//! What this machine is, as its system and drivers tell it. Nothing is looked up by name:
//! a value the system does not give stays empty and is shown as unknown.

use crate::hardware::HardwareReport;
use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Default, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct Device {
    pub model: String,
    pub soc: String,
    pub cpu: String,
    pub arch: String,
    pub cores: usize,
    pub threads: usize,
    /// Highest clock of each group of cores: (cores, MHz).
    pub clocks: Vec<(usize, u32)>,
    pub ram_mb: u64,
    pub gpu: String,
    pub driver: String,
    pub vulkan: String,
    /// Memory the GPU calls its own. Phones share the RAM.
    pub gpu_memory_mb: u64,
    pub gpus: usize,
    pub screen: String,
    pub refresh_hz: u32,
}

impl Device {
    pub fn detect(hardware: &HardwareReport, chosen_gpu: &str) -> Self {
        let mut d = system();
        d.arch = std::env::consts::ARCH.to_string();
        if d.threads == 0 {
            d.threads = std::thread::available_parallelism().map_or(0, |n| n.get());
        }
        if d.cores == 0 {
            d.cores = d.threads;
        }
        d.screen = hardware.display_resolution.clone();
        d.refresh_hz = hardware.display_refresh_hz;
        d.gpus = hardware.vulkan_gpus.len();
        if let Some(gpu) = hardware.active_vulkan_gpu(chosen_gpu) {
            d.gpu = gpu.name.clone();
            d.vulkan = gpu.api_version.clone();
            d.gpu_memory_mb = gpu.device_local_bytes >> 20;
            let known = [&gpu.driver_name, &gpu.driver_version, &gpu.driver_info];
            d.driver = known.into_iter().filter(|s| !s.is_empty()).cloned().collect::<Vec<_>>().join(" · ");
        }
        d
    }

    /// The parts that make it another machine. Memory in use, the monitor and the driver change
    /// on the same one.
    pub fn key(&self) -> String {
        let text = format!("{}|{}|{}|{}|{}|{}", self.model, self.soc, self.cpu, self.threads, self.gpu, self.ram_mb >> 10);
        let hash = text.bytes().fold(0xcbf2_9ce4_8422_2325_u64, |h, b| (h ^ b as u64).wrapping_mul(0x100_0000_01b3));
        format!("{hash:016x}")
    }

    pub fn title(&self) -> String {
        let name = [&self.model, &self.soc, &self.cpu];
        let mut out: Vec<&str> = Vec::new();
        for part in name.into_iter().map(|s| s.trim()).filter(|s| !s.is_empty()) {
            if !out.contains(&part) {
                out.push(part);
            }
        }
        out.join(" · ")
    }

    pub fn details(&self) -> String {
        let clocks: Vec<_> = self.clocks.iter().map(|(n, mhz)| format!("{n} × {:.2} GHz", *mhz as f32 / 1000.0)).collect();
        let mut out = vec![format!("{}C / {}T", self.cores, self.threads)];
        out.extend((!clocks.is_empty()).then(|| clocks.join(" + ")));
        out.extend((self.ram_mb > 0).then(|| format!("{:.1} GB RAM", self.ram_mb as f32 / 1024.0)));
        out.join(" · ")
    }

    /// Lines on the short side of the screen.
    pub fn screen_lines(&self) -> Option<u32> {
        let sides: Vec<u32> = self.screen.split(|c: char| !c.is_ascii_digit()).filter_map(|n| n.parse().ok()).collect();
        (sides.len() >= 2).then(|| sides[0].min(sides[1]))
    }
}

/// Free memory right now, in MB.
pub fn available_ram_mb() -> Option<u64> {
    #[cfg(unix)]
    {
        meminfo("MemAvailable:")
    }
    #[cfg(windows)]
    {
        windows_memory().map(|(_, free)| free)
    }
}

#[cfg(unix)]
fn meminfo(key: &str) -> Option<u64> {
    let text = std::fs::read_to_string("/proc/meminfo").ok()?;
    let line = text.lines().find_map(|l| l.strip_prefix(key))?;
    line.split_whitespace().next()?.parse::<u64>().ok().map(|kb| kb / 1024)
}

/// "model name" of a PC, "Hardware" of some phones; two hardware threads of one core share
/// their `core id`.
#[cfg(any(unix, test))]
fn parse_cpuinfo(text: &str) -> (String, usize, usize) {
    let value = |line: &str, key: &str| {
        line.split_once(':').filter(|(k, _)| k.trim() == key).map(|(_, v)| v.trim().to_string())
    };
    let name = ["model name", "Hardware"].iter().find_map(|key| text.lines().find_map(|l| value(l, key))).unwrap_or_default();
    let threads = text.lines().filter(|l| value(l, "processor").is_some()).count();
    let mut package = String::new();
    let mut cores = std::collections::BTreeSet::new();
    for line in text.lines() {
        if let Some(p) = value(line, "physical id") {
            package = p;
        } else if let Some(c) = value(line, "core id") {
            cores.insert((package.clone(), c));
        }
    }
    (name, if cores.is_empty() { threads } else { cores.len() }, threads)
}

#[cfg(unix)]
fn clocks() -> Vec<(usize, u32)> {
    let mut groups = std::collections::BTreeMap::<u32, usize>::new();
    for n in 0..256 {
        let file = format!("/sys/devices/system/cpu/cpu{n}/cpufreq/cpuinfo_max_freq");
        if let Some(khz) = std::fs::read_to_string(file).ok().and_then(|t| t.trim().parse::<u32>().ok()) {
            // Boost differs by a few MHz between the cores of a PC.
            *groups.entry(khz / 100_000 * 100).or_default() += 1;
        }
    }
    groups.into_iter().rev().map(|(mhz, n)| (n, mhz)).collect()
}

#[cfg(unix)]
fn system() -> Device {
    let (cpu, cores, threads) = parse_cpuinfo(&std::fs::read_to_string("/proc/cpuinfo").unwrap_or_default());
    let mut d = Device { cpu, cores, threads, clocks: clocks(), ram_mb: meminfo("MemTotal:").unwrap_or(0), ..Device::default() };
    #[cfg(target_os = "android")]
    {
        let property = crate::platform::android::system_property;
        d.model = format!("{} {}", property("ro.product.manufacturer"), property("ro.product.model")).trim().to_string();
        d.soc = format!("{} {}", property("ro.soc.manufacturer"), property("ro.soc.model")).trim().to_string();
        if d.soc.is_empty() {
            d.soc = property("ro.board.platform");      // before Android 12
        }
    }
    #[cfg(not(target_os = "android"))]
    {
        let dmi = |name: &str| std::fs::read_to_string(format!("/sys/class/dmi/id/{name}")).unwrap_or_default().trim().to_string();
        d.model = format!("{} {}", dmi("sys_vendor"), dmi("product_name")).trim().to_string();
    }
    d
}

#[cfg(windows)]
fn windows_memory() -> Option<(u64, u64)> {
    use windows_sys::Win32::System::SystemInformation::{GlobalMemoryStatusEx, MEMORYSTATUSEX};
    // SAFETY: the structure is ours and its size is set as the call requires.
    unsafe {
        let mut m: MEMORYSTATUSEX = std::mem::zeroed();
        m.dwLength = std::mem::size_of::<MEMORYSTATUSEX>() as u32;
        (GlobalMemoryStatusEx(&mut m) != 0).then_some((m.ullTotalPhys >> 20, m.ullAvailPhys >> 20))
    }
}

#[cfg(windows)]
fn system() -> Device {
    use windows_sys::Win32::System::Registry::{RegGetValueW, HKEY_LOCAL_MACHINE, RRF_RT_REG_DWORD, RRF_RT_REG_SZ};
    use windows_sys::Win32::System::SystemInformation::{
        GetLogicalProcessorInformation, RelationProcessorCore, SYSTEM_LOGICAL_PROCESSOR_INFORMATION,
    };
    let wide = |s: &str| s.encode_utf16().chain([0]).collect::<Vec<u16>>();
    let read = |key: &str, name: &str, kind: u32, out: &mut [u16]| {
        let mut size = (out.len() * 2) as u32;
        // SAFETY: `size` is the size of `out` in bytes and both names end in zero.
        unsafe {
            RegGetValueW(
                HKEY_LOCAL_MACHINE, wide(key).as_ptr(), wide(name).as_ptr(), kind,
                std::ptr::null_mut(), out.as_mut_ptr().cast(), &mut size,
            ) == 0
        }
    };
    let text = |key: &str, name: &str| {
        let mut b = [0u16; 256];
        if !read(key, name, RRF_RT_REG_SZ, &mut b) {
            return String::new();
        }
        String::from_utf16_lossy(&b[..b.iter().position(|c| *c == 0).unwrap_or(b.len())]).trim().to_string()
    };
    const CPU: &str = "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";
    const BIOS: &str = "HARDWARE\\DESCRIPTION\\System\\BIOS";
    let threads = std::thread::available_parallelism().map_or(0, |n| n.get());
    let mut mhz = [0u16; 2];
    let clocks = if read(CPU, "~MHz", RRF_RT_REG_DWORD, &mut mhz) {
        vec![(threads, mhz[0] as u32 | (mhz[1] as u32) << 16)]
    } else {
        Vec::new()
    };
    let mut bytes = 0u32;
    // SAFETY: the first call asks for the size, the second fills a buffer of at least that size.
    let cores = unsafe {
        GetLogicalProcessorInformation(std::ptr::null_mut(), &mut bytes);
        let one = std::mem::size_of::<SYSTEM_LOGICAL_PROCESSOR_INFORMATION>();
        let mut list = vec![std::mem::zeroed::<SYSTEM_LOGICAL_PROCESSOR_INFORMATION>(); bytes as usize / one + 1];
        if GetLogicalProcessorInformation(list.as_mut_ptr(), &mut bytes) != 0 {
            list[..bytes as usize / one].iter().filter(|p| p.Relationship == RelationProcessorCore).count()
        } else {
            0
        }
    };
    Device {
        model: format!("{} {}", text(BIOS, "SystemManufacturer"), text(BIOS, "SystemProductName")).trim().to_string(),
        cpu: text(CPU, "ProcessorNameString"),
        cores,
        threads,
        clocks,
        ram_mb: windows_memory().map_or(0, |(all, _)| all),
        ..Device::default()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn cores_and_threads_are_told_apart() {
        let pc = "processor\t: 0\nmodel name\t: Some CPU\nphysical id\t: 0\ncore id\t: 0\n\n\
                  processor\t: 1\nmodel name\t: Some CPU\nphysical id\t: 0\ncore id\t: 0\n\n\
                  processor\t: 2\nmodel name\t: Some CPU\nphysical id\t: 0\ncore id\t: 1\n";
        assert_eq!(parse_cpuinfo(pc), ("Some CPU".into(), 2, 3));
        let phone = "processor\t: 0\nCPU part\t: 0xd03\nprocessor\t: 1\n\nHardware\t: Some SoC\n";
        assert_eq!(parse_cpuinfo(phone), ("Some SoC".into(), 2, 2));
        assert_eq!(parse_cpuinfo(""), (String::new(), 0, 0));
    }

    #[test]
    fn a_new_driver_is_the_same_machine_and_another_gpu_is_not() {
        let a = Device { gpu: "A".into(), driver: "1".into(), ..Device::default() };
        assert_eq!(a.key(), Device { driver: "2".into(), screen: "1x1".into(), ..a.clone() }.key());
        assert_ne!(a.key(), Device { gpu: "B".into(), ..a.clone() }.key());
    }

    #[test]
    fn the_short_side_of_the_screen_counts() {
        let lines = |s: &str| Device { screen: s.into(), ..Device::default() }.screen_lines();
        assert_eq!(lines("1080×2400"), Some(1080));
        assert_eq!(lines("2560x1440"), Some(1440));
        assert_eq!(lines("?"), None);
    }
}
