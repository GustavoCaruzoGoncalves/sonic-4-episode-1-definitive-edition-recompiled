//! `.rap` license handling. Raw RAP bytes are never logged.

use crate::error::{ErrorKind, PrepError, PrepResult};
use crate::keys::{KeyStore, RAP_E1, RAP_E2, RAP_KEY, RAP_PBOX};
use aes::cipher::{generic_array::GenericArray, BlockDecrypt, KeyInit};

/// Checks size and trivial content. Cryptographic validation happens when the
/// EBOOT is decrypted with the derived klicensee.
pub fn validate_structure(bytes: &[u8]) -> PrepResult<[u8; 16]> {
    if bytes.len() != 16 {
        return Err(PrepError::new(
            ErrorKind::InvalidRap,
            format!("a .rap license is 16 bytes; this file has {} bytes", bytes.len()),
        ));
    }
    if bytes.iter().all(|&b| b == 0) || bytes.iter().all(|&b| b == 0xFF) {
        return Err(PrepError::new(ErrorKind::InvalidRap, "the .rap license is empty"));
    }
    Ok(bytes.try_into().unwrap())
}

/// True when the RAP file name refers to the expected content ID or title ID.
pub fn name_matches(file_name: &str, content_id: &str, title_id: &str) -> bool {
    let stem = file_name.rsplit_once('.').map(|(s, _)| s).unwrap_or(file_name);
    stem.eq_ignore_ascii_case(content_id) || stem.to_ascii_uppercase().contains(&title_id.to_ascii_uppercase())
}

/// RAP -> klicensee (the "rap2rifkey" transform).
pub fn rap_to_klicensee(rap: &[u8; 16], keys: &KeyStore) -> PrepResult<[u8; 16]> {
    let rap_key = keys.require16(RAP_KEY)?;
    let pbox = keys.require16(RAP_PBOX)?;
    let e1 = keys.require16(RAP_E1)?;
    let e2 = keys.require16(RAP_E2)?;
    if pbox.iter().any(|&p| p > 15) {
        return Err(PrepError::new(ErrorKind::InvalidKeys, "[RAP_PBOX] must be a permutation of 0..15"));
    }

    let cipher = aes::Aes128::new(GenericArray::from_slice(&rap_key));
    let mut block = GenericArray::clone_from_slice(rap);
    cipher.decrypt_block(&mut block);
    let mut key: [u8; 16] = block.into();

    for _ in 0..5 {
        for i in 0..16 {
            let p = pbox[i] as usize;
            key[p] ^= e1[p];
        }
        for i in (1..16).rev() {
            let p = pbox[i] as usize;
            let pp = pbox[i - 1] as usize;
            key[p] ^= key[pp];
        }
        let mut o: u8 = 0;
        for i in 0..16 {
            let p = pbox[i] as usize;
            let kc = key[p].wrapping_sub(o);
            let ec2 = e2[p];
            if o != 1 || kc != 0xFF {
                o = if kc < ec2 { 1 } else { 0 };
            }
            key[p] = kc.wrapping_sub(ec2);
        }
    }
    Ok(key)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn structure_checks() {
        assert!(validate_structure(&[0u8; 16]).is_err());
        assert!(validate_structure(&[1u8; 15]).is_err());
        assert!(validate_structure(&[7u8; 16]).is_ok());
    }

    #[test]
    fn name_matching() {
        let cid = "EP0177-NPEB00153_00-SONICDL000000000";
        assert!(name_matches("EP0177-NPEB00153_00-SONICDL000000000.rap", cid, "NPEB00153"));
        assert!(name_matches("npeb00153.RAP", cid, "NPEB00153"));
        assert!(!name_matches("NPUB30127.rap", cid, "NPEB00153"));
    }

    #[test]
    fn missing_keys_are_reported() {
        let ks = KeyStore::parse("[NP_klic_key]\nkey=00000000000000000000000000000001\n").unwrap();
        let err = rap_to_klicensee(&[3u8; 16], &ks).unwrap_err();
        assert_eq!(err.kind, ErrorKind::MissingKeys);
    }
}
