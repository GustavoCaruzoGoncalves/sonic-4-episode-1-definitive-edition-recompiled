//! The February 2010 prototype of the game, from the player's own copy (docs/BETA_LEVELS.md).
//!
//! It is a debug package: its contents are hidden with a key stream made from the
//! package's own header, so no platform key is needed.

use crate::error::{ErrorKind, PrepError, PrepResult};
use crate::pkg::{self, PkgHeader};
use crate::util::{be32, be64};
use std::fs::File;
use std::io::{self, Read, Seek, SeekFrom};
use std::path::Path;
use zip::{CompressionMethod, ZipArchive};

pub const CONTENT_ID: &str = "EP0177-NPEB00153_00-SONICDL000000000";
const ARCHIVE: &str = "USRDIR/data.cpk";

pub trait Source: Read + Seek + Send {}
impl<T: Read + Seek + Send> Source for T {}

/// SHA-1 of exactly 64 bytes.
fn sha1_64(data: &[u8; 64]) -> [u8; 20] {
    let mut h = [0x67452301u32, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0];
    // The message, then its padding: a one bit and the length in bits.
    let mut end = [0u8; 64];
    end[0] = 0x80;
    end[62] = 2;
    for block in [data, &end] {
        let mut w = [0u32; 80];
        for i in 0..16 {
            w[i] = u32::from_be_bytes([block[4 * i], block[4 * i + 1], block[4 * i + 2], block[4 * i + 3]]);
        }
        for i in 16..80 {
            w[i] = (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]).rotate_left(1);
        }
        let [mut a, mut b, mut c, mut d, mut e] = h;
        for (i, w) in w.iter().enumerate() {
            let (f, k) = match i / 20 {
                0 => (b & c | !b & d, 0x5a827999),
                1 => (b ^ c ^ d, 0x6ed9eba1),
                2 => (b & c | b & d | c & d, 0x8f1bbcdc),
                _ => (b ^ c ^ d, 0xca62c1d6u32),
            };
            let t = a.rotate_left(5).wrapping_add(f).wrapping_add(e).wrapping_add(k).wrapping_add(*w);
            (e, d, c, b, a) = (d, c, b.rotate_left(30), a, t);
        }
        for (h, v) in h.iter_mut().zip([a, b, c, d, e]) {
            *h = h.wrapping_add(v);
        }
    }
    let mut out = [0; 20];
    for (o, h) in out.chunks_exact_mut(4).zip(h) {
        o.copy_from_slice(&h.to_be_bytes());
    }
    out
}

/// A stretch of a file as a file of its own.
struct Window<R> {
    inner: R,
    start: u64,
    len: u64,
    pos: u64,
}

impl<R: Read + Seek> Read for Window<R> {
    fn read(&mut self, out: &mut [u8]) -> io::Result<usize> {
        let n = (out.len() as u64).min(self.len.saturating_sub(self.pos)) as usize;
        self.inner.seek(SeekFrom::Start(self.start + self.pos))?;
        let n = self.inner.read(&mut out[..n])?;
        self.pos += n as u64;
        Ok(n)
    }
}

fn moved(pos: u64, len: u64, to: SeekFrom) -> io::Result<u64> {
    match to {
        SeekFrom::Start(p) => Some(p),
        SeekFrom::Current(d) => pos.checked_add_signed(d),
        SeekFrom::End(d) => len.checked_add_signed(d),
    }
    .ok_or_else(|| io::ErrorKind::InvalidInput.into())
}

impl<R> Seek for Window<R> {
    fn seek(&mut self, to: SeekFrom) -> io::Result<u64> {
        self.pos = moved(self.pos, self.len, to)?;
        Ok(self.pos)
    }
}

/// The readable contents of the package, or one file of them.
struct Contents<R> {
    inner: R,
    seed: [u8; 64],
    /// Of the package's data area in `inner`.
    data: u64,
    /// Of this file in the data area.
    start: u64,
    len: u64,
    pos: u64,
}

impl<R: Read + Seek> Read for Contents<R> {
    fn read(&mut self, out: &mut [u8]) -> io::Result<usize> {
        let n = (out.len() as u64).min(self.len.saturating_sub(self.pos)) as usize;
        let at = self.start + self.pos;
        self.inner.seek(SeekFrom::Start(self.data + at))?;
        let n = self.inner.read(&mut out[..n])?;
        let mut done = 0;
        while done < n {
            let (block, skip) = ((at + done as u64) / 16, ((at + done as u64) % 16) as usize);
            self.seed[56..].copy_from_slice(&block.to_be_bytes());
            let key = sha1_64(&self.seed);
            let k = (16 - skip).min(n - done);
            out[done..done + k].iter_mut().zip(&key[skip..16]).for_each(|(b, k)| *b ^= k);
            done += k;
        }
        self.pos += n as u64;
        Ok(n)
    }
}

impl<R> Seek for Contents<R> {
    fn seek(&mut self, to: SeekFrom) -> io::Result<u64> {
        self.pos = moved(self.pos, self.len, to)?;
        Ok(self.pos)
    }
}

/// Another package, or something that is not one.
fn other(msg: impl Into<String>) -> PrepError {
    PrepError::new(ErrorKind::UnsupportedGame, msg)
}

/// The prototype's `data.cpk`, read from its package or from a ZIP with the package.
/// `scratch` is a file that may be written if the ZIP is compressed.
pub fn open_archive<R: Read + Seek + Send + 'static>(mut source: R, scratch: &Path) -> PrepResult<Box<dyn Source>> {
    let io = |e: io::Error| PrepError::io("prototype", e);
    let mut magic = [0; 4];
    source.seek(SeekFrom::Start(0)).map_err(io)?;
    source.read_exact(&mut magic).map_err(|_| other("the file is empty"))?;
    if &magic == b"\x7fPKG" {
        return from_package(source);
    }
    let mut zip = ZipArchive::new(crate::util::in_blocks(source)).map_err(|_| other("neither a package nor a ZIP"))?;
    let name = zip
        .file_names()
        .find(|n| n.to_ascii_lowercase().ends_with(".pkg") && !n.starts_with("__MACOSX"))
        .map(str::to_string)
        .ok_or_else(|| other("no .pkg in the ZIP"))?;
    let bad = |e: zip::result::ZipError| PrepError::new(ErrorKind::InvalidZip, e.to_string());
    let mut file = zip.by_name(&name).map_err(bad)?;
    if file.compression() == CompressionMethod::Stored {
        let (start, len) = (file.data_start(), file.size());
        drop(file);
        return from_package(Window { inner: zip.into_inner(), start, len, pos: 0 });
    }
    if file.size() > 1 << 30 {
        return Err(other("the package is too large"));
    }
    let mut out = File::create(scratch).map_err(io)?;
    crate::util::copy_blocks(&mut file, &mut out).map_err(io)?;
    drop(out);
    from_package(File::open(scratch).map_err(io)?)
}

fn from_package<R: Read + Seek + Send + 'static>(mut source: R) -> PrepResult<Box<dyn Source>> {
    let h: PkgHeader = pkg::read_header(&mut source)?;
    if h.revision != 0 || h.pkg_type != 1 || h.content_id != CONTENT_ID {
        return Err(other(format!("package {} revision {:#x}", h.content_id, h.revision)));
    }
    let io = |e: io::Error| PrepError::io("prototype", e);
    let mut id = [0; 16];
    source.seek(SeekFrom::Start(0x60)).and_then(|_| source.read_exact(&mut id)).map_err(io)?;
    let mut seed = [0; 64];
    for (i, half) in [0, 0, 8, 8].into_iter().enumerate() {
        seed[8 * i..8 * i + 8].copy_from_slice(&id[half..half + 8]);
    }
    let mut all = Contents { inner: source, seed, data: h.data_offset, start: 0, len: h.data_size, pos: 0 };
    let mut read = |at: u64, n: usize| -> PrepResult<Vec<u8>> {
        let mut b = vec![0; n];
        all.seek(SeekFrom::Start(at)).and_then(|_| all.read_exact(&mut b)).map_err(io)?;
        Ok(b)
    };
    let table = read(0, 32 * h.item_count as usize)?;
    let mut found = None;
    for row in table.chunks_exact(32) {
        let n = be32(row, 4) as usize;
        if n == ARCHIVE.len() && read(be32(row, 0) as u64, n)? == ARCHIVE.as_bytes() {
            found = Some((be64(row, 8), be64(row, 16)));
        }
    }
    let (start, len) = found.ok_or_else(|| other("no data.cpk in the package"))?;
    if start.checked_add(len).is_none_or(|end| end > h.data_size) {
        return Err(PrepError::new(ErrorKind::InvalidPkg, "the package is damaged"));
    }
    (all.start, all.len, all.pos) = (start, len, 0);
    Ok(Box::new(all))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sha1_of_a_block() {
        assert_eq!(hex::encode(sha1_64(&[0; 64])), "c8d7d0ef0eedfa82d2ea1aa592845b9a6d4b02b7");
    }

    /// A small package made the same way, alone, stored and compressed in a ZIP.
    #[test]
    fn reads_the_archive_from_a_package_or_a_zip() {
        let content: Vec<u8> = (0..5000u32).map(|i| (i % 251) as u8).collect();
        let make = |content_id: &str| {
            let mut data = Vec::new();
            for v in [32u32, ARCHIVE.len() as u32] {
                data.extend(v.to_be_bytes());
            }
            for v in [80u64, content.len() as u64, 0] {
                data.extend(v.to_be_bytes());
            }
            data.truncate(32);
            data.extend(ARCHIVE.as_bytes());
            data.resize(80, 0);
            data.extend(&content);
            let mut pkg = vec![0u8; 0x100];
            pkg[..4].copy_from_slice(b"\x7fPKG");
            pkg[7] = 1;
            pkg[0x17] = 1;
            pkg[0x20..0x28].copy_from_slice(&0x100u64.to_be_bytes());
            pkg[0x28..0x30].copy_from_slice(&(data.len() as u64).to_be_bytes());
            pkg[0x30..0x30 + content_id.len()].copy_from_slice(content_id.as_bytes());
            (0x60..0x70).for_each(|i| pkg[i] = i as u8);
            let mut seed = [0; 64];
            seed[..8].copy_from_slice(&pkg[0x60..0x68]);
            seed[8..16].copy_from_slice(&pkg[0x60..0x68]);
            seed[16..24].copy_from_slice(&pkg[0x68..0x70]);
            seed[24..32].copy_from_slice(&pkg[0x68..0x70]);
            for (i, block) in data.chunks_mut(16).enumerate() {
                seed[56..].copy_from_slice(&(i as u64).to_be_bytes());
                block.iter_mut().zip(sha1_64(&seed)).for_each(|(b, k)| *b ^= k);
            }
            pkg.extend(data);
            pkg
        };
        let scratch = std::env::temp_dir().join(format!("s4-prototype-{}", std::process::id()));
        let zipped = |method| {
            let mut z = zip::ZipWriter::new(io::Cursor::new(Vec::new()));
            let how = zip::write::SimpleFileOptions::default().compression_method(method);
            z.start_file("a folder/game.PKG", how).unwrap();
            io::Write::write_all(&mut z, &make(CONTENT_ID)).unwrap();
            z.finish().unwrap().into_inner()
        };
        for file in [make(CONTENT_ID), zipped(CompressionMethod::Stored), zipped(CompressionMethod::Deflated)] {
            let mut a = open_archive(io::Cursor::new(file), &scratch).unwrap();
            let mut all = Vec::new();
            a.read_to_end(&mut all).unwrap();
            assert_eq!(all, content);
            let mut part = [0; 37];
            a.seek(SeekFrom::Start(1003)).unwrap();
            a.read_exact(&mut part).unwrap();
            assert_eq!(part, content[1003..1040]);
        }
        let _ = std::fs::remove_file(&scratch);
        for wrong in [make("EP0177-NPEB00153_00-SOMETHINGELSE000"), b"text".to_vec(), vec![]] {
            let e = open_archive(io::Cursor::new(wrong), &scratch).err().unwrap();
            assert_eq!(e.kind, ErrorKind::UnsupportedGame);
        }
    }
}
