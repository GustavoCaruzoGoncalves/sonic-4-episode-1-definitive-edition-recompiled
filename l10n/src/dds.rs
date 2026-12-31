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
}
