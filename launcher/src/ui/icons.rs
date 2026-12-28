//! The launcher's icons: one outline set, drawn as vectors so it is sharp at any density.

pub use super::icon_data::*;
use eframe::egui::{self, Color32, Pos2, Rect, Response, Sense, Shape, Stroke, Ui, Vec2};

/// Draws an icon to fill the square `rect`.
pub fn paint(painter: &egui::Painter, rect: Rect, lines: Lines, color: Color32) {
    let scale = rect.width() / 24.0;
    let stroke = Stroke::new((2.0 * scale).max(1.4), color);
    let at = |&(x, y): &(f32, f32)| Pos2::new(rect.left() + x * scale, rect.top() + y * scale);
    for line in lines {
        let mut points: Vec<Pos2> = line.iter().map(at).collect();
        points.dedup_by(|a, b| a.distance_sq(*b) < 1e-4);
        // A line that turns back on itself gets a long spike there, so it is drawn in parts.
        let turns_back = |a: Pos2, b: Pos2, c: Pos2| (b - a).normalized().dot((c - b).normalized()) < -0.5;
        let n = points.len();
        let closed = n > 2 && points[0] == points[n - 1] && !turns_back(points[n - 2], points[0], points[1]);
        if closed {
            points.pop();
            painter.add(Shape::closed_line(points, stroke));
            continue;
        }
        let mut from = 0;
        for i in 1..n {
            if i + 1 < n && !turns_back(points[i - 1], points[i], points[i + 1]) {
                continue;
            }
            // Lines have flat ends; small discs round them.
            for end in [points[from], points[i]] {
                painter.circle_filled(end, stroke.width * 0.5, color);
            }
            painter.add(Shape::line(points[from..=i].to_vec(), stroke));
            from = i;
        }
    }
}

/// The solid triangle of the main action.
pub fn paint_play(painter: &egui::Painter, center: Pos2, size: f32, color: Color32) {
    let h = size * 0.5;
    let points = vec![
        center + Vec2::new(-h * 0.62, -h),
        center + Vec2::new(h * 0.98, 0.0),
        center + Vec2::new(-h * 0.62, h),
    ];
    painter.add(Shape::convex_polygon(points, color, Stroke::new(size * 0.12, color)));
}

pub fn show(ui: &mut Ui, lines: Lines, size: f32, color: Color32) -> Response {
    let (rect, response) = ui.allocate_exact_size(Vec2::splat(size), Sense::hover());
    paint(ui.painter(), rect, lines, color);
    response
}
