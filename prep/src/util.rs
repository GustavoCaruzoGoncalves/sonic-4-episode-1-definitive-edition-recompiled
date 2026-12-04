use crate::error::{ErrorKind, PrepError, PrepResult};
use sha2::{Digest, Sha256};
use std::fs::File;
use std::io::Read;
use std::path::{Component, Path};

pub fn sha256_file(path: &Path) -> PrepResult<String> {
    let mut f = File::open(path).map_err(|e| PrepError::io(format!("open {}", path.display()), e))?;
    let mut h = Sha256::new();
    let mut buf = vec![0u8; 256 * 1024];
    loop {
        let n = f.read(&mut buf).map_err(|e| PrepError::io(format!("read {}", path.display()), e))?;
        if n == 0 {
            break;
        }
        h.update(&buf[..n]);
    }
    Ok(hex::encode(h.finalize()))
}

pub fn sha256_bytes(data: &[u8]) -> String {
    hex::encode(Sha256::digest(data))
}

/// Rejects absolute paths, drive prefixes, `..` and NUL bytes. Returns a `/`-separated path.
pub fn safe_relative_path(raw: &str) -> PrepResult<String> {
    if raw.is_empty() || raw.contains('\0') {
        return Err(PrepError::new(ErrorKind::UnsafePath, format!("invalid path '{raw}'")));
    }
    let norm = raw.replace('\\', "/");
    let b = norm.as_bytes();
    if norm.starts_with('/') || (b.len() >= 2 && b[0].is_ascii_alphabetic() && b[1] == b':') {
        return Err(PrepError::new(ErrorKind::UnsafePath, format!("absolute path rejected: '{raw}'")));
    }
    for c in Path::new(&norm).components() {
        match c {
            Component::Normal(_) | Component::CurDir => {}
            _ => return Err(PrepError::new(ErrorKind::UnsafePath, format!("path traversal rejected: '{raw}'"))),
        }
    }
    Ok(norm)
}

pub fn be16(b: &[u8], o: usize) -> u16 {
    u16::from_be_bytes([b[o], b[o + 1]])
}
pub fn be32(b: &[u8], o: usize) -> u32 {
    u32::from_be_bytes(b[o..o + 4].try_into().unwrap())
}
pub fn be64(b: &[u8], o: usize) -> u64 {
    u64::from_be_bytes(b[o..o + 8].try_into().unwrap())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rejects_unsafe_paths() {
        assert!(safe_relative_path("../x").is_err());
        assert!(safe_relative_path("/etc/passwd").is_err());
        assert!(safe_relative_path("C:/Windows").is_err());
        assert!(safe_relative_path("a/../../b").is_err());
        assert_eq!(safe_relative_path("USRDIR\\data.cpk").unwrap(), "USRDIR/data.cpk");
    }
}
