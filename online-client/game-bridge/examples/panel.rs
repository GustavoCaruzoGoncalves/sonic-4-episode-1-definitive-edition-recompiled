//! Drives the panel as the game does and keeps what it shows, to look at it without a game.
//!   panel DIR SERVER GAMEDATA DESCRIPTION OUT STEP...
//! Steps: open:N  key names (down, confirm...)  text:abc  wait:MS  shot:NAME
use sonic4_online::panel;
use std::ffi::CString;
use std::time::Duration;

fn shot(sheet: &mut [u32], path: &str) {
    let (w, h) = (panel::SHEET_W, panel::SHEET_H);
    unsafe { sonic4_online::s4on_sheet(sheet.as_mut_ptr()) };
    // On a sky blue, as the title screen has it.
    let mut out = Vec::with_capacity(w * h * 3);
    for p in sheet.iter() {
        let [a, r, g, b] = u32::from_be(*p).to_be_bytes().map(u32::from);
        for (c, back) in [(r, 40), (g, 110), (b, 200)] {
            out.push(((c * a + back * (255 - a)) / 255) as u8);
        }
    }
    let mut e = png::Encoder::new(std::fs::File::create(path).unwrap(), w as u32, h as u32);
    e.set_color(png::ColorType::Rgb);
    e.write_header().unwrap().write_image_data(&out).unwrap();
}

fn main() {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let c = |s: &str| CString::new(s).unwrap();
    let version = c("example");
    unsafe {
        sonic4_online::s4on_start(c(&a[0]).as_ptr(), c(&a[1]).as_ptr(), version.as_ptr(), c(&a[2]).as_ptr());
        sonic4_online::s4on_panel_start(c(&a[3]).as_ptr());
    }
    let pause = |ms| std::thread::sleep(Duration::from_millis(ms));
    let mut sheet = vec![0u32; panel::SHEET_W * panel::SHEET_H];
    pause(300);
    for step in &a[5..] {
        let (name, value) = step.split_once(':').unwrap_or((step, ""));
        match name {
            "open" => sonic4_online::s4on_panel_open(value.parse().unwrap()),
            "text" => unsafe { sonic4_online::s4on_panel_text(c(&value.replace("\\n", "\n")).as_ptr()) },
            "wait" => pause(value.parse().unwrap()),
            "shot" => {
                pause(500);
                let started = std::time::Instant::now();
                shot(&mut sheet, &format!("{}/{value}.png", a[4]));
                println!("{value}: state {} badge {} ({:?})", sonic4_online::s4on_panel_state(), sonic4_online::s4on_badge_width(), started.elapsed());
            }
            key => {
                let keys = ["up", "down", "left", "right", "confirm", "back", "delete", "shift", "done"];
                sonic4_online::s4on_panel_key(keys.iter().position(|k| *k == key).expect("a key") as u32);
                pause(60);
            }
        }
    }
    let mut out = [0i8; 128];
    let epoch = unsafe { sonic4_online::s4on_profile(out.as_mut_ptr().cast(), 128) };
    let path = |b: &[i8]| b.iter().take_while(|c| **c != 0).map(|c| *c as u8 as char).collect::<String>();
    print!("profile '{}' epoch {epoch} ", path(&out));
    unsafe { sonic4_online::s4on_save_path(out.as_mut_ptr().cast(), 128) };
    println!("save '{}'", path(&out));
}
