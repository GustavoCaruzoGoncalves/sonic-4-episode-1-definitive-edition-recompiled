//! Checks that a `.rap` belongs to the licence file of an unlock package.
//!
//! Only the check: the runtime is what opens the file. The unlock packages carry the oldest
//! form of the format (NPD version 1, licence type 2, no flags): each block is encrypted
//! with AES(key, block number) and its AES-CMAC under that same key is in the table at 0x100.

use crate::error::{ErrorKind, PrepError, PrepResult};
use aes::cipher::{generic_array::GenericArray, BlockEncrypt, KeyInit};

fn invalid(msg: impl Into<String>) -> PrepError {
    PrepError::new(ErrorKind::InvalidPkg, msg)
}

fn encrypt(key: &[u8; 16], block: [u8; 16]) -> [u8; 16] {
    let mut b = GenericArray::from(block);
    aes::Aes128::new(key.into()).encrypt_block(&mut b);
    b.into()
}

/// AES-CMAC (RFC 4493).
fn cmac(key: &[u8; 16], msg: &[u8]) -> [u8; 16] {
    let double = |b: [u8; 16]| {
        let v = u128::from_be_bytes(b);
        ((v << 1) ^ if v >> 127 == 1 { 0x87 } else { 0 }).to_be_bytes()
    };
    let k1 = double(encrypt(key, [0; 16]));
    let blocks = msg.len().div_ceil(16).max(1);
    let mut x = [0u8; 16];
    for i in 0..blocks {
        let part = &msg[i * 16..msg.len().min(i * 16 + 16)];
        let mut block = [0u8; 16];
        block[..part.len()].copy_from_slice(part);
        if i == blocks - 1 {
            let last = if part.len() == 16 {
                k1
            } else {
                block[part.len()] = 0x80;
                double(k1)
            };
            for (b, k) in block.iter_mut().zip(last) {
                *b ^= k;
            }
        }
        for (a, b) in x.iter_mut().zip(block) {
            *a ^= b;
        }
        x = encrypt(key, x);
    }
    x
}

/// True when `rif_key` (from [`crate::rap::rap_to_klicensee`]) opens this licence file.
pub fn opens_with(edat: &[u8], content_id: &str, rif_key: &[u8; 16]) -> PrepResult<bool> {
    if edat.len() < 0x120 || &edat[0..4] != b"NPD\0" {
        return Err(invalid("the licence file is damaged"));
    }
    let be32 = |o: usize| u32::from_be_bytes(edat[o..o + 4].try_into().unwrap());
    let (version, license, flags, block_size) = (be32(4), be32(8), be32(0x80), be32(0x84) as usize);
    let size = u64::from_be_bytes(edat[0x88..0x90].try_into().unwrap());
    if version != 1 || license != 2 || flags != 0 {
        return Err(invalid(format!("unknown licence file (version {version}, licence {license}, flags {flags:#x})")));
    }
    let id = &edat[0x10..0x40];
    let id = &id[..id.iter().position(|&b| b == 0).unwrap_or(id.len())];
    if !id.eq_ignore_ascii_case(content_id.as_bytes()) {
        return Err(invalid("the licence file is for other content"));
    }
    if size == 0 || size > edat.len() as u64 || block_size == 0 {
        return Err(invalid("the licence file is damaged"));
    }
    let size = size as usize;
    let blocks = size.div_ceil(block_size);
    let mut at = 0x100 + blocks * 16;
    for i in 0..blocks {
        let len = block_size.min(size - i * block_size).next_multiple_of(16);
        let data = edat.get(at..at + len).ok_or_else(|| invalid("the licence file is cut short"))?;
        let mut number = [0u8; 16];
        number[12..].copy_from_slice(&(i as u32).to_be_bytes());
        if cmac(&encrypt(rif_key, number), data) != edat[0x100 + i * 16..0x110 + i * 16] {
            return Ok(false);
        }
        at += len;
    }
    Ok(true)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn cmac_vectors() {
        // RFC 4493, examples 1 to 3.
        let key: [u8; 16] = hex::decode("2b7e151628aed2a6abf7158809cf4f3c").unwrap().try_into().unwrap();
        let msg = hex::decode("6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e5130c81c46a35ce411").unwrap();
        assert_eq!(hex::encode(cmac(&key, b"")), "bb1d6929e95937287fa37d129b756746");
        assert_eq!(hex::encode(cmac(&key, &msg[..16])), "070a16b46b4d4144f79bdd9dd04a287c");
        assert_eq!(hex::encode(cmac(&key, &msg)), "dfa66747de9ae63030ca32611497c827");
    }

    #[test]
    fn only_the_right_key_opens_a_licence() {
        let (id, key) = ("UP0177-NPUB30127_00-SONICDLLICENSE00", [5u8; 16]);
        let mut f = vec![0u8; 0x110 + 64];
        f[..4].copy_from_slice(b"NPD\0");
        f[7] = 1;
        f[11] = 2;
        f[0x10..0x10 + id.len()].copy_from_slice(id.as_bytes());
        f[0x86] = 0x40;
        f[0x8F] = 64;
        for (i, b) in f[0x110..].iter_mut().enumerate() {
            *b = i as u8;
        }
        let mac = cmac(&encrypt(&key, [0; 16]), &f[0x110..]);
        f[0x100..0x110].copy_from_slice(&mac);
        assert!(opens_with(&f, id, &key).unwrap());
        assert!(!opens_with(&f, id, &[6u8; 16]).unwrap());
        assert!(opens_with(&f, "JP0177-NPJB00035_00-SONICDLLICENSE00", &key).is_err());
        assert!(opens_with(&f[..0x130], id, &key).is_err());
        f[0x115] ^= 1;
        assert!(!opens_with(&f, id, &key).unwrap());
    }
}
