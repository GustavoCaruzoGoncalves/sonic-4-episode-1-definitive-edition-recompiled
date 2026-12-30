//! `SDATA000.DAT`, the save the game itself writes (608 bytes, big-endian).
//!
//! Layout, recovered from the lifted game code (`func_000EA3D4` initialises the block,
//! `func_000EA438`..`func_000EB074` are its accessors) and checked against real saves:
//!
//! | offset | size | meaning |
//! |---|---|---|
//! | 0x000 | 4 | magic `3C998BC1` |
//! | 0x004 | 4 | file size, 0x260 |
//! | 0x008 | 4 | payload size, 0x238 |
//! | 0x00C | 4 | zero |
//! | 0x010 | 16 | MD5 of the payload |
//! | 0x020 | 4 | system word: lives (bits 0-9), enemies defeated (bits 10-19), flags |
//! | 0x024 | 4 | options word |
//! | 0x028 | 17 x 28 | acts: {score, time/flags, bits} for Sonic, the same for Super Sonic, act word |
//! | 0x204 | 7 x 12 | special stages: {score, time/flags, bits} |
//! | 0x258 | 8 | zero padding |
//!
//! Bits are numbered from the most significant one, as in the PowerPC manuals. Scores are
//! stored divided by ten. Fields with no confirmed meaning are left out of [`SaveSummary`].

use md5::{Digest, Md5};
use serde::{Deserialize, Serialize};

pub const SAVE_SIZE: usize = 608;
pub const PAYLOAD_SIZE: usize = 568;
pub const ACT_COUNT: usize = 17;
pub const SPECIAL_STAGE_COUNT: usize = 7;
pub const MAX_LIVES: u32 = 1000;
pub const MAX_ENEMIES: u32 = 1000;
pub const MAX_SCORE: u32 = 1_000_000_000;
/// 10 minutes at 60 frames per second; also the "no time yet" value.
pub const MAX_TIME_FRAMES: u32 = 36_000;
/// PARAM.SFO the runtime writes is 2736 bytes.
pub const MAX_PARAM_SFO: usize = 8 * 1024;

const MAGIC: u32 = 0x3C99_8BC1;
const PAYLOAD: usize = 0x20;
const ACTS: usize = 0x28;
const ACT_STRIDE: usize = 28;
const SPECIALS: usize = 0x204;
const RECORD_STRIDE: usize = 12;
const HAS_SCORE: u32 = 0x8000;
const HAS_TIME: u32 = 0x4000;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SaveError {
    WrongSize(usize),
    BadMagic,
    BadHeader,
    BadChecksum,
    OutOfRange(&'static str),
}

impl std::fmt::Display for SaveError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::WrongSize(n) => write!(f, "save is {n} bytes, expected {SAVE_SIZE}"),
            Self::BadMagic => f.write_str("not a Sonic 4 Episode I save"),
            Self::BadHeader => f.write_str("unsupported save version"),
            Self::BadChecksum => f.write_str("save checksum does not match its content"),
            Self::OutOfRange(what) => write!(f, "{what} is outside the range the game allows"),
        }
    }
}
impl std::error::Error for SaveError {}

/// A best result. `None` means the game has not recorded that value yet.
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "openapi", derive(utoipa::ToSchema))]
pub struct StageRecord {
    pub score: Option<u32>,
    pub time_frames: Option<u32>,
}

impl StageRecord {
    pub fn is_empty(&self) -> bool {
        self.score.is_none() && self.time_frames.is_none()
    }
}

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "openapi", derive(utoipa::ToSchema))]
pub struct ActRecord {
    pub sonic: StageRecord,
    pub super_sonic: StageRecord,
}

/// Progress read out of a validated save. Always computed from the bytes, never sent by a client.
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[cfg_attr(feature = "openapi", derive(utoipa::ToSchema))]
pub struct SaveSummary {
    pub lives: u32,
    /// Capped at 1000 by the game.
    pub enemies_defeated: u32,
    /// One entry per special stage: true once its Chaos Emerald was obtained.
    pub emeralds: Vec<bool>,
    pub acts: Vec<ActRecord>,
    pub special_stages: Vec<StageRecord>,
}

impl SaveSummary {
    pub fn emerald_count(&self) -> usize {
        self.emeralds.iter().filter(|e| **e).count()
    }
    /// Acts with a best score or time for either character.
    pub fn acts_recorded(&self) -> usize {
        self.acts
            .iter()
            .filter(|a| !a.sonic.is_empty() || !a.super_sonic.is_empty())
            .count()
    }
    /// The best of two games of the same player.
    pub fn join(&mut self, other: &SaveSummary) {
        fn better(a: &mut StageRecord, b: &StageRecord) {
            a.score = a.score.max(b.score);
            a.time_frames = a.time_frames.into_iter().chain(b.time_frames).min();
        }
        self.lives = self.lives.max(other.lives);
        self.enemies_defeated = self.enemies_defeated.max(other.enemies_defeated);
        self.emeralds
            .resize(self.emeralds.len().max(other.emeralds.len()), false);
        for (a, b) in self.emeralds.iter_mut().zip(&other.emeralds) {
            *a |= b;
        }
        self.acts
            .resize(self.acts.len().max(other.acts.len()), ActRecord::default());
        for (a, b) in self.acts.iter_mut().zip(&other.acts) {
            better(&mut a.sonic, &b.sonic);
            better(&mut a.super_sonic, &b.super_sonic);
        }
        let stages = self.special_stages.len().max(other.special_stages.len());
        self.special_stages.resize(stages, StageRecord::default());
        for (a, b) in self.special_stages.iter_mut().zip(&other.special_stages) {
            better(a, b);
        }
    }
    /// Whether everything `other` has reached is reached here too. A game started anew does not
    /// cover the one before it.
    pub fn covers(&self, other: &SaveSummary) -> bool {
        let mut both = self.clone();
        both.join(other);
        (both.emeralds, both.acts, both.special_stages)
            == (
                self.emeralds.clone(),
                self.acts.clone(),
                self.special_stages.clone(),
            )
    }
    /// Sum of the best score of each act and special stage.
    pub fn total_score(&self) -> u64 {
        let acts = self
            .acts
            .iter()
            .map(|a| a.sonic.score.max(a.super_sonic.score));
        let specials = self.special_stages.iter().map(|s| s.score);
        acts.chain(specials).flatten().map(u64::from).sum()
    }
}

fn be32(b: &[u8], at: usize) -> u32 {
    u32::from_be_bytes([b[at], b[at + 1], b[at + 2], b[at + 3]])
}

fn record(b: &[u8], at: usize) -> Result<StageRecord, SaveError> {
    let raw_score = be32(b, at);
    let word = be32(b, at + 4);
    let time = word >> 16;
    if raw_score > MAX_SCORE / 10 {
        return Err(SaveError::OutOfRange("score"));
    }
    if time > MAX_TIME_FRAMES {
        return Err(SaveError::OutOfRange("time"));
    }
    Ok(StageRecord {
        score: (word & HAS_SCORE != 0).then_some(raw_score * 10),
        time_frames: (word & HAS_TIME != 0).then_some(time),
    })
}

/// Validates size, magic, version, checksum and ranges, then reads the progress.
pub fn parse(bytes: &[u8]) -> Result<SaveSummary, SaveError> {
    if bytes.len() != SAVE_SIZE {
        return Err(SaveError::WrongSize(bytes.len()));
    }
    if be32(bytes, 0) != MAGIC {
        return Err(SaveError::BadMagic);
    }
    if be32(bytes, 4) as usize != SAVE_SIZE
        || be32(bytes, 8) as usize != PAYLOAD_SIZE
        || be32(bytes, 12) != 0
    {
        return Err(SaveError::BadHeader);
    }
    if Md5::digest(&bytes[PAYLOAD..PAYLOAD + PAYLOAD_SIZE])[..] != bytes[0x10..0x20] {
        return Err(SaveError::BadChecksum);
    }
    let system = be32(bytes, PAYLOAD);
    let lives = system >> 22;
    let enemies = (system >> 12) & 0x3FF;
    if lives > MAX_LIVES {
        return Err(SaveError::OutOfRange("lives"));
    }
    if enemies > MAX_ENEMIES {
        return Err(SaveError::OutOfRange("enemies defeated"));
    }
    let mut acts = Vec::with_capacity(ACT_COUNT);
    for i in 0..ACT_COUNT {
        let at = ACTS + i * ACT_STRIDE;
        acts.push(ActRecord {
            sonic: record(bytes, at)?,
            super_sonic: record(bytes, at + RECORD_STRIDE)?,
        });
    }
    let mut special_stages = Vec::with_capacity(SPECIAL_STAGE_COUNT);
    let mut emeralds = Vec::with_capacity(SPECIAL_STAGE_COUNT);
    for i in 0..SPECIAL_STAGE_COUNT {
        let at = SPECIALS + i * RECORD_STRIDE;
        special_stages.push(record(bytes, at)?);
        // Bits 2-5: written once, when the stage is first cleared (func_000EA750).
        emeralds.push((be32(bytes, at + 8) >> 26) & 0xF != 0);
    }
    Ok(SaveSummary {
        lives,
        enemies_defeated: enemies,
        emeralds,
        acts,
        special_stages,
    })
}

/// Checks the save folder's PARAM.SFO: right type, right size, nothing else is accepted.
pub fn check_param_sfo(bytes: &[u8]) -> Result<(), &'static str> {
    if bytes.len() < 20 || bytes.len() > MAX_PARAM_SFO {
        return Err("PARAM.SFO has an invalid size");
    }
    if &bytes[..4] != b"\0PSF" {
        return Err("not a PARAM.SFO file");
    }
    Ok(())
}

/// Builds saves without game data, for tests on both sides.
#[derive(Debug, Clone, Default)]
pub struct SaveBuilder {
    pub lives: u32,
    pub enemies: u32,
    pub emeralds: usize,
    /// Best Sonic score of the first acts.
    pub scores: Vec<u32>,
    /// Best Sonic time of act 1.
    pub act1_time: Option<u32>,
}

impl SaveBuilder {
    pub fn build(&self) -> Vec<u8> {
        let mut b = vec![0u8; SAVE_SIZE];
        let put = |b: &mut [u8], at: usize, v: u32| b[at..at + 4].copy_from_slice(&v.to_be_bytes());
        put(&mut b, 0, MAGIC);
        put(&mut b, 4, SAVE_SIZE as u32);
        put(&mut b, 8, PAYLOAD_SIZE as u32);
        put(&mut b, PAYLOAD, (self.lives << 22) | (self.enemies << 12));
        put(&mut b, PAYLOAD + 4, 0xD500_0000);
        let empty = |b: &mut [u8], at: usize| {
            put(b, at, 100_000_000);
            put(b, at + 4, MAX_TIME_FRAMES << 16);
        };
        for i in 0..ACT_COUNT {
            let at = ACTS + i * ACT_STRIDE;
            empty(&mut b, at);
            empty(&mut b, at + RECORD_STRIDE);
            put(&mut b, at + 24, 0x8000_0000);
            if let Some(score) = self.scores.get(i) {
                put(&mut b, at, score / 10);
                put(&mut b, at + 4, (MAX_TIME_FRAMES << 16) | HAS_SCORE);
            }
        }
        if let Some(t) = self.act1_time {
            let flags = be32(&b, ACTS + 4) & 0xFFFF;
            put(&mut b, ACTS + 4, (t << 16) | flags | HAS_TIME);
        }
        for i in 0..SPECIAL_STAGE_COUNT {
            let at = SPECIALS + i * RECORD_STRIDE;
            empty(&mut b, at);
            if i < self.emeralds {
                put(&mut b, at + 8, 1 << 26);
            }
        }
        let sum = Md5::digest(&b[PAYLOAD..PAYLOAD + PAYLOAD_SIZE]);
        b[0x10..0x20].copy_from_slice(&sum);
        b
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_progress() {
        let b = SaveBuilder {
            lives: 7,
            enemies: 25,
            emeralds: 1,
            scores: vec![27_300],
            act1_time: Some(3300),
        }
        .build();
        let s = parse(&b).unwrap();
        assert_eq!((s.lives, s.enemies_defeated, s.emerald_count()), (7, 25, 1));
        assert_eq!(
            s.acts[0].sonic,
            StageRecord {
                score: Some(27_300),
                time_frames: Some(3300)
            }
        );
        assert_eq!((s.acts_recorded(), s.total_score()), (1, 27_300));
    }

    #[test]
    fn rejects_damage() {
        let good = SaveBuilder {
            lives: 3,
            ..Default::default()
        }
        .build();
        assert!(parse(&good).is_ok());
        assert_eq!(parse(&good[..600]), Err(SaveError::WrongSize(600)));
        let mut b = good.clone();
        b[0] = 0;
        assert_eq!(parse(&b), Err(SaveError::BadMagic));
        let mut b = good.clone();
        b[7] = 1;
        assert_eq!(parse(&b), Err(SaveError::BadHeader));
        let mut b = good;
        b[0x40] ^= 1;
        assert_eq!(parse(&b), Err(SaveError::BadChecksum));
    }

    #[test]
    fn rejects_values_the_game_never_writes() {
        let b = SaveBuilder {
            lives: 1023,
            ..Default::default()
        }
        .build();
        assert_eq!(parse(&b), Err(SaveError::OutOfRange("lives")));
    }

    /// Set SONIC4_SDATA to check a save written by the game.
    #[test]
    fn real_save() {
        let Ok(path) = std::env::var("SONIC4_SDATA") else {
            return;
        };
        let s = parse(&std::fs::read(path).unwrap()).unwrap();
        println!("{s:#?}");
        assert_eq!(s.acts.len(), ACT_COUNT);
    }
}
