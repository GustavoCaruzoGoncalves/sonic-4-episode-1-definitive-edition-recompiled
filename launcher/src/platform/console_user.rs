//! Which user of the console goes on when one of our programs opens the other. A start of the
//! player's own always asks, however soon it comes after the last one. The times are seconds
//! since the console was switched on: its clock may say the year 2000.

use std::fs;
use std::path::{Path, PathBuf};

/// From the end of one program to this question in the next.
const SECONDS: u64 = 10;

fn next_file(config: &Path) -> PathBuf {
    config.join("Online").join("console-user.next")
}
/// The game writes the time here as it ends by itself (`nx_exit`).
fn back_file(config: &Path) -> PathBuf {
    config.join("Online").join("console-user.back")
}

/// `at_once`: the time now, when the next program is the launcher. Before the game nothing: that
/// one says itself when it hands back.
pub fn keep(config: &Path, id: &str, several: bool, at_once: Option<u64>) {
    let _ = fs::create_dir_all(config.join("Online"));
    let _ = fs::remove_file(back_file(config));
    let _ = fs::write(next_file(config), format!("{id} {} {}", u8::from(several), at_once.unwrap_or(0)));
}

/// Who was kept, once: the id, and whether the console has other users.
pub fn take(config: &Path, now: u64) -> Option<(String, bool)> {
    let read = |file: PathBuf| {
        let text = fs::read_to_string(&file).unwrap_or_default();
        let _ = fs::remove_file(file);
        text
    };
    let (next, back) = (read(next_file(config)), read(back_file(config)));
    let mut words = next.split_whitespace();
    let (id, several) = (words.next().filter(|id| id.len() == 32)?, words.next()? == "1");
    let time = |word: Option<&str>| word.and_then(|w| w.parse::<u64>().ok()).unwrap_or(0);
    let when = time(words.next()).max(time(back.split_whitespace().next()));
    now.checked_sub(when).filter(|_| when > 0).is_some_and(|gone| gone <= SECONDS).then(|| (id.to_string(), several))
}

#[cfg(test)]
mod tests {
    use super::*;
    const NOW: u64 = 245_410;

    #[test]
    fn only_a_hand_over_keeps_the_user() {
        let dir = std::env::temp_dir().join(format!("s4-console-user-{}", std::process::id()));
        let (id, back) = ("0123456789abcdef0123456789abcdef", |t: u64| fs::write(back_file(&dir), t.to_string()).unwrap());
        assert_eq!(take(&dir, NOW), None);
        // The launcher starts itself again, after an update. Once.
        keep(&dir, id, true, Some(NOW));
        assert_eq!(take(&dir, NOW), Some((id.into(), true)));
        assert_eq!(take(&dir, NOW), None);
        // The game was closed from the HOME menu, and the launcher opened at once.
        keep(&dir, id, true, None);
        assert_eq!(take(&dir, NOW), None);
        // It came back by itself.
        keep(&dir, id, false, None);
        back(NOW);
        assert_eq!(take(&dir, NOW), Some((id.into(), false)));
        assert_eq!(take(&dir, NOW), None);
        // It ended into the Homebrew Menu, and the launcher was opened later.
        keep(&dir, id, true, None);
        back(NOW - SECONDS - 5);
        assert_eq!(take(&dir, NOW), None);
        // An old answer does not count for the next game.
        back(NOW);
        keep(&dir, id, true, None);
        assert_eq!(take(&dir, NOW), None);
        // The console was switched off in between, and has only just started.
        keep(&dir, id, true, None);
        back(NOW);
        assert_eq!(take(&dir, 5), None);
        // The game said nothing, right after the console was switched on.
        keep(&dir, id, true, None);
        assert_eq!(take(&dir, 5), None);
        // The file of 1.1.0 test builds.
        fs::write(next_file(&dir), format!("{id} 1")).unwrap();
        assert_eq!(take(&dir, NOW), None);
        fs::remove_dir_all(dir).unwrap();
    }
}
