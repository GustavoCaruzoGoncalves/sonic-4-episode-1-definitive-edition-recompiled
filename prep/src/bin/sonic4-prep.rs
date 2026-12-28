//! Developer CLI for the preparation pipeline.
//!
//! sonic4-prep inspect  --pkg <file.pkg>
//! sonic4-prep eboot    --pkg <file.pkg> --rap <file.rap> --out <EBOOT.elf>
//! sonic4-prep prepare  (--pkg <file.pkg> --rap <file.rap> | --zip <file.zip>) --out <dir> [--android]

use sonic4_prep::keyvault;
use sonic4_prep::prepare::{self, CpkPlacement, OutputLayout};
use sonic4_prep::{rap, zipimp};
use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::sync::atomic::AtomicBool;

fn usage() -> ! {
    eprintln!("usage: sonic4-prep <inspect|eboot|prepare> [--pkg F] [--rap F] [--zip F] [--out P] [--android]");
    std::process::exit(2)
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let Some(cmd) = args.first().cloned() else { usage() };
    let mut opts: HashMap<String, String> = HashMap::new();
    let mut flags = Vec::new();
    let mut i = 1;
    while i < args.len() {
        let a = &args[i];
        if a == "--android" {
            flags.push(a.clone());
            i += 1;
        } else if a.starts_with("--") && i + 1 < args.len() {
            opts.insert(a.trim_start_matches("--").to_string(), args[i + 1].clone());
            i += 2;
        } else {
            usage()
        }
    }
    if let Err(e) = run(&cmd, &opts, flags.iter().any(|f| f == "--android")) {
        eprintln!("error [{}]: {}", e.kind.code(), e.message);
        std::process::exit(1);
    }
}

fn path(opts: &HashMap<String, String>, k: &str) -> PathBuf {
    opts.get(k).map(PathBuf::from).unwrap_or_else(|| usage())
}

fn read_rap(p: &Path) -> sonic4_prep::PrepResult<[u8; 16]> {
    let b = std::fs::read(p).map_err(|e| sonic4_prep::PrepError::io("read .rap", e))?;
    rap::validate_structure(&b)
}

fn run(cmd: &str, opts: &HashMap<String, String>, android: bool) -> sonic4_prep::PrepResult<()> {
    let keys = keyvault::load(&keyvault::default_cache_dir(), None)?;
    match cmd {
        "inspect" => {
            let insp = prepare::inspect_pkg(&path(opts, "pkg"), Some(&keys))?;
            println!("content_id={}", insp.contents.header.content_id);
            println!("title={}", insp.title);
            println!("app_version={}", insp.app_version);
            println!("entries={}", insp.contents.entries.len());
        }
        "eboot" => {
            let pkg = path(opts, "pkg");
            let insp = prepare::inspect_pkg(&pkg, Some(&keys))?;
            let elf = prepare::decrypt_eboot(&pkg, &insp, &read_rap(&path(opts, "rap"))?, &keys)?;
            std::fs::write(path(opts, "out"), &elf.bytes).map_err(|e| sonic4_prep::PrepError::io("write ELF", e))?;
            println!("key_revision={:04X}", elf.info.key_revision);
            println!("elf_sha256={}", elf.sha256);
        }
        "prepare" => {
            let out = path(opts, "out");
            std::fs::create_dir_all(&out).map_err(|e| sonic4_prep::PrepError::io("create output", e))?;
            let cancel = AtomicBool::new(false);
            let (pkg, rap_bytes, rap_name) = if let Some(z) = opts.get("zip") {
                let open = || std::fs::File::open(z).map_err(|e| sonic4_prep::PrepError::io("open ZIP", e));
                let insp = zipimp::inspect(open()?)?;
                println!("zip: pkg={} rap={}", insp.pkg.path, insp.rap.path);
                let tmp = out.join("import.pkg.tmp");
                let (p, r) = zipimp::extract(open()?, &insp, &tmp, &cancel, |_, _| {})?;
                (p, r, insp.rap.file_name.clone())
            } else {
                let rp = path(opts, "rap");
                let name = rp.file_name().unwrap_or_default().to_string_lossy().to_string();
                (path(opts, "pkg"), read_rap(&rp)?, name)
            };
            let layout = if android {
                OutputLayout {
                    ps3_game_dir: out.join("vfs").join("PS3_GAME"),
                    elf_path: out.join("EBOOT.elf"),
                    hdd0_dir: out.join("dev_hdd0"),
                    cpk: CpkPlacement::MoveAndSymlink,
                }
            } else {
                OutputLayout {
                    ps3_game_dir: out.join("game").join("PS3_GAME"),
                    elf_path: out.join("game").join("EBOOT.elf"),
                    hdd0_dir: out.join("state").join("dev_hdd0"),
                    cpk: CpkPlacement::HardLinkOrCopy,
                }
            };
            let mut last = String::new();
            let game = prepare::prepare(&pkg, &rap_bytes, &rap_name, &keys, &layout, &cancel, |st, f, _| {
                let s = format!("{} {:>3}%", st.code(), (f * 100.0) as u32);
                if s != last {
                    eprintln!("{s}");
                    last = s;
                }
            })?;
            if opts.contains_key("zip") {
                let _ = std::fs::remove_file(&pkg);
            }
            keys.write_ini(&out.join("platform_runtime.ini"))?;
            println!("{}", serde_json::to_string_pretty(&game).unwrap());
        }
        _ => usage(),
    }
    Ok(())
}
