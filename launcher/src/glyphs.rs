//! Button icons: what the player asked for and the pictures of it.
//!
//! The preference lives in `glyphs.conf`, which the running game looks at twice a second and
//! rewrites when it is changed there (Switch menu, Android touch settings). So the file, not
//! `launcher_config.toml`, is the source of truth. The names, the device table and the icons are
//! `runtime/common/glyphs`, the code the game uses. See docs/CONTROLLER_VISUAL_SYSTEM.

use crate::input::ControllerSnapshot;
use std::ffi::{c_char, c_int, CStr, CString};
use std::fs;
use std::io;
use std::path::Path;
use std::sync::Mutex;

pub const CELL: usize = 96;
pub const STYLES: c_int = 12;
pub const TOUCH_LOOKS: c_int = 5;
const SETS: c_int = 14;

// GSET_* that the launcher names itself.
pub const SET_TOUCH: c_int = 0;
const SET_SWITCH: c_int = 1;
const SET_XBOX: c_int = 6;
const SET_PS5: c_int = 9;
const SET_GENERIC: c_int = 11;
const SET_KEYBOARD: c_int = 13;

/// GLYPH_*: the positions, in the order of glyphs.h.
pub const SOUTH: c_int = 0;
pub const EAST: c_int = 1;
pub const WEST: c_int = 2;
pub const NORTH: c_int = 3;
pub const L1: c_int = 4;
pub const R1: c_int = 5;
pub const L2: c_int = 6;
pub const R2: c_int = 7;
pub const START: c_int = 10;
pub const DPAD: c_int = 12;
pub const STICK: c_int = 18;

/// XInput bit of the tester to position.
const HELD: [(u16, c_int); 14] = [
    (0x0001, 13), (0x0002, 14), (0x0004, 15), (0x0008, 16), (0x0010, START), (0x0020, 11), (0x0040, 8), (0x0080, 9),
    (0x0100, L1), (0x0200, R1), (0x1000, SOUTH), (0x2000, EAST), (0x4000, WEST), (0x8000, NORTH),
];

extern "C" {
    fn glyph_style_name(style: c_int) -> *const c_char;
    fn glyph_touch_name(touch: c_int) -> *const c_char;
    fn glyph_style_from_name(name: *const c_char) -> c_int;
    fn glyph_touch_from_name(name: *const c_char) -> c_int;
    fn glyph_set_for_device(vid: u16, pid: u16, sdl_type: c_int) -> c_int;
    fn glyph_icon(set: c_int, glyph: c_int, rgba: *mut u8) -> c_int;
}

/// The C side unpacks the icons on first use and expects one caller at a time.
static PACK: Mutex<()> = Mutex::new(());

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct Look {
    /// GSTYLE_*; 0 is automatic.
    pub style: c_int,
    /// GTOUCH_*; 0 is the classic design.
    pub touch: c_int,
}

fn name(text: *const c_char) -> String {
    // SAFETY: the library returns constants, also for numbers out of range.
    unsafe { CStr::from_ptr(text) }.to_string_lossy().into_owned()
}

/// Their names in the file.
pub fn style_key(style: c_int) -> String {
    // SAFETY: a plain number.
    name(unsafe { glyph_style_name(style) })
}

pub fn touch_key(touch: c_int) -> String {
    // SAFETY: a plain number.
    name(unsafe { glyph_touch_name(touch) })
}

impl Look {
    pub fn parse(text: &str) -> Self {
        let value = |key: &str| {
            text.lines().filter_map(|l| l.trim().strip_prefix(key)).next_back().and_then(|v| CString::new(v.trim()).ok())
        };
        // SAFETY: both strings are NUL-terminated and outlive the call.
        unsafe {
            Self {
                style: value("style=").map_or(0, |v| glyph_style_from_name(v.as_ptr())),
                touch: value("touch=").map_or(0, |v| glyph_touch_from_name(v.as_ptr())),
            }
        }
    }

    pub fn render(self) -> String {
        // SAFETY: no pointers go in.
        let (style, touch) = unsafe { (glyph_style_name(self.style), glyph_touch_name(self.touch)) };
        format!("style={}\ntouch={}\n", name(style), name(touch))
    }

    pub fn load(path: &Path) -> Self {
        fs::read_to_string(path).map(|t| Self::parse(&t)).unwrap_or_default()
    }

    /// Whole and renamed over, so the game never reads half a file.
    pub fn save(self, path: &Path) -> io::Result<()> {
        if let Some(dir) = path.parent() {
            fs::create_dir_all(dir)?;
        }
        let part = path.with_extension("conf.new");
        fs::write(&part, self.render())?;
        fs::rename(part, path)
    }

    /// The icon set the game shows with this controller; without one, what it shows before any is used.
    pub fn set(self, pad: Option<&ControllerSnapshot>) -> c_int {
        const OF_STYLE: [c_int; STYLES as usize] = [0, SET_SWITCH, 3, 4, 5, SET_XBOX, 7, 8, SET_PS5, 10, SET_GENERIC, 12];
        match self.style {
            1..STYLES => OF_STYLE[self.style as usize],
            // SAFETY: plain numbers.
            _ => match pad {
                Some(pad) => unsafe { glyph_set_for_device(pad.vid, pad.pid, 0) },
                None if crate::platform::HANDHELD => self.touch_set(),
                None => SET_KEYBOARD,
            },
        }
    }

    pub fn touch_set(self) -> c_int {
        [SET_TOUCH, SET_SWITCH, SET_XBOX, SET_PS5, SET_GENERIC][self.touch.clamp(0, TOUCH_LOOKS - 1) as usize]
    }
}

/// `CELL`×`CELL` RGBA with straight alpha; nothing when the set has no such button.
pub fn icon(set: c_int, glyph: c_int) -> Option<Vec<u8>> {
    let _one = PACK.lock().unwrap_or_else(|e| e.into_inner());
    let mut rgba = vec![0u8; CELL * CELL * 4];
    // SAFETY: the buffer has the size the function writes; it checks both numbers.
    (0..SETS).contains(&set).then(|| unsafe { glyph_icon(set, glyph, rgba.as_mut_ptr()) }).filter(|ok| *ok != 0)?;
    Some(rgba)
}

/// Positions held in the tester.
pub fn held(pad: &ControllerSnapshot) -> Vec<c_int> {
    let mut out: Vec<_> = HELD.iter().filter(|(bit, _)| pad.buttons & bit != 0).map(|(_, g)| *g).collect();
    out.extend((pad.left_trigger > 30).then_some(L2));
    out.extend((pad.right_trigger > 30).then_some(R2));
    out
}

/// Vendor and product inside the GUID SDL gives a USB or Bluetooth controller.
pub fn ids_from_guid(guid: &str) -> (u16, u16) {
    let word = |at: usize| {
        let byte = |i: usize| guid.get(i..i + 2).and_then(|h| u16::from_str_radix(h, 16).ok());
        Some(byte(at)? | byte(at + 2)? << 8)
    };
    match (word(8), word(16)) {
        (Some(vid), Some(pid)) => (vid, pid),
        _ => (0, 0),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_file_round_trips_and_survives_nonsense() {
        for style in 0..STYLES {
            for touch in 0..TOUCH_LOOKS {
                let look = Look { style, touch };
                assert_eq!(Look::parse(&look.render()), look);
            }
        }
        assert_eq!(Look::parse(""), Look::default());
        assert_eq!(Look::parse("style=wii\ntouch=\nstyle"), Look::default());
    }

    #[test]
    fn a_guid_names_the_controller() {
        assert_eq!(ids_from_guid("030000004c050000e60c000011810000"), (0x054C, 0x0CE6));
        assert_eq!(ids_from_guid("á"), (0, 0));
        let pad = |vid, pid| ControllerSnapshot { vid, pid, ..Default::default() };
        let auto = Look::default();
        assert_eq!(auto.set(Some(&pad(0x054C, 0x0CE6))), SET_PS5);
        assert_eq!(auto.set(Some(&pad(0x057E, 0x2009))), SET_SWITCH);
        for joycon in [0x2006, 0x2007, 0x2008] {
            assert_eq!(auto.set(Some(&pad(0x057E, joycon))), 2, "{joycon:x}");
        }
        assert_eq!(auto.set(Some(&pad(0x045E, 0))), SET_XBOX);
        assert_eq!(auto.set(Some(&pad(0, 0))), SET_GENERIC);
        assert_eq!(Look { style: 7, touch: 0 }.set(Some(&pad(0x045E, 0x028E))), 8);
    }

    #[test]
    fn every_style_has_the_buttons_of_the_preview() {
        for style in 1..STYLES {
            let set = Look { style, touch: 0 }.set(None);
            for glyph in [SOUTH, EAST, WEST, NORTH, L1, R1, L2, R2, START, DPAD, STICK] {
                let rgba = icon(set, glyph).unwrap_or_else(|| panic!("set {set} glyph {glyph}"));
                assert!(rgba.chunks(4).any(|p| p[3] > 200), "set {set} glyph {glyph} is empty");
            }
        }
    }
}
