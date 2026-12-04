use crate::error::{ErrorKind, PrepError, PrepResult};
use std::collections::BTreeMap;

#[derive(Debug, Clone)]
pub enum SfoValue {
    Utf8(String),
    Int32(u32),
    Bytes(Vec<u8>),
}

#[derive(Debug, Clone, Default)]
pub struct SfoFile {
    pub entries: BTreeMap<String, SfoValue>,
}

impl SfoFile {
    pub fn get_str(&self, key: &str) -> Option<&str> {
        match self.entries.get(key) {
            Some(SfoValue::Utf8(s)) => Some(s.as_str()),
            _ => None,
        }
    }
}

fn bad(msg: &str) -> PrepError {
    PrepError::new(ErrorKind::InvalidPkg, format!("PARAM.SFO: {msg}"))
}

/// Parses a PlayStation 3 `PARAM.SFO` (`\0PSF`) table.
pub fn parse_sfo(data: &[u8]) -> PrepResult<SfoFile> {
    if data.len() > 1024 * 1024 {
        return Err(bad("larger than 1 MiB"));
    }
    if data.len() < 20 || &data[0..4] != b"\x00PSF" {
        return Err(bad("invalid header"));
    }
    let le32 = |o: usize| u32::from_le_bytes(data[o..o + 4].try_into().unwrap()) as usize;
    let le16 = |o: usize| u16::from_le_bytes(data[o..o + 2].try_into().unwrap());
    let key_table = le32(8);
    let data_table = le32(12);
    let count = le32(16);
    let index_end = count.checked_mul(16).and_then(|v| v.checked_add(20)).ok_or_else(|| bad("overflow"))?;
    if index_end > data.len() || key_table > data.len() || data_table > data.len() {
        return Err(bad("index out of bounds"));
    }
    let mut entries = BTreeMap::new();
    for i in 0..count {
        let base = 20 + i * 16;
        let key_off = le16(base) as usize;
        let fmt = le16(base + 2);
        let len = le32(base + 4);
        let max_len = le32(base + 8);
        let off = le32(base + 12);
        let ks = key_table.checked_add(key_off).filter(|&v| v < data.len()).ok_or_else(|| bad("key offset"))?;
        let ke = data[ks..].iter().position(|&b| b == 0).map(|p| ks + p).ok_or_else(|| bad("unterminated key"))?;
        let key = String::from_utf8_lossy(&data[ks..ke]).to_string();
        let ds = data_table.checked_add(off).ok_or_else(|| bad("value offset"))?;
        let de = ds.checked_add(len.min(max_len)).filter(|&v| v <= data.len()).ok_or_else(|| bad("value bounds"))?;
        let raw = &data[ds..de];
        let val = match fmt {
            0x0204 | 0x0004 => {
                let t = raw.iter().position(|&b| b == 0).map(|p| &raw[..p]).unwrap_or(raw);
                SfoValue::Utf8(String::from_utf8_lossy(t).to_string())
            }
            0x0404 if raw.len() >= 4 => SfoValue::Int32(u32::from_le_bytes(raw[..4].try_into().unwrap())),
            _ => SfoValue::Bytes(raw.to_vec()),
        };
        entries.insert(key, val);
    }
    Ok(SfoFile { entries })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rejects_invalid() {
        assert!(parse_sfo(b"NOT_A_VALID_SFO_HEADER_BYTES").is_err());
    }

    #[test]
    fn parses_minimal_table() {
        // One UTF-8 entry "TITLE_ID" = "NPEB00153".
        let mut d = vec![0u8; 20 + 16];
        d[0..4].copy_from_slice(b"\x00PSF");
        d[4..8].copy_from_slice(&0x0101u32.to_le_bytes());
        let key_table = d.len();
        d.extend_from_slice(b"TITLE_ID\0\0\0\0");
        let data_table = d.len();
        d.extend_from_slice(b"NPEB00153\0\0\0\0\0\0\0");
        d[8..12].copy_from_slice(&(key_table as u32).to_le_bytes());
        d[12..16].copy_from_slice(&(data_table as u32).to_le_bytes());
        d[16..20].copy_from_slice(&1u32.to_le_bytes());
        d[22..24].copy_from_slice(&0x0204u16.to_le_bytes());
        d[24..28].copy_from_slice(&10u32.to_le_bytes());
        d[28..32].copy_from_slice(&16u32.to_le_bytes());
        let s = parse_sfo(&d).unwrap();
        assert_eq!(s.get_str("TITLE_ID"), Some("NPEB00153"));
    }
}
