//! The trophy set, as identifiers only.
//!
//! The source of truth is the game's own TROPHY.TRP (NPWR00954): it holds the names, texts
//! and icons, and the game itself decides every unlock. The server needs just the IDs and
//! grades to validate a sync; `launcher/src/online` has a test comparing this table with the
//! user's real pack.

pub const COMM_ID: &str = "NPWR00954";

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Grade {
    Bronze,
    Silver,
    Gold,
}

impl Grade {
    pub fn key(self) -> &'static str {
        match self {
            Grade::Bronze => "bronze",
            Grade::Silver => "silver",
            Grade::Gold => "gold",
        }
    }
}

/// Grade of each trophy, indexed by its ID.
pub const GRADES: [Grade; 12] = [
    Grade::Bronze,
    Grade::Bronze,
    Grade::Bronze,
    Grade::Bronze,
    Grade::Bronze,
    Grade::Bronze,
    Grade::Bronze,
    Grade::Bronze,
    Grade::Silver,
    Grade::Silver,
    Grade::Silver,
    Grade::Gold,
];

/// What the player's save says about one trophy, as (progress, target).
/// `None` when the save holds nothing that relates to the trophy's condition.
///
/// The IDs' conditions come from TROPHY.TRP. A save can only back an unlock up; it is made on
/// the player's machine too, so it never proves one.
pub fn save_progress(id: u32, save: &crate::save::SaveSummary) -> Option<(u32, u32)> {
    let act1 = save.acts.first()?;
    let act1_done = !act1.sonic.is_empty() || !act1.super_sonic.is_empty();
    match id {
        0 => Some((act1_done as u32, 1)),
        2 => Some((save.emerald_count().min(1) as u32, 1)),
        3 => Some((save.enemies_defeated, 1000)),
        8 => Some((save.lives.min(99), 99)),
        9 => Some((save.emerald_count() as u32, 7)),
        10 => {
            let best = [&act1.sonic, &act1.super_sonic]
                .into_iter()
                .filter_map(|r| r.time_frames)
                .min();
            Some((best.is_some_and(|t| t <= 60 * 60) as u32, 1))
        }
        _ => None,
    }
}
