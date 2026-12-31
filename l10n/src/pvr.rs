//! Textures of the phone versions: PVR files of the second version, in PVRTC (iPhone and
//! iPad), ETC1 (Android) or with plain pixels.

use crate::raster::Image;

fn le(b: &[u8], o: usize) -> Option<usize> {
    Some(u32::from_le_bytes(b.get(o..o + 4)?.try_into().ok()?) as usize)
}

/// The picture as it is stored. `None` for another format or a damaged file.
pub fn decode(b: &[u8]) -> Option<Image> {
    if b.get(44..48)? != b"PVR!" {
        return None;
    }
    let (head, h, w, kind) = (le(b, 0)?, le(b, 4)?, le(b, 8)?, le(b, 16)? & 0xff);
    if !(1..=4096).contains(&w) || !(1..=4096).contains(&h) {
        return None;
    }
    let p = b.get(head..)?;
    let mut out = Image::new(w, h);
    let wide = |v: u32, bits: u32| (v * 255 / ((1 << bits) - 1)) as u8;
    let mut plain = |step: usize, f: &dyn Fn(u32) -> [u8; 4]| {
        let p = p.get(..w * h * step)?;
        for (o, c) in out.px.iter_mut().zip(p.chunks_exact(step)) {
            *o = f(c.iter().rev().fold(0, |v, &x| v << 8 | x as u32));
        }
        Some(())
    };
    match kind {
        0x10 => plain(2, &|v| [wide(v >> 12, 4), wide(v >> 8 & 15, 4), wide(v >> 4 & 15, 4), wide(v & 15, 4)])?,
        0x11 => plain(2, &|v| [wide(v >> 11, 5), wide(v >> 6 & 31, 5), wide(v >> 1 & 31, 5), wide(v & 1, 1)])?,
        0x12 => plain(4, &|v| v.to_le_bytes())?,
        0x13 => plain(2, &|v| [wide(v >> 11, 5), wide(v >> 5 & 63, 6), wide(v & 31, 5), 255])?,
        0x16 => plain(1, &|v| [v as u8, v as u8, v as u8, 255])?,
        0x17 => plain(2, &|v| [v as u8, v as u8, v as u8, (v >> 8) as u8])?,
        0x18 | 0x19 => return pvrtc(p, w, h, kind == 0x18),
        0x36 => return etc1(p, w, h),
        _ => return None,
    }
    Some(out)
}

/// ETC1: blocks of 4 x 4 in two halves, each a colour that gets lighter or darker.
fn etc1(p: &[u8], w: usize, h: usize) -> Option<Image> {
    const STEPS: [[i32; 2]; 8] = [[2, 8], [5, 17], [9, 29], [13, 42], [18, 60], [24, 80], [33, 106], [47, 183]];
    let mut out = Image::new(w, h);
    let bw = w.div_ceil(4);
    for (n, b) in p.get(..bw * h.div_ceil(4) * 8)?.chunks_exact(8).enumerate() {
        let five = |v: i32| v << 3 | v >> 2;
        let (near, lower) = (b[3] & 2 != 0, b[3] & 1 != 0);
        let halves: [[i32; 3]; 2] = if near {
            // The second as a difference of 3 bits with a sign.
            let first = [0, 1, 2].map(|c| (b[c] >> 3) as i32);
            let more = [0, 1, 2].map(|c| ((b[c] & 7) as i32 ^ 4) - 4);
            [first.map(five), [0, 1, 2].map(|c| five((first[c] + more[c]) & 31))]
        } else {
            [[0, 1, 2].map(|c| (b[c] >> 4) as i32 * 17), [0, 1, 2].map(|c| (b[c] & 15) as i32 * 17)]
        };
        let bits = u32::from_be_bytes([b[4], b[5], b[6], b[7]]);
        for k in 0..16 {
            // Column after column.
            let (x, y) = (k / 4, k % 4);
            let half = if lower { y / 2 } else { x / 2 };
            let steps = STEPS[(if half == 0 { b[3] >> 5 } else { b[3] >> 2 & 7 }) as usize];
            let step = steps[(bits >> k & 1) as usize] * if bits >> (16 + k) & 1 == 1 { -1 } else { 1 };
            let (x, y) = (n % bw * 4 + x, n / bw * 4 + y);
            if x < w && y < h {
                let c = halves[half].map(|c| (c + step).clamp(0, 255) as u8);
                out.px[y * w + x] = [c[0], c[1], c[2], 255];
            }
        }
    }
    Some(out)
}

/// One of the two colours of a block, 5 bits each and 4 for alpha.
fn color(v: u32, second: bool) -> [i32; 4] {
    let v = if second { v >> 16 } else { v & 0xfffe };
    let five = |x: u32, bits: u32| (if bits == 4 { x << 1 | x >> 3 } else { x << 2 | x >> 1 }) as i32;
    if v & 0x8000 != 0 {
        let b = if second { (v & 31) as i32 } else { five(v >> 1 & 15, 4) };
        [(v >> 10 & 31) as i32, (v >> 5 & 31) as i32, b, 15]
    } else {
        let b = if second { five(v & 15, 4) } else { five(v >> 1 & 7, 3) };
        [five(v >> 8 & 15, 4), five(v >> 4 & 15, 4), b, (v >> 12 & 7) as i32 * 2]
    }
}

/// PVRTC of 4 or 2 bits. Sides are powers of two.
fn pvrtc(p: &[u8], w: usize, h: usize, two: bool) -> Option<Image> {
    let bw = if two { 8 } else { 4 };
    if !w.is_power_of_two() || !h.is_power_of_two() || w < 2 * bw || h < 8 {
        return None;
    }
    let (nx, ny) = (w / bw, h / 4);
    let p = p.get(..nx * ny * 8)?;
    // The blocks are in Morton order in squares, and those one after the other.
    let side = nx.min(ny);
    let block = |x: usize, y: usize| {
        let spread = |v: usize| (0..16).fold(0, |o, i| o | (v >> i & 1) << (2 * i));
        let square = if nx > ny { x / side } else { y / side };
        let at = 8 * (square * side * side + (spread(x % side) << 1 | spread(y % side)));
        let word = |o: usize| u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]]);
        (word(at), word(at + 4))
    };
    let blocks: Vec<(u32, u32)> = (0..nx * ny).map(|i| block(i % nx, i / nx)).collect();
    let ends: Vec<[[i32; 4]; 2]> = blocks.iter().map(|b| [color(b.1, false), color(b.1, true)]).collect();

    // How much of the second colour each pixel takes, in eighths; 16 more where it is cut out.
    let mut parts = vec![0u8; w * h];
    let level = |v: u32| [0, 3, 5, 8][v as usize & 3];
    for (i, (bits, tail)) in blocks.iter().enumerate() {
        let (bx, by, cut) = (i % nx * bw, i / nx * 4, tail & 1 == 1);
        for y in 0..4 {
            for x in 0..bw {
                let n = y * bw + x;
                parts[(by + y) * w + bx + x] = match (two, cut) {
                    (false, false) => level(bits >> (2 * n)),
                    (false, true) => [0, 4, 4 + 16, 8][(bits >> (2 * n) & 3) as usize],
                    (true, false) => (bits >> n & 1) as u8 * 8,
                    // Every second pixel; the others follow below.
                    (true, true) if (x + y) % 2 == 0 => {
                        let v = bits >> (2 * (y * 4 + x / 2)) & 3;
                        // The low bit of the first says how the gaps are filled, and that of
                        // the middle one too if there are two ways.
                        let short = n == 0 || n == 20 && bits & 1 == 1;
                        level(if short { v >> 1 | v & 2 } else { v })
                    }
                    (true, true) => 0,
                };
            }
        }
    }
    if two {
        let known = parts.clone();
        for (i, (bits, _)) in blocks.iter().enumerate().filter(|(_, b)| b.1 & 1 == 1) {
            let (bx, by) = (i % nx * 8, i / nx * 4);
            // Bit 0: only along one side; which one is in the middle pixel.
            let (across, down) = match (bits & 1, bits >> 20 & 1) {
                (0, _) => (true, true),
                (_, 0) => (true, false),
                _ => (false, true),
            };
            for y in 0..4 {
                for x in (0..8).filter(|x| (x + y) % 2 == 1) {
                    let (px, py) = (bx + x, by + y);
                    let get = |x: usize, y: usize| known[y % h * w + x % w] as u32;
                    let mut sum = 0;
                    let mut n = 0;
                    if across {
                        sum += get(px + w - 1, py) + get(px + 1, py);
                        n += 2;
                    }
                    if down {
                        sum += get(px, py + h - 1) + get(px, py + 1);
                        n += 2;
                    }
                    parts[py * w + px] = ((sum + n / 2) / n) as u8;
                }
            }
        }
    }

    let mut out = Image::new(w, h);
    for y in 0..h {
        // Colours belong to the middle of the blocks and are mixed in between.
        let (top, fy) = (((y + h - 2) / 4) % ny, ((y + 2) % 4) as i32);
        let below = (top + 1) % ny;
        for x in 0..w {
            let (left, fx) = (((x + w - bw / 2) / bw) % nx, ((x + bw / 2) % bw) as i32);
            let right = (left + 1) % nx;
            let full = bw as i32;
            let mix = |k: usize, c: usize| {
                let at = |bx: usize, by: usize| ends[by * nx + bx][k][c];
                let a = at(left, top) * (full - fx) + at(right, top) * fx;
                let b = at(left, below) * (full - fx) + at(right, below) * fx;
                let v = a * (4 - fy) + b * fy; // of 4 * full
                let v = v * 16 / (4 * full); // 4 more bits
                if c < 3 { (v + (v >> 5)) >> 1 } else { v + (v >> 4) }
            };
            let part = parts[y * w + x] as i32;
            let (much, cut) = (part & 15, part & 16 != 0);
            let px = &mut out.px[y * w + x];
            for (c, o) in px.iter_mut().enumerate() {
                *o = ((mix(0, c) * (8 - much) + mix(1, c) * much) / 8).clamp(0, 255) as u8;
            }
            if cut {
                px[3] = 0;
            }
        }
    }
    Some(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn file(w: usize, h: usize, kind: usize, data: &[u8]) -> Vec<u8> {
        let mut b = vec![0; 52];
        for (o, v) in [(0, 52), (4, h), (8, w), (16, kind)] {
            b[o..o + 4].copy_from_slice(&(v as u32).to_le_bytes());
        }
        b[44..48].copy_from_slice(b"PVR!");
        b.extend_from_slice(data);
        b
    }

    #[test]
    fn plain_pixels() {
        let one = |kind, data: &[u8]| decode(&file(1, 1, kind, data)).unwrap().px[0];
        assert_eq!(one(0x10, &[0x0f, 0xf0]), [255, 0, 0, 255]);
        assert_eq!(one(0x11, &[0x3f, 0]), [0, 0, 255, 255]);
        assert_eq!(one(0x12, &[1, 2, 3, 4]), [1, 2, 3, 4]);
        assert_eq!(one(0x13, &[0xe0, 0x07]), [0, 255, 0, 255]);
        assert_eq!(one(0x16, &[9]), [9, 9, 9, 255]);
        assert_eq!(one(0x17, &[9, 7]), [9, 9, 9, 7]);
        assert!(decode(&file(1, 1, 0x12, &[1, 2, 3])).is_none() && decode(&file(1, 1, 0x40, &[0; 9])).is_none());
        assert!(decode(b"DDS ").is_none() && decode(&file(0, 1, 0x12, &[])).is_none());
    }

    #[test]
    fn halves_of_a_block() {
        // Red over blue, one step up on the left column of pixels and one down elsewhere.
        let b = [0xf0, 0x00, 0x0f, 0x01, 0xff, 0xf0, 0, 0];
        let i = decode(&file(4, 4, 0x36, &b)).unwrap();
        assert_eq!((i.get(0, 0), i.get(3, 0)), ([255, 2, 2, 255], [253, 0, 0, 255]));
        assert_eq!((i.get(0, 3), i.get(3, 3)), ([2, 2, 255, 255], [0, 0, 253, 255]));
        // Side by side, the second one level of blue higher: 8 of 255.
        let i = decode(&file(4, 4, 0x36, &[0, 0, 0x81, 0x02, 0, 0, 0, 0])).unwrap();
        assert_eq!((i.get(1, 3), i.get(2, 0)), ([2, 2, 134, 255], [2, 2, 142, 255]));
        assert!(decode(&file(8, 4, 0x36, &b)).is_none());
    }

    /// Blocks of a red and a blue: all of the one, all of the other, and half of each.
    #[test]
    fn compressed_pixels() {
        let colors = 0x801f_fc00u32; // the second is blue, the first red
        for (kind, w, bits, want) in [
            (0x19, 8, 0, [255, 0, 0, 255]),
            (0x19, 8, u32::MAX, [0, 0, 255, 255]),
            (0x18, 16, 0, [255, 0, 0, 255]),
            (0x18, 16, u32::MAX, [0, 0, 255, 255]),
        ] {
            let data: Vec<u8> = (0..4).flat_map(|_| [bits.to_le_bytes(), colors.to_le_bytes()].concat()).collect();
            let i = decode(&file(w, 8, kind, &data)).unwrap();
            assert!(i.px.iter().all(|p| *p == want), "{kind:x} {bits:x} {:?}", i.px[0]);
        }
        // Where a block can cut pixels out, the third value does.
        let data: Vec<u8> = (0..4).flat_map(|_| [0xaaaa_aaaau32.to_le_bytes(), (colors | 1).to_le_bytes()].concat()).collect();
        assert!(decode(&file(8, 8, 0x19, &data)).unwrap().px.iter().all(|p| p[3] == 0));
        for kind in [0x18, 0x19] {
            assert!(decode(&file(12, 8, kind, &[0; 99])).is_none() && decode(&file(16, 16, kind, &[0; 9])).is_none());
        }
    }
}
