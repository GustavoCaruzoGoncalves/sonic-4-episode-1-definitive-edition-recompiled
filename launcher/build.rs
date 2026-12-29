use std::env;
use std::path::PathBuf;

/// Builds the overlay preview and gives the Windows executable the project's icon.
fn main() {
    println!("cargo:rerun-if-changed=build.rs");
    build_overlay_panel();
    build_stage_video();
    build_glyphs();
    build_controls();
    game_assets();

    if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("windows") {
        println!("cargo:rerun-if-changed=assets/branding/app-icon.ico");
        let mut res = winresource::WindowsResource::new();
        res.set_icon("assets/branding/app-icon.ico");
        res.set("ProductName", "Sonic 4 Recomp Launcher");
        res.set(
            "FileDescription",
            "Sonic the Hedgehog 4: Episode I — Native Windows Launcher",
        );
        res.set(
            "LegalCopyright",
            "Sonic 4 Recomp contributors (MIT). Not affiliated with SEGA or Sony.",
        );
        res.set(
            "ProductVersion",
            &env::var("CARGO_PKG_VERSION").unwrap_or_default(),
        );
        res.set("OriginalFilename", "Sonic4RecompLauncher.exe");
        if let Err(e) = res.compile() {
            println!("cargo:warning=winresource compile failed: {e}");
        }
    }
}

/// The overlay's drawing code from the runtimes, so the preview shows the same pixels.
fn build_overlay_panel() {
    let runtime = PathBuf::from("../runtime");
    let panel = runtime.join("common/perf_overlay");
    println!("cargo:rerun-if-changed={}", panel.display());
    cc::Build::new()
        .file(panel.join("perf_panel.c"))
        .include(runtime.join("linux/ps3-native/external/ps3recomp/libs/font"))
        .std("c11")
        .opt_level(2)
        .warnings(false)
        .compile("sonic4_perf_panel");
    if env::var("CARGO_CFG_TARGET_FAMILY").as_deref() == Ok("unix") {
        println!("cargo:rustc-link-lib=m");
    }
}

/// The button icons and the controller table, the code the runtimes use.
fn build_glyphs() {
    let dir = PathBuf::from("../runtime/common/glyphs");
    println!("cargo:rerun-if-changed={}", dir.display());
    // Microsoft's compiler does not know the GNU name, and without a standard it has no C11.
    let std = if env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc") { "c11" } else { "gnu11" };
    cc::Build::new()
        .file(dir.join("glyphs.c"))
        .file(dir.join("glyph_prompts.c"))
        .std(std)
        .opt_level(2)
        .warnings(false)
        .compile("sonic4_glyphs");
}

/// The player's table of the controllers: the code and the texts of the game.
fn build_controls() {
    let dir = PathBuf::from("../runtime/common/controls");
    println!("cargo:rerun-if-changed={}", dir.display());
    cc::Build::new()
        .file("native/controls.c")
        .file(dir.join("pad_map.c"))
        .file(dir.join("pad_text.c"))
        .include(&dir)
        .std("c11")
        .opt_level(2)
        .warnings(false)
        .compile("sonic4_controls");
}

/// Recordings and shaders that come from the game are not in the repository. Without them the
/// launcher has a plain first page and shaders are built while playing.
fn game_assets() {
    let out = PathBuf::from(env::var("OUT_DIR").unwrap());
    // The folder too: a file put back with its old date would not be noticed.
    println!("cargo:rerun-if-changed=assets");
    for name in ["splash_hill.m1v", "splash_hill_mobile.m1v", "shader-seed.bin"] {
        let source = PathBuf::from("assets").join(name);
        println!("cargo:rerun-if-changed={}", source.display());
        let bytes = std::fs::read(&source).unwrap_or_else(|_| {
            println!("cargo:warning=assets/{name} is missing: this build goes without it");
            Vec::new()
        });
        std::fs::write(out.join(name), bytes).unwrap();
    }
}

/// The decoder of the video behind the first page.
fn build_stage_video() {
    println!("cargo:rerun-if-changed=native");
    cc::Build::new().file("native/stage_video.c").std("c11").opt_level(3).warnings(false).compile("sonic4_stage_video");
}
