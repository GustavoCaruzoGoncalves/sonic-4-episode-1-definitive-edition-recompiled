//! What the game needs for its own accounts panel: the texts in the launcher's language and
//! where the player's things are. `Description` in online-client/game-bridge reads it.

use crate::config::LauncherConfig;
use crate::i18n;
use crate::paths::AppPaths;
use serde::Serialize;
use sonic4_online_client::files;
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

#[derive(Serialize)]
struct Description {
    lang: String,
    words: BTreeMap<String, String>,
    art: Option<PathBuf>,
    backups: PathBuf,
    auto_sync: bool,
    device_name: String,
    launcher_version: &'static str,
    several: bool,
    console_name: Option<String>,
    console_picture: Option<PathBuf>,
}

pub fn file(data_dir: &Path) -> PathBuf {
    data_dir.join("in-game.json")
}

impl super::Online {
    /// Before a start of the game. Without it the game runs the same, only without the panel.
    pub fn describe_to_game(&self, config: &LauncherConfig, paths: &AppPaths) -> std::io::Result<()> {
        let art = super::gamedata(config).map(|(prepared, _)| {
            let game = Path::new("dev_hdd0/game").join(&config.selected_title_id).join("USRDIR/data.cpk");
            crate::platform::prepared::state_dir(&prepared).join(game)
        });
        #[cfg(switch)]
        let user = crate::platform::switch::console_user().map(|u| (u.name.clone(), u.picture.clone()));
        #[cfg(not(switch))]
        let user: Option<(String, Option<PathBuf>)> = None;
        let (console_name, console_picture) = user.map_or((None, None), |(name, picture)| (Some(name), picture));
        files::write_json(&file(&self.data_dir), &Description {
            lang: i18n::current_language(),
            words: i18n::group(&["online.", "friends.", "accounts.", "saves.", "keys.", "rank.", "common.close"]),
            art: art.filter(|p| p.is_file()),
            backups: paths.backups_dir().join("Online"),
            auto_sync: self.settings.auto_sync,
            device_name: super::device_name(),
            launcher_version: env!("CARGO_PKG_VERSION"),
            several: !crate::platform::IS_SWITCH,
            console_name,
            console_picture,
        })
    }
}
