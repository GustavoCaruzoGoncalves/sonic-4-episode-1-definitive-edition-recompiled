//! The two DDS layouts used by the game's text: BGRA32 and DXT5.

use crate::raster::Image;

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Format {
    Bgra,
    Dxt5,
}

#[derive(Clone, Copy, Debug)]
pub struct Info {
    pub w: usize,
    pub h: usize,
    pub format: Format,
}

fn le(b: &[u8], o: usize) -> usize {
    u32::from_le_bytes([b[o], b[o + 1], b[o + 2], b[o + 3]]) as usize
}

pub fn info(d: &[u8]) -> Result<Info, String> {
    if d.len() < 128 || &d[..4] != b"DDS " {
        return Err("not a DDS".into());
    }
    let (h, w, mips) = (le(d, 12), le(d, 16), le(d, 28));
    if mips > 1 {
        return Err(format!("{mips} mip levels are not supported"));
    }
    let format = if &d[84..88] == b"DXT5" {
        Format::Dxt5
    } else if le(d, 80) & 4 == 0 && le(d, 88) == 32 && le(d, 92) == 0x00ff_0000 {
        Format::Bgra
    } else {
        return Err("unsupported pixel format".into());
    };
    let need = match format {
        Format::Bgra => w * h * 4,
        Format::Dxt5 => w.div_ceil(4) * h.div_ceil(4) * 16,
    };
    if d.len() < 128 + need {
        return Err("truncated DDS".into());
    }
    Ok(Info { w, h, format })
}

/// Whether the game's own loader and the console's texture unit take this file.
pub fn playable(d: &[u8]) -> bool {
    if d.len() < 128 || &d[..4] != b"DDS " {
        return false;
    }
    let (h, w, mips, kind, bits) = (le(d, 12), le(d, 16), le(d, 28).max(1), le(d, 80), le(d, 88));
    if !(1..=4096).contains(&w) || !(1..=4096).contains(&h) || mips > 13 || le(d, 112) & 0x20_0200 != 0 {
        return false;
    }
    let block = match &d[84..88] {
        b"DXT1" => 8,
        b"DXT3" | b"DXT5" => 16,
        _ if kind & 4 != 0 => return false,
        _ if matches!(bits, 24 | 32) => 0,
        _ => return false,
    };
    let need: usize = (0..mips)
        .map(|m| ((w >> m).max(1), (h >> m).max(1)))
        .map(|(w, h)| if block > 0 { w.div_ceil(4) * h.div_ceil(4) * block } else { w * h * bits / 8 })
        .sum();
    d.len() >= 128 + need
}

pub fn decode(d: &[u8]) -> Result<Image, String> {
    let i = info(d)?;
    let mut out = Image::new(i.w, i.h);
    let p = &d[128..];
    match i.format {
        Format::Bgra => {
            for (o, c) in out.px.iter_mut().zip(p.chunks_exact(4)) {
                *o = [c[2], c[1], c[0], c[3]];
            }
        }
        Format::Dxt5 => {
            let bw = i.w.div_ceil(4);
            for (n, b) in p.chunks_exact(16).take(bw * i.h.div_ceil(4)).enumerate() {
                let px = decode_block(b);
                for (k, v) in px.iter().enumerate() {
                    let (x, y) = (n % bw * 4 + k % 4, n / bw * 4 + k / 4);
                    if x < i.w && y < i.h {
                        out.px[y * i.w + x] = *v;
                    }
                }
            }
        }
    }
    Ok(out)
}

/// The same picture in at most `most` bytes: without its smaller copies, starting at
/// one of them, compressed if it was not, or made smaller. For files that passed
/// `playable`.
pub fn fit(d: Vec<u8>, most: usize) -> Vec<u8> {
    if d.len() <= most {
        return d;
    }
    let (h, w, mips) = (le(&d, 12), le(&d, 16), le(&d, 28).max(1));
    if le(&d, 80) & 4 != 0 {
        let block = if &d[84..88] == b"DXT1" { 8 } else { 16 };
        let size = |m: usize| (w >> m).max(1).div_ceil(4) * (h >> m).max(1).div_ceil(4) * block;
        let mut at = 128;
        for m in 0..mips {
            let rest: usize = (m..mips).map(size).sum();
            let keep = if 128 + rest <= most { mips - m } else { 1 };
            if 128 + size(m) <= most {
                let len = if keep == 1 { size(m) } else { rest };
                let mut out = d[..128].to_vec();
                for (o, v) in [(12, (h >> m).max(1)), (16, (w >> m).max(1)), (20, size(m)), (28, keep)] {
                    out[o..o + 4].copy_from_slice(&(v as u32).to_le_bytes());
                }
                if keep == 1 {
                    out[10] &= !2; // DDSD_MIPMAPCOUNT, DDSCAPS_MIPMAP and DDSCAPS_COMPLEX
                    out[110] &= !0x40;
                    out[108] &= !8;
                }
                out.extend_from_slice(&d[at..at + len]);
                return out;
            }
            at += size(m);
        }
    }
    let Some(mut img) = pixels(&d, w, h) else { return d };
    drop(d);
    let clear = img.px.iter().any(|p| p[3] < 255);
    let size = |i: &Image| i.w.div_ceil(4) * i.h.div_ceil(4) * if clear { 16 } else { 8 };
    while 128 + size(&img) > most && img.w.min(img.h) > 4 {
        img = half(&img);
    }
    let all = compressed(&img, mips);
    if all.len() <= most || mips == 1 { all } else { compressed(&img, 1) }
}

/// A PNG or JPEG as a texture.
pub fn from_picture(d: &[u8]) -> Option<Vec<u8>> {
    let mut reader = image::ImageReader::new(std::io::Cursor::new(d)).with_guessed_format().ok()?;
    let mut limits = image::Limits::default();
    (limits.max_image_width, limits.max_image_height) = (Some(8192), Some(8192));
    reader.limits(limits);
    let p = reader.decode().ok()?.into_rgba8();
    let mut img = Image::new(p.width() as usize, p.height() as usize);
    img.px.iter_mut().zip(p.pixels()).for_each(|(o, c)| *o = c.0);
    while img.w.max(img.h) > 4096 {
        img = half(&img);
    }
    Some(compressed(&img, 1))
}

/// The largest picture of a file, whatever its format.
pub fn picture(d: &[u8]) -> Option<Image> {
    if !playable(d) {
        return None;
    }
    pixels(d, le(d, 16), le(d, 12))
}

pub fn from_image(img: &Image) -> Vec<u8> {
    compressed(img, 16)
}

/// The largest picture of a file that passed `playable`, whatever its format.
pub(crate) fn pixels(d: &[u8], w: usize, h: usize) -> Option<Image> {
    let mut out = Image::new(w, h);
    let p = &d[128..];
    let code = &d[84..88];
    if le(d, 80) & 4 == 0 {
        let step = le(d, 88) / 8;
        let masks = [92, 96, 100, 104].map(|o| le(d, o) as u32);
        for (o, c) in out.px.iter_mut().zip(p.chunks_exact(step)) {
            let v = c.iter().rev().fold(0u32, |v, &x| v << 8 | x as u32);
            // Whole bytes only, as every tool writes them; no alpha mask means opaque.
            *o = masks.map(|m| if m == 0 { 0 } else { ((v & m) >> m.trailing_zeros()) as u8 });
            if masks[3] == 0 {
                o[3] = 255;
            }
        }
        return Some(out);
    }
    let (size, bw) = (if code == b"DXT1" { 8 } else { 16 }, w.div_ceil(4));
    for (n, b) in p.chunks_exact(size).take(bw * h.div_ceil(4)).enumerate() {
        let px = match code {
            b"DXT1" => decode_dxt1(b),
            b"DXT3" => {
                let mut px = decode_block(b);
                px.iter_mut().enumerate().for_each(|(i, v)| v[3] = (b[i / 2] >> (4 * (i % 2)) & 15) * 17);
                px
            }
            b"DXT5" => decode_block(b),
            _ => return None,
        };
        for (k, v) in px.iter().enumerate() {
            let (x, y) = (n % bw * 4 + k % 4, n / bw * 4 + k / 4);
            if x < w && y < h {
                out.px[y * w + x] = *v;
            }
        }
    }
    Some(out)
}

fn decode_dxt1(b: &[u8]) -> [[u8; 4]; 16] {
    let (c0, c1) = (u16::from_le_bytes([b[0], b[1]]), u16::from_le_bytes([b[2], b[3]]));
    let mut c = colors(c0, c1).map(|c| [c[0] as u8, c[1] as u8, c[2] as u8, 255]);
    if c0 <= c1 {
        let (x, y) = (rgb(c0), rgb(c1));
        c[2] = [0, 1, 2, 3].map(|i| if i < 3 { ((x[i] + y[i]) / 2) as u8 } else { 255 });
        c[3] = [0; 4];
    }
    let idx = u32::from_le_bytes([b[4], b[5], b[6], b[7]]);
    std::array::from_fn(|i| c[(idx >> (2 * i) & 3) as usize])
}

/// Every pixel the mean of four, transparent ones without their colour.
fn half(img: &Image) -> Image {
    let mut out = Image::new((img.w / 2).max(1), (img.h / 2).max(1));
    for y in 0..out.h {
        for x in 0..out.w {
            let four = [(0, 0), (1, 0), (0, 1), (1, 1)]
                .map(|(i, j)| img.get((2 * x + i).min(img.w - 1), (2 * y + j).min(img.h - 1)).map(|v| v as u32));
            let alpha: u32 = four.iter().map(|p| p[3]).sum();
            let mean = |c: usize| match alpha {
                0 => four.iter().map(|p| p[c]).sum::<u32>() / 4,
                _ => (four.iter().map(|p| p[c] * p[3]).sum::<u32>() + alpha / 2) / alpha,
            };
            out.px[y * out.w + x] = [mean(0) as u8, mean(1) as u8, mean(2) as u8, ((alpha + 2) / 4) as u8];
        }
    }
    out
}

/// A DXT1 file, or DXT5 if anything in the picture is transparent.
pub(crate) fn compressed(img: &Image, mips: usize) -> Vec<u8> {
    let clear = img.px.iter().any(|p| p[3] < 255);
    let size = if clear { 16 } else { 8 };
    let levels = mips.min(img.w.max(img.h).ilog2() as usize + 1);
    let mut d = vec![0u8; 128];
    let mut put = |o: usize, v: usize| d[o..o + 4].copy_from_slice(&(v as u32).to_le_bytes());
    put(4, 124);
    put(8, 0x8_1007 | if levels > 1 { 0x2_0000 } else { 0 });
    put(12, img.h);
    put(16, img.w);
    put(20, img.w.div_ceil(4) * img.h.div_ceil(4) * size);
    put(28, levels);
    put(76, 32);
    put(80, 4);
    put(108, 0x1000 | if levels > 1 { 0x40_0008 } else { 0 });
    d[..4].copy_from_slice(b"DDS ");
    d[84..88].copy_from_slice(if clear { b"DXT5" } else { b"DXT1" });
    let mut level = None;
    for m in 0..levels {
        if m > 0 {
            level = Some(half(level.as_ref().unwrap_or(img)));
        }
        let img = level.as_ref().unwrap_or(img);
        for n in 0..img.w.div_ceil(4) * img.h.div_ceil(4) {
            let bw = img.w.div_ceil(4);
            let px = std::array::from_fn(|k| {
                img.get((n % bw * 4 + k % 4).min(img.w - 1), (n / bw * 4 + k / 4).min(img.h - 1))
            });
            let mut b = encode_block(&px);
            if !clear {
                // The order of the two colours means something here: larger first is
                // the mode with four of them.
                let (c0, c1) = (u16::from_le_bytes([b[8], b[9]]), u16::from_le_bytes([b[10], b[11]]));
                if c0 < c1 {
                    b[8..12].rotate_left(2);
                    b[12..16].iter_mut().for_each(|x| *x ^= 0x55);
                } else if c0 == c1 {
                    b[12..16].fill(0);
                }
            }
            d.extend_from_slice(&b[16 - size..]);
        }
    }
    d
}

/// Where a file says that it wants the transparency of the one it replaces: a part of the
/// header that nothing else uses.
const KEEP_ALPHA: (std::ops::Range<usize>, &[u8]) = (32..36, b"S4KA");

pub(crate) fn keep_alpha(d: &mut [u8]) {
    d[KEEP_ALPHA.0].copy_from_slice(KEEP_ALPHA.1);
}

/// `new` with the transparency of `old` if it asks for it and both have the same size.
/// Only the blocks are put together, so nothing is compressed twice.
pub(crate) fn take_alpha(new: Vec<u8>, old: &[u8]) -> Vec<u8> {
    let plain = |d: &[u8], kind: &[u8]| playable(d) && d[84..88] == *kind && le(d, 28) <= 1;
    // The blocks of both kinds are eight bytes of transparency and eight of colour.
    let same = plain(&new, b"DXT1") && old.get(84..88).is_some_and(|k| (k == b"DXT5" || k == b"DXT3") && plain(old, k)) && new[12..20] == old[12..20];
    if new.get(KEEP_ALPHA.0) != Some(KEEP_ALPHA.1) || !same {
        return new;
    }
    let mut out = old[..128].to_vec();
    for (color, block) in new[128..].chunks_exact(8).zip(old[128..].chunks_exact(16)) {
        out.extend_from_slice(&block[..8]);
        out.extend_from_slice(color);
    }
    out
}

/// Replaces the pixels, keeping the header and therefore size and format.
pub fn encode_into(d: &mut [u8], img: &Image) -> Result<(), String> {
    let i = info(d)?;
    if (img.w, img.h) != (i.w, i.h) {
        return Err("image size differs from the texture".into());
    }
    let p = &mut d[128..];
    match i.format {
        Format::Bgra => {
            for (c, v) in p.chunks_exact_mut(4).zip(&img.px) {
                c.copy_from_slice(&[v[2], v[1], v[0], v[3]]);
            }
        }
        Format::Dxt5 => {
            let bw = i.w.div_ceil(4);
            for (n, b) in p.chunks_exact_mut(16).take(bw * i.h.div_ceil(4)).enumerate() {
                let mut px = [[0u8; 4]; 16];
                for (k, v) in px.iter_mut().enumerate() {
                    let x = (n % bw * 4 + k % 4).min(i.w - 1);
                    let y = (n / bw * 4 + k / 4).min(i.h - 1);
                    *v = img.get(x, y);
                }
                b.copy_from_slice(&encode_block(&px));
            }
        }
    }
    Ok(())
}

fn alphas(a0: u8, a1: u8) -> [u8; 8] {
    let (x, y) = (a0 as u32, a1 as u32);
    let mut t = [a0, a1, 0, 0, 0, 0, 0, 255];
    if a0 > a1 {
        (1..7u32).for_each(|i| t[i as usize + 1] = (((7 - i) * x + i * y) / 7) as u8);
    } else {
        (1..5u32).for_each(|i| t[i as usize + 1] = (((5 - i) * x + i * y) / 5) as u8);
    }
    t
}

fn rgb(c: u16) -> [i32; 3] {
    let (r, g, b) = ((c >> 11) as i32, (c >> 5 & 63) as i32, (c & 31) as i32);
    [r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2]
}

fn colors(c0: u16, c1: u16) -> [[i32; 3]; 4] {
    let (a, b) = (rgb(c0), rgb(c1));
    let mix = |p: i32, q: i32| [0, 1, 2].map(|i| (a[i] * p + b[i] * q) / 3);
    [a, b, mix(2, 1), mix(1, 2)]
}

fn decode_block(b: &[u8]) -> [[u8; 4]; 16] {
    let t = alphas(b[0], b[1]);
    let bits = b[2..8].iter().rev().fold(0u64, |v, &x| v << 8 | x as u64);
    let c = colors(u16::from_le_bytes([b[8], b[9]]), u16::from_le_bytes([b[10], b[11]]));
    let idx = u32::from_le_bytes([b[12], b[13], b[14], b[15]]);
    std::array::from_fn(|i| {
        let v = c[(idx >> (2 * i) & 3) as usize];
        [v[0] as u8, v[1] as u8, v[2] as u8, t[(bits >> (3 * i) & 7) as usize]]
    })
}

fn pack(c: [f32; 3]) -> u16 {
    let q = |v: f32, m: f32| (v.clamp(0.0, 255.0) * m / 255.0).round() as u16;
    q(c[0], 31.0) << 11 | q(c[1], 63.0) << 5 | q(c[2], 31.0)
}

fn encode_block(px: &[[u8; 4]; 16]) -> [u8; 16] {
    let mut out = [0u8; 16];
    // Alpha: the block's own range, eight interpolated steps.
    let hi = px.iter().map(|p| p[3]).max().unwrap();
    let lo = px.iter().map(|p| p[3]).min().unwrap();
    let t = alphas(hi, lo);
    let mut bits = 0u64;
    for (i, p) in px.iter().enumerate() {
        let k = (0..8).min_by_key(|&k| (t[k] as i32 - p[3] as i32).abs()).unwrap();
        bits |= (k as u64) << (3 * i);
    }
    out[0] = hi;
    out[1] = lo;
    out[2..8].copy_from_slice(&bits.to_le_bytes()[..6]);

    // Colour: principal axis weighted by visibility, then one least-squares refit.
    let w: Vec<f32> = px.iter().map(|p| p[3] as f32 / 255.0 + 0.002).collect();
    let total: f32 = w.iter().sum();
    let col = |i: usize, c: usize| px[i][c] as f32;
    let mean = [0, 1, 2].map(|c| (0..16).map(|i| col(i, c) * w[i]).sum::<f32>() / total);
    let mut cov = [[0f32; 3]; 3];
    for i in 0..16 {
        for a in 0..3 {
            for b in 0..3 {
                cov[a][b] += w[i] * (col(i, a) - mean[a]) * (col(i, b) - mean[b]);
            }
        }
    }
    let mut axis = [0.577f32, 0.577, 0.577];
    for _ in 0..8 {
        let v = [0, 1, 2].map(|a| (0..3).map(|b| cov[a][b] * axis[b]).sum::<f32>());
        let n = v.iter().map(|x| x * x).sum::<f32>().sqrt();
        if n < 1e-3 {
            break;
        }
        axis = v.map(|x| x / n);
    }
    let proj = |i: usize| (0..3).map(|c| (col(i, c) - mean[c]) * axis[c]).sum::<f32>();
    let visible: Vec<f32> = (0..16).filter(|&i| px[i][3] > 8 || hi <= 8).map(proj).collect();
    let max = visible.iter().cloned().fold(f32::MIN, f32::max);
    let min = visible.iter().cloned().fold(f32::MAX, f32::min);
    let mut ends = (
        pack([0, 1, 2].map(|c| mean[c] + axis[c] * max)),
        pack([0, 1, 2].map(|c| mean[c] + axis[c] * min)),
    );
    let assign = |e: (u16, u16)| {
        let c = colors(e.0, e.1);
        let (mut idx, mut err) = ([0usize; 16], 0f32);
        for i in 0..16 {
            let d = |k: usize| (0..3).map(|j| (px[i][j] as i32 - c[k][j]).pow(2)).sum::<i32>();
            idx[i] = (0..4).min_by_key(|&k| d(k)).unwrap();
            err += d(idx[i]) as f32 * w[i];
        }
        (idx, err)
    };
    let mut best = assign(ends);
    let (mut aa, mut ab, mut bb, mut ax, mut bx) = (0f32, 0f32, 0f32, [0f32; 3], [0f32; 3]);
    for i in 0..16 {
        let a = [1.0, 0.0, 2.0 / 3.0, 1.0 / 3.0][best.0[i]];
        let b = 1.0 - a;
        aa += w[i] * a * a;
        ab += w[i] * a * b;
        bb += w[i] * b * b;
        for c in 0..3 {
            ax[c] += w[i] * a * col(i, c);
            bx[c] += w[i] * b * col(i, c);
        }
    }
    let det = aa * bb - ab * ab;
    if det.abs() > 1e-4 {
        let e = (
            pack([0, 1, 2].map(|c| (ax[c] * bb - bx[c] * ab) / det)),
            pack([0, 1, 2].map(|c| (bx[c] * aa - ax[c] * ab) / det)),
        );
        let again = assign(e);
        if again.1 < best.1 {
            best = again;
            ends = e;
        }
    }
    // DXT5 always uses four-colour mode, so endpoint order carries no meaning.
    out[8..10].copy_from_slice(&ends.0.to_le_bytes());
    out[10..12].copy_from_slice(&ends.1.to_le_bytes());
    let idx = best.0.iter().enumerate().fold(0u32, |v, (i, &k)| v | (k as u32) << (2 * i));
    out[12..16].copy_from_slice(&idx.to_le_bytes());
    out
}

/// The same picture all black.
pub(crate) fn black(d: &[u8]) -> Option<Vec<u8>> {
    let mut out = d.to_vec();
    out.get_mut(128..).filter(|_| d.get(84..88) == Some(b"DXT1"))?.fill(0);
    Some(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dxt5_round_trip_is_close() {
        let px: [[u8; 4]; 16] =
            std::array::from_fn(|i| [255, (i * 16) as u8, 0, if i < 4 { 0 } else { 255 }]);
        let back = decode_block(&encode_block(&px));
        for (a, b) in px.iter().zip(&back) {
            assert_eq!(a[3], b[3]);
            if a[3] > 0 {
                (0..3).for_each(|c| assert!((a[c] as i32 - b[c] as i32).abs() < 40));
            }
        }
    }

    #[test]
    fn a_texture_is_made_to_fit() {
        let mut img = Image::new(64, 32);
        for (i, p) in img.px.iter_mut().enumerate() {
            *p = [(i % 64 * 4) as u8, (i / 64 * 8) as u8, 90, 255];
        }
        let near = |a: &Image, b: &Image| {
            let far = |(p, q): (&[u8; 4], &[u8; 4])| (0..4).any(|c| p[c].abs_diff(q[c]) > 24);
            assert_eq!((a.w, a.h), (b.w, b.h));
            assert_eq!(a.px.iter().zip(&b.px).filter(|&v| far(v)).count(), 0);
        };
        // Uncompressed, the way image programs write it.
        let mut raw = compressed(&img, 1);
        raw.truncate(128);
        raw[80..108].fill(0);
        raw[80] = 0x41;
        raw[88] = 32;
        for (o, m) in [(92, 0xff_0000u32), (96, 0xff00), (100, 0xff), (104, 0xff00_0000)] {
            raw[o..o + 4].copy_from_slice(&m.to_le_bytes());
        }
        img.px.iter().for_each(|p| raw.extend([p[2], p[1], p[0], p[3]]));
        assert!(playable(&raw));
        assert_eq!(fit(raw.clone(), raw.len()), raw);

        let same = fit(raw.clone(), 128 + 64 * 32 / 2);
        assert!(playable(&same) && &same[84..88] == b"DXT1");
        near(&pixels(&same, 64, 32).unwrap(), &img);

        let small = fit(raw.clone(), 128 + 64 * 32 / 2 - 1);
        assert!(playable(&small) && small.len() == 128 + 32 * 16 / 2);
        near(&pixels(&small, 32, 16).unwrap(), &half(&img));

        // Transparency and smaller copies are kept.
        img.px[..64 * 16].iter_mut().for_each(|p| p[3] = 0);
        let clear = compressed(&img, 4);
        assert!(playable(&clear) && &clear[84..88] == b"DXT5" && le(&clear, 28) == 4);
        let less = fit(clear.clone(), clear.len() / 2);
        assert!(playable(&less) && le(&less, 16) == 32 && le(&less, 28) == 3);
        assert_eq!(pixels(&less, 32, 16).unwrap().px[0][3], 0);
        let one = fit(clear.clone(), clear.len() - 1);
        assert!(playable(&one) && le(&one, 16) == 64 && le(&one, 28) == 1 && one.len() == 128 + 64 * 32);
    }
}
