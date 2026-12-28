//! Builds every overlay from the player's data.cpk and reads it back, both here and
//! through the C++ header the runtimes use. Skipped without the game:
//! S4_CPK=<.../USRDIR/data.cpk> cargo test --release

use sonic4_l10n::{catalog, fallback, overlay, prepare, slot, ENVIRONMENT};
use std::path::{Path, PathBuf};
use std::process::Command;

fn cpk() -> Option<PathBuf> {
    let p = std::env::var_os("S4_CPK").map(PathBuf::from).filter(|p| p.is_file());
    if p.is_none() {
        eprintln!("SKIP: S4_CPK does not name a data.cpk");
    }
    p
}

fn dir(name: &str) -> PathBuf {
    let d = Path::new(env!("CARGO_TARGET_TMPDIR")).join(format!("{name}-{}", std::process::id()));
    std::fs::create_dir_all(&d).unwrap();
    d
}

fn u64_at(b: &[u8], o: usize) -> usize {
    u64::from_le_bytes(b[o..o + 8].try_into().unwrap()) as usize
}

#[test]
fn every_text_is_drawn_and_fits() {
    let Some(cpk) = cpk() else { return };
    for lang in catalog::LANGUAGES {
        let built = overlay::build(&cpk, lang).unwrap();
        assert_eq!(built.is_some(), slot(lang).unwrap().redraw, "{lang}");
        let Some(b) = built else { continue };
        assert!(b.report.missing.is_empty(), "{lang}: {:?}", b.report.missing);
        assert!(b.report.no_glyph.is_empty(), "{lang}: {:?}", b.report.no_glyph);
        for d in &b.report.drawn {
            assert!(!d.fit.overflow, "{lang}: {} in {} does not fit", d.id, d.texture);
        }
        for (name, img) in &b.textures {
            // One word of the retail Japanese set is hidden on purpose.
            let shown = img.px.iter().any(|p| p[3] > 128);
            assert!(shown || (lang == "ja" && name == "G_RSLT_TEXT_THRO"), "{lang}: {name} is empty");
        }
    }
}

/// The header must give the guest exactly what the patch describes, for any read size.
#[test]
fn the_runtime_header_applies_it() {
    let Some(cpk) = cpk() else { return };
    let tmp = dir("header");
    let header = concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../runtime/linux/ps3-native/external/ps3recomp/runtime/ppu"
    );
    let src = tmp.join("t.cpp");
    std::fs::write(
        &src,
        r#"#include "s4_l10n_overlay.h"
int main(int, char** v) {
    const char* guest = "/dev_hdd0/game/NPEB00153/USRDIR/data.cpk";
    FILE* f = fopen(v[1], "rb"); s4_overlay_open(guest, f);
    if (ftell(f)) return 2;
    static unsigned char b[300000]; uint64_t h = 0xcbf29ce484222325ull; int64_t at = 0; unsigned k = 7; size_t n;
    for (;;) { k = k * 1103515245u + 12345u; size_t want = 1 + (k >> 8) % sizeof b;
        if (!(n = fread(b, 1, want, f))) break;
        s4_overlay_read(guest, at, b, n); at += n;
        for (size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 0x100000001b3ull; }
    /* Other files with the same offsets are left alone. */
    memset(b, 0, 64); s4_overlay_read("/dev_hdd0/other.cpk", 0x800, b, 64);
    for (int i = 0; i < 64; ++i) if (b[i]) return 3;
    printf("%016llx", (unsigned long long)h); }"#,
    )
    .unwrap();
    let exe = tmp.join("t");
    let built = Command::new("c++").args(["-O2", "-Wall", "-I", header, "-o"]).arg(&exe).arg(&src).status();
    if !built.is_ok_and(|s| s.success()) {
        panic!("the header does not compile");
    }
    let original = std::fs::read(&cpk).unwrap();
    for lang in ["pt-BR", "ko", "ja"] {
        let patch = overlay::build(&cpk, lang).unwrap().unwrap().patch;
        let file = tmp.join("patch");
        std::fs::write(&file, &patch).unwrap();
        let mut want = original.clone();
        let count = u32::from_le_bytes(patch[56..60].try_into().unwrap()) as usize;
        for i in 0..count {
            let s = 64 + 24 * i;
            let (o, n, d) = (u64_at(&patch, s), u64_at(&patch, s + 8), u64_at(&patch, s + 16));
            want[o..o + n].copy_from_slice(&patch[d..d + n]);
        }
        let run = |cpk: &Path| {
            let r = Command::new(&exe).arg(cpk).env("SONIC4_L10N_PATCH", &file).output().unwrap();
            assert!(r.status.success(), "{:?}", r.status);
            (String::from_utf8(r.stdout).unwrap(), String::from_utf8(r.stderr).unwrap())
        };
        let hash = |b: &[u8]| format!("{:016x}", overlay::fnv1a(b));
        let (got, log) = run(&cpk);
        assert_eq!(got, hash(&want), "{lang}");
        assert!(log.contains("active"), "{log}");
        assert_ne!(hash(&want), hash(&original));
        if lang != "ja" {
            continue;
        }
        // A damaged patch, or one for another archive, must change nothing and say so.
        for bad in [patch[..patch.len() / 2].to_vec(), b"S4LP0001".to_vec(), {
            let mut p = patch.clone();
            p[32] ^= 1;
            p
        }] {
            std::fs::write(&file, bad).unwrap();
            let (got, log) = run(&cpk);
            assert_eq!(got, hash(&original));
            assert!(log.contains("ERROR"), "{log}");
        }
    }
    std::fs::remove_dir_all(&tmp).unwrap();
}

#[test]
fn prepare_keeps_and_refreshes_the_cache() {
    let Some(cpk) = cpk() else { return };
    let tmp = dir("prepare");
    let get = |env: &[(&str, String)], k: &str| env.iter().find(|e| e.0 == k).map(|e| e.1.clone());
    let a = prepare(&cpk, "uk", &tmp).unwrap();
    assert!(a.note.contains("built"), "{}", a.note);
    assert!(a.env.iter().all(|e| ENVIRONMENT.contains(&e.0)));
    assert_eq!(get(&a.env, "SONIC4_LANG").unwrap(), "uk");
    assert_eq!(get(&a.env, "PS3_LANG").unwrap(), "es");
    let patch = PathBuf::from(get(&a.env, "SONIC4_L10N_PATCH").unwrap());
    let first = std::fs::read(&patch).unwrap();
    assert!(std::fs::read_to_string(get(&a.env, "SONIC4_L10N_TEXT").unwrap()).unwrap().contains("trophy.unlocked\t"));
    // Restarting reuses it.
    assert!(prepare(&cpk, "uk", &tmp).unwrap().note.contains("up to date"));
    // Lost or outdated files are made again.
    std::fs::remove_file(&patch).unwrap();
    assert!(prepare(&cpk, "uk", &tmp).unwrap().note.contains("built"));
    assert_eq!(std::fs::read(&patch).unwrap(), first, "the result is reproducible");
    std::fs::write(tmp.join("uk.stamp"), "older version").unwrap();
    assert!(prepare(&cpk, "uk", &tmp).unwrap().note.contains("built"));
    // A retail language needs no patch, and says so by leaving the variable out.
    let en = prepare(&cpk, "en", &tmp).unwrap();
    assert_eq!(get(&en.env, "PS3_LANG").unwrap(), "en");
    assert!(get(&en.env, "SONIC4_L10N_PATCH").is_none());
    std::fs::remove_dir_all(&tmp).unwrap();
}

#[test]
fn errors_are_reported_and_leave_a_playable_environment() {
    let tmp = dir("errors");
    assert!(prepare(&tmp.join("none.cpk"), "pt-BR", &tmp).is_err());
    let junk = tmp.join("junk.cpk");
    std::fs::write(&junk, vec![7u8; 5000]).unwrap();
    assert!(prepare(&junk, "pt-BR", &tmp).is_err());
    assert!(prepare(&junk, "xx", &tmp).is_err());
    let env = fallback("pt-BR", &tmp);
    // Without its own textures a language must not show another one's by accident.
    assert!(env.iter().any(|e| e.0 == "PS3_LANG" && e.1 == "en"));
    assert!(env.iter().any(|e| e.0 == "SONIC4_LANG" && e.1 == "pt-BR"));
    assert!(env.iter().all(|e| e.0 != "SONIC4_L10N_PATCH"));
    std::fs::remove_dir_all(&tmp).unwrap();
}
