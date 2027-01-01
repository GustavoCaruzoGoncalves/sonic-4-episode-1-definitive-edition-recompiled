//! What is in the file of a mod: ZIP, RAR and 7-Zip read the same way.

use std::collections::BTreeMap;
use std::fs;
use std::io::{self, Read, Seek, Write};
use std::path::PathBuf;

const MOST_FILES: usize = 20_000;
const MOST_BYTES: u64 = 2 << 30;
/// For the dictionary of an archive. A phone and a console have to have it too.
const MOST_MEMORY: u64 = 320 << 20;

pub enum Archive<R: Read + Seek> {
    Zip(zip::ZipArchive<R>),
    Rar(Box<rar_reader::Archive<R>>),
    Seven(Box<sevenz_rust2::ArchiveReader<R>>),
}

fn text(e: impl std::fmt::Display) -> String {
    e.to_string()
}

/// The name with "/" when it stays inside the folder that it is unpacked to.
fn safe(name: &str) -> Option<String> {
    let name = name.replace('\\', "/");
    let inside = !name.starts_with('/')
        && !name.contains([':', '\0'])
        && !name.split('/').any(|p| p.is_empty() || p == "." || p == "..");
    (inside && !name.starts_with("__MACOSX/")).then_some(name)
}

/// Stops an archive that says it is small and is not.
struct Counted<'a> {
    out: io::BufWriter<fs::File>,
    left: &'a mut u64,
}

impl Write for Counted<'_> {
    fn write(&mut self, b: &[u8]) -> io::Result<usize> {
        *self.left = self.left.checked_sub(b.len() as u64).ok_or_else(|| io::Error::other("too large"))?;
        self.out.write_all(b)?;
        Ok(b.len())
    }
    fn flush(&mut self) -> io::Result<()> {
        self.out.flush()
    }
}

fn create<'a>(to: &PathBuf, left: &'a mut u64) -> Result<Counted<'a>, String> {
    let at = |e: io::Error| format!("{}: {e}", to.display());
    if let Some(p) = to.parent() {
        fs::create_dir_all(p).map_err(at)?;
    }
    Ok(Counted { out: io::BufWriter::with_capacity(256 * 1024, fs::File::create(to).map_err(at)?), left })
}

impl<R: Read + Seek> Archive<R> {
    /// `None`: not an archive.
    pub fn open(mut source: R) -> Result<Option<Self>, String> {
        let mut magic = [0u8; 6];
        let mut n = 0;
        while n < magic.len() {
            match source.read(&mut magic[n..]).map_err(text)? {
                0 => break,
                more => n += more,
            }
        }
        source.rewind().map_err(text)?;
        let magic = &magic[..n];
        let out = if magic.starts_with(b"Rar!") {
            let mut limits = rar_reader::Limits::default();
            limits.max_memory = MOST_MEMORY;
            limits.max_total_size = MOST_BYTES;
            limits.max_entries = 2 * MOST_FILES as u32;
            Self::Rar(Box::new(rar_reader::Archive::with_limits(source, limits).map_err(text)?))
        } else if magic.starts_with(b"7z\xbc\xaf\x27\x1c") {
            let none = sevenz_rust2::Password::empty();
            let limit = (MOST_MEMORY >> 10) as usize;
            Self::Seven(Box::new(sevenz_rust2::ArchiveReader::new_with_memory_limit(source, none, limit).map_err(text)?))
        } else {
            match zip::ZipArchive::new(source) {
                Ok(z) => Self::Zip(z),
                Err(_) => return Ok(None),
            }
        };
        Ok(Some(out))
    }

    /// The files, with the number that `unpack` takes. Links and names that lead elsewhere are left out.
    pub fn files(&mut self) -> Result<Vec<(usize, String)>, String> {
        let mut all = Vec::new();
        match self {
            Self::Zip(z) => {
                for i in 0..z.len().min(MOST_FILES + 1) {
                    let f = z.by_index_raw(i).map_err(text)?;
                    if !f.is_dir() && !f.is_symlink() {
                        all.push((i, f.name().to_string()));
                    }
                }
            }
            Self::Rar(r) => all.extend(r.entries().iter().enumerate().filter(|(_, e)| e.is_file()).filter_map(|(i, e)| Some((i, e.sanitized_path().ok()?)))),
            // A link in a 7-Zip file is a small file with the target as its text: harmless.
            Self::Seven(s) => all.extend(s.archive().files.iter().enumerate().filter(|(_, f)| !f.is_directory && !f.is_anti_item).map(|(i, f)| (i, f.name.clone()))),
        }
        if all.len() > MOST_FILES {
            return Err("too many files".into());
        }
        Ok(all.into_iter().filter_map(|(i, n)| Some((i, safe(&n)?))).collect())
    }

    /// Writes each file of `to` to its path.
    pub fn unpack(&mut self, to: &BTreeMap<usize, PathBuf>) -> Result<(), String> {
        let mut left = MOST_BYTES;
        match self {
            Self::Zip(z) => {
                for (&i, path) in to {
                    let mut f = z.by_index(i).map_err(text)?;
                    let mut out = create(path, &mut left)?;
                    io::copy(&mut f, &mut out).and_then(|_| out.flush()).map_err(|e| format!("{}: {e}", path.display()))?;
                }
            }
            Self::Rar(r) => {
                for (&i, path) in to {
                    let mut out = create(path, &mut left)?;
                    r.extract(i, &mut out).map_err(|e| format!("{}: {e}", path.display()))?;
                    out.flush().map_err(|e| format!("{}: {e}", path.display()))?;
                }
            }
            Self::Seven(s) => {
                // It gives the files that have contents first and names, not numbers.
                let by_name: BTreeMap<String, &PathBuf> = to.iter().map(|(&i, p)| (s.archive().files[i].name.clone(), p)).collect();
                let mut failed = None;
                let read = s.for_each_entries(|entry, data| {
                    if let (Some(path), false) = (by_name.get(&entry.name), entry.is_directory) {
                        let done = create(path, &mut left)
                            .and_then(|mut out| io::copy(data, &mut out).and_then(|_| out.flush()).map_err(|e| format!("{}: {e}", path.display())));
                        if let Err(e) = done {
                            failed = Some(e);
                            return Err(io::Error::other("stopped").into());
                        }
                    }
                    Ok(true)
                });
                if let Some(e) = failed {
                    return Err(e);
                }
                read.map_err(text)?;
            }
        }
        Ok(())
    }
}
