//! Android implementation of the platform services.
//!
//! The Java side (`LauncherActivity`) is a thin host: it opens system screens (file
//! picker, share sheet, package installer, game activity) and reports results through the
//! `native*` functions at the end of this file. All decisions stay in Rust.

use super::{push_pick_event, PickEvent, PickKind};
use crate::i18n;
use crate::input::ControllerSnapshot;
use crate::paths::AppPaths;
use eframe::egui;
use jni::objects::{JClass, JObject, JString, JValue};
use jni::sys::{jfloat, jint};
use jni::{JNIEnv, JavaVM};
use std::collections::BTreeMap;
use std::fs::{self, File};
use std::io::{self, Seek, SeekFrom};
use std::os::fd::FromRawFd;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicI32, Ordering};
use std::sync::{Mutex, OnceLock};
use winit::platform::android::activity::AndroidApp;

static APP: OnceLock<AndroidApp> = OnceLock::new();
static CONTEXT: OnceLock<egui::Context> = OnceLock::new();
static SURFACE_INFO: Mutex<String> = Mutex::new(String::new());
/// left, top, right, bottom in physical pixels.
static INSETS: [AtomicI32; 4] = [const { AtomicI32::new(0) }; 4];
static BACK: AtomicBool = AtomicBool::new(false);
static DIALOG_CLOSED: AtomicBool = AtomicBool::new(false);
static EDITED: Mutex<Vec<(String, String)>> = Mutex::new(Vec::new());
/// Documents the user picked, addressed by a virtual path.
static DOCUMENTS: Mutex<Vec<(PickKind, PathBuf, File)>> = Mutex::new(Vec::new());
static PADS: Mutex<BTreeMap<i32, PadState>> = Mutex::new(BTreeMap::new());

#[derive(Clone, Default)]
struct PadState {
    name: String,
    descriptor: String,
    ids: (u16, u16),
    buttons: u16,
    axes: [f32; 6],
    events: Vec<std::time::Instant>,
}

pub fn init(app: &AndroidApp) {
    let _ = APP.set(app.clone());
}

pub fn set_context(ctx: &egui::Context) {
    let _ = CONTEXT.set(ctx.clone());
}

fn wake() {
    if let Some(ctx) = CONTEXT.get() {
        ctx.request_repaint();
    }
}

fn app() -> &'static AndroidApp {
    APP.get().expect("platform::android::init runs before the launcher")
}

// ---------------------------------------------------------------- calls into Java

fn with_host<R>(
    call: impl FnOnce(&mut JNIEnv, &JObject) -> jni::errors::Result<R>,
) -> Result<R, String> {
    let app = app();
    // SAFETY: both pointers belong to the running NativeActivity and stay valid while the
    // process lives; LauncherActivity.onDestroy ends the process.
    let vm = unsafe { JavaVM::from_raw(app.vm_as_ptr().cast()) }.map_err(|e| e.to_string())?;
    let activity = unsafe { JObject::from_raw(app.activity_as_ptr().cast()) };
    let mut env = vm.attach_current_thread().map_err(|e| e.to_string())?;
    let result = env.with_local_frame(16, |env| call(env, &activity));
    if env.exception_check().unwrap_or(false) {
        let _ = env.exception_describe();
        let _ = env.exception_clear();
    }
    result.map_err(|e| e.to_string())
}

fn host_void(name: &str) -> Result<(), String> {
    with_host(|env, host| env.call_method(host, name, "()V", &[]).map(|_| ()))
}

/// For screens outside Rust, which must follow the language chosen in the launcher.
fn host_language(name: &str) -> Result<(), String> {
    with_host(|env, host| {
        let language = env.new_string(i18n::current_language())?;
        env.call_method(host, name, "(Ljava/lang/String;)V", &[JValue::Object(&language)])
            .map(|_| ())
    })
}

/// For host methods that take one string and return an error message, or null.
fn host_checked(name: &str, arg: &str) -> Result<(), String> {
    let error = with_host(|env, host| {
        let arg = env.new_string(arg)?;
        let out = env
            .call_method(
                host,
                name,
                "(Ljava/lang/String;)Ljava/lang/String;",
                &[JValue::Object(&arg)],
            )?
            .l()?;
        optional_string(env, out)
    })?;
    error.map_or(Ok(()), Err)
}

fn host_string(name: &str) -> Option<String> {
    with_host(|env, host| {
        let out = env.call_method(host, name, "()Ljava/lang/String;", &[])?.l()?;
        optional_string(env, out)
    })
    .ok()
    .flatten()
}

fn optional_string(env: &mut JNIEnv, value: JObject) -> jni::errors::Result<Option<String>> {
    if value.is_null() {
        return Ok(None);
    }
    Ok(Some(env.get_string(&JString::from(value))?.into()))
}

pub(crate) fn system_property(name: &str) -> String {
    let mut value = [0 as libc::c_char; 92];
    let Ok(name) = std::ffi::CString::new(name) else {
        return String::new();
    };
    // SAFETY: PROP_VALUE_MAX is 92, the buffer size.
    unsafe {
        libc::__system_property_get(name.as_ptr(), value.as_mut_ptr());
        std::ffi::CStr::from_ptr(value.as_ptr()).to_string_lossy().trim().to_string()
    }
}

// ---------------------------------------------------------------- device and folders

pub fn files_dir() -> PathBuf {
    app().internal_data_path().expect("Android gives every app a files folder")
}

fn cache_dir() -> PathBuf {
    files_dir().with_file_name("cache")
}

/// The runtime of another edition (docs/REGIONS.md), when this APK has it.
pub fn edition_library(title_id: &str) -> Option<PathBuf> {
    let main = runtime_library()?;
    Some(main.with_file_name(format!("libmain_{title_id}.so"))).filter(|p| p.is_file())
}

/// The game runtime installed with this APK. It runs in Sonic4Activity's own process.
pub fn runtime_library() -> Option<PathBuf> {
    static PATH: OnceLock<Option<PathBuf>> = OnceLock::new();
    PATH.get_or_init(|| {
        host_string("nativeLibraryDir")
            .map(|dir| Path::new(&dir).join("libmain.so"))
            .filter(|p| p.is_file())
    })
    .clone()
}

pub fn game_log(paths: &AppPaths) -> PathBuf {
    paths.data_root.join("sonic4.log")
}

pub fn os_name() -> String {
    format!(
        "Android {} (API {}) · {} {}",
        system_property("ro.build.version.release"),
        system_property("ro.build.version.sdk"),
        system_property("ro.product.manufacturer"),
        system_property("ro.product.model"),
    )
}

/// (resolution, refresh rate, chipset)
pub fn display() -> (String, u32, String) {
    let info = host_string("displayInfo").unwrap_or_default();
    let (size, hz) = info.split_once('@').unwrap_or((i18n::t("hardware.unknown").leak(), "0"));
    let chipset = format!(
        "{} {}",
        system_property("ro.soc.manufacturer"),
        system_property("ro.soc.model")
    );
    (size.to_string(), hz.parse().unwrap_or(0), chipset.trim().to_string())
}

pub fn os_locale() -> String {
    let config = app().config();
    let language = config.language().unwrap_or_default();
    match config.country() {
        Some(country) if !country.is_empty() => format!("{language}-{country}"),
        _ => language,
    }
}

/// Where RecompLauncher listens for achievements (`crate::recomp_channel`).
pub fn recomplauncher_session() -> Option<String> {
    host_string("recompLauncherSession")
}

/// RecompLauncher starts the activity with this extra.
pub fn hosted_by_recomplauncher() -> bool {
    host_string("recompLauncherExtra").as_deref() == Some("1")
}

pub fn safe_area(pixels_per_point: f32) -> egui::SafeAreaInsets {
    let side = |i: usize| INSETS[i].load(Ordering::Relaxed) as f32 / pixels_per_point.max(0.5);
    egui::SafeAreaInsets(egui::epaint::MarginF32 {
        left: side(0),
        top: side(1),
        right: side(2),
        bottom: side(3),
    })
}

/// True once for each Back press that did not arrive as a key event.
pub fn take_back() -> bool {
    BACK.swap(false, Ordering::Relaxed)
}

pub fn move_to_background() {
    let _ = host_void("moveToBackground");
}

/// What the launcher's own Vulkan surface supports, recorded when it was created.
pub fn surface_info() -> String {
    let info = SURFACE_INFO.lock().map(|s| s.clone()).unwrap_or_default();
    if info.is_empty() {
        i18n::t("hardware.unknown")
    } else {
        info
    }
}

pub(crate) fn record_surface(info: String) {
    if let Ok(mut slot) = SURFACE_INFO.lock() {
        *slot = info;
    }
}

/// Native dialog for when Vulkan cannot draw the launcher. Blocks until it is dismissed,
/// still answering lifecycle events so Android does not report the app as frozen.
pub fn fatal_dialog(title: &str, message: &str) {
    let shown = with_host(|env, host| {
        let title = env.new_string(title)?;
        let message = env.new_string(message)?;
        env.call_method(
            host,
            "showFatal",
            "(Ljava/lang/String;Ljava/lang/String;)V",
            &[JValue::Object(&title), JValue::Object(&message)],
        )
        .map(|_| ())
    });
    while shown.is_ok() && !DIALOG_CLOSED.load(Ordering::Relaxed) {
        app().poll_events(Some(std::time::Duration::from_millis(100)), |_| {});
    }
}

// ---------------------------------------------------------------- documents and sharing

pub fn pick(kind: PickKind) {
    let suggested = match kind {
        PickKind::DiagnosticsZip => "sonic4_diagnostics.zip",
        _ => "",
    };
    let sent = with_host(|env, host| {
        let suggested = env.new_string(suggested)?;
        env.call_method(
            host,
            "pickDocument",
            "(ILjava/lang/String;)V",
            &[JValue::Int(kind as jint), JValue::Object(&suggested)],
        )
        .map(|_| ())
    });
    if let Err(e) = sent {
        push_pick_event(PickEvent::Failed(kind, e));
    }
}

fn kind_from(code: jint) -> Option<PickKind> {
    [
        PickKind::GameZip,
        PickKind::GamePkg,
        PickKind::RapLicense,
        PickKind::ReplaceRap,
        PickKind::DataDir,
        PickKind::DiagnosticsZip,
        PickKind::Prototype,
        PickKind::Mod,
        PickKind::PhoneApp,
        PickKind::ClassicApp,
    ]
    .into_iter()
    .find(|k| *k as jint == code)
}

/// Keeps the document open and returns the path that stands for it. Android refuses to
/// reopen another app's file through /proc/self/fd, so the descriptor itself is kept.
fn register_document(kind: PickKind, name: &str, mut file: File) -> Result<PathBuf, String> {
    let name = name.replace('/', "_");
    if kind != PickKind::DiagnosticsZip && file.stream_position().is_err() {
        // A cloud provider can hand out a pipe. The importers seek, so keep a local copy.
        let dir = cache_dir().join("picked");
        fs::create_dir_all(&dir).map_err(|e| e.to_string())?;
        let copy = dir.join(format!("{}.tmp", kind as i32));
        let mut out = File::create(&copy).map_err(|e| e.to_string())?;
        io::copy(&mut file, &mut out).map_err(|e| e.to_string())?;
        file = File::open(&copy).map_err(|e| e.to_string())?;
        let _ = fs::remove_file(&copy); // still readable through the open descriptor
    }
    static NEXT: AtomicI32 = AtomicI32::new(0);
    let id = NEXT.fetch_add(1, Ordering::Relaxed);
    let path = PathBuf::from(format!("/document/{id}/{name}"));
    let mut documents = DOCUMENTS.lock().map_err(|e| e.to_string())?;
    documents.retain(|(k, _, _)| *k != kind);
    documents.push((kind, path.clone(), file));
    Ok(path)
}

pub fn open_source(path: &Path) -> io::Result<File> {
    let documents = DOCUMENTS.lock().map_err(|_| io::Error::other("documents"))?;
    let Some((_, _, file)) = documents.iter().find(|(_, p, _)| p == path) else {
        return File::open(path);
    };
    let mut file = file.try_clone()?;
    let _ = file.seek(SeekFrom::Start(0));
    Ok(file)
}

pub fn source_size(path: &Path) -> Option<u64> {
    let meta = match DOCUMENTS.lock().ok()?.iter().find(|(_, p, _)| p == path) {
        Some((_, _, file)) => file.metadata().ok()?,
        None => fs::metadata(path).ok()?,
    };
    meta.is_file().then(|| meta.len())
}

pub fn open_url(url: &str) -> bool {
    host_checked("openUrl", url).is_ok()
}

/// Folder UpdateFileProvider may read, for the share sheet.
pub fn share_dir() -> PathBuf {
    let dir = cache_dir().join("share");
    let _ = fs::create_dir_all(&dir);
    dir
}

pub fn share_file(path: &Path) -> Result<(), String> {
    host_checked("shareFile", &path.to_string_lossy())
}

/// Hands a verified APK to the system installer. Android only accepts an update signed
/// with the key of the installed app; the host checks that first to explain a refusal.
pub fn install_apk(path: &Path) -> Result<(), String> {
    match host_checked("installApk", &path.to_string_lossy()) {
        Err(code) if code == "signature" => Err(i18n::t("updates.bad_signature")),
        Err(code) if code == "permission" => Err(i18n::t("updates.need_permission")),
        other => other,
    }
}

// ---------------------------------------------------------------- text input

pub fn edit_text(id: &str, hint: &str, value: &str, password: bool) {
    let _ = with_host(|env, host| {
        let id = env.new_string(id)?;
        let hint = env.new_string(hint)?;
        let value = env.new_string(value)?;
        env.call_method(
            host,
            "editText",
            "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Z)V",
            &[
                JValue::Object(&id),
                JValue::Object(&hint),
                JValue::Object(&value),
                JValue::Bool(password as u8),
            ],
        )
        .map(|_| ())
    });
}

pub fn take_edited_text(id: &str) -> Option<String> {
    let mut edited = EDITED.lock().ok()?;
    let index = edited.iter().position(|(i, _)| i == id)?;
    Some(edited.swap_remove(index).1)
}

// ---------------------------------------------------------------- game process

pub(crate) fn start_game() -> Result<(), String> {
    host_language("startGame")
}

/// Asks Sonic4Activity to finish; it then ends its own process.
pub(crate) fn stop_game() -> Result<(), String> {
    host_void("stopGame")
}

pub fn open_touch_controls() {
    let _ = host_language("openTouchControls");
}

// ---------------------------------------------------------------- controllers

/// NativeActivity receives no joystick axes, so while the controller page is open the host
/// keeps a 1×1 focusable window that reports them.
pub fn set_controller_probe(on: bool) {
    static ACTIVE: AtomicBool = AtomicBool::new(false);
    if ACTIVE.swap(on, Ordering::Relaxed) == on {
        return;
    }
    if !on {
        if let Ok(mut pads) = PADS.lock() {
            pads.clear();
        }
    }
    let _ = with_host(|env, host| {
        env.call_method(host, "setControllerProbe", "(Z)V", &[JValue::Bool(on as u8)])
            .map(|_| ())
    });
}

pub fn controllers() -> [ControllerSnapshot; 4] {
    let mut out: [ControllerSnapshot; 4] = Default::default();
    let Ok(mut pads) = PADS.lock() else {
        return out;
    };
    let now = std::time::Instant::now();
    for (slot, pad) in pads.values_mut().take(4).enumerate() {
        pad.events.retain(|t| now.duration_since(*t).as_secs_f32() <= 1.0);
        let stick = |v: f32| (v.clamp(-1.0, 1.0) * 32767.0) as i16;
        let trigger = |v: f32| (v.clamp(0.0, 1.0) * 255.0) as u8;
        let [lx, ly, rx, ry, lt, rt] = pad.axes;
        out[slot] = ControllerSnapshot {
            slot: slot as u32,
            name: pad.name.clone(),
            guid: pad.descriptor.clone(),
            vid: pad.ids.0,
            pid: pad.ids.1,
            connected: true,
            buttons: pad.buttons,
            left_trigger: trigger(lt),
            right_trigger: trigger(rt),
            thumb_lx: stick(lx),
            // Android reports +Y down; the tester shows +Y up.
            thumb_ly: stick(-ly),
            thumb_rx: stick(rx),
            thumb_ry: stick(-ry),
            raw_lx: stick(lx),
            raw_ly: stick(ly),
            raw_rx: stick(rx),
            raw_ry: stick(ry),
            event_hz: pad.events.len() as f32,
            poll_age_ms: pad
                .events
                .last()
                .map_or(0.0, |t| now.duration_since(*t).as_secs_f32() * 1000.0),
        };
    }
    out
}

// ---------------------------------------------------------------- calls from Java

fn text(env: &mut JNIEnv, value: &JString) -> String {
    if value.is_null() {
        return String::new();
    }
    env.get_string(value).map(String::from).unwrap_or_default()
}

/// `fd` is owned by this call. A negative value means `name` carries an error message.
#[no_mangle]
extern "system" fn Java_com_sonic4recomp_LauncherActivity_nativeOnDocument(
    mut env: JNIEnv,
    _class: JClass,
    kind: jint,
    fd: jint,
    name: JString,
) {
    let name = text(&mut env, &name);
    // SAFETY: the host detached the descriptor for us.
    let file = (fd >= 0).then(|| unsafe { File::from_raw_fd(fd) });
    let Some(kind) = kind_from(kind) else {
        return;
    };
    let picked = file.ok_or(name.clone()).and_then(|f| register_document(kind, &name, f));
    push_pick_event(match picked {
        Ok(path) => PickEvent::Picked(kind, path),
        Err(e) => PickEvent::Failed(kind, e),
    });
    wake();
}

#[no_mangle]
extern "system" fn Java_com_sonic4recomp_LauncherActivity_nativeOnInsets(
    _env: JNIEnv,
    _class: JClass,
    left: jint,
    top: jint,
    right: jint,
    bottom: jint,
) {
    for (slot, value) in INSETS.iter().zip([left, top, right, bottom]) {
        slot.store(value, Ordering::Relaxed);
    }
    wake();
}

#[no_mangle]
extern "system" fn Java_com_sonic4recomp_LauncherActivity_nativeOnBack(_env: JNIEnv, _class: JClass) {
    BACK.store(true, Ordering::Relaxed);
    wake();
}

#[no_mangle]
extern "system" fn Java_com_sonic4recomp_LauncherActivity_nativeOnText(
    mut env: JNIEnv,
    _class: JClass,
    id: JString,
    value: JString,
) {
    let entry = (text(&mut env, &id), text(&mut env, &value));
    if let Ok(mut edited) = EDITED.lock() {
        edited.retain(|(id, _)| *id != entry.0);
        edited.push(entry);
    }
    wake();
}

#[no_mangle]
extern "system" fn Java_com_sonic4recomp_LauncherActivity_nativeOnFatalClosed(
    _env: JNIEnv,
    _class: JClass,
) {
    DIALOG_CLOSED.store(true, Ordering::Relaxed);
}

#[no_mangle]
extern "system" fn Java_com_sonic4recomp_LauncherActivity_nativeOnPadConnected(
    mut env: JNIEnv,
    _class: JClass,
    id: jint,
    name: JString,
    descriptor: JString,
    vendor: jint,
    product: jint,
) {
    let (name, descriptor) = (text(&mut env, &name), text(&mut env, &descriptor));
    if let Ok(mut pads) = PADS.lock() {
        let pad = pads.entry(id).or_default();
        pad.name = name;
        pad.descriptor = descriptor;
        pad.ids = (vendor as u16, product as u16);
    }
    wake();
}

#[no_mangle]
extern "system" fn Java_com_sonic4recomp_LauncherActivity_nativeOnPadRemoved(
    _env: JNIEnv,
    _class: JClass,
    id: jint,
) {
    if let Ok(mut pads) = PADS.lock() {
        pads.remove(&id);
    }
    wake();
}

/// `buttons` uses the XInput bit layout, like the desktop pollers.
#[no_mangle]
extern "system" fn Java_com_sonic4recomp_LauncherActivity_nativeOnPadState(
    _env: JNIEnv,
    _class: JClass,
    id: jint,
    buttons: jint,
    lx: jfloat,
    ly: jfloat,
    rx: jfloat,
    ry: jfloat,
    lt: jfloat,
    rt: jfloat,
) {
    if let Ok(mut pads) = PADS.lock() {
        let pad = pads.entry(id).or_default();
        pad.buttons = buttons as u16;
        pad.axes = [lx, ly, rx, ry, lt, rt];
        pad.events.push(std::time::Instant::now());
    }
    wake();
}
