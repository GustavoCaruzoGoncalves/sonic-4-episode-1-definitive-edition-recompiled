use super::{push_pick_event, PickEvent, PickKind};
use crate::i18n;
use std::fs::File;
use std::path::Path;

pub fn pick(kind: PickKind) {
    let dialog = rfd::FileDialog::new();
    let chosen = match kind {
        PickKind::GameZip => dialog
            .add_filter("Game Archive (*.zip)", &["zip"])
            .set_title(i18n::t("import.zip_dialog"))
            .pick_file(),
        PickKind::GamePkg => dialog
            .add_filter("PS3 Package (*.pkg)", &["pkg"])
            .set_title(i18n::t("import.pkg_dialog"))
            .pick_file(),
        PickKind::RapLicense => dialog
            .add_filter("PS3 License (*.rap)", &["rap"])
            .set_title(i18n::t("import.rap_dialog"))
            .pick_file(),
        PickKind::ReplaceRap => dialog
            .add_filter("PS3 License (*.rap)", &["rap"])
            .pick_file(),
        PickKind::DataDir => dialog.set_title(i18n::t("games.pick_dir")).pick_folder(),
        PickKind::Prototype => dialog
            .add_filter("*.pkg, *.zip", &["pkg", "zip"])
            .set_title(i18n::t("beta.choose"))
            .pick_file(),
        PickKind::Mod => dialog.add_filter("*.zip, *.rar, *.7z", &["zip", "rar", "7z"]).set_title(i18n::t("mods.choose")).pick_file(),
        PickKind::PhoneApp => dialog
            .add_filter("*.ipa, *.obb, *.apk, *.zip", &["ipa", "obb", "apk", "xapk", "zip"])
            .set_title(i18n::t("phone.choose"))
            .pick_file(),
        PickKind::ClassicApp => dialog
            .add_filter("*.ipa, *.obb, *.apk, *.zip", &["ipa", "obb", "apk", "xapk", "zip"])
            .set_title(i18n::t("classic.choose"))
            .pick_file(),
        PickKind::DiagnosticsZip => dialog
            .add_filter("Diagnostic Bundle (*.zip)", &["zip"])
            .set_file_name("sonic4_diagnostics.zip")
            .save_file(),
    };
    if let Some(path) = chosen {
        push_pick_event(PickEvent::Picked(kind, path));
    }
}

pub fn open_source(path: &Path) -> std::io::Result<File> {
    File::open(path)
}

pub fn source_size(path: &Path) -> Option<u64> {
    std::fs::metadata(path).ok().filter(|m| m.is_file()).map(|m| m.len())
}

#[cfg(target_os = "windows")]
pub fn open_url(url: &str) -> bool {
    std::process::Command::new("cmd.exe")
        .args(["/C", "start", "", url])
        .spawn()
        .is_ok()
}

#[cfg(not(target_os = "windows"))]
pub fn open_url(url: &str) -> bool {
    std::process::Command::new("xdg-open").arg(url).spawn().is_ok()
}
