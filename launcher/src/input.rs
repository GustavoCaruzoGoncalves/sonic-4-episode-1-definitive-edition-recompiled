use libloading::Library;
#[cfg(target_os = "linux")]
use std::ffi::{c_void, CStr};
#[cfg(target_os = "linux")]
use std::sync::Mutex;

#[derive(Debug, Clone, Default)]
pub struct ControllerSnapshot {
    #[allow(dead_code)]
    pub slot: u32,
    pub name: String,
    pub guid: String,
    pub connected: bool,
    pub buttons: u16,
    pub left_trigger: u8,
    pub right_trigger: u8,
    pub thumb_lx: i16,
    pub thumb_ly: i16,
    pub thumb_rx: i16,
    pub thumb_ry: i16,
    pub raw_lx: i16,
    pub raw_ly: i16,
    pub raw_rx: i16,
    pub raw_ry: i16,
    pub event_hz: f32,
    pub poll_age_ms: f32,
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

#[cfg(not(target_os = "linux"))]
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

#[cfg(not(target_os = "linux"))]
#[repr(C)]
#[derive(Default, Clone, Copy)]
struct XInputState {
    dw_packet_number: u32,
    gamepad: XInputGamepad,
}

#[cfg(not(target_os = "linux"))]
type FnXInputGetState = unsafe extern "system" fn(u32, *mut XInputState) -> u32;

pub struct XInputPoller {
    #[cfg(not(target_os = "linux"))]
    _lib: Option<Library>,
    #[cfg(not(target_os = "linux"))]
    get_state: Option<FnXInputGetState>,
    #[cfg(target_os = "linux")]
    linux_pads: Mutex<Option<SdlGamepads>>,
}

#[cfg(target_os = "linux")]
#[repr(C)]
#[derive(Clone, Copy)]
struct SdlJoystickGuid {
    data: [u8; 16],
}

#[cfg(target_os = "linux")]
struct SdlGamepads {
    _lib: Library,
    pump: unsafe extern "C" fn(),
    update: unsafe extern "C" fn(),
    num: unsafe extern "C" fn() -> i32,
    is_gc: unsafe extern "C" fn(i32) -> i32,
    open: unsafe extern "C" fn(i32) -> *mut c_void,
    axis: unsafe extern "C" fn(*mut c_void, i32) -> i16,
    button: unsafe extern "C" fn(*mut c_void, i32) -> u8,
    name: unsafe extern "C" fn(*mut c_void) -> *const i8,
    close: unsafe extern "C" fn(*mut c_void),
    attached: unsafe extern "C" fn(*mut c_void) -> i32,
    joystick_guid: unsafe extern "C" fn(*mut c_void) -> SdlJoystickGuid,
    guid_string: unsafe extern "C" fn(SdlJoystickGuid, *mut i8, i32),
    joystick: unsafe extern "C" fn(*mut c_void) -> *mut c_void,
    pads: Vec<(*mut c_void, String, String)>,
    last_poll: std::time::Instant,
    event_marks: Vec<std::time::Instant>,
    last_axes: [(i16, i16, i16, i16, u16); 4],
}

impl XInputPoller {
    pub fn new() -> Self {
        #[cfg(not(target_os = "linux"))]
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
            #[cfg(not(target_os = "linux"))]
            _lib: None,
            #[cfg(not(target_os = "linux"))]
            get_state: None,
            #[cfg(target_os = "linux")]
            linux_pads: Mutex::new(None),
        }
    }

    pub fn poll_all(&self) -> [ControllerSnapshot; 4] {
        let mut out = [
            ControllerSnapshot {
                slot: 0,
                ..Default::default()
            },
            ControllerSnapshot {
                slot: 1,
                ..Default::default()
            },
            ControllerSnapshot {
                slot: 2,
                ..Default::default()
            },
            ControllerSnapshot {
                slot: 3,
                ..Default::default()
            },
        ];
        #[cfg(target_os = "linux")]
        {
            self.poll_linux(&mut out);
        }
        #[cfg(not(target_os = "linux"))]
        let Some(func) = self.get_state else {
            return out;
        };

        #[cfg(not(target_os = "linux"))]
        for slot in 0..4u32 {
            let mut st = XInputState::default();
            let res = unsafe { func(slot, &mut st) };
            if res == 0 {
                out[slot as usize] = ControllerSnapshot {
                    slot,
                    name: "XInput".to_string(),
                    connected: true,
                    buttons: st.gamepad.w_buttons,
                    left_trigger: st.gamepad.b_left_trigger,
                    right_trigger: st.gamepad.b_right_trigger,
                    thumb_lx: st.gamepad.s_thumb_lx,
                    thumb_ly: st.gamepad.s_thumb_ly,
                    thumb_rx: st.gamepad.s_thumb_rx,
                    thumb_ry: st.gamepad.s_thumb_ry,
                    ..Default::default()
                };
            }
        }
        out
    }

    #[cfg(target_os = "linux")]
    fn poll_linux(&self, out: &mut [ControllerSnapshot; 4]) {
        let Ok(mut slot) = self.linux_pads.lock() else {
            return;
        };
        if slot.is_none() {
            *slot = SdlGamepads::open();
        }
        let Some(sdl) = slot.as_mut() else {
            return;
        };
        sdl.refresh();
        let trigger = |raw: i16| -> u8 {
            if raw <= 0 {
                0
            } else {
                ((raw as u32) * 255 / 32767).min(255) as u8
            }
        };
        let pads: Vec<_> = sdl.pads.iter().take(4).cloned().collect();
        for (index, (pad, name, guid)) in pads.into_iter().enumerate() {
            let axis = |which: i32| unsafe { (sdl.axis)(pad, which) };
            let pressed = |which: i32| unsafe { (sdl.button)(pad, which) != 0 };
            let mut buttons = 0u16;
            let map: &[(i32, u16)] = &[
                (11, 0x0001),
                (12, 0x0002),
                (13, 0x0004),
                (14, 0x0008),
                (6, 0x0010),
                (4, 0x0020),
                (7, 0x0040),
                (8, 0x0080),
                (9, 0x0100),
                (10, 0x0200),
                (0, 0x1000),
                (1, 0x2000),
                (2, 0x4000),
                (3, 0x8000),
            ];
            for &(which, bit) in map {
                if pressed(which) {
                    buttons |= bit;
                }
            }
            let raw_lx = axis(0);
            let raw_ly = axis(1);
            let raw_rx = axis(2);
            let raw_ry = axis(3);
            let sticks_u8 = [raw_lx, raw_ly, raw_rx, raw_ry]
                .iter()
                .all(|v| (0..=255).contains(v))
                && [raw_lx, raw_ly, raw_rx, raw_ry]
                    .iter()
                    .any(|v| (64..=192).contains(v));
            let to_i16 = |raw: i16| -> i16 {
                if sticks_u8 {
                    (((raw as i32) - 128) * 256).clamp(-32768, 32767) as i16
                } else {
                    raw
                }
            };
            let lx = to_i16(raw_lx);
            let ly = to_i16(raw_ly);
            let rx = to_i16(raw_rx);
            let ry = to_i16(raw_ry);
            let sample = (raw_lx, raw_ly, raw_rx, raw_ry, buttons);
            if sdl.last_axes[index] != sample {
                sdl.event_marks.push(std::time::Instant::now());
                sdl.last_axes[index] = sample;
            }
            // Tester UI uses the XInput convention: +X right, +Y up.
            // SDL GameController uses +Y down, so Y is reflected here only.
            out[index] = ControllerSnapshot {
                slot: index as u32,
                name,
                guid,
                connected: true,
                buttons,
                left_trigger: trigger(axis(4)),
                right_trigger: trigger(axis(5)),
                thumb_lx: lx,
                thumb_ly: ly.saturating_neg(),
                thumb_rx: rx,
                thumb_ry: ry.saturating_neg(),
                raw_lx,
                raw_ly,
                raw_rx,
                raw_ry,
                event_hz: 0.0,
                poll_age_ms: 0.0,
            };
        }
        let hz = sdl.event_hz();
        let age = sdl.last_poll.elapsed().as_secs_f32() * 1000.0;
        for snap in out.iter_mut().filter(|s| s.connected) {
            snap.event_hz = hz;
            snap.poll_age_ms = age;
        }
        sdl.last_poll = std::time::Instant::now();
    }
}

#[cfg(target_os = "linux")]
impl SdlGamepads {
    fn open() -> Option<Self> {
        unsafe {
            let lib = Library::new("libSDL2-2.0.so.0").ok()?;
            let set_hint: unsafe extern "C" fn(*const i8, *const i8) -> i32 =
                *lib.get(b"SDL_SetHint\0").ok()?;
            let init: unsafe extern "C" fn(u32) -> i32 = *lib.get(b"SDL_InitSubSystem\0").ok()?;
            let hint = std::ffi::CString::new("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS").ok()?;
            let one = std::ffi::CString::new("1").ok()?;
            set_hint(hint.as_ptr(), one.as_ptr());
            if init(0x0000_2200) != 0 {
                return None;
            }
            let add_mapping: unsafe extern "C" fn(*const i8) -> i32 =
                *lib.get(b"SDL_GameControllerAddMapping\0").ok()?;
            let zikway = std::ffi::CString::new(
                "0300ff0a373500004110000011010000,Zikway HID gamepad,\
                 a:b0,b:b1,x:b3,y:b4,\
                 back:b10,guide:b12,start:b11,leftstick:b13,rightstick:b14,\
                 leftshoulder:b6,rightshoulder:b7,\
                 dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,\
                 leftx:a0,lefty:a1,rightx:a2,righty:a3,\
                 lefttrigger:a5,righttrigger:a4,\
                 platform:Linux,",
            )
            .ok()?;
            add_mapping(zikway.as_ptr());
            Some(Self {
                pump: *lib.get(b"SDL_PumpEvents\0").ok()?,
                update: *lib.get(b"SDL_GameControllerUpdate\0").ok()?,
                num: *lib.get(b"SDL_NumJoysticks\0").ok()?,
                is_gc: *lib.get(b"SDL_IsGameController\0").ok()?,
                open: *lib.get(b"SDL_GameControllerOpen\0").ok()?,
                axis: *lib.get(b"SDL_GameControllerGetAxis\0").ok()?,
                button: *lib.get(b"SDL_GameControllerGetButton\0").ok()?,
                name: *lib.get(b"SDL_GameControllerName\0").ok()?,
                close: *lib.get(b"SDL_GameControllerClose\0").ok()?,
                attached: *lib.get(b"SDL_GameControllerGetAttached\0").ok()?,
                joystick_guid: *lib.get(b"SDL_JoystickGetGUID\0").ok()?,
                guid_string: *lib.get(b"SDL_JoystickGetGUIDString\0").ok()?,
                joystick: *lib.get(b"SDL_GameControllerGetJoystick\0").ok()?,
                _lib: lib,
                pads: Vec::new(),
                last_poll: std::time::Instant::now(),
                event_marks: Vec::new(),
                last_axes: [(0, 0, 0, 0, 0); 4],
            })
        }
    }

    fn event_hz(&mut self) -> f32 {
        let now = std::time::Instant::now();
        self.event_marks
            .retain(|mark| now.duration_since(*mark).as_secs_f32() <= 1.0);
        self.event_marks.len() as f32
    }

    fn refresh(&mut self) {
        unsafe {
            (self.pump)();
            (self.update)();
        }
        let mut detached = Vec::new();
        self.pads.retain(|(pad, _, _)| {
            let live = unsafe { (self.attached)(*pad) } != 0;
            if !live {
                detached.push(*pad);
            }
            live
        });
        for pad in detached {
            unsafe { (self.close)(pad) };
        }
        let count = unsafe { (self.num)() }.clamp(0, 16);
        for index in 0..count {
            if self.pads.len() >= 4 {
                break;
            }
            if unsafe { (self.is_gc)(index) } == 0 {
                continue;
            }
            let pad = unsafe { (self.open)(index) };
            if pad.is_null() {
                continue;
            }
            let already = self.pads.iter().any(|(open, _, _)| *open == pad);
            if already {
                // SDL_GameControllerOpen increments the refcount even when the
                // same pointer is already tracked. Drop the extra reference.
                unsafe { (self.close)(pad) };
                continue;
            }
            let name = unsafe { (self.name)(pad) };
            let name = if name.is_null() {
                crate::i18n::tf("input.unnamed", &[("index", &index.to_string())])
            } else {
                unsafe { CStr::from_ptr(name) }.to_string_lossy().into_owned()
            };
            let mut guid_buf = [0i8; 40];
            let joy = unsafe { (self.joystick)(pad) };
            if !joy.is_null() {
                let guid = unsafe { (self.joystick_guid)(joy) };
                unsafe { (self.guid_string)(guid, guid_buf.as_mut_ptr(), guid_buf.len() as i32) };
            }
            let guid = unsafe { CStr::from_ptr(guid_buf.as_ptr()) }
                .to_string_lossy()
                .into_owned();
            self.pads.push((pad, name, guid));
        }
    }
}

#[cfg(target_os = "linux")]
impl Drop for SdlGamepads {
    fn drop(&mut self) {
        for (pad, _, _) in self.pads.drain(..) {
            unsafe { (self.close)(pad) };
        }
    }
}
