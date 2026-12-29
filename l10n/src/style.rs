//! Looks of the game's lettering, measured on the original textures.

use std::borrow::Cow;

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Role {
    Body,
    Ui,
    Heavy,
}

type Rgb = u32;

#[derive(Clone, Copy)]
pub enum Layer {
    /// dx, dy, grow, blur, colour, opacity
    Shadow(i32, i32, f32, f32, Rgb, f32),
    /// grow, blur, colour, gain
    Glow(f32, f32, Rgb, f32),
    /// grow, colour
    Outline(f32, Rgb),
    /// colour stops from the cap line (0) to the baseline (1)
    Fill(&'static [(f32, Rgb)]),
}
use Layer::*;

pub struct Style {
    pub role: Role,
    /// Height of a capital letter in pixels.
    pub cap: f32,
    pub skew: f32,
    /// Horizontal scale before any fitting.
    pub wide: f32,
    pub layers: Cow<'static, [Layer]>,
}

impl Style {
    /// The same look, `k` times as large.
    pub fn scaled(&self, k: f32) -> Style {
        let whole = |v: i32| (v as f32 * k).round() as i32;
        let layers = self.layers.iter().map(|l| match *l {
            Shadow(dx, dy, grow, blur, rgb, a) => Shadow(whole(dx), whole(dy), grow * k, blur * k, rgb, a),
            Glow(grow, blur, rgb, gain) => Glow(grow * k, blur * k, rgb, gain),
            Outline(grow, rgb) => Outline(grow * k, rgb),
            Fill(stops) => Fill(stops),
        });
        Style { cap: self.cap * k, layers: layers.collect(), ..*self }
    }
}

const GOLD: &[(f32, Rgb)] =
    &[(0.0, 0xfce845), (0.40, 0xfcf060), (0.50, 0xfeff95), (0.52, 0xfcd41c), (1.0, 0xffc000)];
const SILVER: &[(f32, Rgb)] =
    &[(0.0, 0xffffff), (0.42, 0xffffff), (0.52, 0xd6d6d6), (1.0, 0xb4b4b4)];
const RED: &[(f32, Rgb)] =
    &[(0.0, 0xff4f45), (0.40, 0xff5a50), (0.50, 0xf0625a), (0.52, 0xd8302a), (1.0, 0xa00808)];
const STEEL: &[(f32, Rgb)] =
    &[(0.0, 0x9cb0c4), (0.30, 0x94a8b8), (0.50, 0x2c3844), (0.60, 0x101418), (1.0, 0x000000)];
const BLUE: &[(f32, Rgb)] = &[(0.0, 0x5ae8ff), (0.35, 0x4cc0f8), (0.6, 0x2468d8), (1.0, 0x1034a0)];
const DROP: Layer = Shadow(3, 3, 1.4, 0.5, 0x000000, 0.92);
const EDGE: Layer = Outline(1.7, 0x202024);

pub fn style(name: &str) -> Option<Style> {
    let s = |role, cap, skew, wide, layers: &'static [Layer]| Some(Style { role, cap, skew, wide, layers: layers.into() });
    use Role::*;
    const WHITE: Layer = Fill(&[(0.0, 0xffffff)]);
    match name {
        "body" => s(Body, 16.5, 0.0, 1.0, &[WHITE]),
        "body_shadow" => {
            s(Body, 16.0, 0.0, 1.0, &[Shadow(1, 1, 0.8, 0.8, 0x000000, 0.75), WHITE])
        }
        "small_shadow" => {
            s(Body, 14.0, 0.0, 1.0, &[Shadow(1, 1, 0.8, 0.8, 0x000000, 0.75), WHITE])
        }
        "obi" => s(Body, 16.0, 0.0, 1.0, &[Glow(0.9, 0.4, 0x303038, 0.8), Fill(&[(0.0, 0xf7f7f7)])]),
        "act_name" => s(Body, 14.0, 0.2, 1.0, &[WHITE]),
        "yes_on" => s(Ui, 18.0, 0.0, 1.0, &[Glow(1.0, 1.0, 0xc89800, 0.5), Fill(&[(0.0, 0xffeb00)])]),
        "yes_off" => s(Ui, 18.0, 0.0, 1.0, &[Fill(&[(0.0, 0x848284)])]),
        "back" => s(Ui, 13.5, 0.0, 0.95, &[Glow(1.4, 0.5, 0x202020, 1.0), WHITE]),
        "menu_off" => s(Ui, 17.5, 0.0, 1.0, &[Fill(&[(0.0, 0x9c9a9c)])]),
        "menu_on" => s(Ui, 17.5, 0.0, 1.0, &[Outline(2.6, 0x0061e7), WHITE]),
        "option_on" => s(
            Ui,
            20.0,
            0.0,
            1.0,
            &[Glow(2.0, 1.8, 0x00a4ec, 1.3), WHITE],
        ),
        "option_off" => s(Ui, 20.0, 0.0, 1.0, &[Fill(&[(0.0, 0x7b7d84)])]),
        "pause_off" => s(Ui, 14.5, 0.0, 0.95, &[Glow(1.3, 0.5, 0x243848, 1.0), Fill(&[(0.0, 0xa8aeb4)])]),
        "pause_on" => s(Ui, 14.5, 0.0, 0.95, &[Glow(1.5, 0.6, 0xd17800, 1.4), WHITE]),
        "pause_title" => s(Heavy, 12.0, 0.0, 1.15, &[Fill(&[(0.0, 0xf7f7f7)])]),
        "title_dark" => {
            s(Ui, 18.5, 0.0, 0.95, &[Shadow(1, 1, 0.3, 0.9, 0x404040, 0.45), Fill(&[(0.0, 0x181818)])])
        }
        "label" => s(Ui, 16.5, 0.0, 0.95, &[WHITE]),
        "label_small" => s(Ui, 15.0, 0.0, 0.95, &[WHITE]),
        "black" => {
            s(Ui, 16.5, 0.0, 0.95, &[Shadow(1, 1, 0.3, 0.9, 0x404040, 0.5), Fill(&[(0.0, 0x000000)])])
        }
        "navy_yellow" => s(
            Ui,
            16.5,
            0.0,
            0.95,
            &[Shadow(1, 1, 2.0, 0.8, 0x000000, 0.5), Outline(2.2, 0x001439), Fill(&[(0.0, 0xfff000)])],
        ),
        "manual_title" => {
            s(Ui, 17.5, 0.0, 0.95, &[Shadow(1, 1, 1.0, 1.0, 0x101010, 0.8), Fill(&[(0.0, 0xffff00)])])
        }
        "manual_head" => s(
            Ui,
            37.0,
            0.0,
            0.95,
            &[Shadow(0, 5, 3.0, 1.0, 0x1c1c24, 0.85), Outline(3.6, 0x00205a), WHITE],
        ),
        "choice_on" => s(Ui, 29.0, 0.0, 0.95, &[Glow(2.4, 2.2, 0x8a4600, 1.3), Fill(&[(0.0, 0xffe321)])]),
        "choice_off" => s(Ui, 26.5, 0.0, 0.93, &[Fill(&[(0.0, 0x5a51c6)])]),
        "next" => s(Ui, 16.0, 0.0, 0.95, &[Shadow(1, 1, 0.6, 0.8, 0x000000, 0.6), WHITE]),
        "act_title" => s(Ui, 24.0, 0.0, 0.92, &[Glow(1.8, 0.8, 0x1c1c28, 1.2), WHITE]),
        "act_word" => s(Heavy, 9.5, 0.0, 1.1, &[WHITE]),
        "stage_word" => s(Heavy, 9.5, 0.2, 1.0, &[WHITE]),
        "chart" => s(Heavy, 12.5, 0.0, 1.0, &[Fill(&[(0.0, 0x8cdbff)])]),
        "mode_small" => s(Ui, 11.0, 0.0, 0.92, &[Fill(&[(0.0, 0x313431)])]),
        "index" => s(Body, 14.5, 0.0, 1.0, &[Fill(&[(0.0, 0x313431)])]),
        "tab_dark" => s(Body, 11.5, 0.0, 1.0, &[Fill(&[(0.0, 0x313431)])]),
        "tab_blue" => s(Body, 11.5, 0.0, 1.0, &[Fill(&[(0.0, 0x00349c)])]),
        "tab_white" => s(Body, 11.5, 0.0, 1.0, &[WHITE]),
        "region" => s(Body, 12.0, 0.0, 1.0, &[WHITE]),
        "rank_caps" => s(Ui, 11.5, 0.0, 1.1, &[Fill(&[(0.0, 0xf7f7f7)])]),
        "rank_stage" => s(Ui, 14.0, 0.0, 1.05, &[WHITE]),
        "boss_off" => s(Heavy, 14.5, 0.0, 1.0, &[Fill(&[(0.0, 0xe7c329)])]),
        "boss_on" => s(Heavy, 21.0, 0.0, 0.9, &[Glow(1.4, 1.4, 0xb4b088, 1.3), WHITE]),
        "rank_player" => s(Body, 15.0, 0.0, 1.0, &[Glow(1.2, 0.6, 0x202020, 1.0), WHITE]),
        "mode_big" => s(
            Ui,
            15.5,
            0.0,
            0.92,
            &[Shadow(1, 1, 2.4, 0.8, 0x202020, 0.6), Outline(2.3, 0xffffff), Fill(&[(0.0, 0x000000)])],
        ),
        "loading" => s(Heavy, 18.0, 0.0, 1.0, &[Glow(1.4, 1.4, 0xb4b088, 1.3), WHITE]),
        "press" => s(
            Ui,
            16.5,
            0.0,
            0.95,
            &[
                Outline(4.6, 0xffffff),
                Outline(2.9, 0x000000),
                Fill(&[(0.0, 0xf0a818), (0.45, 0xffff00), (1.0, 0xe8a018)]),
            ],
        ),
        "ending" => s(
            Ui,
            26.5,
            0.0,
            0.95,
            &[Glow(4.0, 1.5, 0x5038b0, 1.3), Outline(2.3, 0xe4dcf4), Fill(&[(0.0, 0x000000)])],
        ),
        "hud_time" => s(
            Heavy,
            20.0,
            0.0,
            0.95,
            &[
                Outline(2.4, 0xffffff),
                Fill(&[(0.0, 0x40c8f8), (0.35, 0x2090e8), (0.5, 0x0820a8), (1.0, 0x1050d0)]),
            ],
        ),
        "over_gold" => s(
            Heavy,
            46.0,
            0.2,
            1.0,
            &[
                Shadow(3, 3, 3.6, 0.5, 0x000000, 1.0),
                Outline(3.4, 0xffffff),
                Fill(&[(0.0, 0xffc800), (0.42, 0xf0b400), (0.5, 0xd09000), (1.0, 0x8c5000)]),
            ],
        ),
        "over_purple" => s(
            Heavy,
            46.0,
            0.2,
            1.0,
            &[
                Shadow(3, 3, 3.6, 0.5, 0x000000, 1.0),
                Outline(3.4, 0xffffff),
                Fill(&[(0.0, 0x7848f0), (0.35, 0x8c60f8), (0.42, 0x4c20c0), (1.0, 0x240878)]),
            ],
        ),
        "gold" => s(Heavy, 43.0, 0.2, 1.0, &[DROP, EDGE, Fill(GOLD)]),
        "gold_mid" => s(Heavy, 38.0, 0.2, 1.0, &[DROP, EDGE, Fill(GOLD)]),
        "gold_small" => s(Heavy, 24.0, 0.0, 1.0, &[DROP, EDGE, Fill(GOLD)]),
        "gold_big" => s(Heavy, 60.0, 0.2, 1.0, &[DROP, EDGE, Fill(GOLD)]),
        "gold_list" => s(Heavy, 18.0, 0.0, 1.0, &[Shadow(2, 2, 1.4, 0.5, 0x000000, 0.92), EDGE, Fill(GOLD)]),
        "silver" => s(Heavy, 43.0, 0.2, 1.0, &[DROP, EDGE, Fill(SILVER)]),
        "silver_mid" => s(Heavy, 38.0, 0.2, 1.0, &[DROP, EDGE, Fill(SILVER)]),
        "silver_small" => s(Heavy, 24.0, 0.2, 0.95, &[DROP, EDGE, Fill(SILVER)]),
        "blue_small" => s(Heavy, 24.0, 0.2, 0.95, &[DROP, EDGE, Fill(BLUE)]),
        "silver_list" => s(Heavy, 24.0, 0.0, 1.0, &[Shadow(2, 2, 1.4, 0.5, 0x000000, 0.92), EDGE, Fill(SILVER)]),
        "red" => s(Heavy, 43.0, 0.2, 1.0, &[DROP, EDGE, Fill(RED)]),
        "red_big" => s(
            Heavy,
            86.0,
            0.2,
            1.0,
            &[Shadow(6, 6, 2.4, 1.2, 0x181820, 0.8), Outline(4.0, 0x100808), Fill(RED)],
        ),
        "steel" => s(
            Heavy,
            43.0,
            0.2,
            1.0,
            &[Glow(4.2, 1.6, 0xffffff, 0.8), Outline(3.4, 0xffffff), Outline(1.6, 0x303438), Fill(STEEL)],
        ),
        "stage_blue" => s(
            Heavy,
            28.0,
            0.2,
            1.05,
            &[Glow(5.0, 1.8, 0xffffff, 0.6), Outline(4.0, 0x002eff), Fill(SILVER)],
        ),
        "magenta" => s(Body, 16.5, 0.0, 1.0, &[Fill(&[(0.0, 0xba2996)])]),
        "tab_caps" => s(Heavy, 8.5, 0.0, 1.1, &[WHITE]),
        "tiny_dark" => s(Body, 6.5, 0.0, 1.0, &[Fill(&[(0.0, 0x202428)])]),
        "tiny_blue" => s(Body, 6.5, 0.0, 1.0, &[Fill(&[(0.0, 0x00349c)])]),
        "tiny_white" => s(Body, 6.5, 0.0, 1.0, &[WHITE]),
        "tiny_head" => s(Body, 6.5, 0.0, 1.0, &[Outline(0.9, 0x7f8fb0), WHITE]),
        "tiny_act" => s(Heavy, 6.5, 0.0, 1.0, &[Outline(1.0, 0x3a3a20), Fill(&[(0.0, 0xffe030)])]),
        "time_plus" => s(
            Heavy,
            64.0,
            0.0,
            1.0,
            &[
                Outline(14.0, 0xffffff),
                Outline(10.0, 0x000000),
                Fill(&[(0.0, 0xff5a20), (0.45, 0xffc000), (0.6, 0xffa000), (1.0, 0xff4800)]),
            ],
        ),
        _ => return None,
    }
}
