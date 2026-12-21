//! In-memory platform key store.
//!
//! The format is the INI-like layout used by scetool, plus five sections
//! that scetool keeps hardcoded (`PKG_AES_KEY`, `RAP_KEY`, `RAP_PBOX`, `RAP_E1`,
//! `RAP_E2`). The importer fills this store from RPCS3's public `key_vault`
//! sources. Values are never logged.

use crate::error::{ErrorKind, PrepError, PrepResult};
use std::collections::BTreeMap;
use std::path::Path;

const MAX_KEYS_FILE_BYTES: usize = 1024 * 1024;

#[derive(Debug, Clone)]
struct Section {
    name: String,
    fields: BTreeMap<String, String>,
}

#[derive(Clone)]
pub struct KeyStore {
    sections: Vec<Section>,
}

impl std::fmt::Debug for KeyStore {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "KeyStore({} sections)", self.sections.len())
    }
}

pub const PKG_AES_KEY: &str = "PKG_AES_KEY";
pub const RAP_KEY: &str = "RAP_KEY";
pub const RAP_PBOX: &str = "RAP_PBOX";
pub const RAP_E1: &str = "RAP_E1";
pub const RAP_E2: &str = "RAP_E2";
pub const NP_KLIC_KEY: &str = "NP_klic_key";

fn parse_hex(s: &str) -> Option<Vec<u8>> {
    let clean: String = s.chars().filter(|c| !c.is_whitespace()).collect();
    if clean.is_empty() || clean.len() % 2 != 0 {
        return None;
    }
    hex::decode(clean).ok()
}

impl KeyStore {
    pub fn load(path: &Path) -> PrepResult<Self> {
        let meta = std::fs::metadata(path).map_err(|e| PrepError::io("keys file", e))?;
        if meta.len() as usize > MAX_KEYS_FILE_BYTES {
            return Err(PrepError::new(ErrorKind::InvalidKeys, "keys file is larger than 1 MiB"));
        }
        let bytes = std::fs::read(path).map_err(|e| PrepError::io("keys file", e))?;
        Self::parse(&String::from_utf8_lossy(&bytes))
    }

    pub fn parse(text: &str) -> PrepResult<Self> {
        if text.len() > MAX_KEYS_FILE_BYTES {
            return Err(PrepError::new(ErrorKind::InvalidKeys, "keys file is larger than 1 MiB"));
        }
        let mut sections: Vec<Section> = Vec::new();
        for raw in text.lines() {
            let line = raw.trim();
            if line.is_empty() || line.starts_with('#') || line.starts_with(';') {
                continue;
            }
            if line.starts_with('[') && line.ends_with(']') {
                sections.push(Section { name: line[1..line.len() - 1].trim().to_string(), fields: BTreeMap::new() });
                continue;
            }
            if let Some((k, v)) = line.split_once('=') {
                if let Some(cur) = sections.last_mut() {
                    cur.fields.insert(k.trim().to_ascii_lowercase(), v.trim().to_string());
                }
            }
        }
        if sections.is_empty() {
            return Err(PrepError::new(
                ErrorKind::InvalidKeys,
                "the selected file is not a keys file (no [sections] found)",
            ));
        }
        Ok(Self { sections })
    }

    /// 16-byte `key=` value of a named section (name match is case-insensitive).
    pub fn key16(&self, name: &str) -> Option<[u8; 16]> {
        self.sections
            .iter()
            .filter(|s| s.name.eq_ignore_ascii_case(name))
            .filter_map(|s| s.fields.get("key").and_then(|v| parse_hex(v)))
            .find(|b| b.len() == 16)
            .map(|b| b.try_into().unwrap())
    }

    /// `erk`/`riv` of a SELF keyset matching `self_type` (e.g. `NPDRM`) and key revision.
    pub fn self_keys(&self, self_type: &str, revision: u16) -> Option<([u8; 32], [u8; 16])> {
        for s in &self.sections {
            let ty = s.fields.get("self_type").map(String::as_str).unwrap_or("");
            if !ty.eq_ignore_ascii_case(self_type) {
                continue;
            }
            let rev = s.fields.get("revision").and_then(|r| u16::from_str_radix(r.trim(), 16).ok());
            if rev != Some(revision) {
                continue;
            }
            let erk = s.fields.get("erk").and_then(|v| parse_hex(v));
            let riv = s.fields.get("riv").and_then(|v| parse_hex(v));
            if let (Some(erk), Some(riv)) = (erk, riv) {
                if erk.len() == 32 && riv.len() == 16 {
                    return Some((erk.try_into().unwrap(), riv.try_into().unwrap()));
                }
            }
        }
        None
    }

    pub fn require16(&self, name: &str) -> PrepResult<[u8; 16]> {
        self.key16(name).ok_or_else(|| {
            PrepError::new(ErrorKind::MissingKeys, format!("the platform crypto material has no valid [{name}] section"))
        })
    }

    /// Names of the entries needed to import a PSN title with the given SELF key revision.
    pub fn missing_entries(&self, npdrm_revision: Option<u16>) -> Vec<String> {
        let mut missing: Vec<String> = [PKG_AES_KEY, RAP_KEY, RAP_PBOX, RAP_E1, RAP_E2, NP_KLIC_KEY]
            .iter()
            .filter(|n| self.key16(n).is_none())
            .map(|n| n.to_string())
            .collect();
        if let Some(rev) = npdrm_revision {
            if self.self_keys("NPDRM", rev).is_none() {
                missing.push(format!("appldr self_type=NPDRM revision={rev:04X}"));
            }
        } else if !self.sections.iter().any(|s| {
            s.fields.get("self_type").map(|t| t.eq_ignore_ascii_case("NPDRM")).unwrap_or(false)
        }) {
            missing.push("appldr self_type=NPDRM".to_string());
        }
        missing
    }

    pub fn section_count(&self) -> usize {
        self.sections.len()
    }

    /// Serializes the store to the INI layout the runtime EDAT reader expects.
    /// Callers write this only to an application-owned cache path.
    pub fn to_ini(&self) -> String {
        let mut out = String::from("# internal runtime material generated by Sonic 4 Recomp\n");
        for section in &self.sections {
            out.push('[');
            out.push_str(&section.name);
            out.push_str("]\n");
            for (k, v) in &section.fields {
                out.push_str(k);
                out.push('=');
                out.push_str(v);
                out.push('\n');
            }
            out.push('\n');
        }
        out
    }

    pub fn write_ini(&self, path: &Path) -> PrepResult<()> {
        if let Some(parent) = path.parent() {
            std::fs::create_dir_all(parent).map_err(|e| PrepError::io("create runtime key cache", e))?;
        }
        std::fs::write(path, self.to_ini()).map_err(|e| PrepError::io("write runtime key cache", e))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const SAMPLE: &str = "\
# synthetic test values only
[RAP_KEY]
type=OTHER
key=00112233445566778899AABBCCDDEEFF

[appldr]
type=SELF
revision=0003
self_type=NPDRM
erk=000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F
riv=0F0E0D0C0B0A09080706050403020100
";

    #[test]
    fn parses_sections() {
        let ks = KeyStore::parse(SAMPLE).unwrap();
        assert_eq!(ks.key16("rap_key").unwrap()[0], 0x00);
        assert!(ks.key16("RAP_E1").is_none());
        let (erk, riv) = ks.self_keys("npdrm", 3).unwrap();
        assert_eq!(erk[31], 0x1F);
        assert_eq!(riv[0], 0x0F);
        assert!(ks.self_keys("NPDRM", 4).is_none());
        let missing = ks.missing_entries(Some(3));
        assert!(missing.contains(&"PKG_AES_KEY".to_string()));
        assert!(!missing.iter().any(|m| m.starts_with("appldr")));
    }

    #[test]
    fn rejects_non_keys_file() {
        assert!(KeyStore::parse("hello world").is_err());
    }
}
