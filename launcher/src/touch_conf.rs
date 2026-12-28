//! The touch controls that `sonic4-game.nro` reads: `touch.conf`, one `KEY=VALUE` per line.
//! A key that is not there has its default, and an empty file is all defaults.
#![cfg_attr(not(switch), allow(dead_code))]
use std::path::Path;

/// The controls with their place, size, opacity and visibility in the game's defaults.
pub const CONTROLS: [(&str, &str, &str); 7] = [
    ("dpad", "touch.dpad", "0.14 0.72 1.00 255 1"),
    ("analog", "touch.analog", "0.14 0.72 1.00 255 1"),
    ("jump", "touch.jump", "0.88 0.72 1.00 255 1"),
    ("action", "touch.time", "0.79 0.84 1.00 255 1"),
    ("b", "touch.back", "0.96 0.57 1.00 255 1"),
    ("pause", "touch.pause", "0.95 0.12 0.80 255 1"),
    ("super", "touch.super", "0.79 0.48 0.90 255 1"),
];
const DEFAULTS: [(&str, &str); 13] = [
    ("mode", "auto"), ("hide_on_pad", "1"), ("reappear", "touch"), ("reappear_seconds", "5"), ("shortcut", "minus"),
    ("layout", "dpad"), ("stick", "fixed"), ("dead_zone", "18"), ("opacity", "200"), ("haptic", "0"), ("haptic_strength", "40"),
    ("edit", "0"), ("version", "1"),
];

#[derive(Clone, Debug, Default, PartialEq)]
pub struct TouchConf(Vec<(String, String)>);

impl TouchConf {
    pub fn parse(text: &str) -> Self {
        let mut out = Self::default();
        for line in text.lines().map(str::trim).filter(|l| !l.starts_with('#')) {
            if let Some((key, value)) = line.split_once('=') {
                out.set(key.trim(), value.trim());
            }
        }
        out
    }

    fn default_of(key: &str) -> &'static str {
        let all = DEFAULTS.iter().copied().chain(CONTROLS.iter().map(|c| (c.0, c.2)));
        all.into_iter().find(|(k, _)| *k == key).map_or("", |(_, v)| v)
    }

    pub fn get(&self, key: &str) -> &str {
        self.0.iter().find(|(k, _)| k == key).map_or(Self::default_of(key), |(_, v)| v)
    }

    pub fn number(&self, key: &str, low: i32, high: i32) -> i32 {
        let read = |v: &str| v.parse::<i32>().ok();
        read(self.get(key)).or_else(|| read(Self::default_of(key))).unwrap_or(low).clamp(low, high)
    }

    pub fn set(&mut self, key: &str, value: &str) {
        self.0.retain(|(k, _)| k != key);
        if value != Self::default_of(key) {
            self.0.push((key.into(), value.into()));
        }
    }

    pub fn text(&self) -> String {
        self.0.iter().map(|(k, v)| format!("{k}={v}\n")).collect()
    }

    pub fn save(&self, path: &Path) -> std::io::Result<()> {
        let next = path.with_extension("conf.new");
        std::fs::write(&next, self.text())?;
        std::fs::rename(next, path)
    }

    /// One field of a control's line: 3 is the opacity, 4 the visibility.
    pub fn part(&self, control: &str, field: usize) -> i32 {
        let read = |line: &str| line.split_whitespace().nth(field).and_then(|v| v.parse::<i32>().ok());
        read(self.get(control)).or_else(|| read(Self::default_of(control))).unwrap_or(0)
    }

    pub fn set_part(&mut self, control: &str, field: usize, value: i32) {
        let line = self.get(control);
        let source = if line.split_whitespace().count() == 5 { line } else { Self::default_of(control) };
        let mut parts: Vec<String> = source.split_whitespace().map(str::to_string).collect();
        parts[field] = value.to_string();
        let line = parts.join(" ");
        self.set(control, &line);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_what_differs_is_written() {
        let mut c = TouchConf::parse("mode=always\nopacity=200\nfuture=7\njump=0.50 0.60 1.25 255 1\n");
        assert_eq!((c.get("mode"), c.get("layout"), c.number("opacity", 0, 255)), ("always", "dpad", 200));
        c.set("mode", "auto");
        c.set_part("jump", 3, 128);
        assert_eq!(c.text(), "future=7\njump=0.50 0.60 1.25 128 1\n");
        c.set_part("b", 4, 0);
        assert_eq!(c.get("b"), "0.96 0.57 1.00 255 0");
    }

    #[test]
    fn broken_values_become_the_default() {
        let mut c = TouchConf::parse("opacity=abc\ndead_zone=900\njump=x\n");
        assert_eq!((c.number("opacity", 0, 255), c.number("dead_zone", 0, 60), c.part("jump", 3)), (200, 60, 255));
        c.set_part("jump", 4, 0);
        assert_eq!(c.get("jump"), "0.88 0.72 1.00 255 0");
    }
}
