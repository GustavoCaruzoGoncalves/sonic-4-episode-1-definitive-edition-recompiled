//! Nintendo Switch implementation of the platform services.
//!
//! The C side (`switch/native/nxl_host.c`) talks to libnx. The keyboard, the game and the end
//! of the program take over the screen, so they are asked for here and done by the loop in
//! `switch/host` between two frames.

use super::{push_pick_event, PickEvent, PickKind};
use crate::hardware::VulkanGpuInfo;
use crate::i18n;
use crate::input::ControllerSnapshot;
use crate::paths::AppPaths;
use std::ffi::{c_char, c_int, CStr, CString};
use std::fs::File;
use std::io;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Mutex, OnceLock};
use std::time::Instant;

/// Everything this project writes on the SD card is below this folder. A release has its own:
/// `scripts/build-switch-release.sh`.
pub const ROOT: &str = match option_env!("NX_APP_ROOT") {
    Some(root) => root,
    None => "/switch/sonic4-probe",
};
const GAME: &str = "sonic4-game.nro";

/// `nxl_pad` of nxl_host.h.
#[repr(C)]
#[derive(Clone, Copy, Default)]
struct RawPad {
    connected: c_int,
    style: c_int,
    buttons: u64,
    axes: [i32; 4],
}

extern "C" {
    fn nxl_pads(out: *mut RawPad, count: c_int);
    fn nxl_text(what: c_int, out: *mut c_char, size: usize);
    fn nxl_docked() -> c_int;
    fn nxl_uptime() -> u64;
    fn nxl_user_choose(id: *mut c_char, size: usize, several: *mut c_int) -> c_int;
    fn nxl_user(id: *const c_char, name: *mut c_char, size: usize, picture: *mut u8, room: usize) -> usize;
}
const TEXT_LANGUAGE: c_int = 0;
const TEXT_SYSTEM: c_int = 1;
pub const TEXT_RENDERER: c_int = 2;

pub fn host_text(what: c_int) -> String {
    let mut out = [0 as c_char; 256];
    // SAFETY: the function writes a NUL-terminated text of at most the given size.
    unsafe {
        nxl_text(what, out.as_mut_ptr(), out.len());
        CStr::from_ptr(out.as_ptr()).to_string_lossy().into_owned()
    }
}

// ---------------------------------------------------------------- the console's users

pub struct ConsoleUser {
    pub id: String,
    pub name: String,
    /// Width, height and RGBA, as the game reads it too.
    pub picture: Option<PathBuf>,
    /// The console has others.
    pub several: bool,
}

static USER: OnceLock<Option<ConsoleUser>> = OnceLock::new();

pub fn console_user() -> Option<&'static ConsoleUser> {
    USER.get()?.as_ref()
}

/// Who plays, for the launcher that follows, now (`at_once`) or after the game.
pub fn keep_user(config: &Path, at_once: bool) {
    if let Some(user) = console_user() {
        super::console_user::keep(config, &user.id, user.several, at_once.then(|| unsafe { nxl_uptime() }));
    }
}

/// Call once, before the launcher's first picture: the console may take the screen to ask.
pub fn choose_user(config: &Path) {
    let (id, several) = match super::console_user::take(config, unsafe { nxl_uptime() }) {
        Some(kept) => {
            eprintln!("[launcher] console user: the same as before");
            kept
        }
        None => {
            let (mut out, mut several) = ([0 as c_char; 40], 0);
            // SAFETY: a NUL-terminated text of at most the given size.
            let id = unsafe {
                nxl_user_choose(out.as_mut_ptr(), out.len(), &mut several);
                CStr::from_ptr(out.as_ptr()).to_string_lossy().into_owned()
            };
            (id, several != 0)
        }
    };
    let _ = USER.set((!id.is_empty()).then(|| {
        let (mut name, mut jpeg) = ([0 as c_char; 64], vec![0u8; 512 << 10]);
        let c_id = CString::new(id.as_str()).unwrap_or_default();
        // SAFETY: both have the sizes that are passed.
        let (name, size) = unsafe {
            let size = nxl_user(c_id.as_ptr(), name.as_mut_ptr(), name.len(), jpeg.as_mut_ptr(), jpeg.len());
            (CStr::from_ptr(name.as_ptr()).to_string_lossy().into_owned(), size)
        };
        let picture = config.join("Online").join("console-user.rgba");
        let saved = save_picture(&jpeg[..size.min(jpeg.len())], &picture);
        ConsoleUser { id, name, picture: saved.then_some(picture), several }
    }));
}

fn save_picture(jpeg: &[u8], to: &Path) -> bool {
    let Ok(picture) = image::load_from_memory(jpeg) else { return false };
    let small = picture.thumbnail(256, 256).to_rgba8();
    let mut out = Vec::with_capacity(8 + small.as_raw().len());
    out.extend(small.width().to_le_bytes());
    out.extend(small.height().to_le_bytes());
    out.extend(small.as_raw());
    to.parent().is_some_and(|dir| std::fs::create_dir_all(dir).is_ok()) && std::fs::write(to, out).is_ok()
}

// ---------------------------------------------------------------- requests to the loop

pub struct TextRequest {
    pub id: String,
    pub hint: String,
    pub value: String,
    pub password: bool,
}

#[derive(Default)]
pub struct Requests {
    pub text: Option<TextRequest>,
    pub start_game: bool,
    /// Another version was put in place: open it.
    pub restart: bool,
    pub quit: bool,
}

static REQUESTS: Mutex<Requests> = Mutex::new(Requests { text: None, start_game: false, restart: false, quit: false });
static EDITED: Mutex<Vec<(String, String)>> = Mutex::new(Vec::new());
static BACK: AtomicBool = AtomicBool::new(false);
/// An address to show, because there is no browser to open it.
static LINK: Mutex<Option<String>> = Mutex::new(None);
static FAILURE: Mutex<Option<String>> = Mutex::new(None);

pub fn take_requests() -> Requests {
    REQUESTS.lock().map(|mut r| std::mem::take(&mut *r)).unwrap_or_default()
}

pub fn quit() {
    if let Ok(mut r) = REQUESTS.lock() {
        r.quit = true;
    }
}

pub fn edit_text(id: &str, hint: &str, value: &str, password: bool) {
    if let Ok(mut r) = REQUESTS.lock() {
        r.text = Some(TextRequest { id: id.into(), hint: hint.into(), value: value.into(), password });
    }
}

pub fn finish_edit(id: String, value: String) {
    if let Ok(mut edited) = EDITED.lock() {
        edited.retain(|(i, _)| *i != id);
        edited.push((id, value));
    }
}

pub fn take_edited_text(id: &str) -> Option<String> {
    let mut edited = EDITED.lock().ok()?;
    let index = edited.iter().position(|(i, _)| i == id)?;
    Some(edited.swap_remove(index).1)
}

pub fn press_back() {
    BACK.store(true, Ordering::Relaxed);
}
pub fn take_back() -> bool {
    BACK.swap(false, Ordering::Relaxed)
}
/// HOME does this on the console; B on the first page does nothing.
pub fn move_to_background() {}

pub(crate) fn start_game() -> Result<(), String> {
    REQUESTS.lock().map_err(|e| e.to_string())?.start_game = true;
    Ok(())
}
pub fn restart_launcher() {
    if let Ok(mut r) = REQUESTS.lock() {
        r.restart = true;
    }
}
/// The loop could not hand the console over to the game.
pub fn report_failure(why: String) {
    if let Ok(mut f) = FAILURE.lock() {
        *f = Some(why);
    }
}
pub fn take_failure() -> Option<String> {
    FAILURE.lock().ok()?.take()
}

// ---------------------------------------------------------------- device and folders

/// The game's folder, which it reads directly. The launcher keeps its own files beside it.
pub fn files_dir() -> PathBuf {
    Path::new(ROOT).join("game")
}

pub fn game_program() -> PathBuf {
    Path::new(ROOT).join(GAME)
}

pub fn launcher_program() -> PathBuf {
    Path::new(ROOT).join("sonic4-launcher.nro")
}

/// The program for the edition in the game's folder, which holds one at a time.
pub fn installed_program() -> PathBuf {
    let games = files_dir().join("dev_hdd0/game");
    crate::catalog::SUPPORTED_TITLES
        .iter()
        .filter(|s| games.join(s.title_id).is_dir())
        .find_map(|s| edition_library(s.title_id))
        .unwrap_or_else(game_program)
}

/// The runtime of another edition (docs/REGIONS.md), when it was copied to the card.
pub fn edition_library(title_id: &str) -> Option<PathBuf> {
    Some(game_program().with_file_name(format!("sonic4-game-{title_id}.nro"))).filter(|p| p.is_file())
}

pub fn runtime_library() -> Option<PathBuf> {
    Some(game_program()).filter(|p| p.is_file())
}

pub fn game_log(paths: &AppPaths) -> PathBuf {
    paths.data_root.join("sonic4.log")
}

pub fn os_name() -> String {
    host_text(TEXT_SYSTEM)
}

pub fn os_locale() -> String {
    host_text(TEXT_LANGUAGE)
}

pub fn docked() -> bool {
    // SAFETY: no arguments and no state on this side.
    unsafe { nxl_docked() != 0 }
}

/// (resolution, refresh rate, chipset)
pub fn display() -> (String, u32, String) {
    let size = if docked() { "1920x1080" } else { "1280x720" };
    (size.to_string(), 60, "NVIDIA Tegra X1".to_string())
}

/// The driver is part of the game's program, so it cannot be asked from here. These are the
/// values it reported on the console (docs/nintendo-switch/VULKAN_PROBE.md); the ones that
/// were not recorded stay empty.
pub fn gpu() -> VulkanGpuInfo {
    VulkanGpuInfo {
        index: 0,
        name: "NVIDIA Tegra X1 (NVK GM20B)".into(),
        api_version: "1.4.363".into(),
        driver_version: "Mesa 26.3.1".into(),
        device_type: i18n::t("hardware.gpu_integrated"),
        device_type_raw: 1,
        vendor_id: 0x10DE,
        sampler_anisotropy: true,
        max_sampler_anisotropy: 16.0,
        msaa_sample_mask: 1 | 2 | 4 | 8,
        sample_rate_shading: true,
        driver_name: "NVK".into(),
        driver_info: String::new(),
        device_local_bytes: 2391 << 20,
        max_image_2d: 16384,
        texture_bc: true,
        texture_astc: false,
        extensions: Vec::new(),
    }
}

// ---------------------------------------------------------------- files

/// Files are chosen in the launcher's own browser (`ui::file_browser`).
pub fn pick(kind: PickKind) {
    if kind == PickKind::DiagnosticsZip {
        // Nothing to choose: the card has one place for it.
        let name = format!("sonic4_diagnostics_{}.zip", chrono::Local::now().format("%Y%m%d_%H%M%S"));
        push_pick_event(PickEvent::Picked(kind, files_dir().join("Launcher").join(name)));
        return;
    }
    crate::ui::file_browser::open(kind);
}

pub fn open_source(path: &Path) -> io::Result<File> {
    File::open(path)
}

pub fn source_size(path: &Path) -> Option<u64> {
    std::fs::metadata(path).ok().filter(|m| m.is_file()).map(|m| m.len())
}

/// Shows the address, also as a code for a phone's camera.
pub fn open_url(url: &str) -> bool {
    LINK.lock().map(|mut l| *l = Some(url.to_string())).is_ok()
}
pub fn link() -> Option<String> {
    LINK.lock().ok()?.clone()
}
pub fn close_link() {
    if let Ok(mut l) = LINK.lock() {
        *l = None;
    }
}

// ---------------------------------------------------------------- controllers

/// The pads are read all the time.
pub fn set_controller_probe(_on: bool) {}

/// HidNpadButton bits and the XInput bits the tester uses. As in the game, the position on
/// the controller counts: B is the lower button, the PS3's cross.
const BUTTONS: [(u32, u16); 14] = [
    (13, 0x0001),
    (15, 0x0002),
    (12, 0x0004),
    (14, 0x0008),
    (10, 0x0010),
    (11, 0x0020),
    (4, 0x0040),
    (5, 0x0080),
    (6, 0x0100),
    (7, 0x0200),
    (1, 0x1000),
    (0, 0x2000),
    (3, 0x4000),
    (2, 0x8000),
];

struct Seen {
    last: [(u16, [i32; 4]); 4],
    marks: Vec<Instant>,
    at: Instant,
}
static SEEN: Mutex<Option<Seen>> = Mutex::new(None);

pub fn controllers() -> [ControllerSnapshot; 4] {
    let mut raw = [RawPad::default(); 4];
    // SAFETY: room for the number of entries that is passed.
    unsafe { nxl_pads(raw.as_mut_ptr(), raw.len() as c_int) };
    let now = Instant::now();
    let mut seen = SEEN.lock().unwrap_or_else(|e| e.into_inner());
    let seen = seen.get_or_insert_with(|| Seen { last: Default::default(), marks: Vec::new(), at: now });
    let age = now.duration_since(seen.at).as_secs_f32() * 1000.0;
    seen.at = now;
    let mut out: [ControllerSnapshot; 4] = Default::default();
    for (slot, pad) in raw.iter().enumerate() {
        out[slot].slot = slot as u32;
        if pad.connected == 0 {
            continue;
        }
        let held = |bit: u32| pad.buttons >> bit & 1 != 0;
        let buttons = BUTTONS.iter().filter(|(from, _)| held(*from)).fold(0, |all, (_, to)| all | to);
        if seen.last[slot] != (buttons, pad.axes) {
            seen.last[slot] = (buttons, pad.axes);
            seen.marks.push(now);
        }
        let axis = |i: usize| pad.axes[i].clamp(-32767, 32767) as i16;
        out[slot] = ControllerSnapshot {
            slot: slot as u32,
            name: match pad.style {
                1 => "Pro Controller",
                2 => "Joy-Con (L/R)",
                3 => "Joy-Con (L)",
                4 => "Joy-Con (R)",
                _ => "Nintendo Switch",
            }
            .into(),
            guid: String::new(),
            vid: 0x057E,
            pid: [0x2009, 0x2009, 0x2008, 0x2006, 0x2007].get(pad.style as usize).copied().unwrap_or(0x2009),
            connected: true,
            buttons,
            left_trigger: if held(8) { 255 } else { 0 },
            right_trigger: if held(9) { 255 } else { 0 },
            thumb_lx: axis(0),
            thumb_ly: axis(1),
            thumb_rx: axis(2),
            thumb_ry: axis(3),
            raw_lx: axis(0),
            raw_ly: axis(1),
            raw_rx: axis(2),
            raw_ry: axis(3),
            event_hz: 0.0,
            poll_age_ms: age,
        };
    }
    seen.marks.retain(|t| now.duration_since(*t).as_secs_f32() <= 1.0);
    let hz = seen.marks.len() as f32;
    out.iter_mut().filter(|s| s.connected).for_each(|s| s.event_hz = hz);
    out
}

// ---------------------------------------------------------------- the installed game

fn app_version(sfo: &Path) -> Option<String> {
    let file = sonic4_prep::sfo::parse_sfo(&std::fs::read(sfo).ok()?).ok()?;
    file.get_str("APP_VER").or_else(|| file.get_str("VERSION")).map(|v| v.trim().to_string())
}

/// The game copied to the card by hand has no installation record yet.
pub fn adopt_installation(files: &Path) -> Option<crate::catalog::InstalledGameRecord> {
    let elf = super::prepared::elf_path(files);
    let games = files.join("dev_hdd0/game");
    let spec = crate::catalog::SUPPORTED_TITLES.iter().find(|s| games.join(s.title_id).is_dir())?;
    let game = super::prepared::vfs_root(files).join("PS3_GAME");
    let cpk = games.join(spec.title_id).join("USRDIR/data.cpk");
    if !elf.is_file() || !cpk.is_file() || !game.join("PARAM.SFO").is_file() {
        return None;
    }
    let text = |p: PathBuf| p.to_string_lossy().into_owned();
    let art = |name: &str| Some(game.join(name)).filter(|p| p.is_file()).map(text);
    let elf_sha256 = crate::game_format::sha256_file(&elf).ok()?;
    let known = elf_sha256.eq_ignore_ascii_case(spec.expected_elf_sha256);
    Some(crate::catalog::InstalledGameRecord {
        title_id: spec.title_id.to_string(),
        content_id: spec.content_id.to_string(),
        title: spec.display_title.to_string(),
        region: spec.region,
        app_version: app_version(&game.join("PARAM.SFO")).unwrap_or_else(|| "—".into()),
        source_path: String::new(),
        source_kind: "PKG".into(),
        source_sha256: String::new(),
        rap_filename: None,
        rap_valid: spec.unlock_content_id.is_none_or(|id| {
            files.join("dev_hdd0/home/00000001/exdata").join(format!("{id}.edat")).is_file()
        }),
        prepared_dir: text(files.to_path_buf()),
        elf_path: text(elf),
        elf_sha256,
        runtime_exe_path: text(edition_library(spec.title_id).unwrap_or_else(game_program)),
        runtime_exe_sha256: String::new(),
        vfs_root: text(super::prepared::vfs_root(files)),
        state_dir: text(super::prepared::state_dir(files)),
        build_identity: "sonic4-game.nro".into(),
        prepared_at: chrono::Local::now().format("%Y-%m-%d %H:%M:%S").to_string(),
        status: if known {
            crate::catalog::GameInstallStatus::PreparedReady
        } else {
            crate::catalog::GameInstallStatus::PreparationFailed
        },
        last_error: (!known).then(|| i18n::t("games.elf_hash")),
        icon_path: art("ICON0.PNG"),
        pic1_path: art("PIC1.PNG"),
    })
}
