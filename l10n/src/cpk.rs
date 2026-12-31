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

/// Where an archive is read from: a file, or part of one.
pub trait Source: Read + Seek + Send {}
impl<T: Read + Seek + Send> Source for T {}

struct Part {
    file: File,
    from: u64,
    len: u64,
    at: u64,
}

impl Read for Part {
    fn read(&mut self, b: &mut [u8]) -> std::io::Result<usize> {
        let n = (b.len() as u64).min(self.len.saturating_sub(self.at)) as usize;
        self.file.seek(SeekFrom::Start(self.from + self.at))?;
        let n = self.file.read(&mut b[..n])?;
        self.at += n as u64;
        Ok(n)
    }
}

impl Seek for Part {
    fn seek(&mut self, to: SeekFrom) -> std::io::Result<u64> {
        let at = match to {
            SeekFrom::Start(v) => Some(v),
            SeekFrom::End(v) => self.len.checked_add_signed(v),
            SeekFrom::Current(v) => self.at.checked_add_signed(v),
        };
        self.at = at.ok_or(std::io::ErrorKind::InvalidInput)?;
        Ok(self.at)
    }
}

pub struct Cpk {
    file: Box<dyn Source>,
    pub len: u64,
    pub entries: Vec<Entry>,
    /// Decoded table of contents and where its bytes live in the file.
    pub toc: Vec<u8>,
    pub toc_at: u64,
    scrambled: bool,
    base: u64,
    /// The first table of the file, and whether it is stored scrambled.
    head: Vec<u8>,
    head_scrambled: bool,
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

fn chunk(f: &mut dyn Source, at: u64) -> Result<(Vec<u8>, bool), String> {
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
        Cpk::read_from(Box::new(File::open(path).map_err(|e| format!("{}: {e}", path.display()))?))
    }

    /// An archive stored in another one, `outer`, read from the same file.
    pub fn inside(file: &std::path::Path, outer: &Cpk, name: &str) -> Result<Cpk, String> {
        let e = &outer.entries[outer.find(name).ok_or_else(|| format!("{name} not found in data.cpk"))?];
        let f = File::open(file).map_err(|x| format!("{}: {x}", file.display()))?;
        Cpk::read_from(Box::new(Part { file: f, from: e.offset, len: e.size, at: 0 })).map_err(|x| format!("{name}: {x}"))
    }

    pub fn read_from(mut file: Box<dyn Source>) -> Result<Cpk, String> {
        let len = file.seek(SeekFrom::End(0)).map_err(|e| e.to_string())?;
        let bad = || "data.cpk: unreadable table of contents".to_string();
        let (head, head_scrambled) = chunk(&mut *file, 0)?;
        let row = Table { b: &head }.rows().and_then(|r| r.into_iter().next()).ok_or_else(bad)?;
        let toc_offset = cell(&row, "TocOffset").ok_or_else(bad)?.num;
        let content = cell(&row, "ContentOffset").map_or(0, |c| c.num);
        let base = if content == 0 { toc_offset } else { toc_offset.min(content) };
        let (toc, scrambled) = chunk(&mut *file, toc_offset)?;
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
        Ok(Cpk { file, len, entries, toc, toc_at: toc_offset + 16, scrambled, base, head, head_scrambled })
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

    /// Adds files to the in-memory table, which the game searches in the order of
    /// the names. Each is (path, offset, size, extracted size).
    pub fn insert(&mut self, files: &[(String, u64, u64, u64)]) -> Result<(), String> {
        const COLUMNS: [&str; 6] = ["DirName", "FileName", "FileSize", "ExtractSize", "FileOffset", "ID"];
        let bad = || "data.cpk: unexpected table of contents".to_string();
        let t = Table { b: &self.toc };
        let table = t.rows().ok_or_else(bad)?;
        let first = table.first().ok_or_else(bad)?;
        // Every column kept per file must be one we can fill in.
        let spots: Vec<(usize, usize)> = COLUMNS
            .iter()
            .map(|c| cell(first, c).filter(|c| c.size > 0).map(|c| (c.at, c.size)).ok_or_else(bad))
            .collect::<Result<_, _>>()?;
        let u = |o: usize, n: usize| t.u(o, n).map(|v| v as usize).ok_or_else(bad);
        let (at, strings, data) = (u(8, 4)? + 8, u(12, 4)? + 8, u(16, 4)? + 8);
        let (width, count) = (u(26, 2)?, u(28, 4)?);
        if spots.iter().map(|s| s.1).sum::<usize>() != width || strings != at + width * count {
            return Err(bad());
        }
        let mut pool = self.toc.get(strings..data).ok_or_else(bad)?.to_vec();
        let next = table.iter().filter_map(|r| cell(r, "ID")).map(|c| c.num).max().map_or(0, |m| m + 1);
        let key = |path: &str| {
            let (dir, name) = path.rsplit_once('/').unwrap_or(("", path));
            (dir.as_bytes().to_vec(), name.as_bytes().to_vec())
        };
        let mut rows: Vec<(_, Vec<u8>)> = self
            .entries
            .iter()
            .enumerate()
            .map(|(i, e)| (key(&e.path), self.toc[at + width * i..at + width * (i + 1)].to_vec()))
            .collect();
        for (i, (path, offset, size, extract)) in files.iter().enumerate() {
            let k = key(path);
            if rows.iter().any(|r| r.0 == k) {
                return Err(format!("{path} is already in data.cpk"));
            }
            let mut text = |s: &[u8]| {
                let o = pool.len() as u64;
                pool.extend_from_slice(s);
                pool.push(0);
                o
            };
            let values =
                [text(&k.0), text(&k.1), *size, *extract, offset - self.base, next + i as u64];
            let mut row = vec![0; width];
            for ((o, n), v) in spots.iter().zip(values) {
                if *n < 8 && v >> (8 * n) != 0 {
                    return Err(format!("{path}: value does not fit the table"));
                }
                row[o - at..o - at + n].copy_from_slice(&v.to_be_bytes()[8 - n..]);
            }
            rows.push((k, row));
        }
        rows.sort_by(|a, b| a.0.cmp(&b.0));
        let mut toc = self.toc[..at].to_vec();
        rows.iter().for_each(|r| toc.extend_from_slice(&r.1));
        let strings = toc.len();
        toc.extend_from_slice(&pool);
        toc.resize(toc.len().div_ceil(32) * 32, 0);
        let end = toc.len();
        for (o, v) in [(4, end - 8), (12, strings - 8), (16, end - 8), (28, rows.len())] {
            toc[o..o + 4].copy_from_slice(&(v as u32).to_be_bytes());
        }
        let spot = |i: usize, k: usize| Some((width * i + spots[k].0, spots[k].1));
        self.entries = Table { b: &toc }
            .rows()
            .ok_or_else(bad)?
            .iter()
            .enumerate()
            .map(|(i, r)| {
                let c = |n: &str| cell(r, n).ok_or_else(bad);
                Ok(Entry {
                    path: format!("{}/{}", c("DirName")?.text, c("FileName")?.text),
                    offset: self.base + c("FileOffset")?.num,
                    size: c("FileSize")?.num,
                    extract: c("ExtractSize")?.num,
                    cells: [spot(i, 4), spot(i, 2), spot(i, 3)],
                })
            })
            .collect::<Result<_, String>>()?;
        self.toc = toc;
        Ok(())
    }

    /// The stretches of the file that describe its contents, as they have to be
    /// after `insert`.
    pub fn stored_tables(&mut self) -> Result<Vec<(u64, Vec<u8>)>, String> {
        let bad = || "data.cpk: unexpected header".to_string();
        let row = Table { b: &self.head }.rows().and_then(|r| r.into_iter().next()).ok_or_else(bad)?;
        let size = self.toc.len() as u64 + 16;
        // It has to end before whatever the header places next.
        let after = ["ContentOffset", "EtocOffset", "ItocOffset", "GtocOffset"]
            .iter()
            .filter_map(|n| cell(&row, n))
            .map(|c| c.num)
            .filter(|&o| o >= self.toc_at)
            .min()
            .unwrap_or(self.len);
        if self.toc_at - 16 + size > after {
            return Err("too many added files for this data.cpk".into());
        }
        for (name, v) in [("TocSize", size), ("Files", self.entries.len() as u64)] {
            let c = cell(&row, name).ok_or_else(bad)?;
            if c.size > 0 {
                self.head[c.at..c.at + c.size].copy_from_slice(&v.to_be_bytes()[8 - c.size..]);
            } else if c.num != v {
                return Err(bad());
            }
        }
        let mut head = self.head.clone();
        if self.head_scrambled {
            scramble(&mut head);
        }
        let mut toc = (self.toc.len() as u64).to_le_bytes().to_vec();
        toc.extend(self.stored_toc());
        Ok(vec![(16, head), (self.toc_at - 8, toc)])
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
