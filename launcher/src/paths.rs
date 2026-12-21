use std::fs;
use std::path::{Path, PathBuf};

/// Clean Windows filesystem layout for Sonic4Recomp.
/// Keeps user data and configuration separate from launcher binaries and independent
/// of the developer source tree.
#[derive(Debug, Clone)]
pub struct AppPaths {
    pub data_root: PathBuf,
}

impl AppPaths {
    pub fn default_data_root() -> PathBuf {
        if let Ok(hosted) = std::env::var("RECOMPLAUNCHER_DATA") {
            let trimmed = hosted.trim();
            if !trimmed.is_empty() {
                return PathBuf::from(trimmed);
            }
        }
        if let Some(local) = dirs::data_local_dir() {
            return local.join("Sonic4Recomp");
        }
        if let Ok(exe) = std::env::current_exe() {
            if let Some(parent) = exe.parent() {
                return parent.join("Sonic4RecompData");
            }
        }
        PathBuf::from("Sonic4Recomp")
    }

    pub fn new(data_root: PathBuf) -> Self {
        Self { data_root }
    }

    pub fn config_dir(&self) -> PathBuf {
        self.data_root.join("Config")
    }

    pub fn config_file(&self) -> PathBuf {
        self.config_dir().join("launcher_config.toml")
    }

    pub fn games_dir(&self) -> PathBuf {
        self.data_root.join("Games")
    }

    pub fn game_root(&self, title_id: &str) -> PathBuf {
        self.games_dir().join(sanitize_segment(title_id))
    }

    pub fn game_source_dir(&self, title_id: &str) -> PathBuf {
        self.game_root(title_id).join("Source")
    }

    pub fn game_license_dir(&self, title_id: &str) -> PathBuf {
        self.game_root(title_id).join("License")
    }

    pub fn game_prepared_dir(&self, title_id: &str) -> PathBuf {
        self.game_root(title_id).join("Prepared")
    }

    pub fn game_staging_dir(&self, title_id: &str) -> PathBuf {
        self.game_root(title_id).join("Prepared.staging")
    }

    pub fn game_cache_dir(&self, title_id: &str) -> PathBuf {
        self.game_root(title_id).join("Cache")
    }

    pub fn game_logs_dir(&self, title_id: &str) -> PathBuf {
        self.game_root(title_id).join("Logs")
    }

    pub fn launcher_logs_dir(&self) -> PathBuf {
        self.data_root.join("Launcher").join("Logs")
    }

    /// Download, staging and rollback files for the GitHub updater.
    /// Kept beside launcher logs, away from game saves and recordings.
    pub fn launcher_updates_dir(&self) -> PathBuf {
        self.data_root.join("Launcher").join("Updates")
    }

    pub fn shader_cache_dir(&self) -> PathBuf {
        if hosted_data_root() {
            self.data_root.join("cache").join("shaders")
        } else {
            self.data_root.join("ShaderCache")
        }
    }

    /// Cache of the downloaded RPCS3 `key_vault` sources. Not a user keys file.
    pub fn platform_cache_dir(&self) -> PathBuf {
        self.cache_root().join("rpcs3-keyvault")
    }

    /// Application-generated INI consumed by the runtime EDAT reader.
    pub fn platform_runtime_ini(&self) -> PathBuf {
        self.cache_root().join("platform_runtime.ini")
    }

    fn cache_root(&self) -> PathBuf {
        if hosted_data_root() {
            self.data_root.join("cache")
        } else {
            self.data_root.join("Cache")
        }
    }

    pub fn pipeline_cache_file(&self) -> PathBuf {
        self.shader_cache_dir().join("ps3recomp_pipeline.cache")
    }

    pub fn backups_dir(&self) -> PathBuf {
        self.data_root.join("Backups")
    }

    pub fn ensure_base_dirs(&self) -> std::io::Result<()> {
        for dir in [
            self.config_dir(),
            self.games_dir(),
            self.launcher_logs_dir(),
            self.shader_cache_dir(),
            self.backups_dir(),
            self.cache_root(),
        ] {
            fs::create_dir_all(dir)?;
        }
        Ok(())
    }

    pub fn ensure_game_dirs(&self, title_id: &str) -> std::io::Result<()> {
        for dir in [
            self.game_source_dir(title_id),
            self.game_license_dir(title_id),
            self.game_cache_dir(title_id),
            self.game_logs_dir(title_id),
        ] {
            fs::create_dir_all(dir)?;
        }
        Ok(())
    }
}

/// Locates the native game runtime.
/// 1. `Runtime/ps3-native-module.exe` next to `Sonic4RecompLauncher.exe` (release package)
/// 2. `SONIC4_RUNTIME_EXE` environment variable (development builds)
#[derive(Debug, Clone, Default)]
pub struct DiscoveredToolchain {
    pub promoted_runtime_exe: Option<PathBuf>,
    pub bundled_mode: bool,
}

impl DiscoveredToolchain {
    pub fn discover() -> Self {
        let exe_dir = std::env::current_exe()
            .ok()
            .and_then(|p| p.parent().map(|d| d.to_path_buf()));
        Self::discover_with_options(exe_dir.as_deref(), true)
    }

    pub fn discover_with_options(exe_dir: Option<&Path>, allow_env_override: bool) -> Self {
        let mut tc = Self::default();
        if let Some(dir) = exe_dir {
            #[cfg(target_os = "windows")]
            let runtime_candidates = ["ps3-native-module.exe"];
            #[cfg(target_os = "linux")]
            let runtime_candidates = ["ps3-native"];
            #[cfg(not(any(target_os = "windows", target_os = "linux")))]
            let runtime_candidates = ["ps3-native"];
            for rt_dir_name in ["Runtime", "runtime"] {
                for rt_name in runtime_candidates {
                    let bundled_rt = dir.join(rt_dir_name).join(rt_name);
                    if bundled_rt.is_file() {
                        tc.promoted_runtime_exe = Some(bundled_rt);
                        tc.bundled_mode = true;
                        return tc;
                    }
                }
            }
        }
        if allow_env_override {
            if let Some(p) = std::env::var_os("SONIC4_RUNTIME_EXE").map(PathBuf::from) {
                if p.is_file() {
                    tc.promoted_runtime_exe = Some(p);
                }
            }
        }
        tc
    }
}

fn hosted_data_root() -> bool {
    std::env::var("RECOMPLAUNCHER_DATA")
        .ok()
        .map(|value| !value.trim().is_empty())
        .unwrap_or(false)
}

/// Prevents path traversal when building subdirectories from user/metadata strings.
pub fn sanitize_segment(input: &str) -> String {
    let cleaned: String = input
        .chars()
        .filter(|c| c.is_ascii_alphanumeric() || *c == '_' || *c == '-')
        .collect();
    if cleaned.is_empty() {
        "unknown".to_string()
    } else {
        cleaned
    }
}

/// Checks that `candidate` stays inside `root` after lexical normalization.
#[allow(dead_code)]
pub fn is_safe_relative_path(rel: &str) -> bool {
    let p = Path::new(rel);
    if p.is_absolute() {
        return false;
    }
    for comp in p.components() {
        match comp {
            std::path::Component::ParentDir
            | std::path::Component::RootDir
            | std::path::Component::Prefix(_) => return false,
            _ => {}
        }
    }
    true
}
