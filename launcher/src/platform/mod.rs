//! Everything the shared launcher needs from the operating system.
//!
//! The UI, settings, pipeline and updater never talk to `rfd`, `xdg-open`, JNI or the
//! Storage Access Framework directly: they call the functions below, and each target
//! provides them.

use std::path::{Path, PathBuf};
use std::sync::Mutex;

pub mod prepared;

#[cfg(any(target_os = "android", switch, test))]
pub mod bench_env;
#[cfg(any(target_os = "android", test))]
pub mod legacy_android;

/// How older Android versions rewrote the prompts in data.cpk. No longer used: the runtime draws
/// them (runtime/common/glyphs) and also recognises the files this left behind.
#[cfg(test)]
pub mod prompt_overrides;
#[cfg(any(switch, test))]
pub mod console_user;

#[cfg(target_os = "android")]
pub mod android;
#[cfg(target_os = "android")]
pub use android as host;
#[cfg(target_os = "android")]
pub use android::share_file;
#[cfg(switch)]
pub mod switch;
#[cfg(switch)]
pub use switch as host;
#[cfg(any(target_os = "android", switch))]
pub use host::{edit_text, open_source, open_url, pick, source_size};
#[cfg(any(target_os = "android", switch))]
pub(crate) use host::start_game;

#[cfg(not(any(target_os = "android", switch)))]
mod desktop;
#[cfg(not(any(target_os = "android", switch)))]
pub use desktop::{open_source, open_url, pick, source_size};

pub const IS_ANDROID: bool = cfg!(target_os = "android");
pub const IS_SWITCH: bool = cfg!(switch);
/// One full-screen program on a small device, with Vulkan as the only renderer: no windows,
/// no file manager, and the game runs from the launcher's own data folder.
pub const HANDHELD: bool = IS_ANDROID || IS_SWITCH;

/// RecompLauncher keeps the app up to date itself, so the updater stays out of the way.
pub fn hosted_by_recomplauncher() -> bool {
    #[cfg(target_os = "android")]
    {
        static HOSTED: std::sync::OnceLock<bool> = std::sync::OnceLock::new();
        *HOSTED.get_or_init(android::hosted_by_recomplauncher)
    }
    #[cfg(not(any(target_os = "android", switch)))]
    {
        matches!(
            std::env::var("RECOMPLAUNCHER").ok().as_deref(),
            Some("1") | Some("true") | Some("TRUE")
        )
    }
    #[cfg(switch)]
    {
        false
    }
}

#[cfg(target_os = "android")]
pub use android::recomplauncher_session;

/// What the user is being asked to choose. The answer comes back as a [`PickEvent`],
/// immediately on the desktop and after the system picker closes on Android.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PickKind {
    GameZip,
    GamePkg,
    RapLicense,
    ReplaceRap,
    DataDir,
    DiagnosticsZip,
    /// The package of the prototype, or a ZIP with it. 
    Prototype,
    /// A mod in a ZIP.
    Mod,
    /// The phone version, for its textures. New ones go last: Android counts them.
    PhoneApp,
    /// The phone version with the first Sonic.
    ClassicApp,
}

#[derive(Debug, Clone)]
pub enum PickEvent {
    Picked(PickKind, PathBuf),
    Failed(PickKind, String),
}

static PICK_EVENTS: Mutex<Vec<PickEvent>> = Mutex::new(Vec::new());

pub(crate) fn push_pick_event(event: PickEvent) {
    if let Ok(mut queue) = PICK_EVENTS.lock() {
        queue.push(event);
    }
}

pub fn take_pick_events() -> Vec<PickEvent> {
    PICK_EVENTS
        .lock()
        .map(|mut queue| std::mem::take(&mut *queue))
        .unwrap_or_default()
}

/// True when `path` names a readable user-selected file. On Android the path may be a
/// document held open by descriptor instead of a file on disk.
pub fn source_is_file(path: &Path) -> bool {
    source_size(path).is_some()
}

/// A picked source as the user knows it. Android documents have no path, only a name.
pub fn display_path(path: &Path) -> String {
    match path.file_name() {
        Some(name) if IS_ANDROID => name.to_string_lossy().into_owned(),
        _ => path.display().to_string(),
    }
}

/// egui's bundled fonts have no CJK glyphs; borrow the system's.
pub fn install_fonts(ctx: &eframe::egui::Context) {
    use eframe::egui;
    let candidates = [
        "/system/fonts/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
        "C:\\Windows\\Fonts\\msyh.ttc",
        "C:\\Windows\\Fonts\\msyh.ttf",
        "C:\\Windows\\Fonts\\msjh.ttc",
        "C:\\Windows\\Fonts\\YuGothR.ttc",
        "C:\\Windows\\Fonts\\msgothic.ttc",
        "C:\\Windows\\Fonts\\malgun.ttf",
        "C:\\Windows\\Fonts\\NotoSansCJK-Regular.ttc",
    ];
    let Some(bytes) = candidates
        .iter()
        .find(|p| Path::new(p).is_file())
        .and_then(|p| std::fs::read(p).ok())
    else {
        ctx.set_fonts(crate::ui::theme::fonts());
        return;
    };
    let mut fonts = crate::ui::theme::fonts();
    fonts
        .font_data
        .insert("noto_cjk".to_owned(), egui::FontData::from_owned(bytes).into());
    for list in fonts.families.values_mut() {
        list.push("noto_cjk".to_owned());
    }
    ctx.set_fonts(fonts);
}
