//! NPDRM SELF (`EBOOT.BIN`) -> ELF64 decryption.
//!
//! Format reference: public PS3 developer wiki documentation of the SCE/SELF
//! container, and RPCS3's `rpcs3/Crypto/unself.cpp` as a behavioural reference
//! (no RPCS3 code is included). Every key comes from the in-memory platform store.

use crate::error::{ErrorKind, PrepError, PrepResult};
use crate::keys::{KeyStore, NP_KLIC_KEY};
use crate::util::{be16, be32, be64, sha256_bytes};
use aes::cipher::{generic_array::GenericArray, BlockDecrypt, BlockDecryptMut, KeyInit, KeyIvInit, StreamCipher};
use std::io::Read;

type Aes128Ctr = ctr::Ctr128BE<aes::Aes128>;
type Aes128CbcDec = cbc::Decryptor<aes::Aes128>;
type Aes256CbcDec = cbc::Decryptor<aes::Aes256>;

const SCE_HEADER: usize = 0x20;
const META_INFO: usize = 0x40;
const META_HEADER: usize = 0x20;
const META_SECTION: usize = 0x30;

#[derive(Debug, Clone)]
pub struct SelfInfo {
    pub key_revision: u16,
    pub self_type: u32,
    pub app_version: u64,
    pub npdrm: Option<NpdInfo>,
}

#[derive(Debug, Clone)]
pub struct NpdInfo {
    pub license: u32,
    pub app_type: u32,
    pub content_id: String,
}

impl SelfInfo {
    pub fn self_type_name(&self) -> &'static str {
        match self.self_type {
            1 => "LV0",
            2 => "LV1",
            3 => "LV2",
            4 => "APP",
            5 => "ISO",
            6 => "LDR",
            8 => "NPDRM",
            _ => "UNKNOWN",
        }
    }
}

#[derive(Debug, Clone)]
struct Layout {
    info: SelfInfo,
    metadata_offset: usize,
    header_len: usize,
    elf_off: usize,
    phdr_off: usize,
    shdr_off: usize,
}

fn bad(msg: impl Into<String>) -> PrepError {
    PrepError::new(ErrorKind::InvalidSelf, msg)
}

fn slice(b: &[u8], off: usize, len: usize) -> PrepResult<&[u8]> {
    off.checked_add(len).filter(|&e| e <= b.len()).map(|e| &b[off..e]).ok_or_else(|| bad("SELF structure out of bounds"))
}

fn parse_layout(s: &[u8]) -> PrepResult<Layout> {
    if s.len() < 0x80 || &s[0..4] != b"SCE\0" {
        return Err(bad("EBOOT.BIN is not an SCE container"));
    }
    if be16(s, 0x0A) != 1 {
        return Err(bad("SCE container is not a SELF"));
    }
    let key_revision = be16(s, 0x08);
    let metadata_offset = be32(s, 0x0C) as usize;
    let header_len = be64(s, 0x10) as usize;
    let appinfo_off = be64(s, 0x28) as usize;
    let elf_off = be64(s, 0x30) as usize;
    let phdr_off = be64(s, 0x38) as usize;
    let shdr_off = be64(s, 0x40) as usize;
    let ctrl_off = be64(s, 0x58) as usize;
    let ctrl_size = be64(s, 0x60) as usize;
    if header_len > s.len() || header_len < SCE_HEADER + metadata_offset + META_INFO + META_HEADER {
        return Err(bad("invalid SELF header length"));
    }
    let app = slice(s, appinfo_off, 0x20)?;
    let self_type = be32(app, 0x0C);
    let app_version = be64(app, 0x10);

    let mut npdrm = None;
    let ctrl = slice(s, ctrl_off, ctrl_size)?;
    let mut o = 0usize;
    while o + 0x10 <= ctrl.len() {
        let ty = be32(ctrl, o);
        let size = be32(ctrl, o + 4) as usize;
        if size < 0x10 || o + size > ctrl.len() {
            break;
        }
        if ty == 3 && size >= 0x10 + 0x40 {
            let n = &ctrl[o + 0x10..o + size];
            if &n[0..4] == b"NPD\0" {
                let cid = &n[0x10..0x40];
                let end = cid.iter().position(|&b| b == 0).unwrap_or(cid.len());
                npdrm = Some(NpdInfo {
                    license: be32(n, 8),
                    app_type: be32(n, 0x0C),
                    content_id: String::from_utf8_lossy(&cid[..end]).to_string(),
                });
            }
        }
        o += size;
    }
    Ok(Layout {
        info: SelfInfo { key_revision, self_type, app_version, npdrm },
        metadata_offset,
        header_len,
        elf_off,
        phdr_off,
        shdr_off,
    })
}

/// Reads identification fields without any key.
pub fn inspect(self_bytes: &[u8]) -> PrepResult<SelfInfo> {
    Ok(parse_layout(self_bytes)?.info)
}

pub struct DecryptedElf {
    pub bytes: Vec<u8>,
    pub sha256: String,
    pub info: SelfInfo,
}

fn aes128_ecb_decrypt(key: &[u8; 16], block: &[u8; 16]) -> [u8; 16] {
    let c = aes::Aes128::new(GenericArray::from_slice(key));
    let mut b = GenericArray::clone_from_slice(block);
    c.decrypt_block(&mut b);
    b.into()
}

fn write_at(out: &mut Vec<u8>, off: usize, data: &[u8]) {
    let end = off + data.len();
    if out.len() < end {
        out.resize(end, 0);
    }
    out[off..end].copy_from_slice(data);
}

/// Decrypts an NPDRM/APP SELF. `klicensee` is required for NPDRM local/network licenses.
pub fn decrypt(self_bytes: &[u8], klicensee: Option<&[u8; 16]>, keys: &KeyStore) -> PrepResult<DecryptedElf> {
    let l = parse_layout(self_bytes)?;
    if l.info.key_revision & 0x8000 != 0 {
        return Err(bad("debug/fake SELF files are not supported"));
    }
    let type_name = l.info.self_type_name();
    let (erk, riv) = keys.self_keys(type_name, l.info.key_revision).ok_or_else(|| {
        PrepError::new(
            ErrorKind::MissingKeys,
            format!("the keys file has no SELF keyset for self_type={type_name} revision={:04X}", l.info.key_revision),
        )
    })?;

    let mi_off = SCE_HEADER + l.metadata_offset;
    let mut meta_info: [u8; META_INFO] = slice(self_bytes, mi_off, META_INFO)?.try_into().unwrap();

    if let Some(npd) = &l.info.npdrm {
        let klic = match npd.license {
            1 | 2 => *klicensee.ok_or_else(|| {
                PrepError::new(ErrorKind::InvalidRap, "this EBOOT needs the game's .rap license")
            })?,
            3 => keys.require16("NP_klic_free")?,
            other => return Err(bad(format!("unsupported NPDRM license type {other}"))),
        };
        let klic_key = keys.require16(NP_KLIC_KEY)?;
        let npdrm_key = aes128_ecb_decrypt(&klic_key, &klic);
        Aes128CbcDec::new(GenericArray::from_slice(&npdrm_key), &GenericArray::default())
            .decrypt_padded_mut::<cbc::cipher::block_padding::NoPadding>(&mut meta_info)
            .map_err(|_| bad("metadata info size"))?;
    }
    Aes256CbcDec::new(GenericArray::from_slice(&erk), GenericArray::from_slice(&riv))
        .decrypt_padded_mut::<cbc::cipher::block_padding::NoPadding>(&mut meta_info)
        .map_err(|_| bad("metadata info size"))?;

    if meta_info[0x10..0x20].iter().any(|&b| b != 0) || meta_info[0x30..0x40].iter().any(|&b| b != 0) {
        return Err(PrepError::new(
            ErrorKind::DecryptFailed,
            "could not decrypt the EBOOT metadata: the .rap license does not belong to this package, or the platform crypto material is wrong",
        ));
    }
    let meta_key: [u8; 16] = meta_info[0x00..0x10].try_into().unwrap();
    let meta_iv: [u8; 16] = meta_info[0x20..0x30].try_into().unwrap();

    let mh_off = mi_off + META_INFO;
    let mut mh = slice(self_bytes, mh_off, l.header_len - mh_off)?.to_vec();
    Aes128Ctr::new(GenericArray::from_slice(&meta_key), GenericArray::from_slice(&meta_iv)).apply_keystream(&mut mh);

    let section_count = be32(&mh, 0x0C) as usize;
    let key_count = be32(&mh, 0x10) as usize;
    let keys_off = META_HEADER + section_count * META_SECTION;
    if section_count > 256 || key_count > 1024 || keys_off + key_count * 16 > mh.len() {
        return Err(PrepError::new(ErrorKind::DecryptFailed, "decrypted metadata header is invalid"));
    }
    let data_key = |i: usize| -> PrepResult<[u8; 16]> {
        if i >= key_count {
            return Err(bad("metadata key index out of range"));
        }
        Ok(mh[keys_off + i * 16..keys_off + i * 16 + 16].try_into().unwrap())
    };

    let ehdr = slice(self_bytes, l.elf_off, 0x40)?;
    if &ehdr[0..4] != b"\x7fELF" || ehdr[4] != 2 {
        return Err(bad("embedded ELF header is not ELF64"));
    }
    let e_phoff = be64(ehdr, 0x20) as usize;
    let e_shoff = be64(ehdr, 0x28) as usize;
    let e_phnum = be16(ehdr, 0x38) as usize;
    let e_shnum = be16(ehdr, 0x3C) as usize;
    let phdrs = slice(self_bytes, l.phdr_off, e_phnum * 0x38)?;

    let mut out = Vec::with_capacity(self_bytes.len() * 2);
    write_at(&mut out, 0, ehdr);

    for i in 0..section_count {
        let sh = &mh[META_HEADER + i * META_SECTION..META_HEADER + (i + 1) * META_SECTION];
        let data_offset = be64(sh, 0x00) as usize;
        let data_size = be64(sh, 0x08) as usize;
        let ty = be32(sh, 0x10);
        let index = be32(sh, 0x14) as usize;
        let encrypted = be32(sh, 0x20);
        let compressed = be32(sh, 0x2C);
        if ty != 2 {
            continue;
        }
        if index >= e_phnum {
            return Err(bad("metadata section refers to a missing program header"));
        }
        let ph = &phdrs[index * 0x38..(index + 1) * 0x38];
        let p_offset = be64(ph, 0x08) as usize;
        let p_filesz = be64(ph, 0x20) as usize;
        let mut data = slice(self_bytes, data_offset, data_size)?.to_vec();
        if encrypted == 3 {
            let k = data_key(be32(sh, 0x24) as usize)?;
            let iv = data_key(be32(sh, 0x28) as usize)?;
            Aes128Ctr::new(GenericArray::from_slice(&k), GenericArray::from_slice(&iv)).apply_keystream(&mut data);
        }
        if compressed == 2 {
            let mut inflated = Vec::with_capacity(p_filesz);
            flate2::read::ZlibDecoder::new(&data[..])
                .take(p_filesz as u64)
                .read_to_end(&mut inflated)
                .map_err(|_| PrepError::new(ErrorKind::DecryptFailed, "segment decompression failed (wrong keys or license)"))?;
            write_at(&mut out, p_offset, &inflated);
        } else {
            write_at(&mut out, p_offset, &data);
        }
    }

    if l.shdr_off != 0 && e_shnum > 0 {
        let shdrs = slice(self_bytes, l.shdr_off, e_shnum * 0x40)?;
        write_at(&mut out, e_shoff, shdrs);
    }
    if e_phnum > 0 {
        write_at(&mut out, e_phoff, phdrs);
    }

    let sha256 = sha256_bytes(&out);
    Ok(DecryptedElf { bytes: out, sha256, info: l.info })
}

/// Big-endian ELF64 PPC64 executable check.
pub fn validate_ppc64_elf(b: &[u8]) -> PrepResult<()> {
    if b.len() < 64 || &b[0..4] != b"\x7fELF" || b[4] != 2 || b[5] != 2 {
        return Err(bad("output is not a big-endian ELF64"));
    }
    if be16(b, 16) != 2 || be16(b, 18) != 21 {
        return Err(bad("output is not a PPC64 executable"));
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rejects_non_self() {
        assert!(inspect(&[0u8; 0x100]).is_err());
        assert!(validate_ppc64_elf(b"\x7fELF").is_err());
    }
}
