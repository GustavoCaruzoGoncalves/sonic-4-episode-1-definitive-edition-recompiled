//! PS3 retail `.pkg` reader. The AES key comes from the user's keys file.

use crate::error::{ErrorKind, PrepError, PrepResult};
use crate::sfo;
use crate::util::{be16, be32, be64, safe_relative_path};
use aes::cipher::{KeyIvInit, StreamCipher, StreamCipherSeek};
use std::fs::{self, File};
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::Path;
use std::sync::atomic::{AtomicBool, Ordering};

type Aes128Ctr = ctr::Ctr128BE<aes::Aes128>;

#[derive(Debug, Clone, Default)]
pub struct PkgHeader {
    pub revision: u16,
    pub pkg_type: u16,
    pub item_count: u32,
    pub data_offset: u64,
    pub data_size: u64,
    pub content_id: String,
    pub iv: [u8; 16],
}

impl PkgHeader {
    pub fn is_retail_ps3(&self) -> bool {
        (self.revision & 0x8000) != 0 && self.pkg_type == 0x0001
    }
}

#[derive(Debug, Clone)]
pub struct PkgEntry {
    pub name: String,
    pub data_offset: u64,
    pub data_size: u64,
    pub entry_type: u32,
}

impl PkgEntry {
    pub fn is_directory(&self) -> bool {
        (self.entry_type & 0xFF) == 4
    }
}

#[derive(Debug, Clone)]
pub struct PkgContents {
    pub header: PkgHeader,
    pub entries: Vec<PkgEntry>,
    pub title: Option<String>,
    pub app_version: Option<String>,
    pub sfo_title_id: Option<String>,
}

fn invalid(msg: impl Into<String>) -> PrepError {
    PrepError::new(ErrorKind::InvalidPkg, msg)
}

/// Reads the unencrypted PKG header. Needs no key.
pub fn read_header<R: Read + Seek>(r: &mut R) -> PrepResult<PkgHeader> {
    let len = r.seek(SeekFrom::End(0)).map_err(|e| PrepError::io("PKG", e))?;
    r.seek(SeekFrom::Start(0)).map_err(|e| PrepError::io("PKG", e))?;
    if len < 0xC0 {
        return Err(invalid("file is too small to be a PS3 package"));
    }
    let mut h = [0u8; 0x80];
    r.read_exact(&mut h).map_err(|e| PrepError::io("PKG header", e))?;
    if &h[0..4] != b"\x7fPKG" {
        return Err(invalid("not a PS3 package (missing \\x7fPKG signature)"));
    }
    let data_offset = be64(&h, 0x20);
    let data_size = be64(&h, 0x28);
    let item_count = be32(&h, 0x14);
    if data_offset.checked_add(data_size).map_or(true, |end| end > len) {
        return Err(invalid("package is truncated or corrupted"));
    }
    if item_count == 0 || item_count > 65536 {
        return Err(invalid("invalid item count"));
    }
    let cid = &h[0x30..0x54];
    let end = cid.iter().position(|&b| b == 0).unwrap_or(cid.len());
    let mut iv = [0u8; 16];
    iv.copy_from_slice(&h[0x70..0x80]);
    Ok(PkgHeader {
        revision: be16(&h, 0x04),
        pkg_type: be16(&h, 0x06),
        item_count,
        data_offset,
        data_size,
        content_id: String::from_utf8_lossy(&cid[..end]).trim().to_string(),
        iv,
    })
}

fn decrypt_at(key: &[u8; 16], iv: &[u8; 16], rel: u64, buf: &mut [u8]) {
    let mut c = Aes128Ctr::new(key.into(), iv.into());
    c.seek(rel);
    c.apply_keystream(buf);
}

fn read_decrypted<R: Read + Seek>(
    r: &mut R,
    h: &PkgHeader,
    key: &[u8; 16],
    rel: u64,
    len: usize,
) -> PrepResult<Vec<u8>> {
    let mut buf = vec![0u8; len];
    r.seek(SeekFrom::Start(h.data_offset + rel)).map_err(|e| PrepError::io("PKG", e))?;
    r.read_exact(&mut buf).map_err(|e| PrepError::io("PKG", e))?;
    decrypt_at(key, &h.iv, rel, &mut buf);
    Ok(buf)
}

/// Decrypts the entry table. A wrong key shows up as an invalid table.
pub fn read_contents<R: Read + Seek>(r: &mut R, key: &[u8; 16]) -> PrepResult<PkgContents> {
    let header = read_header(r)?;
    if !header.is_retail_ps3() {
        return Err(invalid(format!(
            "only PS3 retail packages are supported (revision 0x{:04X}, type 0x{:04X})",
            header.revision, header.pkg_type
        )));
    }
    let table = read_decrypted(r, &header, key, 0, header.item_count as usize * 32)?;
    let mut entries = Vec::with_capacity(header.item_count as usize);
    let mut title = None;
    let mut app_version = None;
    let mut sfo_title_id = None;
    for i in 0..header.item_count as usize {
        let b = i * 32;
        let name_off = be32(&table, b) as u64;
        let name_size = be32(&table, b + 4) as usize;
        let data_offset = be64(&table, b + 8);
        let data_size = be64(&table, b + 16);
        let entry_type = be32(&table, b + 24);
        let bad_range = |o: u64, s: u64| o.checked_add(s).map_or(true, |e| e > header.data_size);
        if name_size == 0 || name_size > 1024 || bad_range(name_off, name_size as u64) || bad_range(data_offset, data_size) {
            return Err(PrepError::new(
                ErrorKind::InvalidKeys,
                "the package entry table is invalid: PKG_AES_KEY in the keys file is wrong, or the package is damaged",
            ));
        }
        let raw = read_decrypted(r, &header, key, name_off, name_size)?;
        let name = String::from_utf8_lossy(&raw).trim_end_matches('\0').replace('\\', "/");
        if name.eq_ignore_ascii_case("PARAM.SFO") && data_size <= 1024 * 1024 {
            let sfo_raw = read_decrypted(r, &header, key, data_offset, data_size as usize)?;
            if let Ok(s) = sfo::parse_sfo(&sfo_raw) {
                title = s.get_str("TITLE").map(|t| t.replace('\n', " ").trim().to_string());
                app_version = s.get_str("APP_VER").or_else(|| s.get_str("VERSION")).map(|v| v.trim().to_string());
                sfo_title_id = s.get_str("TITLE_ID").map(|v| v.trim().to_ascii_uppercase());
            }
        }
        entries.push(PkgEntry { name, data_offset, data_size, entry_type });
    }
    Ok(PkgContents { header, entries, title, app_version, sfo_title_id })
}

/// Extracts every entry under `dest`. Progress is `(bytes_done, bytes_total, entry_name)`.
pub fn extract<R, F>(
    r: &mut R,
    contents: &PkgContents,
    key: &[u8; 16],
    dest: &Path,
    cancel: &AtomicBool,
    mut progress: F,
) -> PrepResult<()>
where
    R: Read + Seek,
    F: FnMut(u64, u64, &str),
{
    fs::create_dir_all(dest).map_err(|e| PrepError::io("create extraction folder", e))?;
    let total: u64 = contents.entries.iter().filter(|e| !e.is_directory()).map(|e| e.data_size).sum();
    let mut done = 0u64;
    let mut chunk = vec![0u8; 1024 * 1024];
    let h = &contents.header;
    for entry in &contents.entries {
        if cancel.load(Ordering::Relaxed) {
            return Err(PrepError::new(ErrorKind::Cancelled, "import cancelled"));
        }
        let rel = safe_relative_path(&entry.name)?;
        let out = dest.join(&rel);
        if entry.is_directory() {
            fs::create_dir_all(&out).map_err(|e| PrepError::io(format!("create {rel}"), e))?;
            continue;
        }
        if let Some(p) = out.parent() {
            fs::create_dir_all(p).map_err(|e| PrepError::io(format!("create {}", p.display()), e))?;
        }
        let mut f = File::create(&out).map_err(|e| PrepError::io(format!("create {rel}"), e))?;
        r.seek(SeekFrom::Start(h.data_offset + entry.data_offset)).map_err(|e| PrepError::io("PKG", e))?;
        let mut remaining = entry.data_size;
        let mut pos = entry.data_offset;
        while remaining > 0 {
            if cancel.load(Ordering::Relaxed) {
                return Err(PrepError::new(ErrorKind::Cancelled, "import cancelled"));
            }
            let n = (remaining as usize).min(chunk.len());
            r.read_exact(&mut chunk[..n]).map_err(|e| PrepError::io(format!("read {rel}"), e))?;
            decrypt_at(key, &h.iv, pos, &mut chunk[..n]);
            f.write_all(&chunk[..n]).map_err(|e| PrepError::io(format!("write {rel}"), e))?;
            remaining -= n as u64;
            pos += n as u64;
            done += n as u64;
            progress(done, total, &rel);
        }
    }
    Ok(())
}
