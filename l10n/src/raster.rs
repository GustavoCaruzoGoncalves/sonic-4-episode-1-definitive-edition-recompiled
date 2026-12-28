//! Coverage masks, layer effects and colour images.

#[derive(Clone)]
pub struct Mask {
    pub w: usize,
    pub h: usize,
    pub a: Vec<f32>,
}

impl Mask {
    pub fn new(w: usize, h: usize) -> Self {
        Mask { w, h, a: vec![0.0; w * h] }
    }

    /// Grows the shape by `r` pixels with an anti-aliased edge.
    pub fn dilate(&self, r: f32) -> Mask {
        if r <= 0.0 {
            return self.clone();
        }
        let n = r.ceil() as i32;
        let mut kernel = Vec::new();
        for dy in -n..=n {
            for dx in -n..=n {
                let k = (r + 0.5 - ((dx * dx + dy * dy) as f32).sqrt()).clamp(0.0, 1.0);
                if k > 0.0 {
                    kernel.push((dx, dy, k));
                }
            }
        }
        let mut out = Mask::new(self.w, self.h);
        for y in 0..self.h as i32 {
            for x in 0..self.w as i32 {
                let v = self.a[y as usize * self.w + x as usize];
                if v <= 0.0 {
                    continue;
                }
                for &(dx, dy, k) in &kernel {
                    let (px, py) = (x + dx, y + dy);
                    if px >= 0 && py >= 0 && px < self.w as i32 && py < self.h as i32 {
                        let o = &mut out.a[py as usize * self.w + px as usize];
                        *o = o.max(v * k);
                    }
                }
            }
        }
        out
    }

    pub fn blur(&self, sigma: f32) -> Mask {
        if sigma <= 0.0 {
            return self.clone();
        }
        let n = (sigma * 2.5).ceil() as i32;
        let mut k: Vec<f32> =
            (-n..=n).map(|i| (-(i * i) as f32 / (2.0 * sigma * sigma)).exp()).collect();
        let sum: f32 = k.iter().sum();
        k.iter_mut().for_each(|v| *v /= sum);
        let (w, h) = (self.w as i32, self.h as i32);
        let mut tmp = Mask::new(self.w, self.h);
        let mut out = Mask::new(self.w, self.h);
        for y in 0..h {
            for x in 0..w {
                tmp.a[(y * w + x) as usize] = (-n..=n)
                    .filter(|i| x + i >= 0 && x + i < w)
                    .map(|i| self.a[(y * w + x + i) as usize] * k[(i + n) as usize])
                    .sum();
            }
        }
        for y in 0..h {
            for x in 0..w {
                out.a[(y * w + x) as usize] = (-n..=n)
                    .filter(|i| y + i >= 0 && y + i < h)
                    .map(|i| tmp.a[((y + i) * w + x) as usize] * k[(i + n) as usize])
                    .sum();
            }
        }
        out
    }

    pub fn offset(&self, dx: i32, dy: i32) -> Mask {
        let mut out = Mask::new(self.w, self.h);
        for y in 0..self.h as i32 {
            for x in 0..self.w as i32 {
                let (sx, sy) = (x - dx, y - dy);
                if sx >= 0 && sy >= 0 && sx < self.w as i32 && sy < self.h as i32 {
                    out.a[y as usize * self.w + x as usize] =
                        self.a[sy as usize * self.w + sx as usize];
                }
            }
        }
        out
    }
}

/// Straight-alpha RGBA image.
#[derive(Clone, PartialEq)]
pub struct Image {
    pub w: usize,
    pub h: usize,
    pub px: Vec<[u8; 4]>,
}

impl Image {
    /// First and last column with visible pixels in the top `rows` rows.
    pub fn columns(&self, rows: usize) -> (usize, usize) {
        let seen = |x: &usize| (0..rows.min(self.h)).any(|y| self.get(*x, y)[3] > 128);
        ((0..self.w).find(seen).unwrap_or(0), (0..self.w).rev().find(seen).unwrap_or(self.w - 1) + 1)
    }

    pub fn new(w: usize, h: usize) -> Self {
        Image { w, h, px: vec![[0; 4]; w * h] }
    }

    pub fn get(&self, x: usize, y: usize) -> [u8; 4] {
        self.px[y * self.w + x]
    }

    pub fn crop(&self, x: usize, y: usize, w: usize, h: usize) -> Image {
        let mut out = Image::new(w, h);
        for j in 0..h.min(self.h.saturating_sub(y)) {
            for i in 0..w.min(self.w.saturating_sub(x)) {
                out.px[j * w + i] = self.get(x + i, y + j);
            }
        }
        out
    }

    /// Copies pixels over the destination, replacing it.
    pub fn put(&mut self, src: &Image, x: usize, y: usize) {
        for j in 0..src.h.min(self.h.saturating_sub(y)) {
            for i in 0..src.w.min(self.w.saturating_sub(x)) {
                self.px[(y + j) * self.w + x + i] = src.get(i, j);
            }
        }
    }

    pub fn blend(&mut self, x: i32, y: i32, rgb: [f32; 3], a: f32) {
        if a <= 0.0 || x < 0 || y < 0 || x >= self.w as i32 || y >= self.h as i32 {
            return;
        }
        let a = a.min(1.0);
        let d = &mut self.px[y as usize * self.w + x as usize];
        let da = d[3] as f32 / 255.0;
        let oa = a + da * (1.0 - a);
        for c in 0..3 {
            let v = (rgb[c] * a + d[c] as f32 * da * (1.0 - a)) / oa;
            d[c] = v.round().clamp(0.0, 255.0) as u8;
        }
        d[3] = (oa * 255.0).round().clamp(0.0, 255.0) as u8;
    }

    /// Gives transparent pixels the colour of their nearest visible neighbour, so
    /// bilinear filtering does not pull black into the edge of the letters.
    pub fn bleed(&mut self) {
        for _ in 0..3 {
            let src = self.px.clone();
            for y in 0..self.h {
                for x in 0..self.w {
                    let i = y * self.w + x;
                    if src[i][3] != 0 || src[i][..3] != [0, 0, 0] {
                        continue;
                    }
                    let (mut sum, mut n) = ([0u32; 3], 0);
                    for (dx, dy) in [(-1i32, 0i32), (1, 0), (0, -1), (0, 1)] {
                        let (px, py) = (x as i32 + dx, y as i32 + dy);
                        if px < 0 || py < 0 || px >= self.w as i32 || py >= self.h as i32 {
                            continue;
                        }
                        let p = src[py as usize * self.w + px as usize];
                        if p != [0; 4] {
                            (0..3).for_each(|c| sum[c] += p[c] as u32);
                            n += 1;
                        }
                    }
                    if n > 0 {
                        (0..3).for_each(|c| self.px[i][c] = (sum[c] / n) as u8);
                    }
                }
            }
        }
    }
}
