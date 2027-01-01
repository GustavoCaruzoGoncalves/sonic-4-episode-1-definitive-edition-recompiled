//! The launcher's window on the Nintendo Switch: one full-screen picture, drawn by egui with
//! OpenGL ES (Mesa on libnx), driven by the controller and the touch screen.

use egui::{Event, Key, Modifiers, Pos2, Rect, Vec2};
use nx_eframe::{App, CreationContext, Frame};
use sonic4_launcher::app::LauncherApp;
use sonic4_launcher::platform::switch;
use sonic4_launcher::ui::{pad_nav, theme};
use sonic4_launcher::{config::LauncherConfig, i18n, paths::AppPaths};
use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::sync::Arc;
use std::time::{Duration, Instant};

#[repr(C)]
#[derive(Clone, Copy, Default)]
struct Input {
    held: u64,
    axes: [i32; 4],
    touched: c_int,
    x: f32,
    y: f32,
}

extern "C" {
    fn nxl_frame(input: *mut Input) -> c_int;
    fn nxl_video_open() -> c_int;
    fn nxl_gl(name: *const c_char) -> *const c_void;
    fn nxl_video_size(w: *mut c_int, h: *mut c_int);
    fn nxl_present();
    fn nxl_video_close();
    fn nxl_font(which: c_int, size: *mut u32) -> *const u8;
    fn nxl_keyboard(header: *const c_char, text: *const c_char, password: c_int, limit: c_int, out: *mut c_char, size: usize) -> c_int;
    fn nxl_open_next(path: *const c_char, args: *const c_char) -> c_int;
    fn nxl_threads() -> c_int;
    fn nxl_awake(on: c_int);
}

// HidNpadButton
const A: u64 = 1 << 0;
const B: u64 = 1 << 1;
const L: u64 = 1 << 6;
const R: u64 = 1 << 7;
const ZL: u64 = 1 << 8;
const ZR: u64 = 1 << 9;
const PLUS: u64 = 1 << 10;
const LEFT: u64 = 1 << 12;
const UP: u64 = 1 << 13;
const RIGHT: u64 = 1 << 14;
const DOWN: u64 = 1 << 15;
const ARROWS: [(u64, Key); 4] = [(UP, Key::ArrowUp), (DOWN, Key::ArrowDown), (LEFT, Key::ArrowLeft), (RIGHT, Key::ArrowRight)];

const STICK: i32 = 16000;
const REPEAT_FIRST: Duration = Duration::from_millis(380);
const REPEAT_NEXT: Duration = Duration::from_millis(75);

struct Controls {
    held: u64,
    repeat_at: Instant,
    touch: Option<Pos2>,
    active: bool,
}

fn key(key: Key, pressed: bool) -> Event {
    Event::Key { key, physical_key: None, pressed, repeat: false, modifiers: Modifiers::NONE }
}

impl Controls {
    fn new() -> Self {
        Self { held: 0, repeat_at: Instant::now(), touch: None, active: true }
    }

    /// egui events for this frame, and what `pad_nav` handles itself.
    fn read(&mut self, input: &Input, ctx: &egui::Context, size: Vec2, dt: f32) -> (Vec<Event>, pad_nav::Pressed) {
        let mut events = Vec::new();
        let mut held = input.held;
        // The left stick is a second directional pad: the stronger axis counts.
        let (x, y) = (input.axes[0], input.axes[1]);
        if x.abs().max(y.abs()) > STICK {
            held |= match (x.abs() > y.abs(), x > 0, y > 0) {
                (true, true, _) => RIGHT,
                (true, false, _) => LEFT,
                (_, _, true) => UP,
                _ => DOWN,
            };
        }
        let down = held & !self.held;
        let up = self.held & !held;
        self.held = held;
        let now = Instant::now();
        let any = UP | DOWN | LEFT | RIGHT;
        let repeat = if down & any != 0 {
            self.repeat_at = now + REPEAT_FIRST;
            down
        } else if held & any != 0 && now >= self.repeat_at {
            self.repeat_at = now + REPEAT_NEXT;
            held
        } else {
            0
        };
        for (button, arrow) in ARROWS {
            if repeat & button != 0 {
                events.push(key(arrow, true));
                events.push(key(arrow, false));
            }
        }
        for (mask, pressed) in [(down, true), (up, false)] {
            if mask & A != 0 {
                events.push(key(Key::Enter, pressed));
            }
        }
        if down & B != 0 {
            // An open list closes first; otherwise the launcher decides what "back" is.
            if egui::Popup::is_any_open(ctx) {
                egui::Popup::close_all(ctx);
            } else {
                switch::press_back();
            }
        }
        let right = input.axes[3];
        let scroll = if right.abs() > 6000 { right as f32 / 32767.0 * 1100.0 * dt } else { 0.0 };
        if down != 0 || scroll != 0.0 {
            self.active = true;
        }

        let touch = (input.touched != 0).then(|| Pos2::new(input.x * size.x, input.y * size.y));
        let button = |pos, pressed| Event::PointerButton { pos, button: egui::PointerButton::Primary, pressed, modifiers: Modifiers::NONE };
        match (self.touch, touch) {
            (None, Some(pos)) => {
                self.active = false;
                events.extend([Event::PointerMoved(pos), button(pos, true)]);
            }
            (Some(old), Some(pos)) if old != pos => events.push(Event::PointerMoved(pos)),
            (Some(old), None) => events.extend([button(old, false), Event::PointerGone]),
            _ => {}
        }
        self.touch = touch;

        let pair = |minus: u64, plus: u64| (down & plus != 0) as i32 - (down & minus != 0) as i32;
        let pressed = pad_nav::Pressed {
            area: pair(L, R),
            page: pair(ZL, ZR),
            plus: down & PLUS != 0,
            scroll,
            active: self.active,
        };
        (events, pressed)
    }
}

/// Inter for the interface, the console's fonts for the other scripts and the buttons.
fn install_fonts(ctx: &egui::Context) {
    let mut fonts = theme::fonts();
    let names = ["nintendo_ext", "nx_standard", "nx_zh_cn", "nx_zh_cn_ext", "nx_zh_tw", "nx_ko"];
    let mut loaded = Vec::new();
    for (which, name) in names.iter().enumerate() {
        let mut size = 0u32;
        // SAFETY: the font stays mapped until the program closes the service at its very end.
        let bytes: &'static [u8] = unsafe {
            let at = nxl_font(which as c_int, &mut size);
            if at.is_null() {
                eprintln!("[launcher] no font {name}");
                continue;
            }
            std::slice::from_raw_parts(at, size as usize)
        };
        let mut font = egui::FontData::from_static(bytes);
        if which == 0 {
            // The button symbols stand higher than the text beside them.
            font.tweak.y_offset_factor = 0.2;
        }
        fonts.font_data.insert((*name).into(), Arc::new(font));
        loaded.push((*name).to_string());
    }
    for list in fonts.families.values_mut() {
        list.extend(loaded.iter().filter(|n| *n != "nintendo_ext").cloned());
    }
    fonts.families.insert(pad_nav::symbols(), loaded);
    ctx.set_fonts(fonts);
}

fn ask_text(request: switch::TextRequest) {
    let clean = |s: &str| CString::new(s.replace('\0', "")).unwrap_or_default();
    let mut out = vec![0u8; 8192];
    // SAFETY: the texts live through the call and `out` has the size that is passed.
    let accepted = unsafe {
        nxl_keyboard(clean(&request.hint).as_ptr(), clean(&request.value).as_ptr(), request.password as c_int, 500, out.as_mut_ptr().cast(), out.len())
    };
    if accepted != 0 {
        let end = out.iter().position(|b| *b == 0).unwrap_or(0);
        switch::finish_edit(request.id, String::from_utf8_lossy(&out[..end]).into_owned());
    }
}

/// True when everything of this program has ended and the loader will open `program`.
fn hand_over(program: std::path::PathBuf, args: &CStr) -> Result<(), String> {
    // Work in progress, such as a request to the server, gets a moment to finish.
    let limit = Instant::now() + Duration::from_secs(20);
    while unsafe { nxl_threads() } > 0 {
        if Instant::now() > limit {
            eprintln!("[launcher] {} threads did not end", unsafe { nxl_threads() });
            return Err(i18n::t("launch.busy_switch"));
        }
        std::thread::sleep(Duration::from_millis(20));
    }
    let path = CString::new(program.to_string_lossy().into_owned()).unwrap_or_default();
    match unsafe { nxl_open_next(path.as_ptr(), args.as_ptr()) } {
        0 => Ok(()),
        _ => Err(i18n::tf("launch.start_fail", &[("err", "envSetNextLoad")])),
    }
}

/// 1: the loader opens the game next. 0: the launcher was closed.
/// An update being downloaded or installed, or a game being imported.
fn working(app: &LauncherApp) -> bool {
    use sonic4_launcher::updater::UpdateStatus::{Downloading, Installing, Verifying};
    matches!(app.updates.snapshot().status, Downloading | Verifying | Installing) || app.wizard.handle.as_ref().is_some_and(|h| h.progress.lock().is_ok_and(|p| p.running))
}

#[no_mangle]
pub extern "C" fn nxl_launcher_main(_dev: c_int) -> c_int {
    std::panic::set_hook(Box::new(|info| eprintln!("[launcher] panic: {info}")));
    if unsafe { nxl_video_open() } == 0 {
        eprintln!("[launcher] no OpenGL");
        return 0;
    }
    let start = Instant::now();
    // SAFETY: the context was just made current on this thread and stays so.
    let gl = Arc::new(unsafe {
        glow::Context::from_loader_function(|name| CString::new(name).map_or(std::ptr::null(), |n| nxl_gl(n.as_ptr())))
    });
    let mut painter = match egui_glow::Painter::new(gl, "", None, false) {
        Ok(painter) => painter,
        Err(e) => {
            eprintln!("[launcher] painter: {e}");
            return 0;
        }
    };
    let paths = AppPaths::new(AppPaths::default_data_root());
    switch::choose_user(&paths.config_dir());
    let (config, _) = LauncherConfig::load_or_default(&paths.config_file());
    i18n::set_language(&config.language.unwrap_or_else(i18n::detect_os_language));

    let ctx = egui::Context::default();
    install_fonts(&ctx);
    let mut app = LauncherApp::new(&CreationContext::new(ctx.clone()));
    eprintln!("[launcher] ready in {} ms", start.elapsed().as_millis());

    let mut controls = Controls::new();
    let mut awake = false;
    unsafe { nxl_awake(0) };
    let mut last = Instant::now();
    let (mut frames, mut worst, mut work, mut mark) = (0u32, 0f32, 0f32, Instant::now());
    let next = loop {
        let mut input = Input::default();
        if unsafe { nxl_frame(&mut input) } == 0 {
            break false;
        }
        let begin = Instant::now();
        let dt = begin.duration_since(last).as_secs_f32().min(0.1);
        last = begin;
        let (mut w, mut h) = (0, 0);
        unsafe { nxl_video_size(&mut w, &mut h) };
        // About the size of a phone's text in the hands, and readable from the sofa.
        let scale = if h > 720 { 2.0 } else { 1.5 };
        let size = Vec2::new(w as f32, h as f32) / scale;
        let (events, pressed) = controls.read(&input, &ctx, size, dt);
        pad_nav::set(&ctx, pressed);

        let mut raw = egui::RawInput {
            screen_rect: Some(Rect::from_min_size(Pos2::ZERO, size)),
            max_texture_side: Some(painter.max_texture_side()),
            time: Some(start.elapsed().as_secs_f64()),
            predicted_dt: 1.0 / 60.0,
            events,
            focused: true,
            ..Default::default()
        };
        raw.viewports.entry(egui::ViewportId::ROOT).or_default().native_pixels_per_point = Some(scale);
        app.raw_input_hook(&ctx, &mut raw);
        let mut frame = Frame::default();
        let mut output = ctx.run_ui(raw, |ui| app.ui(ui, &mut frame));
        let shapes = ctx.tessellate(output.shapes, output.pixels_per_point);
        let pixels = [w as u32, h as u32];
        painter.clear(pixels, app.clear_color(&ctx.global_style().visuals));
        painter.paint_and_update_textures(pixels, output.pixels_per_point, &shapes, &mut output.textures_delta);
        // Long work without a touch: the console would go to sleep and stop it halfway.
        let busy = working(&app);
        if busy != awake {
            awake = busy;
            unsafe { nxl_awake(busy as c_int) };
        }
        let took = begin.elapsed().as_secs_f32() * 1000.0;
        unsafe { nxl_present() };

        frames += 1;
        worst = worst.max(took);
        work += took;
        if mark.elapsed() >= Duration::from_secs(5) {
            let fps = frames as f32 / mark.elapsed().as_secs_f32();
            eprintln!("[launcher] {fps:.1} fps, cpu {:.2} ms (worst {worst:.1}), page {:?}", work / frames as f32, app.active_tab);
            (frames, worst, work, mark) = (0, 0.0, 0.0, Instant::now());
        }

        let requests = switch::take_requests();
        if let Some(request) = requests.text {
            ask_text(request);
        }
        if requests.quit {
            break false;
        }
        if requests.restart {
            sonic4_launcher::ui::stage_video::stop(&ctx);
            switch::keep_user(&paths.config_dir(), true);
            match hand_over(switch::launcher_program(), c"") {
                Ok(()) => break true,
                // The new version is in place all the same; it opens next time.
                Err(why) => switch::report_failure(why),
            }
        }
        if requests.start_game {
            sonic4_launcher::ui::stage_video::stop(&ctx);
            switch::keep_user(&paths.config_dir(), false);
            match hand_over(switch::installed_program(), c"play restart") {
                Ok(()) => break true,
                Err(why) => {
                    app.launch_failed();
                    switch::report_failure(why);
                }
            }
        }
    };
    if next {
        painter.destroy();
        drop(app);
        drop(ctx);
        unsafe { nxl_video_close() };
    }
    next as c_int
}
