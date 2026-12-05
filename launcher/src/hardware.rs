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
        level <= 1 || (self.sampler_anisotropy && (level as f32) <= self.max_sampler_anisotropy + 0.01)
    }

    pub fn capabilities_summary_pt(&self) -> String {
        let mut msaa = Vec::new();
        for s in [2u32, 4, 8] {
            if self.supports_msaa(s) {
                msaa.push(format!("{s}×"));
            }
        }
        let msaa_str = if msaa.is_empty() {
            "1× apenas".to_string()
        } else {
            msaa.join(", ")
        };
        let aniso_str = if self.sampler_anisotropy {
            format!("até {:.0}×", self.max_sampler_anisotropy)
        } else {
            "indisponível".to_string()
        };
        format!(
            "GPU ativa ({}) — Aniso: {} | MSAA: {} | Sample Shading: {}",
            self.name,
            aniso_str,
            msaa_str,
            if self.sample_rate_shading { "Sim" } else { "Não" }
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
        let (display_resolution, display_refresh_hz, primary_adapter) = detect_windows_display();
        let (vulkan_available, vulkan_status, vulkan_gpus) = detect_vulkan_gpus();
        let opengl_dll_present = unsafe { Library::new("opengl32.dll").is_ok() };

        Self {
            os_name: format!("Windows x86_64 ({})", std::env::consts::ARCH),
            display_resolution,
            display_refresh_hz,
            primary_adapter,
            vulkan_available,
            vulkan_status,
            vulkan_gpus,
            opengl_dll_present,
            opengl_backend_status:
                "OpenGL 3.3 Core disponível no runtime (seleção via PS3RECOMP_GRAPHICS_BACKEND)"
                    .to_string(),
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
            .find(|g| g.device_type.contains("Discreta"))
            .or_else(|| self.vulkan_gpus.first())
    }
}

fn detect_windows_display() -> (String, u32, String) {
    use windows_sys::Win32::Graphics::Gdi::{
        EnumDisplayDevicesW, EnumDisplaySettingsW, DEVMODEW, DISPLAY_DEVICEW,
        ENUM_CURRENT_SETTINGS,
    };

    unsafe {
        let mut dm: DEVMODEW = std::mem::zeroed();
        dm.dmSize = std::mem::size_of::<DEVMODEW>() as u16;
        let (res, hz) = if EnumDisplaySettingsW(std::ptr::null(), ENUM_CURRENT_SETTINGS, &mut dm) != 0
        {
            (
                format!("{}×{}", dm.dmPelsWidth, dm.dmPelsHeight),
                dm.dmDisplayFrequency,
            )
        } else {
            ("Desconhecida".to_string(), 60)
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
            "Adaptador de Vídeo Windows".to_string()
        };

        (res, hz, adapter)
    }
}

// Minimal Vulkan C ABI definitions to query physical devices safely from vulkan-1.dll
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
    unsafe {
        let lib = match Library::new("vulkan-1.dll") {
            Ok(l) => l,
            Err(_) => {
                return (
                    false,
                    "vulkan-1.dll não encontrada — instale ou atualize o driver de vídeo com suporte Vulkan."
                        .to_string(),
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
        type FnEnumPhysDevs = unsafe extern "system" fn(
            *mut c_void,
            *mut u32,
            *mut *mut c_void,
        ) -> i32;
        type FnGetProps =
            unsafe extern "system" fn(*mut c_void, *mut VkPhysicalDevicePropertiesRaw);
        type FnGetFeats =
            unsafe extern "system" fn(*mut c_void, *mut VkPhysicalDeviceFeaturesRaw);

        let create_inst = match lib.get::<FnCreateInstance>(b"vkCreateInstance\0") {
            Ok(f) => f,
            Err(_) => {
                return (
                    false,
                    "vulkan-1.dll carregada, mas símbolo vkCreateInstance ausente.".to_string(),
                    Vec::new(),
                )
            }
        };
        let destroy_inst = match lib.get::<FnDestroyInstance>(b"vkDestroyInstance\0") {
            Ok(f) => f,
            Err(_) => return (false, "Símbolo vkDestroyInstance ausente.".to_string(), Vec::new()),
        };
        let enum_devs = match lib.get::<FnEnumPhysDevs>(b"vkEnumeratePhysicalDevices\0") {
            Ok(f) => f,
            Err(_) => {
                return (
                    false,
                    "Símbolo vkEnumeratePhysicalDevices ausente.".to_string(),
                    Vec::new(),
                )
            }
        };
        let get_props = match lib.get::<FnGetProps>(b"vkGetPhysicalDeviceProperties\0") {
            Ok(f) => f,
            Err(_) => {
                return (
                    false,
                    "Símbolo vkGetPhysicalDeviceProperties ausente.".to_string(),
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
                format!("Falha ao inicializar Vulkan (VkResult {}).", res),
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
                        1 => "Integrada (iGPU)".to_string(),
                        2 => "Discreta (dGPU)".to_string(),
                        3 => "Virtual".to_string(),
                        4 => "CPU / Software".to_string(),
                        _ => "Outro".to_string(),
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
                "Vulkan carregado, mas nenhuma GPU compatível foi encontrada.".to_string(),
                gpus,
            )
        } else {
            (
                true,
                format!("Vulkan operacional ({} GPU(s) detectada(s))", gpus.len()),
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
