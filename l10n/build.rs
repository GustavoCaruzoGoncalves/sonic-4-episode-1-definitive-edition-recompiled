//! Fingerprint of everything that decides how the overlay looks.
use std::{env, fs, path::Path};

fn main() {
    let mut hash = 0xcbf2_9ce4_8422_2325u64;
    for dir in ["catalog", "fonts", "src"] {
        println!("cargo:rerun-if-changed={dir}");
        let mut files: Vec<_> = fs::read_dir(Path::new(&env::var("CARGO_MANIFEST_DIR").unwrap()).join(dir))
            .unwrap()
            .filter_map(|e| Some(e.ok()?.path()).filter(|p| p.is_file()))
            .collect();
        files.sort();
        for b in files.iter().flat_map(|f| fs::read(f).unwrap()) {
            hash = (hash ^ b as u64).wrapping_mul(0x100_0000_01b3);
        }
    }
    println!("cargo:rustc-env=L10N_BUILD_ID={hash:016x}");
}
