//! Which widget is above or below the one a controller is on. egui looks within 45 degrees,
//! so from a wide control on the right it passes over a narrow one on the left of the next
//! row. Here a row of options counts with its whole width; columns side by side stay apart.
#![cfg_attr(not(switch), allow(dead_code))]
use eframe::egui::{Id, Rect};

#[derive(Clone, Copy)]
pub struct Spot {
    pub id: Id,
    pub rect: Rect,
}

fn wide(rows: &[Rect], rect: Rect) -> Rect {
    rows.iter().find(|r| r.contains(rect.center())).map_or(rect, |r| rect.union(*r))
}

pub fn next(from: Rect, spots: &[Spot], rows: &[Rect], down: bool) -> Option<Id> {
    /// Tops this close together are one row.
    const SAME: f32 = 12.0;
    let x = wide(rows, from).x_range();
    let gap = |r: Rect| if down { r.min.y - from.max.y } else { from.min.y - r.max.y };
    let beyond: Vec<Spot> = spots
        .iter()
        .copied()
        .filter(|s| gap(s.rect) > -0.5 * from.height().min(s.rect.height()))
        .filter(|s| wide(rows, s.rect).x_range().intersection(x).span() > 1.0)
        .collect();
    let nearest = beyond.iter().map(|s| gap(s.rect)).reduce(f32::min)?;
    let aside = |s: &Spot| (s.rect.center().x - from.center().x).abs();
    beyond.into_iter().filter(|s| gap(s.rect) <= nearest + SAME).min_by(|a, b| aside(a).total_cmp(&aside(b))).map(|s| s.id)
}

#[cfg(test)]
mod tests {
    use super::*;
    use eframe::egui::{pos2, vec2};

    fn spot(name: &str, x: f32, y: f32, w: f32) -> Spot {
        Spot { id: Id::unique(name), rect: Rect::from_min_size(pos2(x, y), vec2(w, 30.0)) }
    }
    fn row(x: f32, y: f32, w: f32) -> Rect {
        Rect::from_min_size(pos2(x, y - 5.0), vec2(w, 40.0))
    }

    #[test]
    fn no_row_is_passed_over() {
        let slider = spot("slider", 600.0, 100.0, 160.0);
        let all = [slider, spot("toggle", 810.0, 150.0, 42.0), spot("header", 300.0, 200.0, 90.0), spot("far", 600.0, 250.0, 160.0)];
        let rows = [row(290.0, 100.0, 570.0), row(290.0, 150.0, 570.0), row(290.0, 250.0, 570.0)];
        let mut at = slider;
        for name in ["toggle", "header", "far"] {
            let id = next(at.rect, &all, &rows, true).unwrap();
            assert_eq!(id, Id::unique(name));
            at = *all.iter().find(|s| s.id == id).unwrap();
        }
        assert_eq!(next(at.rect, &all, &rows, true), None);
        assert_eq!(next(at.rect, &all, &rows, false), Some(Id::unique("header")));
    }

    #[test]
    fn columns_stay_apart_and_the_nearer_of_two_wins() {
        let left = spot("left", 20.0, 100.0, 200.0);
        let all = [left, spot("other column", 500.0, 140.0, 200.0), spot("one", 20.0, 300.0, 90.0), spot("two", 120.0, 300.0, 90.0)];
        assert_eq!(next(spot("x", 130.0, 100.0, 80.0).rect, &all[1..], &[], true), Some(Id::unique("two")));
        assert_eq!(next(left.rect, &all[..2], &[], true), None);
    }
}
