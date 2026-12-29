//! Detects how this launcher was installed so updates use the matching artifact.

use std::fs;
use std::path::{Path, PathBuf};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum InstallKind {
    WindowsPortable,
    WindowsInstalled,
    LinuxPortable,
    LinuxAppImage,
    LinuxDeb,
    LinuxRpm,
    AndroidApk,
    SwitchCard,
}

impl InstallKind {
    #[allow(dead_code)]
    pub fn as_str(self) -> &'static str {
        match self {
            Self::WindowsPortable => "windows-portable",
            Self::WindowsInstalled => "windows-installed",
            Self::LinuxPortable => "linux-portable",
            Self::LinuxAppImage => "linux-appimage",
            Self::LinuxDeb => "linux-deb",
            Self::LinuxRpm => "linux-rpm",
            Self::AndroidApk => "android-apk",
            Self::SwitchCard => "switch-card",
        }
    }

    pub fn platform_suffix(self) -> &'static str {
        match self {
            Self::WindowsPortable | Self::WindowsInstalled => "windows",
            Self::LinuxPortable | Self::LinuxAppImage | Self::LinuxDeb | Self::LinuxRpm => "linux",
            Self::AndroidApk => "android",
            Self::SwitchCard => "switch",
        }
    }

    #[allow(dead_code)]
    pub fn uses_package_manager(self) -> bool {
        matches!(self, Self::LinuxDeb | Self::LinuxRpm)
    }
}

pub fn detect() -> InstallKind {
    if crate::platform::IS_ANDROID {
        return InstallKind::AndroidApk;
    }
    if crate::platform::IS_SWITCH {
        return InstallKind::SwitchCard;
    }
    detect_from(
        std::env::var_os("SONIC4_INSTALL_KIND").as_deref().and_then(|v| v.to_str()),
        std::env::var_os("APPIMAGE").is_some() || std::env::var_os("SONIC4_APPIMAGE").is_some(),
        std::env::current_exe().ok().as_deref(),
    )
}

pub fn detect_from(kind_env: Option<&str>, appimage: bool, exe: Option<&Path>) -> InstallKind {
    if let Some(kind) = kind_env.and_then(parse_kind) {
        return kind;
    }
    if appimage {
        return InstallKind::LinuxAppImage;
    }
    if let Some(exe) = exe {
        if let Some(kind) = kind_from_marker(exe) {
            return kind;
        }
        let text = exe.to_string_lossy().replace('\\', "/").to_ascii_lowercase();
        #[cfg(target_os = "windows")]
        {
            if text.contains("/programs/sonic4recomp/") || text.contains("/sonic 4 recompiled/") {
                return InstallKind::WindowsInstalled;
            }
            return InstallKind::WindowsPortable;
        }
        #[cfg(not(target_os = "windows"))]
        {
            if text.starts_with("/opt/sonic4-recompiled/") {
                if Path::new("/var/lib/rpm").exists() && !Path::new("/var/lib/dpkg").exists() {
                    return InstallKind::LinuxRpm;
                }
                return InstallKind::LinuxDeb;
            }
            let _ = text;
            return InstallKind::LinuxPortable;
        }
    }
    #[cfg(target_os = "windows")]
    {
        InstallKind::WindowsPortable
    }
    #[cfg(not(target_os = "windows"))]
    {
        InstallKind::LinuxPortable
    }
}

fn parse_kind(value: &str) -> Option<InstallKind> {
    match value.trim() {
        "windows-portable" => Some(InstallKind::WindowsPortable),
        "windows-installed" => Some(InstallKind::WindowsInstalled),
        "linux-portable" => Some(InstallKind::LinuxPortable),
        "linux-appimage" => Some(InstallKind::LinuxAppImage),
        "linux-deb" | "linux-installed" => Some(InstallKind::LinuxDeb),
        "linux-rpm" => Some(InstallKind::LinuxRpm),
        _ => None,
    }
}

fn kind_from_marker(exe: &Path) -> Option<InstallKind> {
    let dir = exe.parent()?;
    let text = fs::read_to_string(dir.join("install-kind.json")).ok()?;
    let value: serde_json::Value = serde_json::from_str(&text).ok()?;
    parse_kind(value.get("kind")?.as_str()?)
}

pub fn appimage_path() -> Option<PathBuf> {
    std::env::var_os("APPIMAGE")
        .or_else(|| std::env::var_os("SONIC4_APPIMAGE"))
        .map(PathBuf::from)
        .filter(|p| p.is_file())
}

#[allow(dead_code)]
pub fn launcher_file_name() -> &'static str {
    #[cfg(target_os = "windows")]
    {
        "Sonic4RecompLauncher.exe"
    }
    #[cfg(not(target_os = "windows"))]
    {
        "Sonic4RecompLauncher"
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::Path;

    #[test]
    fn env_kind_wins() {
        assert_eq!(
            detect_from(Some("linux-deb"), false, Some(Path::new("/tmp/Sonic4RecompLauncher"))),
            InstallKind::LinuxDeb
        );
        assert_eq!(
            detect_from(Some("linux-appimage"), false, None),
            InstallKind::LinuxAppImage
        );
    }

    #[test]
    fn appimage_env_is_detected() {
        assert_eq!(
            detect_from(None, true, Some(Path::new("/tmp/.mount_sonic/usr/bin/Sonic4RecompLauncher"))),
            InstallKind::LinuxAppImage
        );
    }
}
