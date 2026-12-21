use libloading::Library;
use serde::Serialize;
use std::ffi::{c_char, c_void, CStr};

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
}

impl VulkanGpuInfo {
    pub fn supports_msaa(&self, samples: u32) -> bool {
        samples <= 1 || (self.msaa_sample_mask & samples) != 0
    }

    pub fn supports_aniso(&self, level: u32) -> bool {
        level <= 1
            || (self.sampler_anisotropy && (level as f32) <= self.max_sampler_anisotropy + 0.01)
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
        #[cfg(not(target_os = "windows"))]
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
            opengl_backend_status: crate::i18n::t("hardware.gl_ok"),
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
#[cfg(target_os = "linux")]
fn os_name_core() -> String {
    "Linux".to_string()
}
#[cfg(not(any(target_os = "windows", target_os = "linux")))]
fn os_name_core() -> String {
    format!("{}", std::env::consts::OS)
}

fn detect_display() -> (String, u32, String) {
    #[cfg(target_os = "windows")]
    return detect_windows_display();
    #[cfg(not(target_os = "windows"))]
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

#[cfg(target_os = "linux")]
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

#[cfg(target_os = "linux")]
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

#[cfg(target_os = "linux")]
fn parse_xrandr_mode_token(part: &str) -> Option<String> {
    let core = part.split('+').next().unwrap_or(part);
    let (w, h) = core.split_once('x')?;
    if w.chars().all(|c| c.is_ascii_digit()) && h.chars().all(|c| c.is_ascii_digit()) {
        Some(format!("{w}x{h}"))
    } else {
        None
    }
}

#[cfg(target_os = "linux")]
fn parse_sysfs_hex(text: &str) -> Option<u32> {
    let trimmed = text.trim();
    let digits = trimmed
        .strip_prefix("0x")
        .or_else(|| trimmed.strip_prefix("0X"))
        .unwrap_or(trimmed);
    u32::from_str_radix(digits, 16).ok()
}

#[cfg(target_os = "linux")]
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

#[cfg(target_os = "linux")]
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

#[cfg(target_os = "linux")]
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

#[cfg(target_os = "linux")]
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

#[cfg(target_os = "linux")]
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

#[cfg(target_os = "linux")]
fn detect_linux_vulkan_gpus() -> (bool, String, Vec<VulkanGpuInfo>) {
    unsafe {
        let lib = match Library::new("libvulkan.so.1") {
            Ok(l) => l,
            Err(_) => {
                return (
                false,
                crate::i18n::t("hardware.vk_lib_linux"),
                Vec::new(),
            );
            }
        };

        type FnCreateInstance = unsafe extern "system" fn(
            *const VkInstanceCreateInfo,
            *const c_void,
            *mut *mut c_void,
        ) -> i32;
        type FnDestroyInstance = unsafe extern "system" fn(*mut c_void, *const c_void);
        type FnEnumPhysDevs =
            unsafe extern "system" fn(*mut c_void, *mut u32, *mut *mut c_void) -> i32;
        type FnGetProps =
            unsafe extern "system" fn(*mut c_void, *mut VkPhysicalDevicePropertiesRaw);
        type FnGetFeats = unsafe extern "system" fn(*mut c_void, *mut VkPhysicalDeviceFeaturesRaw);

        let create_inst = match lib.get::<FnCreateInstance>(b"vkCreateInstance\0") {
            Ok(f) => f,
            Err(_) => {
                return (
                    false,
                    crate::i18n::tf("hardware.vk_symbol", &[("name", "vkCreateInstance")]),
                    Vec::new(),
                )
            }
        };
        let destroy_inst = match lib.get::<FnDestroyInstance>(b"vkDestroyInstance\0") {
            Ok(f) => f,
            Err(_) => {
                return (
                    false,
                    crate::i18n::tf("hardware.vk_symbol", &[("name", "vkDestroyInstance")]),
                    Vec::new(),
                )
            }
        };
        let enum_devs = match lib.get::<FnEnumPhysDevs>(b"vkEnumeratePhysicalDevices\0") {
            Ok(f) => f,
            Err(_) => {
                return (
                    false,
                    crate::i18n::tf(
                        "hardware.vk_symbol",
                        &[("name", "vkEnumeratePhysicalDevices")],
                    ),
                    Vec::new(),
                )
            }
        };
        let get_props = match lib.get::<FnGetProps>(b"vkGetPhysicalDeviceProperties\0") {
            Ok(f) => f,
            Err(_) => {
                return (
                    false,
                    crate::i18n::tf(
                        "hardware.vk_symbol",
                        &[("name", "vkGetPhysicalDeviceProperties")],
                    ),
                    Vec::new(),
                )
            }
        };
        let get_feats = lib.get::<FnGetFeats>(b"vkGetPhysicalDeviceFeatures\0").ok();

        let app_name = b"Sonic4RecompLauncher\0";
        let app_info = VkApplicationInfo {
            s_type: 0,
            p_next: std::ptr::null(),
            p_application_name: app_name.as_ptr() as *const c_char,
            application_version: 1,
            p_engine_name: app_name.as_ptr() as *const c_char,
            engine_version: 1,
            api_version: (1 << 22) | (1 << 12),
        };

        let create_info = VkInstanceCreateInfo {
            s_type: 1,
            p_next: std::ptr::null(),
            flags: 0,
            p_application_info: &app_info,
            enabled_layer_count: 0,
            pp_enabled_layer_names: std::ptr::null(),
            enabled_extension_count: 0,
            pp_enabled_extension_names: std::ptr::null(),
        };

        let mut instance: *mut c_void = std::ptr::null_mut();
        let res = create_inst(&create_info, std::ptr::null(), &mut instance);
        if res != 0 || instance.is_null() {
            return (
                false,
                crate::i18n::tf("hardware.vk_init_fail", &[("code", &res.to_string())]),
                Vec::new(),
            );
        }

        let mut count: u32 = 0;
        let mut gpus = Vec::new();
        if enum_devs(instance, &mut count, std::ptr::null_mut()) == 0 && count > 0 {
            let mut handles = vec![std::ptr::null_mut(); count as usize];
            if enum_devs(instance, &mut count, handles.as_mut_ptr()) == 0 {
                for (idx, dev) in handles.into_iter().enumerate() {
                    let mut props = VkPhysicalDevicePropertiesRaw { raw: [0u8; 1024] };
                    get_props(dev, &mut props);
                    let api_raw = read_u32_le(&props.raw, 0);
                    let drv_raw = read_u32_le(&props.raw, 4);
                    let vendor_id = read_u32_le(&props.raw, 8);
                    let dev_type_raw = read_u32_le(&props.raw, 16);
                    let name = CStr::from_ptr(props.raw.as_ptr().add(20) as *const c_char)
                        .to_string_lossy()
                        .to_string();
                    let major = (api_raw >> 22) & 0x7F;
                    let minor = (api_raw >> 12) & 0x3FF;
                    let patch = api_raw & 0xFFF;
                    let api_version = format!("{}.{}.{}", major, minor, patch);
                    let driver_version = format_driver_version(vendor_id, drv_raw);
                    let device_type = match dev_type_raw {
                        1 => crate::i18n::t("hardware.gpu_integrated"),
                        2 => crate::i18n::t("hardware.gpu_discrete"),
                        3 => crate::i18n::t("hardware.gpu_virtual"),
                        4 => crate::i18n::t("hardware.gpu_cpu"),
                        _ => crate::i18n::t("hardware.gpu_other"),
                    };
                    let max_aniso = read_f32_le(&props.raw, 568).max(1.0);
                    let color_samples = read_u32_le(&props.raw, 672);
                    let depth_samples = read_u32_le(&props.raw, 676);
                    let msaa_sample_mask = color_samples & depth_samples;

                    let mut sampler_anisotropy = false;
                    let mut sample_rate_shading = false;
                    if let Some(ref gf) = get_feats {
                        let mut feats = VkPhysicalDeviceFeaturesRaw { raw: [0u32; 64] };
                        gf(dev, &mut feats);
                        sample_rate_shading = feats.raw[6] != 0;
                        sampler_anisotropy = feats.raw[19] != 0;
                    }

                    gpus.push(VulkanGpuInfo {
                        index: idx,
                        name,
                        api_version,
                        driver_version,
                        device_type,
                        device_type_raw: dev_type_raw,
                        vendor_id,
                        sampler_anisotropy,
                        max_sampler_anisotropy: if sampler_anisotropy { max_aniso } else { 1.0 },
                        msaa_sample_mask,
                        sample_rate_shading,
                    });
                }
            }
        }

        destroy_inst(instance, std::ptr::null());

        if gpus.is_empty() {
            (
                false,
                crate::i18n::t("hardware.vk_no_gpu"),
                gpus,
            )
        } else {
            (
                true,
                crate::i18n::tf("hardware.vk_ok", &[("n", &gpus.len().to_string())]),
                gpus,
            )
        }
    }
}

// Minimal Vulkan C ABI definitions to query physical devices safely
#[repr(C)]
struct VkApplicationInfo {
    s_type: u32,
    p_next: *const c_void,
    p_application_name: *const c_char,
    application_version: u32,
    p_engine_name: *const c_char,
    engine_version: u32,
    api_version: u32,
}

#[repr(C)]
struct VkInstanceCreateInfo {
    s_type: u32,
    p_next: *const c_void,
    flags: u32,
    p_application_info: *const VkApplicationInfo,
    enabled_layer_count: u32,
    pp_enabled_layer_names: *const *const c_char,
    enabled_extension_count: u32,
    pp_enabled_extension_names: *const *const c_char,
}

#[repr(C)]
struct VkPhysicalDevicePropertiesRaw {
    raw: [u8; 1024], // sizeof(VkPhysicalDeviceProperties) == 824 on Windows x86_64
}

#[repr(C)]
struct VkPhysicalDeviceFeaturesRaw {
    raw: [u32; 64], // sizeof(VkPhysicalDeviceFeatures) == 220 (55 VkBool32)
}

fn read_u32_le(buf: &[u8], off: usize) -> u32 {
    u32::from_le_bytes([buf[off], buf[off + 1], buf[off + 2], buf[off + 3]])
}

fn read_f32_le(buf: &[u8], off: usize) -> f32 {
    f32::from_le_bytes([buf[off], buf[off + 1], buf[off + 2], buf[off + 3]])
}

fn detect_vulkan_gpus() -> (bool, String, Vec<VulkanGpuInfo>) {
    #[cfg(target_os = "windows")]
    return detect_windows_vulkan_gpus();
    #[cfg(not(target_os = "windows"))]
    return detect_linux_vulkan_gpus();
}

#[cfg(target_os = "windows")]
fn detect_windows_vulkan_gpus() -> (bool, String, Vec<VulkanGpuInfo>) {
    unsafe {
        let lib = match Library::new("vulkan-1.dll") {
            Ok(l) => l,
            Err(_) => {
                return (
                    false,
                    crate::i18n::t("hardware.vk_lib_win"),
                    Vec::new(),
                );
            }
        };

        type FnCreateInstance = unsafe extern "system" fn(
            *const VkInstanceCreateInfo,
            *const c_void,
            *mut *mut c_void,
        ) -> i32;
        type FnDestroyInstance = unsafe extern "system" fn(*mut c_void, *const c_void);
        type FnEnumPhysDevs =
            unsafe extern "system" fn(*mut c_void, *mut u32, *mut *mut c_void) -> i32;
        type FnGetProps =
            unsafe extern "system" fn(*mut c_void, *mut VkPhysicalDevicePropertiesRaw);
        type FnGetFeats = unsafe extern "system" fn(*mut c_void, *mut VkPhysicalDeviceFeaturesRaw);

        let create_inst = match lib.get::<FnCreateInstance>(b"vkCreateInstance\0") {
            Ok(f) => f,
            Err(_) => {
                return (
                    false,
                    crate::i18n::tf("hardware.vk_symbol", &[("name", "vkCreateInstance")]),
                    Vec::new(),
                )
            }
        };
        let destroy_inst = match lib.get::<FnDestroyInstance>(b"vkDestroyInstance\0") {
            Ok(f) => f,
            Err(_) => {
                return (
                    false,
                    crate::i18n::tf("hardware.vk_symbol", &[("name", "vkDestroyInstance")]),
                    Vec::new(),
                )
            }
        };
        let enum_devs = match lib.get::<FnEnumPhysDevs>(b"vkEnumeratePhysicalDevices\0") {
            Ok(f) => f,
            Err(_) => {
                return (
                    false,
                    crate::i18n::tf(
                        "hardware.vk_symbol",
                        &[("name", "vkEnumeratePhysicalDevices")],
                    ),
                    Vec::new(),
                )
            }
        };
        let get_props = match lib.get::<FnGetProps>(b"vkGetPhysicalDeviceProperties\0") {
            Ok(f) => f,
            Err(_) => {
                return (
                    false,
                    crate::i18n::tf(
                        "hardware.vk_symbol",
                        &[("name", "vkGetPhysicalDeviceProperties")],
                    ),
                    Vec::new(),
                )
            }
        };
        let get_feats = lib.get::<FnGetFeats>(b"vkGetPhysicalDeviceFeatures\0").ok();

        let app_name = b"Sonic4RecompLauncher\0";
        let app_info = VkApplicationInfo {
            s_type: 0, // VK_STRUCTURE_TYPE_APPLICATION_INFO
            p_next: std::ptr::null(),
            p_application_name: app_name.as_ptr() as *const c_char,
            application_version: 1,
            p_engine_name: app_name.as_ptr() as *const c_char,
            engine_version: 1,
            api_version: (1 << 22) | (1 << 12), // Vulkan 1.1
        };

        let create_info = VkInstanceCreateInfo {
            s_type: 1, // VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO
            p_next: std::ptr::null(),
            flags: 0,
            p_application_info: &app_info,
            enabled_layer_count: 0,
            pp_enabled_layer_names: std::ptr::null(),
            enabled_extension_count: 0,
            pp_enabled_extension_names: std::ptr::null(),
        };

        let mut instance: *mut c_void = std::ptr::null_mut();
        let res = create_inst(&create_info, std::ptr::null(), &mut instance);
        if res != 0 || instance.is_null() {
            return (
                false,
                crate::i18n::tf("hardware.vk_init_fail", &[("code", &res.to_string())]),
                Vec::new(),
            );
        }

        let mut count: u32 = 0;
        let mut gpus = Vec::new();
        if enum_devs(instance, &mut count, std::ptr::null_mut()) == 0 && count > 0 {
            let mut handles = vec![std::ptr::null_mut(); count as usize];
            if enum_devs(instance, &mut count, handles.as_mut_ptr()) == 0 {
                for (idx, dev) in handles.into_iter().enumerate() {
                    let mut props = VkPhysicalDevicePropertiesRaw { raw: [0u8; 1024] };
                    get_props(dev, &mut props);
                    let api_raw = read_u32_le(&props.raw, 0);
                    let drv_raw = read_u32_le(&props.raw, 4);
                    let vendor_id = read_u32_le(&props.raw, 8);
                    let dev_type_raw = read_u32_le(&props.raw, 16);
                    let name = CStr::from_ptr(props.raw.as_ptr().add(20) as *const c_char)
                        .to_string_lossy()
                        .to_string();
                    let major = (api_raw >> 22) & 0x7F;
                    let minor = (api_raw >> 12) & 0x3FF;
                    let patch = api_raw & 0xFFF;
                    let api_version = format!("{}.{}.{}", major, minor, patch);
                    let driver_version = format_driver_version(vendor_id, drv_raw);
                    let device_type = match dev_type_raw {
                        1 => crate::i18n::t("hardware.gpu_integrated"),
                        2 => crate::i18n::t("hardware.gpu_discrete"),
                        3 => crate::i18n::t("hardware.gpu_virtual"),
                        4 => crate::i18n::t("hardware.gpu_cpu"),
                        _ => crate::i18n::t("hardware.gpu_other"),
                    };
                    // Verified Vulkan 1.0 x86_64 offsets:
                    // limits.maxSamplerAnisotropy = 568, framebufferColorSampleCounts = 672,
                    // framebufferDepthSampleCounts = 676
                    let max_aniso = read_f32_le(&props.raw, 568).max(1.0);
                    let color_samples = read_u32_le(&props.raw, 672);
                    let depth_samples = read_u32_le(&props.raw, 676);
                    let msaa_sample_mask = color_samples & depth_samples;

                    let mut sampler_anisotropy = false;
                    let mut sample_rate_shading = false;
                    if let Some(ref gf) = get_feats {
                        let mut feats = VkPhysicalDeviceFeaturesRaw { raw: [0u32; 64] };
                        gf(dev, &mut feats);
                        // sampleRateShading = byte offset 24 (index 6), samplerAnisotropy = byte offset 76 (index 19)
                        sample_rate_shading = feats.raw[6] != 0;
                        sampler_anisotropy = feats.raw[19] != 0;
                    }

                    gpus.push(VulkanGpuInfo {
                        index: idx,
                        name,
                        api_version,
                        driver_version,
                        device_type,
                        device_type_raw: dev_type_raw,
                        vendor_id,
                        sampler_anisotropy,
                        max_sampler_anisotropy: if sampler_anisotropy { max_aniso } else { 1.0 },
                        msaa_sample_mask,
                        sample_rate_shading,
                    });
                }
            }
        }

        destroy_inst(instance, std::ptr::null());

        if gpus.is_empty() {
            (
                false,
                crate::i18n::t("hardware.vk_no_gpu"),
                gpus,
            )
        } else {
            (
                true,
                crate::i18n::tf("hardware.vk_ok", &[("n", &gpus.len().to_string())]),
                gpus,
            )
        }
    }
}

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
