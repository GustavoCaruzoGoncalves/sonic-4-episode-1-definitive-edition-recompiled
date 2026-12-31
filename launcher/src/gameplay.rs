//! What the player changes in the original game: Drop Dash, Peel Out, the Super Sonic music and the physics.
//!
//! The variables are read by `runtime/common/abilities/abilities.c` and `runtime/common/classic_physics/classic_physics.c`.
//! See docs/NEW_SONIC_ABILITIES/CONTROL_MAPPING.md and docs/CLASSIC_PHYSICS.md.

use serde::{Deserialize, Serialize};

/// The Drop Dash and the homing attack share two buttons; this says which has which.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
pub enum DropDash {
    Off,
    /// The homing attack stays on Cross.
    #[default]
    OnSquare,
    /// Cross again in the air, as in Sonic Mania; the homing attack goes to Square.
    OnCross,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
pub enum SuperMusic {
    #[default]
    SpecialTheme,
    KeepStageMusic,
}

/// How Sonic gains and loses speed, jumps and falls.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
pub enum Physics {
    #[default]
    Original,
    /// The rules and the numbers of Sonic Mania.
    Mania,
    /// Its rules with numbers for the acts of this game.
    Adapted,
}

impl Physics {
    pub const ALL: [Self; 3] = [Self::Original, Self::Mania, Self::Adapted];

    /// Names of games are the same in every language.
    pub fn name(self) -> String {
        match self {
            Self::Original => "Sonic 4".into(),
            Self::Mania => "Sonic Mania".into(),
            Self::Adapted => crate::i18n::t("gameplay.physics_adapted"),
        }
    }
}

/// Ready-made choices. `Custom` is anything else.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Mode {
    Original,
    NewFeatures,
    Custom,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct GameplayConfig {
    pub drop_dash: DropDash,
    pub peel_out: bool,
    pub super_sonic_music: SuperMusic,
    pub physics: Physics,
    /// Two acts of the prototype instead of the final ones (`crate::beta_levels`). Not a part of the modes.
    pub beta_levels: bool,
}

impl Default for GameplayConfig {
    fn default() -> Self {
        Self { drop_dash: DropDash::OnSquare, peel_out: true, super_sonic_music: SuperMusic::SpecialTheme, physics: Physics::Original, beta_levels: false }
    }
}

/// Which buttons the texts mean, for the controls of this platform.
pub const BUTTONS_TEXT: &str = if crate::platform::HANDHELD { "gameplay.buttons_touch" } else { "gameplay.buttons" };

impl GameplayConfig {
    /// The game exactly as it was.
    pub fn original() -> Self {
        Self { drop_dash: DropDash::Off, peel_out: false, super_sonic_music: SuperMusic::SpecialTheme, physics: Physics::Original, beta_levels: false }
    }

    pub fn mode(&self) -> Mode {
        let acts = |c: Self| Self { beta_levels: self.beta_levels, ..c };
        if *self == acts(Self::original()) {
            Mode::Original
        } else if *self == acts(Self::default()) {
            Mode::NewFeatures
        } else {
            Mode::Custom
        }
    }

    pub fn apply(&mut self, mode: Mode) {
        let beta_levels = self.beta_levels;
        match mode {
            Mode::Original => *self = Self::original(),
            Mode::NewFeatures => *self = Self::default(),
            Mode::Custom => {}
        }
        self.beta_levels = beta_levels;
    }

    /// Only what differs from the original game, so that the original is no variable at all.
    pub fn variables(&self) -> Vec<(&'static str, &'static str)> {
        let mut list = Vec::new();
        match self.drop_dash {
            DropDash::Off => {}
            DropDash::OnSquare => list.push(("SONIC4_DROP_DASH", "square")),
            DropDash::OnCross => list.push(("SONIC4_DROP_DASH", "jump")),
        }
        if self.peel_out {
            list.push(("SONIC4_PEEL_OUT", "1"));
        }
        if self.super_sonic_music == SuperMusic::KeepStageMusic {
            list.push(("SONIC4_SUPER_MUSIC", "stage"));
        }
        match self.physics {
            Physics::Original => {}
            Physics::Mania => list.push(("SONIC4_PHYSICS", "mania")),
            Physics::Adapted => list.push(("SONIC4_PHYSICS", "adapted")),
        }
        list
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn variables_say_only_what_changed() {
        let mut c = GameplayConfig::original();
        assert!(c.variables().is_empty());
        c.super_sonic_music = SuperMusic::KeepStageMusic;
        assert_eq!(c.variables(), [("SONIC4_SUPER_MUSIC", "stage")]);
        c = GameplayConfig::default();
        assert_eq!(c.variables(), [("SONIC4_DROP_DASH", "square"), ("SONIC4_PEEL_OUT", "1")]);
        c.drop_dash = DropDash::OnCross;
        assert_eq!(c.variables()[0], ("SONIC4_DROP_DASH", "jump"));
        assert_eq!(c.physics, Physics::Original, "off until the player asks for it");
        c.physics = Physics::Mania;
        assert_eq!(c.variables()[2], ("SONIC4_PHYSICS", "mania"));
    }

    #[test]
    fn modes_are_recognised_and_applied() {
        let mut c = GameplayConfig::default();
        assert_eq!(c.mode(), Mode::NewFeatures);
        c.drop_dash = DropDash::OnCross;
        assert_eq!(c.mode(), Mode::Custom);
        c.apply(Mode::Custom);
        assert_eq!(c.drop_dash, DropDash::OnCross);
        c.apply(Mode::Original);
        assert_eq!((c.mode(), c.variables().len()), (Mode::Original, 0));
        c.physics = Physics::Mania;
        assert_eq!(c.mode(), Mode::Custom);
        c.apply(Mode::NewFeatures);
        assert_eq!(c, GameplayConfig::default());
        assert!(!c.beta_levels, "off until the player asks for it");
        c.beta_levels = true;
        assert_eq!(c.mode(), Mode::NewFeatures);
        c.apply(Mode::Original);
        assert!(c.beta_levels && c.mode() == Mode::Original && c.variables().is_empty());
    }

    /// The runtime reads the names written here.
    #[test]
    fn names_match_the_runtime() {
        let runtime = include_str!("../../runtime/common/abilities/abilities.c");
        for (name, value) in [("SONIC4_DROP_DASH", "square"), ("SONIC4_DROP_DASH", "jump"), ("SONIC4_PEEL_OUT", "1"), ("SONIC4_SUPER_MUSIC", "stage")] {
            assert!(runtime.contains(&format!("\"{name}\"")) && runtime.contains(&format!("\"{value}\"")), "{name}={value}");
        }
        let runtime = include_str!("../../runtime/common/classic_physics/classic_physics.c");
        for physics in [Physics::Mania, Physics::Adapted] {
            for (name, value) in (GameplayConfig { physics, ..GameplayConfig::original() }).variables() {
                assert!(runtime.contains(&format!("getenv(\"{name}\")")) && runtime.contains(&format!("strcmp(v, \"{value}\")")), "{name}={value}");
            }
        }
    }

    #[test]
    fn choices_survive_a_restart_and_older_files_get_the_defaults() {
        let mut c = crate::config::LauncherConfig::default();
        c.global_input.gameplay = GameplayConfig {
            drop_dash: DropDash::OnCross,
            peel_out: false,
            super_sonic_music: SuperMusic::KeepStageMusic,
            physics: Physics::Mania,
            beta_levels: true,
        };
        let dir = std::env::temp_dir().join(format!("sonic4-gameplay-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let file = dir.join("launcher_config.toml");
        c.save_atomic(&file).unwrap();
        assert!(std::fs::read_to_string(&file).unwrap().contains("[global_input.gameplay]"));
        let (back, _) = crate::config::LauncherConfig::load_or_default(&file);
        assert_eq!(back.global_input.gameplay, c.global_input.gameplay);
        std::fs::remove_dir_all(&dir).unwrap();

        // Also one written while the abilities still had keys of their own.
        let old = "keyboard_enabled = false\nenter_button = \"Cross\"\n[abilities.drop_dash]\nenabled = true\nkey = \"C\"\n";
        let old: crate::config::InputConfig = toml::from_str(old).unwrap();
        assert_eq!(old.gameplay, GameplayConfig::default());
    }
}
