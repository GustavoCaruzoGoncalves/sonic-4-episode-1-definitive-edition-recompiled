//! C ABI used by `jni/sonic4prep_jni.c`. File descriptors come from the
//! Storage Access Framework; they are duplicated here and never closed for
//! the caller.

use sonic4_prep::error::ErrorKind;
use sonic4_prep::keyvault;
use sonic4_prep::prepare::{self, CpkPlacement, OutputLayout};
use sonic4_prep::{rap, zipimp, PrepError, PrepResult};
use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::fs::{self, File};
use std::io::Read;
use std::os::fd::{BorrowedFd, RawFd};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};

pub type ProgressFn =
    extern "C" fn(user: *mut c_void, stage: *const c_char, fraction: f32, detail: *const c_char);

static CANCEL: AtomicBool = AtomicBool::new(false);

pub const INSTALL_MARKER: &str = "install.json";

fn file_from_fd(fd: RawFd, what: &str) -> PrepResult<File> {
    if fd < 0 {
        return Err(PrepError::io(what, std::io::Error::from_raw_os_error(9)));
    }
    // SAFETY: the caller keeps `fd` open for the duration of the call.
    let owned = unsafe { BorrowedFd::borrow_raw(fd) }
        .try_clone_to_owned()
        .map_err(|e| PrepError::io(what, e))?;
    Ok(File::from(owned))
}

fn c_path(p: *const c_char) -> Option<PathBuf> {
    if p.is_null() {
        return None;
    }
    // SAFETY: non-null, NUL-terminated string owned by the caller.
    let s = unsafe { CStr::from_ptr(p) }.to_str().ok()?;
    (!s.is_empty()).then(|| PathBuf::from(s))
}

struct Reporter {
    cb: Option<ProgressFn>,
    user: *mut c_void,
}

impl Reporter {
    fn report(&self, stage: &str, fraction: f32, detail: &str) {
        let Some(cb) = self.cb else { return };
        let st = CString::new(stage).unwrap_or_default();
        let dt = CString::new(detail.replace('\0', "")).unwrap_or_default();
        cb(self.user, st.as_ptr(), fraction.clamp(0.0, 1.0), dt.as_ptr());
    }
}

fn run(
    zip_fd: RawFd,
    pkg_fd: RawFd,
    rap_fd: RawFd,
    out: &Path,
    rep: &Reporter,
) -> PrepResult<String> {
    fs::create_dir_all(out).map_err(|e| PrepError::io("create output", e))?;
    let cache = out.join("Cache").join("rpcs3-keyvault");
    let runtime_ini = out.join("platform_runtime.ini");
    let keys = keyvault::load_with_runtime_ini(&cache, &runtime_ini)?;
    let _ = fs::remove_file(out.join(INSTALL_MARKER));

    let tmp_pkg = out.join("import.pkg.tmp");
    // The PKG is read through the descriptor itself: reopening a SAF file by path
    // (e.g. /proc/self/fd/N) is denied without storage permissions.
    let (mut pkg_file, rap_bytes, rap_name, remove_pkg) = if zip_fd >= 0 {
        rep.report("validating", 0.0, "Reading ZIP");
        let insp = zipimp::inspect(file_from_fd(zip_fd, "open ZIP")?)?;
        let (p, r) = zipimp::extract(file_from_fd(zip_fd, "open ZIP")?, &insp, &tmp_pkg, &CANCEL, |done, total| {
            rep.report("unpacking", done as f32 / total.max(1) as f32, &insp.pkg.file_name);
        })?;
        let f = File::open(&p).map_err(|e| PrepError::io("open PKG", e))?;
        (f, r, insp.rap.file_name.clone(), true)
    } else {
        let mut raw = Vec::new();
        file_from_fd(rap_fd, "open .rap")?
            .take(64)
            .read_to_end(&mut raw)
            .map_err(|e| PrepError::io("read .rap", e))?;
        let r = rap::validate_structure(&raw)?;
        let f = file_from_fd(pkg_fd, "open PKG")?;
        let meta = f.metadata().map_err(|e| PrepError::io("PKG", e))?;
        if !meta.is_file() {
            return Err(PrepError::new(ErrorKind::Io, "not_seekable: the PKG is not a regular file"));
        }
        (f, r, String::new(), false)
    };

    let layout = OutputLayout {
        ps3_game_dir: out.join("vfs").join("PS3_GAME"),
        elf_path: out.join("EBOOT.elf"),
        hdd0_dir: out.join("dev_hdd0"),
        cpk: CpkPlacement::MoveAndSymlink,
    };
    let result = prepare::prepare_file(&mut pkg_file, &rap_bytes, &rap_name, Some(&keys), &layout, &CANCEL, |st, f, d| {
        rep.report(st.code(), f, d)
    });
    drop(pkg_file);
    if remove_pkg {
        let _ = fs::remove_file(&tmp_pkg);
    }
    let game = result?;
    let json = serde_json::to_string_pretty(&game).unwrap_or_default();
    fs::write(out.join(INSTALL_MARKER), &json).map_err(|e| PrepError::io("write install.json", e))?;
    Ok(json)
}

fn write_c(buf: *mut c_char, len: usize, text: &str) {
    if buf.is_null() || len == 0 {
        return;
    }
    let bytes = text.as_bytes();
    let n = bytes.len().min(len - 1);
    // SAFETY: caller provides `len` writable bytes.
    unsafe {
        std::ptr::copy_nonoverlapping(bytes.as_ptr(), buf as *mut u8, n);
        *buf.add(n) = 0;
    }
}

/// Imports and prepares the game into `out_dir`.
/// Pass `zip_fd` (>= 0) for a ZIP holding the PKG and RAP, or `pkg_fd` + `rap_fd`.
/// `keys_path` is ignored: platform material is loaded from the public RPCS3 vault.
/// Returns 0 on success; otherwise writes "<error_code>: <message>" to `msg`.
/// On success `msg` receives the install record JSON.
#[no_mangle]
pub extern "C" fn s4p_prepare(
    zip_fd: c_int,
    pkg_fd: c_int,
    rap_fd: c_int,
    keys_path: *const c_char,
    out_dir: *const c_char,
    cb: Option<ProgressFn>,
    user: *mut c_void,
    msg: *mut c_char,
    msg_len: usize,
) -> c_int {
    let _ = keys_path;
    CANCEL.store(false, Ordering::SeqCst);
    let Some(out) = c_path(out_dir) else {
        write_c(msg, msg_len, "io: missing output folder");
        return 1;
    };
    let rep = Reporter { cb, user };
    match run(zip_fd, pkg_fd, rap_fd, &out, &rep) {
        Ok(json) => {
            write_c(msg, msg_len, &json);
            0
        }
        Err(e) => {
            write_c(msg, msg_len, &format!("{}: {}", e.kind.code(), e.message));
            1
        }
    }
}

/// Confirms the platform crypto source can be loaded into `cache_dir`.
#[no_mangle]
pub extern "C" fn s4p_check_keys(keys_path: *const c_char, msg: *mut c_char, msg_len: usize) -> c_int {
    let cache = c_path(keys_path).unwrap_or_else(keyvault::default_cache_dir);
    match keyvault::load(&cache) {
        Ok(k) => {
            let missing = k.missing_entries(None);
            if missing.is_empty() {
                write_c(msg, msg_len, &format!("{} sections", k.section_count()));
                0
            } else {
                write_c(msg, msg_len, &format!("missing_keys: {}", missing.join(", ")));
                1
            }
        }
        Err(e) => {
            write_c(msg, msg_len, &format!("{}: {}", e.kind.code(), e.message));
            1
        }
    }
}

#[no_mangle]
pub extern "C" fn s4p_cancel() {
    CANCEL.store(true, Ordering::SeqCst);
}

#[no_mangle]
pub extern "C" fn s4p_version() -> *const c_char {
    concat!(env!("CARGO_PKG_VERSION"), "\0").as_ptr() as *const c_char
}
