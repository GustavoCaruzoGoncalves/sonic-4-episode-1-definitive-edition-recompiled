use libloading::Library;

#[derive(Debug, Clone, Default)]
pub struct ControllerSnapshot {
    pub slot: u32,
    pub connected: bool,
    pub buttons: u16,
    pub left_trigger: u8,
    pub right_trigger: u8,
    pub thumb_lx: i16,
    pub thumb_ly: i16,
    pub thumb_rx: i16,
    pub thumb_ry: i16,
}

impl ControllerSnapshot {
    pub fn pressed_labels(&self) -> Vec<&'static str> {
        let mut out = Vec::new();
        let pairs: &[(u16, &str)] = &[
            (0x0001, "D-Up"),
            (0x0002, "D-Down"),
            (0x0004, "D-Left"),
            (0x0008, "D-Right"),
            (0x0010, "Start"),
            (0x0020, "Back/Select"),
            (0x0040, "L3"),
            (0x0080, "R3"),
            (0x0100, "L1/LB"),
            (0x0200, "R1/RB"),
            (0x1000, "A / Cross"),
            (0x2000, "B / Circle"),
            (0x4000, "X / Square"),
            (0x8000, "Y / Triangle"),
        ];
        for &(mask, name) in pairs {
            if (self.buttons & mask) != 0 {
                out.push(name);
            }
        }
        out
    }
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
struct XInputGamepad {
    w_buttons: u16,
    b_left_trigger: u8,
    b_right_trigger: u8,
    s_thumb_lx: i16,
    s_thumb_ly: i16,
    s_thumb_rx: i16,
    s_thumb_ry: i16,
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
struct XInputState {
    dw_packet_number: u32,
    gamepad: XInputGamepad,
}

type FnXInputGetState = unsafe extern "system" fn(u32, *mut XInputState) -> u32;

pub struct XInputPoller {
    _lib: Option<Library>,
    get_state: Option<FnXInputGetState>,
}

impl XInputPoller {
    pub fn new() -> Self {
        unsafe {
            for dll in ["xinput1_4.dll", "xinput9_1_0.dll", "xinput1_3.dll"] {
                if let Ok(lib) = Library::new(dll) {
                    if let Ok(sym) = lib.get::<FnXInputGetState>(b"XInputGetState\0") {
                        let func = *sym;
                        return Self {
                            _lib: Some(lib),
                            get_state: Some(func),
                        };
                    }
                }
            }
        }
        Self {
            _lib: None,
            get_state: None,
        }
    }

    pub fn poll_all(&self) -> [ControllerSnapshot; 4] {
        let mut out = [
            ControllerSnapshot { slot: 0, ..Default::default() },
            ControllerSnapshot { slot: 1, ..Default::default() },
            ControllerSnapshot { slot: 2, ..Default::default() },
            ControllerSnapshot { slot: 3, ..Default::default() },
        ];
        let Some(func) = self.get_state else {
            return out;
        };

        for slot in 0..4u32 {
            let mut st = XInputState::default();
            let res = unsafe { func(slot, &mut st) };
            if res == 0 {
                out[slot as usize] = ControllerSnapshot {
                    slot,
                    connected: true,
                    buttons: st.gamepad.w_buttons,
                    left_trigger: st.gamepad.b_left_trigger,
                    right_trigger: st.gamepad.b_right_trigger,
                    thumb_lx: st.gamepad.s_thumb_lx,
                    thumb_ly: st.gamepad.s_thumb_ly,
                    thumb_rx: st.gamepad.s_thumb_rx,
                    thumb_ry: st.gamepad.s_thumb_ry,
                };
            }
        }
        out
    }
}
