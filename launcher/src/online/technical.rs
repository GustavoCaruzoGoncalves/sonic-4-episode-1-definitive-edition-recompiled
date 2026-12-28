//! Technical data for a problem report. Runs only after the player accepted the notice, and
//! reads nothing outside the list the notice shows: no serial numbers, accounts, network
//! names or personal files.

use crate::hardware::HardwareReport;
use crate::runtime::ActiveSession;
use sonic4_online_client::contracts::api::{LogAttachment, TechnicalInfo};
use sonic4_online_client::report::attach_log;
use std::collections::BTreeMap;
use std::path::PathBuf;

/// Copied on the interface thread, turned into a report on another one.
pub struct Input {
    pub hardware: HardwareReport,
    pub game_version: String,
    pub runtime_build: String,
    pub session: Option<ActiveSession>,
    pub backend: String,
    pub launcher_log: PathBuf,
    pub import_log: PathBuf,
}

pub fn collect(input: Input) -> (TechnicalInfo, Vec<LogAttachment>) {
    let hw = &input.hardware;
    let mut d: BTreeMap<String, String> = BTreeMap::new();
    let mut put = |key: &str, value: String| {
        if !value.trim().is_empty() {
            d.insert(key.into(), value.trim().to_string());
        }
    };
    put("resolution", format!("{} @ {} Hz", hw.display_resolution, hw.display_refresh_hz));
    put("graphics_status", format!("{} {}", hw.vulkan_status, surface()));
    put("graphics_api", if hw.vulkan_available { "Vulkan" } else { "none" }.into());
    put("graphics_backend", input.backend);
    if let Some(gpu) = hw.active_vulkan_gpu("") {
        put("gpu", gpu.name.clone());
        put("gpu_driver", format!("{} {} ({})", gpu.driver_name, gpu.driver_info, gpu.driver_version));
        put("vulkan_version", gpu.api_version.clone());
        put("vulkan_extensions", relevant_extensions(&gpu.extensions));
    } else {
        put("gpu", hw.primary_adapter.clone());
    }
    put("cpu_cores", std::thread::available_parallelism().map(|n| n.to_string()).unwrap_or_default());
    put("runtime_version", sonic4_prep::VERSION.into());
    put("runtime_build", input.runtime_build);
    for (key, value) in system() {
        put(key, value);
    }
    let mut logs = Vec::new();
    logs.extend(attach_log("launcher.log", &input.launcher_log));
    if let Some(s) = &input.session {
        put("startup", format!("started {}; running {}; audio {:?}", s.started_at, s.running, s.audio_key));
        put("last_exit_code", s.exit_code.map(|c| c.to_string()).unwrap_or_default());
        put("performance", frame_rate(&s.framelog).unwrap_or_default());
        logs.extend(attach_log("runtime_stdout.log", &s.stdout_log));
        if s.stderr_log != s.stdout_log {
            logs.extend(attach_log("runtime_stderr.log", &s.stderr_log));
        }
    }
    logs.extend(attach_log("import.log", &input.import_log));
    let technical = TechnicalInfo {
        platform: super::platform(),
        os_version: os_version(),
        arch: std::env::consts::ARCH.into(),
        game_version: input.game_version,
        launcher_version: env!("CARGO_PKG_VERSION").into(),
        details: d,
    };
    (technical, logs)
}

/// Frame rate over the last minute of play. Each line of the log starts with a time in ns.
fn frame_rate(path: &std::path::Path) -> Option<String> {
    let log = attach_log("framelog", path)?.content;
    let times: Vec<u64> = log.lines().filter_map(|l| l.split_whitespace().next()?.parse().ok()).collect();
    let end = *times.last()?;
    let mut frames: Vec<f64> = times
        .windows(2)
        .filter(|w| w[1] > w[0] && end - w[0] < 60_000_000_000)
        .map(|w| (w[1] - w[0]) as f64 / 1e6)
        .collect();
    if frames.len() < 30 {
        return None;
    }
    frames.sort_by(f64::total_cmp);
    let average = frames.iter().sum::<f64>() / frames.len() as f64;
    let slow = frames[frames.len() * 99 / 100];
    Some(format!("{} frames, average {:.1} fps ({average:.2} ms), 99th percentile {slow:.2} ms", frames.len(), 1000.0 / average))
}

fn relevant_extensions(all: &[String]) -> String {
    const RELEVANT: &[&str] = &[
        "swapchain", "dynamic_rendering", "synchronization2", "descriptor_indexing", "push_descriptor",
        "extended_dynamic_state", "custom_border_color", "robustness2", "memory_budget", "driver_properties",
        "texture_compression", "depth_clip", "vertex_attribute_divisor", "provoking_vertex", "16bit_storage",
        "8bit_storage", "float16_int8", "timeline_semaphore", "portability_subset", "line_rasterization",
    ];
    let mut found: Vec<&str> = all.iter().map(String::as_str).filter(|e| RELEVANT.iter().any(|r| e.contains(r))).collect();
    found.sort_unstable();
    found.join(" ")
}

#[cfg(target_os = "android")]
fn surface() -> String {
    crate::platform::android::surface_info()
}
#[cfg(not(any(target_os = "android", switch)))]
fn surface() -> String {
    String::new()
}

// ---- Nintendo Switch ----

#[cfg(switch)]
pub fn device_model() -> String {
    "Nintendo Switch".into()
}
#[cfg(switch)]
fn os_version() -> String {
    crate::platform::switch::os_name()
}
#[cfg(switch)]
fn system() -> Vec<(&'static str, String)> {
    vec![("manufacturer", "Nintendo".into()), ("model", device_model()), ("soc", "NVIDIA Tegra X1".into()), ("os_build", os_version())]
}
#[cfg(switch)]
fn surface() -> String {
    crate::platform::switch::host_text(crate::platform::switch::TEXT_RENDERER)
}

// ---- Linux and Android ----

#[cfg(all(unix, not(switch)))]
fn kernel() -> String {
    // SAFETY: uname fills the zeroed struct with NUL-terminated strings.
    unsafe {
        let mut u: libc::utsname = std::mem::zeroed();
        if libc::uname(&mut u) != 0 {
            return String::new();
        }
        std::ffi::CStr::from_ptr(u.release.as_ptr()).to_string_lossy().into_owned()
    }
}

#[cfg(all(unix, not(switch)))]
fn proc_value(file: &str, key: &str) -> Option<String> {
    let text = std::fs::read_to_string(file).ok()?;
    let line = text.lines().find(|l| l.split(':').next().is_some_and(|k| k.trim() == key))?;
    Some(line.split_once(':')?.1.trim().to_string())
}

#[cfg(all(unix, not(switch)))]
fn ram_mb() -> String {
    proc_value("/proc/meminfo", "MemTotal")
        .and_then(|v| v.split_whitespace().next()?.parse::<u64>().ok())
        .map(|kb| (kb / 1024).to_string())
        .unwrap_or_default()
}

#[cfg(all(target_os = "linux", not(switch)))]
fn os_release(key: &str) -> Option<String> {
    let text = std::fs::read_to_string("/etc/os-release").ok()?;
    text.lines().find_map(|l| l.strip_prefix(key)?.strip_prefix('=').map(|v| v.trim_matches('"').to_string()))
}

#[cfg(all(target_os = "linux", not(switch)))]
pub fn device_model() -> String {
    os_release("NAME").map(|n| format!("{n} PC")).unwrap_or_else(|| "Linux PC".into())
}
#[cfg(all(target_os = "linux", not(switch)))]
fn os_version() -> String {
    os_release("PRETTY_NAME").unwrap_or_else(|| "Linux".into())
}
#[cfg(all(target_os = "linux", not(switch)))]
fn system() -> Vec<(&'static str, String)> {
    // Only the server's own name line; `pactl info` also prints the user and host names.
    let audio = std::process::Command::new("pactl")
        .arg("info")
        .env("LC_ALL", "C")
        .output()
        .ok()
        .and_then(|o| {
            let text = String::from_utf8_lossy(&o.stdout).into_owned();
            text.lines().find_map(|l| l.strip_prefix("Server Name:").map(|v| v.trim().to_string()))
        })
        .unwrap_or_default();
    vec![
        ("kernel", kernel()),
        ("distribution", os_version()),
        ("cpu", proc_value("/proc/cpuinfo", "model name").unwrap_or_default()),
        ("ram_mb", ram_mb()),
        ("audio", audio),
    ]
}

#[cfg(target_os = "android")]
fn property(name: &str) -> String {
    let mut value = [0 as libc::c_char; 92];
    let Ok(name) = std::ffi::CString::new(name) else { return String::new() };
    // SAFETY: PROP_VALUE_MAX is 92, the buffer size.
    unsafe {
        libc::__system_property_get(name.as_ptr(), value.as_mut_ptr());
        std::ffi::CStr::from_ptr(value.as_ptr()).to_string_lossy().trim().to_string()
    }
}
#[cfg(target_os = "android")]
pub fn device_model() -> String {
    format!("{} {}", property("ro.product.manufacturer"), property("ro.product.model")).trim().to_string()
}
#[cfg(target_os = "android")]
fn os_version() -> String {
    format!("Android {} (API {})", property("ro.build.version.release"), property("ro.build.version.sdk"))
}
#[cfg(target_os = "android")]
fn system() -> Vec<(&'static str, String)> {
    vec![
        ("manufacturer", property("ro.product.manufacturer")),
        ("model", property("ro.product.model")),
        ("soc", format!("{} {}", property("ro.soc.manufacturer"), property("ro.soc.model"))),
        ("cpu", property("ro.board.platform")),
        ("kernel", kernel()),
        ("ram_mb", ram_mb()),
        ("os_build", property("ro.build.display.id")),
    ]
}

// ---- Windows ----

#[cfg(windows)]
fn registry(path: &str, value: &str) -> String {
    use std::os::windows::process::CommandExt;
    const NO_WINDOW: u32 = 0x0800_0000;
    let output = std::process::Command::new("reg").args(["query", path, "/v", value]).creation_flags(NO_WINDOW).output();
    let Ok(output) = output else { return String::new() };
    let text = String::from_utf8_lossy(&output.stdout).into_owned();
    text.lines()
        .find(|l| l.trim_start().to_ascii_lowercase().starts_with(&value.to_ascii_lowercase()))
        .and_then(|l| l.split_once("REG_SZ"))
        .map(|(_, v)| v.trim().to_string())
        .unwrap_or_default()
}
#[cfg(windows)]
const NT: &str = r"HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion";
#[cfg(windows)]
pub fn device_model() -> String {
    "Windows PC".into()
}
#[cfg(windows)]
fn os_version() -> String {
    // ProductName still says Windows 10 on Windows 11; the build number tells them apart.
    let build = registry(NT, "CurrentBuild");
    let name = registry(NT, "ProductName");
    let name = if build.parse::<u32>().is_ok_and(|b| b >= 22000) { name.replace("Windows 10", "Windows 11") } else { name };
    let text = format!("{name} {}", registry(NT, "DisplayVersion"));
    if text.trim().is_empty() { "Windows".into() } else { text.trim().to_string() }
}
#[cfg(windows)]
fn system() -> Vec<(&'static str, String)> {
    #[repr(C)]
    #[derive(Default)]
    struct MemoryStatus {
        length: u32,
        load: u32,
        total: u64,
        rest: [u64; 6],
    }
    #[link(name = "kernel32")]
    extern "system" {
        fn GlobalMemoryStatusEx(status: *mut MemoryStatus) -> i32;
    }
    let mut memory = MemoryStatus { length: std::mem::size_of::<MemoryStatus>() as u32, ..Default::default() };
    // SAFETY: the struct has the layout and the length field MEMORYSTATUSEX requires.
    let known = unsafe { GlobalMemoryStatusEx(&mut memory) } != 0;
    vec![
        ("os_build", registry(NT, "CurrentBuild")),
        ("cpu", registry(r"HKLM\HARDWARE\DESCRIPTION\System\CentralProcessor\0", "ProcessorNameString")),
        ("ram_mb", if known { (memory.total / (1024 * 1024)).to_string() } else { String::new() }),
    ]
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn frame_rate_from_the_runtime_log() {
        let file = std::env::temp_dir().join(format!("s4frames_{}", std::process::id()));
        let lines: String = (0..200u64).map(|i| format!("{} 0 0 2\n", 1_000_000_000 + i * 20_000_000)).collect();
        std::fs::write(&file, lines).unwrap();
        assert!(frame_rate(&file).unwrap().contains("average 50.0 fps"));
        let _ = std::fs::remove_file(file);
    }

    #[test]
    fn this_system_is_described_without_identity() {
        let values = system();
        assert!(values.iter().any(|(k, v)| *k == "ram_mb" && v.parse::<u32>().is_ok_and(|n| n > 256)));
        assert!(values.iter().any(|(k, v)| *k == "cpu" && !v.is_empty()));
        let all = format!("{values:?} {} {}", os_version(), device_model());
        for var in ["USER", "HOSTNAME", "HOME"] {
            if let Ok(value) = std::env::var(var) {
                assert!(!all.contains(&value), "{var} must not be sent");
            }
        }
    }
}
