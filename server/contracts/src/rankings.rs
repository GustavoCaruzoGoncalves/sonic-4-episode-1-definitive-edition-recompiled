//! The game's own leaderboards.
//!
//! Recovered from the EU release (NPEB00153): `0012720C` turns a stage, a kind of record and a
//! form into one of 116 boards, and `001040F0` fills them from the save. Stages 0 to 16 are the
//! acts, 17 to 23 the special stages. An act has six boards; a special stage, where Sonic never
//! changes form, has two. One board more, not in the game, adds up every stage.

use crate::api::{Metric, RecordForm};

pub const ACTS: u8 = 17;
pub const STAGES: u8 = 24;
pub const GAME_BOARDS: u16 = 116;
/// Sum of the best score of every stage.
pub const TOTAL_BOARD: u16 = 116;
/// Highest score the game can show.
pub const MAX_SCORE: u32 = 999_999_990;
/// 10 minutes at 60 frames per second, which the game stores as "no time".
pub const NO_TIME: u32 = 36_000;
/// Trophy "Contender": a score and a time registered for every stage (`0012AF98`).
pub const CONTENDER: u32 = 6;
/// Records "Contender" needs: a score and a time for each stage.
pub const CONTENDER_RECORDS: u32 = STAGES as u32 * 2;
/// Results accepted in one request.
pub const MAX_BATCH: usize = 20;

/// Moves that the original game does not have, added by this project.
pub const ABILITY_DROP_DASH: u8 = 1;
pub const ABILITY_PEEL_OUT: u8 = 2;
pub const ABILITY_MASK: u8 = ABILITY_DROP_DASH | ABILITY_PEEL_OUT;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Board {
    /// None for the total.
    pub stage: Option<u8>,
    pub metric: Metric,
    pub form: RecordForm,
}

impl Board {
    pub fn id(self) -> Option<u16> {
        let score = u16::from(self.metric == Metric::Score);
        match (self.stage, self.form) {
            (None, RecordForm::Any) if score == 1 => Some(TOTAL_BOARD),
            (Some(s), form) if s < ACTS => {
                let form = match form {
                    RecordForm::Any => 0,
                    RecordForm::Sonic => 1,
                    RecordForm::Super => 2,
                };
                Some(6 * u16::from(s) + 3 * score + form)
            }
            (Some(s), RecordForm::Any) if s < STAGES => {
                Some(6 * u16::from(ACTS) + 2 * u16::from(s - ACTS) + score)
            }
            _ => None,
        }
    }

    pub fn from_id(id: u16) -> Option<Self> {
        let metric = |score: bool| if score { Metric::Score } else { Metric::Time };
        let acts = 6 * u16::from(ACTS);
        Some(match id {
            TOTAL_BOARD => Self {
                stage: None,
                metric: Metric::Score,
                form: RecordForm::Any,
            },
            _ if id < acts => Self {
                stage: Some((id / 6) as u8),
                metric: metric(id % 6 >= 3),
                form: [RecordForm::Any, RecordForm::Sonic, RecordForm::Super][usize::from(id % 3)],
            },
            _ if id < GAME_BOARDS => Self {
                stage: Some(ACTS + ((id - acts) / 2) as u8),
                metric: metric((id - acts) % 2 == 1),
                form: RecordForm::Any,
            },
            _ => return None,
        })
    }

    /// Times of acts are elapsed, so less is better. In a special stage the time is what was
    /// left on the clock.
    pub fn lower_is_better(self) -> bool {
        self.metric == Metric::Time && self.stage.is_some_and(|s| s < ACTS)
    }
}

/// Every board a result counts for: the stage's own and, in an act, the one for the form.
pub fn boards_of(stage: u8, metric: Metric, super_sonic: bool) -> Vec<u16> {
    let form = if super_sonic {
        RecordForm::Super
    } else {
        RecordForm::Sonic
    };
    [RecordForm::Any, form]
        .into_iter()
        .filter_map(|form| {
            Board {
                stage: Some(stage),
                metric,
                form,
            }
            .id()
        })
        .collect()
}

/// `1'23"45`, as the game writes a time: it counts the 60 frames of a second as 0 to 59 over 59.
pub fn format_time(frames: u64) -> String {
    let (seconds, rest) = (frames / 60, frames % 60);
    format!(
        "{}'{:02}\"{:02}",
        seconds / 60,
        seconds % 60,
        (rest * 100 / 59).min(99)
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn ids_match_the_game() {
        for id in 0..=TOTAL_BOARD {
            assert_eq!(Board::from_id(id).unwrap().id(), Some(id));
        }
        assert_eq!(Board::from_id(TOTAL_BOARD + 1), None);
        // 6 * stage + 3 * score + form, then two for each special stage.
        assert_eq!(boards_of(0, Metric::Score, false), [3, 4]);
        assert_eq!(boards_of(16, Metric::Time, true), [96, 98]);
        assert_eq!(boards_of(17, Metric::Time, false), [102]);
        assert_eq!(boards_of(23, Metric::Score, false), [115]);
        assert!(boards_of(24, Metric::Score, false).is_empty());
        assert!(Board::from_id(0).unwrap().lower_is_better());
        assert!(!Board::from_id(102).unwrap().lower_is_better());
    }

    #[test]
    fn times_read_as_in_the_game() {
        assert_eq!(format_time(3 * 3600 + 5 * 60 + 33), "3'05\"55");
        // Read off the game's own Leaderboards screen.
        for (frames, shown) in [
            (3600, "1'00\"00"),
            (3677, "1'01\"28"),
            (3754, "1'02\"57"),
            (3831, "1'03\"86"),
            (4062, "1'07\"71"),
            (4447, "1'14\"11"),
            (4678, "1'17\"98"),
        ] {
            assert_eq!(format_time(frames), shown);
        }
    }
}
