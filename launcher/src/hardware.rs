#[cfg(not(switch))]
use ash::vk;
#[cfg(not(any(target_os = "android", switch)))]
use libloading::Library;
use serde::Serialize;
#[cfg(not(switch))]
use std::ffi::CStr;

#[derive(Debug, Clone, Serialize)]
pub struct VulkanGpuInfo {
    pub index: usize,
    pub name: String,
    pub api_version: String,
    pub driver_version: String,
    pub device_type: String,
    pub device_type_raw: u32,
    pub vendor_id: u32,
    pub sampler_anisotropy: bool,
    pub max_sampler_anisotropy: f32,
    pub msaa_sample_mask: u32,
    pub sample_rate_shading: bool,
    /// Empty when the driver does not implement VK_KHR_driver_properties.
    pub driver_name: String,
    pub driver_info: String,
    pub device_local_bytes: u64,
    pub max_image_2d: u32,
    pub texture_bc: bool,
    pub texture_astc: bool,
    pub extensions: Vec<String>,
}

impl VulkanGpuInfo {
    pub fn supports_msaa(&self, samples: u32) -> bool {
        samples <= 1 || (self.msaa_sample_mask & samples) != 0
    }

    pub fn supports_aniso(&self, level: u32) -> bool {
        level <= 1
            || (self.sampler_anisotropy && (level as f32) <= self.max_sampler_anisotropy + 0.01)
    }

    pub fn vendor_name(&self) -> String {
        let name = match self.vendor_id {
            0x10DE => "NVIDIA",
            0x1002 => "AMD",
            0x8086 => "Intel",
            0x5143 => "Qualcomm",
            0x13B5 => "ARM",
            0x1010 => "Imagination",
            0x144D => "Samsung",
            0x10005 => "Mesa",
            _ => return format!("0x{:04X}", self.vendor_id),
        };
        format!("{name} (0x{:04X})", self.vendor_id)
    }

    pub fn capabilities_summary(&self) -> String {
        let mut msaa = Vec::new();
        for s in [2u32, 4, 8] {
            if self.supports_msaa(s) {
                msaa.push(format!("{s}×"));
            }
        }
        let msaa_str = if msaa.is_empty() {
            crate::i18n::t("hardware.msaa_only")
        } else {
            msaa.join(", ")
        };
        let aniso_str = if self.sampler_anisotropy {
            crate::i18n::tf(
                "hardware.aniso_up_to",
                &[("n", &format!("{:.0}", self.max_sampler_anisotropy))],
            )
        } else {
            crate::i18n::t("hardware.aniso_unavailable")
        };
        crate::i18n::tf(
            "hardware.caps",
            &[
                ("name", &self.name),
                ("aniso", &aniso_str),
                ("msaa", &msaa_str),
                (
                    "ss",
                    &if self.sample_rate_shading {
                        crate::i18n::t("hardware.yes")
                    } else {
                        crate::i18n::t("hardware.no")
                    },
                ),
            ],
        )
    }
}

#[derive(Debug, Clone, Serialize)]
pub struct HardwareReport {
    pub os_name: String,
    pub display_resolution: String,
    pub display_refresh_hz: u32,
    pub primary_adapter: String,
    pub vulkan_available: bool,
    pub vulkan_status: String,
    pub vulkan_gpus: Vec<VulkanGpuInfo>,
    pub opengl_dll_present: bool,
    pub opengl_backend_status: String,
}

impl HardwareReport {
    pub fn detect() -> Self {
        let (display_resolution, display_refresh_hz, primary_adapter) = detect_display();
        let (vulkan_available, vulkan_status, vulkan_gpus) = detect_vulkan_gpus();
        #[cfg(target_os = "windows")]
        let opengl_dll_present = unsafe { Library::new("opengl32.dll").is_ok() };
        // Vulkan is the only graphics API on Android.
        #[cfg(any(target_os = "android", switch))]
        let opengl_dll_present = false;
        #[cfg(not(any(target_os = "windows", target_os = "android", switch)))]
        let opengl_dll_present = unsafe { Library::new("libGL.so.1").is_ok() };

        Self {
            os_name: format!("{} ({})", os_name_core(), std::env::consts::ARCH),
            display_resolution,
            display_refresh_hz,
            primary_adapter,
            vulkan_available,
            vulkan_status,
            vulkan_gpus,
            opengl_dll_present,
            opengl_backend_status: if crate::platform::HANDHELD {
                String::new()
            } else {
                crate::i18n::t("hardware.gl_ok")
            },
        }
    }

    pub fn primary_gpu_name(&self) -> String {
        if let Some(gpu) = self.active_vulkan_gpu("") {
            return gpu.name.clone();
        }
        self.primary_adapter.clone()
    }

    pub fn active_vulkan_gpu(&self, override_name: &str) -> Option<&VulkanGpuInfo> {
        let trimmed = override_name.trim();
        if !trimmed.is_empty() {
            if let Some(found) = self
                .vulkan_gpus
                .iter()
                .find(|g| g.name.eq_ignore_ascii_case(trimmed))
            {
                return Some(found);
            }
        }
        self.vulkan_gpus
            .iter()
            .find(|g| g.device_type_raw == 2)
            .or_else(|| self.vulkan_gpus.first())
    }
}

#[cfg(target_os = "windows")]
fn os_name_core() -> String {
    "Windows".to_string()
}
#[cfg(all(target_os = "linux", not(switch)))]
fn os_name_core() -> String {
    "Linux".to_string()
}
#[cfg(any(switch, not(any(target_os = "windows", target_os = "linux"))))]
fn os_name_core() -> String {
    crate::platform::host::os_name()
}

fn detect_display() -> (String, u32, String) {
    #[cfg(target_os = "windows")]
    return detect_windows_display();
    #[cfg(any(target_os = "android", switch))]
    return crate::platform::host::display();
    #[cfg(not(any(target_os = "windows", target_os = "android", switch)))]
    return detect_linux_display();
}

#[cfg(target_os = "windows")]
fn detect_windows_display() -> (String, u32, String) {
    use windows_sys::Win32::Graphics::Gdi::{
        EnumDisplayDevicesW, EnumDisplaySettingsW, DEVMODEW, DISPLAY_DEVICEW, ENUM_CURRENT_SETTINGS,
    };

    unsafe {
        let mut dm: DEVMODEW = std::mem::zeroed();
        dm.dmSize = std::mem::size_of::<DEVMODEW>() as u16;
        let (res, hz) =
            if EnumDisplaySettingsW(std::ptr::null(), ENUM_CURRENT_SETTINGS, &mut dm) != 0 {
                (
                    format!("{}×{}", dm.dmPelsWidth, dm.dmPelsHeight),
                    dm.dmDisplayFrequency,
                )
            } else {
                (crate::i18n::t("hardware.unknown"), 60)
            };

        let mut dd: DISPLAY_DEVICEW = std::mem::zeroed();
        dd.cb = std::mem::size_of::<DISPLAY_DEVICEW>() as u32;
        let adapter = if EnumDisplayDevicesW(std::ptr::null(), 0, &mut dd, 0) != 0 {
            let len = dd
                .DeviceString
                .iter()
                .position(|&c| c == 0)
                .unwrap_or(dd.DeviceString.len());
            String::from_utf16_lossy(&dd.DeviceString[..len])
        } else {
            crate::i18n::t("hardware.win_adapter")
        };

        (res, hz, adapter)
    }
}

#[cfg(all(target_os = "linux", not(switch)))]
fn detect_linux_display() -> (String, u32, String) {
    // Try xrandr first (X11)
    let resolution = read_xrandr_resolution();
    let refresh = read_xrandr_refresh();
    let adapter = read_linux_gpu_name();

    if !resolution.is_empty() {
        return (resolution, refresh.unwrap_or(60), adapter);
    }

    // Fallback: read from /sys/class/drm
    let sys_res = read_drm_sysfs_resolution();
    if !sys_res.0.is_empty() {
        return sys_res;
    }

    (crate::i18n::t("hardware.unknown"), 60, adapter)
}

#[cfg(all(target_os = "linux", not(switch)))]
fn read_xrandr_resolution() -> String {
    use std::process::Command;
    let output = Command::new("xrandr").args(["--current"]).output();
    let Ok(out) = output else {
        return String::new();
    };
    if !out.status.success() {
        return String::new();
    }
    let text = String::from_utf8_lossy(&out.stdout);
    for line in text.lines() {
        if line.contains(" connected") && line.contains('+') {
            // Example: "HDMI-1 connected primary 1920x1080+0+0 ..."
            let parts: Vec<&str> = line.split_whitespace().collect();
            for part in &parts {
                if let Some(mode) = parse_xrandr_mode_token(part) {
                    return mode;
                }
            }
        }
        // Also check "1920x1080" pattern in resolution lines
        if line.trim().starts_with(|c: char| c.is_ascii_digit()) {
            let fields: Vec<&str> = line.split_whitespace().collect();
            if fields.len() >= 2 && fields[0].contains('x') {
                if let Some(mode) = parse_xrandr_mode_token(fields[0]) {
                    return mode;
                }
            }
        }
    }
    String::new()
}

#[cfg(all(target_os = "linux", not(switch)))]
fn parse_xrandr_mode_token(part: &str) -> Option<String> {
    let core = part.split('+').next().unwrap_or(part);
    let (w, h) = core.split_once('x')?;
    if w.chars().all(|c| c.is_ascii_digit()) && h.chars().all(|c| c.is_ascii_digit()) {
        Some(format!("{w}x{h}"))
    } else {
        None
    }
}

#[cfg(all(target_os = "linux", not(switch)))]
fn parse_sysfs_hex(text: &str) -> Option<u32> {
    let trimmed = text.trim();
    let digits = trimmed
        .strip_prefix("0x")
        .or_else(|| trimmed.strip_prefix("0X"))
        .unwrap_or(trimmed);
    u32::from_str_radix(digits, 16).ok()
}

#[cfg(all(target_os = "linux", not(switch)))]
fn read_xrandr_refresh() -> Option<u32> {
    use std::process::Command;
    let output = Command::new("xrandr").args(["--current"]).output().ok()?;
    if !output.status.success() {
        return None;
    }
    let text = String::from_utf8_lossy(&output.stdout);
    let mut take_modes = false;
    let mut fallback = None;
    for line in text.lines() {
        if line.contains(" connected") {
            take_modes = line.contains(" connected primary");
            continue;
        }
        if line.contains(" disconnected") {
            take_modes = false;
            continue;
        }
        if !take_modes && fallback.is_some() {
            continue;
        }
        if !take_modes && !line.starts_with(|c: char| c.is_whitespace()) {
            continue;
        }
        let trimmed = line.trim_start();
        if !trimmed.starts_with(|c: char| c.is_ascii_digit()) {
            continue;
        }
        for field in trimmed.split_whitespace().skip(1) {
            if field.contains('*') {
                let hz = field.trim_end_matches('*').trim_end_matches('+');
                if let Ok(v) = hz.parse::<f32>() {
                    let rounded = v.round() as u32;
                    if take_modes {
                        return Some(rounded);
                    }
                    if fallback.is_none() {
                        fallback = Some(rounded);
                    }
                }
            }
        }
    }
    fallback
}

#[cfg(all(target_os = "linux", not(switch)))]
fn read_drm_sysfs_resolution() -> (String, u32, String) {
    use std::fs;
    if let Ok(entries) = fs::read_dir("/sys/class/drm") {
        for entry in entries.flatten() {
            let name = entry.file_name();
            let name_str = name.to_string_lossy();
            if !name_str.starts_with("card") || !name_str.contains('-') {
                continue;
            }
            let status_path = entry.path().join("status");
            if let Ok(status) = fs::read_to_string(status_path) {
                if !status.trim().eq_ignore_ascii_case("connected") {
                    continue;
                }
            }
            // Try to read the EDID to get modes
            let edid_path = entry.path().join("edid");
            if let Ok(edid) = fs::read(edid_path) {
                if let Some(res) = parse_edid_mode(&edid) {
                    return res;
                }
            }
            // Fallback to modes directory
            let modes_path = entry.path().join("modes");
            if let Ok(modes_text) = fs::read_to_string(modes_path) {
                if let Some(first_mode) = modes_text.lines().next() {
                    return (first_mode.to_string(), 60, "DRM".to_string());
                }
            }
        }
    }
    (String::new(), 60, String::new())
}

#[cfg(all(target_os = "linux", not(switch)))]
fn parse_edid_mode(edid: &[u8]) -> Option<(String, u32, String)> {
    // Simplified EDID parsing: look for detailed timing descriptors
    if edid.len() < 128 {
        return None;
    }
    // Preferred timing starts at offset 54 in basic EDID (first detailed timing)
    // Horizontal active: bytes 58-59 LE, Vertical active: bytes 60-61 LE
    if edid.len() > 75 {
        let h = edid[56] as u32 | (((edid[58] as u32) & 0xF0) << 4);
        let v = edid[59] as u32 | (((edid[61] as u32) & 0xF0) << 4);
        let pixclk_hz = u16::from_le_bytes([edid[54], edid[55]]) as u32 * 10_000;
        let h_blank = edid[57] as u32 | (((edid[58] as u32) & 0x0F) << 8);
        let v_blank = edid[60] as u32 | (((edid[61] as u32) & 0x0F) << 8);
        let denom = (h + h_blank).saturating_mul(v + v_blank);
        let hz = if pixclk_hz > 0 && denom > 0 {
            ((pixclk_hz as f32) / (denom as f32)).round() as u32
        } else {
            60
        };
        if h > 100 && v > 100 {
            return Some((format!("{h}x{v}"), hz.max(1), "EDID".to_string()));
        }
    }
    None
}

#[cfg(all(target_os = "linux", not(switch)))]
fn read_linux_gpu_name() -> String {
    use std::fs;
    // Try /sys/class/drm/card0/device/vendor and /sys/class/drm/card0-*/edid
    if let Ok(entries) = fs::read_dir("/sys/class/drm") {
        for entry in entries.flatten() {
            let file_name = entry.file_name();
            let name_str = file_name.to_str().unwrap_or_default();
            if !name_str.starts_with("card") || name_str.contains('-') {
                continue;
            }
            let vendor_path = entry.path().join("device/vendor");
            let device_path = entry.path().join("device/device");
            let vendor_id = fs::read_to_string(vendor_path)
                .ok()
                .and_then(|s| parse_sysfs_hex(&s));
            let device_id = fs::read_to_string(device_path)
                .ok()
                .and_then(|s| parse_sysfs_hex(&s));
            if let (Some(vid), Some(did)) = (vendor_id, device_id) {
                return gpu_name_from_pci_ids(vid, did);
            }
        }
    }
    "GPU Linux".to_string()
}

#[cfg(all(target_os = "linux", not(switch)))]
fn gpu_name_from_pci_ids(vendor_id: u32, device_id: u32) -> String {
    // Known GPU vendor IDs
    match vendor_id {
        0x10DE => {
            let _ = device_id;
            "NVIDIA GPU".to_string()
        }
        0x1002 => {
            // AMD
            let _ = device_id;
            "AMD GPU".to_string()
        }
        0x8086 => {
            // Intel
            let _ = device_id;
            "Intel GPU".to_string()
        }
        0x15AD => "VMware SVGA".to_string(),
        0x1AB8 => "Parallels GPU".to_string(),
        _ => format!("GPU (0x{vendor_id:04X}:0x{device_id:04X})"),
    }
}

/// Why Vulkan cannot be used, when it cannot.
#[cfg(not(switch))]
fn vulkan_library_missing() -> String {
    crate::i18n::t(if cfg!(target_os = "windows") {
        "hardware.vk_lib_win"
    } else if cfg!(target_os = "android") {
        "hardware.vk_lib_android"
    } else {
        "hardware.vk_lib_linux"
    })
}

/// The launcher draws with OpenGL there and the Vulkan driver is linked into the game.
#[cfg(switch)]
pub(crate) fn detect_vulkan_gpus() -> (bool, String, Vec<VulkanGpuInfo>) {
    (true, crate::i18n::tf("hardware.vk_ok", &[("n", "1")]), vec![crate::platform::switch::gpu()])
}

#[cfg(not(switch))]
pub(crate) fn detect_vulkan_gpus() -> (bool, String, Vec<VulkanGpuInfo>) {
    // SAFETY: the loader is the system Vulkan library and the instance is destroyed before
    // the entry (and its library handle) is dropped.
    unsafe {
        let entry = match ash::Entry::load() {
            Ok(entry) => entry,
            Err(_) => return (false, vulkan_library_missing(), Vec::new()),
        };
        let app_info = vk::ApplicationInfo::default()
            .application_name(c"Sonic4RecompLauncher")
            .application_version(1)
            .api_version(vk::API_VERSION_1_1);
        let create = vk::InstanceCreateInfo::default().application_info(&app_info);
        let instance = match entry.create_instance(&create, None) {
            Ok(instance) => instance,
            Err(code) => {
                return (
                    false,
                    crate::i18n::tf("hardware.vk_init_fail", &[("code", &code.as_raw().to_string())]),
                    Vec::new(),
                )
            }
        };
        let gpus: Vec<_> = instance
            .enumerate_physical_devices()
            .unwrap_or_default()
            .into_iter()
            .enumerate()
            .map(|(index, device)| describe_gpu(&instance, index, device))
            .collect();
        instance.destroy_instance(None);
        if gpus.is_empty() {
            (false, crate::i18n::t("hardware.vk_no_gpu"), gpus)
        } else {
            (
                true,
                crate::i18n::tf("hardware.vk_ok", &[("n", &gpus.len().to_string())]),
                gpus,
            )
        }
    }
}

#[cfg(not(switch))]
unsafe fn describe_gpu(
    instance: &ash::Instance,
    index: usize,
    device: vk::PhysicalDevice,
) -> VulkanGpuInfo {
    let props = instance.get_physical_device_properties(device);
    let features = instance.get_physical_device_features(device);
    let memory = instance.get_physical_device_memory_properties(device);
    let text = |raw: Result<&CStr, _>| {
        raw.map(|c: &CStr| c.to_string_lossy().trim().to_string())
            .unwrap_or_default()
    };
    let mut extensions: Vec<String> = instance
        .enumerate_device_extension_properties(device)
        .unwrap_or_default()
        .iter()
        .map(|e| text(e.extension_name_as_c_str()))
        .filter(|e| !e.is_empty())
        .collect();
    extensions.sort();

    // The driver's own name is optional: leave it empty when the device cannot report it.
    let (mut driver_name, mut driver_info) = (String::new(), String::new());
    if props.api_version >= vk::API_VERSION_1_1
        && (props.api_version >= vk::API_VERSION_1_2
            || extensions.iter().any(|e| e == "VK_KHR_driver_properties"))
    {
        let mut driver = vk::PhysicalDeviceDriverProperties::default();
        let mut query = vk::PhysicalDeviceProperties2::default().push_next(&mut driver);
        instance.get_physical_device_properties2(device, &mut query);
        driver_name = text(driver.driver_name_as_c_str());
        driver_info = text(driver.driver_info_as_c_str());
    }

    let limits = &props.limits;
    let sampler_anisotropy = features.sampler_anisotropy == vk::TRUE;
    let version = props.api_version;
    VulkanGpuInfo {
        index,
        name: text(props.device_name_as_c_str()),
        api_version: format!(
            "{}.{}.{}",
            vk::api_version_major(version),
            vk::api_version_minor(version),
            vk::api_version_patch(version)
        ),
        driver_version: format_driver_version(props.vendor_id, props.driver_version),
        driver_name,
        driver_info,
        device_type: crate::i18n::t(match props.device_type {
            vk::PhysicalDeviceType::INTEGRATED_GPU => "hardware.gpu_integrated",
            vk::PhysicalDeviceType::DISCRETE_GPU => "hardware.gpu_discrete",
            vk::PhysicalDeviceType::VIRTUAL_GPU => "hardware.gpu_virtual",
            vk::PhysicalDeviceType::CPU => "hardware.gpu_cpu",
            _ => "hardware.gpu_other",
        }),
        device_type_raw: props.device_type.as_raw() as u32,
        vendor_id: props.vendor_id,
        sampler_anisotropy,
        max_sampler_anisotropy: if sampler_anisotropy {
            limits.max_sampler_anisotropy.max(1.0)
        } else {
            1.0
        },
        msaa_sample_mask: (limits.framebuffer_color_sample_counts
            & limits.framebuffer_depth_sample_counts)
            .as_raw(),
        sample_rate_shading: features.sample_rate_shading == vk::TRUE,
        device_local_bytes: memory.memory_heaps[..memory.memory_heap_count as usize]
            .iter()
            .filter(|h| h.flags.contains(vk::MemoryHeapFlags::DEVICE_LOCAL))
            .map(|h| h.size)
            .sum(),
        max_image_2d: limits.max_image_dimension2_d,
        texture_bc: features.texture_compression_bc == vk::TRUE,
        texture_astc: features.texture_compression_astc_ldr == vk::TRUE,
        extensions,
    }
}

#[cfg(not(switch))]
fn format_driver_version(vendor_id: u32, raw: u32) -> String {
    if vendor_id == 0x10DE {
        // NVIDIA encoding
        let major = (raw >> 22) & 0x3FF;
        let minor = (raw >> 14) & 0xFF;
        let sec = (raw >> 6) & 0xFF;
        let tert = raw & 0x3F;
        format!("{}.{}.{}.{}", major, minor, sec, tert)
    } else {
        let major = (raw >> 22) & 0x3FF;
        let minor = (raw >> 12) & 0x3FF;
        let patch = raw & 0xFFF;
        format!("{}.{}.{}", major, minor, patch)
    }
}
