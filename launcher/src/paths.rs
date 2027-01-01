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
        #[cfg(any(target_os = "android", switch))]
        return crate::platform::host::files_dir();
        #[cfg(not(any(target_os = "android", switch)))]
        Self::desktop_data_root()
    }

    #[cfg(not(any(target_os = "android", switch)))]
    fn desktop_data_root() -> PathBuf {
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

    /// Performance overlay settings, read by the runtime while the game runs. The Android
    /// runtime looks in the files folder itself.
    pub fn perf_overlay_file(&self) -> PathBuf {
        if crate::platform::HANDHELD {
            return self.data_root.join("perf_overlay.conf");
        }
        self.config_dir().join("perf_overlay.conf")
    }

    /// Icons of the buttons, read by the runtime while the game runs, from the same places.
    pub fn glyphs_file(&self) -> PathBuf {
        self.perf_overlay_file().with_file_name("glyphs.conf")
    }

    /// The options a running game takes; on Android the file it started from.
    pub fn live_graphics_file(&self) -> PathBuf {
        if crate::platform::HANDHELD {
            return self.data_root.join("bench.env");
        }
        self.config_dir().join("graphics_live.conf")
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
        if crate::platform::HANDHELD {
            // See platform::prepared: the native runtime reads the files folder itself.
            return self.data_root.clone();
        }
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
        if crate::platform::HANDHELD {
            return self.data_root.join("platform_runtime.ini");
        }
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
        if crate::platform::HANDHELD {
            return self.data_root.join(if crate::platform::IS_SWITCH { "pipeline.cache" } else { "ps3recomp_pipeline.cache" });
        }
        self.shader_cache_dir().join("ps3recomp_pipeline.cache")
    }

    /// Shaders the runtime prepares before the game starts (rsx_prep.h).
    pub fn prepared_shaders_dir(&self) -> PathBuf {
        self.shader_cache_dir().join("prepared")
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
/// The runtime of another edition is beside the European one, with the title ID in its name:
/// `Runtime/ps3-native-NPUB30127`, `Runtime/ps3-native-module-NPUB30127.exe`
/// or `SONIC4_RUNTIME_EXE_NPUB30127`.
///
/// 1. `Runtime/ps3-native-module.exe` next to `Sonic4RecompLauncher.exe` (release package)
/// 2. `SONIC4_RUNTIME_EXE` environment variable (development builds)
#[derive(Debug, Clone, Default)]
pub struct DiscoveredToolchain {
    pub promoted_runtime_exe: Option<PathBuf>,
    /// The other editions (docs/REGIONS.md), each compiled from its own program.
    pub editions: Vec<(&'static str, PathBuf)>,
    pub bundled_mode: bool,
}

fn other_editions() -> impl Iterator<Item = &'static str> {
    let default = crate::catalog::default_title().title_id;
    crate::catalog::SUPPORTED_TITLES.iter().map(|s| s.title_id).filter(move |t| *t != default)
}

impl DiscoveredToolchain {
    /// The runtime compiled from the program of this edition. Another one would run it with
    /// the wrong code, so there is no fallback.
    pub fn runtime_for(&self, title_id: &str) -> Option<&PathBuf> {
        if title_id == crate::catalog::default_title().title_id {
            return self.promoted_runtime_exe.as_ref();
        }
        self.editions.iter().find(|(t, _)| *t == title_id).map(|(_, p)| p)
    }

    pub fn discover() -> Self {
        #[cfg(any(target_os = "android", switch))]
        return Self {
            promoted_runtime_exe: crate::platform::host::runtime_library(),
            editions: other_editions().filter_map(|t| Some((t, crate::platform::host::edition_library(t)?))).collect(),
            bundled_mode: true,
        };
        #[cfg(not(any(target_os = "android", switch)))]
        Self::discover_desktop()
    }

    #[cfg(not(any(target_os = "android", switch)))]
    fn discover_desktop() -> Self {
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
            #[cfg(all(target_os = "linux", not(switch)))]
            let runtime_candidates = ["ps3-native"];
            #[cfg(any(switch, not(any(target_os = "windows", target_os = "linux"))))]
            let runtime_candidates = ["ps3-native"];
            tc.editions = other_editions()
                .filter_map(|title| {
                    let found = ["Runtime", "runtime"]
                        .iter()
                        .flat_map(|d| {
                            runtime_candidates.iter().map(move |n| {
                                let (name, exe) = n.strip_suffix(".exe").map_or((*n, ""), |n| (n, ".exe"));
                                dir.join(d).join(format!("{name}-{title}{exe}"))
                            })
                        })
                        .find(|p| p.is_file())?;
                    Some((title, found))
                })
                .collect();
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
            for title in other_editions() {
                let given = std::env::var_os(format!("SONIC4_RUNTIME_EXE_{title}")).map(PathBuf::from);
                if let Some(p) = given.filter(|p| p.is_file()) {
                    tc.editions.retain(|(t, _)| *t != title);
                    tc.editions.push((title, p));
                }
            }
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
