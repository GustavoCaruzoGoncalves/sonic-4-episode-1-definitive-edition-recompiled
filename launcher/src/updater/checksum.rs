//! SHA-256 checks against the GitHub asset digest and `SHA256SUMS.txt`.
//!
//! The published manifest uses GNU coreutils form: `<64 hex><two spaces><filename>`.

use crate::updater::github::{decode_sha256_hex, RemoteFile};
use sha2::{Digest, Sha256};
use std::fs::File;
use std::io::{self, Read};
use std::path::Path;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Integrity {
    Verified,
    Missing,
    Mismatch,
    Conflict,
}

pub fn parse_sha256sums(text: &str) -> Vec<(String, [u8; 32])> {
    let mut out = Vec::new();
    for line in text.lines() {
        let line = line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let mut parts = line.split_whitespace();
        let Some(hash) = parts.next() else { continue };
        let Some(mut name) = parts.next() else {
            continue;
        };
        if parts.next().is_some() {
            continue;
        }
        if let Some(stripped) = name.strip_prefix('*') {
            name = stripped;
        }
        if let Some(bytes) = decode_sha256_hex(hash) {
            out.push((name.to_string(), bytes));
        }
    }
    out
}

pub fn lookup_sums<'a>(entries: &'a [(String, [u8; 32])], filename: &str) -> Option<[u8; 32]> {
    entries
        .iter()
        .find(|(name, _)| name.eq_ignore_ascii_case(filename))
        .map(|(_, hash)| *hash)
}

/// Combines the asset digest GitHub publishes with the project manifest.
/// A disagreement between the two published values is a conflict, before the
/// downloaded bytes are trusted.
pub fn expected_sha256(
    asset: &RemoteFile,
    sums_entry: Option<[u8; 32]>,
) -> Result<Option<[u8; 32]>, Integrity> {
    match (asset.sha256, sums_entry) {
        (Some(a), Some(b)) if a != b => Err(Integrity::Conflict),
        (Some(a), _) => Ok(Some(a)),
        (None, Some(b)) => Ok(Some(b)),
        (None, None) => Ok(None),
    }
}

pub fn integrity_of(actual: [u8; 32], expected: Option<[u8; 32]>) -> Integrity {
    match expected {
        None => Integrity::Missing,
        Some(exp) if hashes_equal(actual, exp) => Integrity::Verified,
        Some(_) => Integrity::Mismatch,
    }
}

pub fn hashes_equal(a: [u8; 32], b: [u8; 32]) -> bool {
    let mut diff = 0u8;
    for (x, y) in a.iter().zip(b.iter()) {
        diff |= x ^ y;
    }
    diff == 0
}

pub fn sha256_file(path: &Path) -> io::Result<[u8; 32]> {
    let mut file = File::open(path)?;
    let mut hasher = Sha256::new();
    let mut buf = [0u8; 64 * 1024];
    loop {
        let n = file.read(&mut buf)?;
        if n == 0 {
            break;
        }
        hasher.update(&buf[..n]);
    }
    let digest = hasher.finalize();
    let mut out = [0u8; 32];
    out.copy_from_slice(&digest);
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_published_gnu_format() {
        let text = "\
85884eb2aa39ffd376edb3061fd0e5f5c35124b494ad4b6e4cd12cf8727b0316  Sonic4RecompLauncher_Windows_x64_v0.1.0-alpha.1.zip
fb1b612abf9e3643edfe2f23c5e7cb4e17ba941f0bb65c02d8ba5def2bd6a341  Sonic4Recomp_Android_ARM64_v0.1.0-alpha.1.apk
";
        let entries = parse_sha256sums(text);
        assert_eq!(entries.len(), 2);
        let zip = lookup_sums(
            &entries,
            "Sonic4RecompLauncher_Windows_x64_v0.1.0-alpha.1.zip",
        )
        .unwrap();
        assert_eq!(
            hex::encode(zip),
            "85884eb2aa39ffd376edb3061fd0e5f5c35124b494ad4b6e4cd12cf8727b0316"
        );
    }

    #[test]
    fn mismatch_conflict_and_missing() {
        let file = RemoteFile {
            name: "a.zip".into(),
            url: "https://github.com/x".into(),
            size: 1,
            sha256: Some([1u8; 32]),
        };
        assert_eq!(
            expected_sha256(&file, Some([1u8; 32])).unwrap(),
            Some([1u8; 32])
        );
        assert_eq!(
            expected_sha256(&file, Some([2u8; 32])),
            Err(Integrity::Conflict)
        );
        let bare = RemoteFile {
            sha256: None,
            ..file.clone()
        };
        assert_eq!(expected_sha256(&bare, None).unwrap(), None);
        assert_eq!(
            integrity_of([1u8; 32], Some([1u8; 32])),
            Integrity::Verified
        );
        assert_eq!(
            integrity_of([1u8; 32], Some([2u8; 32])),
            Integrity::Mismatch
        );
        assert_eq!(integrity_of([1u8; 32], None), Integrity::Missing);

        let dir = std::env::temp_dir().join("sonic4_checksum_mismatch");
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        let path = dir.join("file.bin");
        std::fs::write(&path, b"not-the-expected-bytes").unwrap();
        let actual = sha256_file(&path).unwrap();
        assert_eq!(integrity_of(actual, Some([9u8; 32])), Integrity::Mismatch);
        let _ = std::fs::remove_dir_all(&dir);
    }
}
