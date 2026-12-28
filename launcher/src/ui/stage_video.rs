//! Splash Hill Zone Act 1, recorded from the game (scripts/gen_stage_video.py), playing
//! behind the first page and in the preview of the performance overlay.

use eframe::egui::{self, Color32, ColorImage, Rect, TextureHandle, TextureOptions, Ui, Vec2};
use std::os::raw::{c_int, c_void};
use std::sync::mpsc::{sync_channel, Receiver};
use std::sync::{Arc, Mutex};
use std::thread::JoinHandle;
use std::time::{Duration, Instant};

/// Smaller on phones, where decoding the other one takes most of a processor core.
#[cfg(any(target_os = "android", switch))]
const VIDEO: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/splash_hill_mobile.m1v"));
#[cfg(not(any(target_os = "android", switch)))]
const VIDEO: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/splash_hill.m1v"));
const FRAME: Duration = Duration::from_nanos(1_000_000_000 / 30);
/// Around where Sonic runs, as a fraction of the width.
const FOCUS: f32 = 0.33;

extern "C" {
    fn stage_video_open(bytes: *const u8, length: usize, width: *mut c_int, height: *mut c_int) -> *mut c_void;
    fn stage_video_next(video: *mut c_void, rgba: *mut u8, stride: c_int) -> c_int;
    fn stage_video_close(video: *mut c_void);
}

struct Decoder {
    video: *mut c_void,
    size: [usize; 2],
}

impl Decoder {
    fn new(bytes: &'static [u8]) -> Option<Self> {
        let (mut width, mut height) = (0, 0);
        let video = unsafe { stage_video_open(bytes.as_ptr(), bytes.len(), &mut width, &mut height) };
        (!video.is_null()).then(|| Self { video, size: [width as usize, height as usize] })
    }

    /// The next frame, and the first one again after the last.
    fn next(&mut self) -> Option<ColorImage> {
        let mut pixels = vec![Color32::BLACK; self.size[0] * self.size[1]];
        let stride = (self.size[0] * 4) as c_int;
        let done = unsafe { stage_video_next(self.video, pixels.as_mut_ptr().cast(), stride) };
        (done != 0).then(|| ColorImage::new(self.size, pixels))
    }
}

impl Drop for Decoder {
    fn drop(&mut self) {
        unsafe { stage_video_close(self.video) }
    }
}

/// The thread that decodes. It waits while two frames are ready, so it rests whenever the
/// video is not shown.
struct Decoding {
    frames: Receiver<ColorImage>,
    thread: JoinHandle<()>,
}

struct Player {
    decoding: Option<Decoding>,
    texture: Option<TextureHandle>,
    due: Instant,
}

impl Player {
    fn decode() -> Option<Decoding> {
        if VIDEO.is_empty() {
            return None; // built without the recording
        }
        let (to, frames) = sync_channel(2);
        let decode = move || {
            let Some(mut decoder) = Decoder::new(VIDEO) else { return };
            while let Some(frame) = decoder.next() {
                if to.send(frame).is_err() {
                    break;
                }
            }
        };
        let thread = std::thread::Builder::new().name("stage-video".into()).spawn(decode).ok()?;
        Some(Decoding { frames, thread })
    }

    /// Ends the decoder and gives its memory back. The last frame stays.
    fn stop(&mut self) {
        if let Some(Decoding { frames, thread }) = self.decoding.take() {
            drop(frames);
            let _ = thread.join();
        }
    }

    fn advance(&mut self, ctx: &egui::Context) {
        let now = Instant::now();
        if self.decoding.is_none() {
            self.decoding = Self::decode();
        }
        let Some(Decoding { frames, .. }) = &self.decoding else { return };
        if now >= self.due {
            let frame = match &self.texture {
                None => frames.recv_timeout(Duration::from_millis(250)).ok(),
                Some(_) => frames.try_recv().ok(),
            };
            if let Some(frame) = frame {
                match &mut self.texture {
                    Some(texture) => texture.set_partial([0, 0], frame, TextureOptions::LINEAR),
                    None => self.texture = Some(ctx.load_texture("stage_video", frame, TextureOptions::LINEAR)),
                }
                // Keep the pace, but do not rush after a pause.
                self.due = (self.due + FRAME).max(now);
            }
        }
        ctx.request_repaint_after(self.due.saturating_duration_since(now).max(Duration::from_millis(2)));
    }
}

/// Fills `room` with the video, which stands still, with no decoder left, unless `playing`.
pub fn paint(ui: &Ui, room: Rect, playing: bool, tint: Color32) {
    let id = egui::Id::unique("stage_video");
    let player = ui.data(|d| d.get_temp::<Arc<Mutex<Player>>>(id)).unwrap_or_else(|| {
        let player = Arc::new(Mutex::new(Player { decoding: None, texture: None, due: Instant::now() }));
        ui.data_mut(|d| d.insert_temp(id, player.clone()));
        player
    });
    let mut player = player.lock().unwrap_or_else(|e| e.into_inner());
    let hidden = ui.input(|i| i.viewport().minimized == Some(true));
    if player.texture.is_none() || (playing && !hidden) {
        player.advance(ui.ctx());
    }
    if !playing {
        player.stop();
    }
    if let Some(texture) = &player.texture {
        ui.painter().image(texture.id(), room, cover(texture.resolution_vec2(), room.size()), tint);
    }
}

/// Ends the decoder: the game opens only when this program has no thread left.
#[cfg(switch)]
pub fn stop(ctx: &egui::Context) {
    if let Some(player) = ctx.data(|d| d.get_temp::<Arc<Mutex<Player>>>(egui::Id::unique("stage_video"))) {
        player.lock().unwrap_or_else(|e| e.into_inner()).stop();
    }
}

/// The part of the picture that fills `room` without stretching it.
fn cover(picture: Vec2, room: Vec2) -> Rect {
    let scale = (room.x / picture.x).max(room.y / picture.y);
    // Rounding can make a part a hair larger than the whole, which clamp() below answers with a panic.
    let part = (room / (picture * scale)).min(Vec2::splat(1.0));
    let left = (FOCUS - part.x * 0.5).clamp(0.0, 1.0 - part.x);
    // Rather the ground than Sonic at the top of a jump.
    Rect::from_min_size(egui::pos2(left, (1.0 - part.y) * 0.25), part)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn video_plays_and_starts_over() {
        for video in [VIDEO, include_bytes!(concat!(env!("OUT_DIR"), "/splash_hill_mobile.m1v"))] {
            if video.is_empty() {
                continue; // built without the recording
            }
            let mut decoder = Decoder::new(video).expect("a video");
            let first = decoder.next().expect("a first frame");
            assert!(first.pixels().iter().all(|p| p.a() == 255));
            let same = |a: &ColorImage, b: &ColorImage| a.pixels() == b.pixels();
            let count = 1 + (1..1000).take_while(|_| !same(&decoder.next().expect("a frame"), &first)).count();
            assert!((90..900).contains(&count), "{count} frames");
        }
    }

    #[test]
    fn stopping_ends_the_decoder_and_playing_starts_it_again() {
        if VIDEO.is_empty() {
            return;
        }
        let ctx = egui::Context::default();
        let mut player = Player { decoding: None, texture: None, due: Instant::now() };
        for _ in 0..2 {
            player.advance(&ctx);
            assert!(player.decoding.is_some() && player.texture.is_some());
            player.stop();
            assert!(player.decoding.is_none() && player.texture.is_some());
        }
    }

    #[test]
    fn video_fills_any_room_without_stretching() {
        let picture = Vec2::new(1600.0, 640.0);
        for room in [Vec2::new(950.0, 300.0), Vec2::new(1600.0, 300.0), Vec2::new(340.0, 230.0), Vec2::new(1280.0, 800.0)] {
            let part = cover(picture, room);
            assert!(part.left() >= 0.0 && part.right() <= 1.001 && part.top() >= -0.001);
            let shown = part.size() * picture;
            assert!((shown.x / shown.y - room.x / room.y).abs() < 0.01);
            assert!(part.left() < FOCUS && part.right() > FOCUS);
        }
    }

    #[test]
    fn video_fills_every_room_whatever_the_rounding() {
        for picture in [Vec2::new(1600.0, 640.0), Vec2::new(1280.0, 512.0), Vec2::new(960.0, 384.0)] {
            for width in (800..12000).map(|w| w as f32 / 3.6) {
                for height in [180.0, 230.0, 300.5, 411.3] {
                    let part = cover(picture, Vec2::new(width, height));
                    assert!(part.left() >= 0.0 && part.right() <= 1.0001, "{width}x{height}");
                }
            }
        }
    }
}
