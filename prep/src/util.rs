use crate::error::{ErrorKind, PrepError, PrepResult};
use sha2::{Digest, Sha256};
use std::fs::File;
use std::io::{self, BufReader, Read, Write};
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

/// What one read or write of a large file takes. On the Switch every program shares one service for
/// the card: unpacking a game 8 KB at a time, as the ZIP reader does by itself, kept the whole
/// console waiting for minutes.
pub const BLOCK: usize = 1024 * 1024;

/// A ZIP read from the card in large blocks.
pub fn in_blocks<R: Read>(from: R) -> BufReader<R> {
    BufReader::with_capacity(BLOCK, from)
}

/// Fills `buf` with the next block, however little each read gives. 0: the end.
pub fn next_block(from: &mut impl Read, buf: &mut Vec<u8>) -> io::Result<usize> {
    buf.clear();
    from.take(BLOCK as u64).read_to_end(buf)
}

/// `io::copy` with large writes.
pub fn copy_blocks(from: &mut impl Read, to: &mut impl Write) -> io::Result<u64> {
    let (mut buf, mut total) = (Vec::new(), 0);
    loop {
        match next_block(from, &mut buf)? {
            0 => return Ok(total),
            n => total += n as u64,
        }
        to.write_all(&buf)?;
    }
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

    /// Gives 8 KB at a time, as the ZIP reader does.
    struct Drip<'a>(&'a [u8]);
    impl Read for Drip<'_> {
        fn read(&mut self, b: &mut [u8]) -> io::Result<usize> {
            let n = b.len().min(8192).min(self.0.len());
            b[..n].copy_from_slice(&self.0[..n]);
            self.0 = &self.0[n..];
            Ok(n)
        }
    }
    #[derive(Default)]
    struct Writes(Vec<u8>, Vec<usize>);
    impl Write for Writes {
        fn write(&mut self, b: &[u8]) -> io::Result<usize> {
            self.0.extend_from_slice(b);
            self.1.push(b.len());
            Ok(b.len())
        }
        fn flush(&mut self) -> io::Result<()> {
            Ok(())
        }
    }

    #[test]
    fn small_reads_become_large_writes() {
        let data: Vec<u8> = (0..BLOCK * 2 + 77).map(|i| ((i * 31) >> 3) as u8).collect();
        let mut out = Writes::default();
        assert_eq!(copy_blocks(&mut Drip(&data), &mut out).unwrap(), data.len() as u64);
        assert!(out.0 == data);
        assert_eq!(out.1, [BLOCK, BLOCK, 77]);
    }


    #[test]
    fn rejects_unsafe_paths() {
        assert!(safe_relative_path("../x").is_err());
        assert!(safe_relative_path("/etc/passwd").is_err());
        assert!(safe_relative_path("C:/Windows").is_err());
        assert!(safe_relative_path("a/../../b").is_err());
        assert_eq!(safe_relative_path("USRDIR\\data.cpk").unwrap(), "USRDIR/data.cpk");
    }
}
