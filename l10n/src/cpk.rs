//! Reads the CPK table of contents, keeping the position of the cells to patch.

use crate::layla;
use std::fs::File;
use std::io::{Read, Seek, SeekFrom};

#[derive(Clone, Debug)]
pub struct Entry {
    pub path: String,
    pub offset: u64,
    pub size: u64,
    pub extract: u64,
    /// Positions of the FileOffset, FileSize and ExtractSize cells inside the
    /// table, with their width in bytes. `None` for a constant column.
    cells: [Option<(usize, usize)>; 3],
}

pub struct Cpk {
    file: File,
    pub len: u64,
    pub entries: Vec<Entry>,
    /// Decoded table of contents and where its bytes live in the file.
    pub toc: Vec<u8>,
    pub toc_at: u64,
    scrambled: bool,
    base: u64,
}

fn scramble(b: &mut [u8]) {
    let mut m = 0x655fu32;
    for v in b {
        *v ^= m as u8;
        m = m.wrapping_mul(0x4115);
    }
}

struct Table<'a> {
    b: &'a [u8],
}

#[derive(Clone)]
struct Cell {
    num: u64,
    text: String,
    at: usize,
    size: usize,
}

type Row = Vec<(String, Option<Cell>)>;

impl Table<'_> {
    fn u(&self, o: usize, n: usize) -> Option<u64> {
        Some(self.b.get(o..o + n)?.iter().fold(0, |v, &c| v << 8 | c as u64))
    }

    fn rows(&self) -> Option<Vec<Row>> {
        let b = self.b;
        if b.get(..4)? != b"@UTF" {
            return None;
        }
        let rows = self.u(8, 4)? as usize + 8;
        let strs = self.u(12, 4)? as usize + 8;
        let (ncol, rlen, nrow) =
            (self.u(24, 2)? as usize, self.u(26, 2)? as usize, self.u(28, 4)? as usize);
        if nrow > 1 << 20 {
            return None;
        }
        let text = |o: usize| -> Option<String> {
            let s = b.get(strs + o..)?;
            let e = s.iter().position(|&c| c == 0)?;
            Some(String::from_utf8_lossy(&s[..e]).into_owned())
        };
        let read = |kind: u8, at: usize| -> Option<Cell> {
            let size = match kind {
                0 | 1 => 1,
                2 | 3 => 2,
                4 | 5 | 8 | 10 => 4,
                6 | 7 | 11 => 8,
                _ => return None,
            };
            let num = self.u(at, size)?;
            let text = if kind == 10 { text(num as usize)? } else { String::new() };
            Some(Cell { num, text, at, size })
        };
        let mut p = 32;
        let mut cols = Vec::new();
        for _ in 0..ncol {
            let mut flag = *b.get(p)?;
            p += 1;
            if flag == 0 {
                p += 3;
                flag = *b.get(p)?;
                p += 1;
            }
            let name = text(self.u(p, 4)? as usize)?;
            p += 4;
            let mut constant = None;
            if flag & 0xf0 == 0x30 {
                let c = read(flag & 15, p)?;
                p += c.size;
                constant = Some(c);
            }
            cols.push((name, flag, constant));
        }
        (0..nrow)
            .map(|r| {
                let mut q = rows + r * rlen;
                cols.iter()
                    .map(|(name, flag, constant)| {
                        let mut cell = constant.clone().map(|c| Cell { size: 0, ..c });
                        if flag & 0xf0 == 0x50 {
                            let c = read(flag & 15, q)?;
                            q += c.size;
                            cell = Some(c);
                        }
                        Some((name.clone(), cell))
                    })
                    .collect()
            })
            .collect()
    }
}

fn cell<'a>(row: &'a Row, name: &str) -> Option<&'a Cell> {
    row.iter().find(|(n, _)| n == name)?.1.as_ref()
}

fn chunk(f: &mut File, at: u64) -> Result<(Vec<u8>, bool), String> {
    let io = |e: std::io::Error| format!("data.cpk: {e}");
    let mut h = [0u8; 16];
    f.seek(SeekFrom::Start(at)).map_err(io)?;
    f.read_exact(&mut h).map_err(io)?;
    let n = u64::from_le_bytes(h[8..16].try_into().unwrap());
    if n < 32 || n > 64 << 20 {
        return Err("data.cpk: unexpected table size".into());
    }
    let mut b = vec![0; n as usize];
    f.read_exact(&mut b).map_err(io)?;
    let hidden = &b[..4] != b"@UTF";
    if hidden {
        scramble(&mut b);
    }
    Ok((b, hidden))
}

impl Cpk {
    pub fn open(path: &std::path::Path) -> Result<Cpk, String> {
        let mut file = File::open(path).map_err(|e| format!("{}: {e}", path.display()))?;
        let len = file.metadata().map_err(|e| e.to_string())?.len();
        let bad = || "data.cpk: unreadable table of contents".to_string();
        let (head, _) = chunk(&mut file, 0)?;
        let row = Table { b: &head }.rows().and_then(|r| r.into_iter().next()).ok_or_else(bad)?;
        let toc_offset = cell(&row, "TocOffset").ok_or_else(bad)?.num;
        let content = cell(&row, "ContentOffset").map_or(0, |c| c.num);
        let base = if content == 0 { toc_offset } else { toc_offset.min(content) };
        let (toc, scrambled) = chunk(&mut file, toc_offset)?;
        let rows = Table { b: &toc }.rows().ok_or_else(bad)?;
        let mut entries = Vec::new();
        for r in &rows {
            let c = |n: &str| cell(r, n).ok_or_else(bad);
            let spot = |c: &Cell| (c.size > 0).then_some((c.at, c.size));
            let (o, s, e) = (c("FileOffset")?, c("FileSize")?, c("ExtractSize")?);
            let e2 = Entry {
                path: format!("{}/{}", c("DirName")?.text, c("FileName")?.text),
                offset: base + o.num,
                size: s.num,
                extract: e.num,
                cells: [spot(o), spot(s), spot(e)],
            };
            if e2.offset + e2.size > len {
                return Err("data.cpk is truncated".into());
            }
            entries.push(e2);
        }
        Ok(Cpk { file, len, entries, toc, toc_at: toc_offset + 16, scrambled, base })
    }

    pub fn find(&self, path: &str) -> Option<usize> {
        self.entries.iter().position(|e| e.path.eq_ignore_ascii_case(path))
    }

    pub fn raw(&mut self, at: u64, len: u64) -> Result<Vec<u8>, String> {
        let mut b = vec![0; len as usize];
        self.file
            .seek(SeekFrom::Start(at))
            .and_then(|_| self.file.read_exact(&mut b))
            .map_err(|e| format!("data.cpk: {e}"))?;
        Ok(b)
    }

    pub fn read(&mut self, i: usize) -> Result<Vec<u8>, String> {
        let e = self.entries[i].clone();
        let b = layla::decompress(&self.raw(e.offset, e.size)?)?;
        if b.len() as u64 != e.extract {
            return Err(format!("{}: size mismatch after decompression", e.path));
        }
        Ok(b)
    }

    pub fn alignment(&self) -> u64 {
        2048
    }

    /// Points an entry somewhere else in the in-memory table.
    pub fn redirect(&mut self, i: usize, offset: u64, size: u64, extract: u64) -> Result<(), String> {
        let values = [offset - self.base, size, extract];
        let e = &mut self.entries[i];
        let old = [e.offset - self.base, e.size, e.extract];
        for k in 0..3 {
            match e.cells[k] {
                Some((at, n)) => {
                    if n < 8 && values[k] >> (8 * n) != 0 {
                        return Err(format!("{}: value does not fit the table", e.path));
                    }
                    let v = values[k].to_be_bytes();
                    self.toc[at..at + n].copy_from_slice(&v[8 - n..]);
                }
                None if values[k] == old[k] => {}
                None => return Err(format!("{}: constant column", e.path)),
            }
        }
        (e.offset, e.size, e.extract) = (offset, size, extract);
        Ok(())
    }

    /// The table exactly as it is stored in the file.
    pub fn stored_toc(&self) -> Vec<u8> {
        let mut b = self.toc.clone();
        if self.scrambled {
            scramble(&mut b);
        }
        b
    }
}
