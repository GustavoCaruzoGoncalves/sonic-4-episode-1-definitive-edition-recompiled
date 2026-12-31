//! LZMA in its `.lzma` form, reading only: what the archive of the later mobile
//! versions is compressed with.

struct Coder<'a> {
    b: &'a [u8],
    at: usize,
    range: u32,
    code: u32,
}

const HALF: u16 = 1024;

impl Coder<'_> {
    fn byte(&mut self) -> Option<u32> {
        self.at += 1;
        self.b.get(self.at - 1).map(|&b| b as u32)
    }

    fn fill(&mut self) -> Option<()> {
        if self.range < 1 << 24 {
            self.range <<= 8;
            self.code = self.code << 8 | self.byte()?;
        }
        Some(())
    }

    fn bit(&mut self, p: &mut u16) -> Option<usize> {
        self.fill()?;
        let bound = (self.range >> 11) * *p as u32;
        Some(if self.code < bound {
            self.range = bound;
            *p += (2048 - *p) >> 5;
            0
        } else {
            self.range -= bound;
            self.code -= bound;
            *p -= *p >> 5;
            1
        })
    }

    fn plain(&mut self, n: u32) -> Option<usize> {
        let mut v = 0;
        for _ in 0..n {
            self.fill()?;
            self.range >>= 1;
            let one = self.code >= self.range;
            if one {
                self.code -= self.range;
            }
            v = v << 1 | one as usize;
        }
        Some(v)
    }

    /// The highest bit first.
    fn tree(&mut self, p: &mut [u16], n: u32) -> Option<usize> {
        let mut m = 1;
        for _ in 0..n {
            m = m << 1 | self.bit(&mut p[m])?;
        }
        Some(m - (1 << n))
    }

    /// The lowest bit first.
    fn back(&mut self, p: &mut [u16], n: u32) -> Option<usize> {
        let (mut m, mut v) = (1, 0);
        for i in 0..n {
            let b = self.bit(&mut p[m])?;
            m = m << 1 | b;
            v |= b << i;
        }
        Some(v)
    }
}

struct Length {
    choice: [u16; 2],
    low: [[u16; 8]; 16],
    mid: [[u16; 8]; 16],
    high: [u16; 256],
}

impl Length {
    fn new() -> Self {
        Length { choice: [HALF; 2], low: [[HALF; 8]; 16], mid: [[HALF; 8]; 16], high: [HALF; 256] }
    }

    fn read(&mut self, c: &mut Coder, pos: usize) -> Option<usize> {
        Some(if c.bit(&mut self.choice[0])? == 0 {
            2 + c.tree(&mut self.low[pos], 3)?
        } else if c.bit(&mut self.choice[1])? == 0 {
            10 + c.tree(&mut self.mid[pos], 3)?
        } else {
            18 + c.tree(&mut self.high, 8)?
        })
    }
}

/// The first `size` bytes of what `b` holds. `None` if it is damaged.
pub fn decode(b: &[u8], size: usize) -> Option<Vec<u8>> {
    let props = *b.first()? as usize;
    if props >= 225 || b.len() < 18 {
        return None;
    }
    let (lc, lp, pb) = (props % 9, props / 9 % 5, props / 45);
    let mut c = Coder { b, at: 14, range: u32::MAX, code: 0 };
    for _ in 0..4 {
        c.code = c.code << 8 | c.byte()?;
    }
    let mut out: Vec<u8> = Vec::with_capacity(size.min(1 << 28));
    let mut literal = vec![[HALF; 0x300]; 1 << (lc + lp)];
    let mut is_match = [[HALF; 16]; 12];
    let mut is_rep = [HALF; 12];
    let mut rep0 = [HALF; 12];
    let mut rep0_long = [[HALF; 16]; 12];
    let mut rep1 = [HALF; 12];
    let mut rep2 = [HALF; 12];
    let mut slots = [[HALF; 64]; 4];
    let mut special = [HALF; 128];
    let mut align = [HALF; 16];
    let (mut lengths, mut rep_lengths) = (Length::new(), Length::new());
    let mut reps = [0usize; 4];
    let mut state = 0usize;
    while out.len() < size {
        let pos = out.len() & ((1 << pb) - 1);
        if c.bit(&mut is_match[state][pos])? == 0 {
            let last = out.last().map_or(0, |&b| b as usize);
            let probs = &mut literal[(out.len() & ((1 << lp) - 1)) << lc | last >> (8 - lc)];
            let mut m = 1;
            if state >= 7 {
                let mut other = out[out.len().checked_sub(reps[0] + 1)?] as usize;
                while m < 0x100 {
                    let want = other >> 7 & 1;
                    other <<= 1;
                    let got = c.bit(&mut probs[(1 + want) << 8 | m])?;
                    m = m << 1 | got;
                    if got != want {
                        break;
                    }
                }
            }
            while m < 0x100 {
                m = m << 1 | c.bit(&mut probs[m])?;
            }
            out.push(m as u8);
            state = [0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 4, 5][state];
            continue;
        }
        let len;
        if c.bit(&mut is_rep[state])? == 0 {
            len = lengths.read(&mut c, pos)?;
            state = if state < 7 { 7 } else { 10 };
            let slot = c.tree(&mut slots[(len - 2).min(3)], 6)?;
            let mut far = slot;
            if slot >= 4 {
                let n = (slot >> 1) as u32 - 1;
                far = (2 | slot & 1) << n;
                far += if slot < 14 {
                    c.back(&mut special[far - slot..], n)?
                } else {
                    (c.plain(n - 4)? << 4) + c.back(&mut align, 4)?
                };
            }
            if far == u32::MAX as usize {
                return None; // the end, before all of it was there
            }
            reps = [far, reps[0], reps[1], reps[2]];
        } else {
            if c.bit(&mut rep0[state])? == 0 {
                if c.bit(&mut rep0_long[state][pos])? == 0 {
                    state = if state < 7 { 9 } else { 11 };
                    let v = *out.get(out.len().checked_sub(reps[0] + 1)?)?;
                    out.push(v);
                    continue;
                }
            } else {
                let i = if c.bit(&mut rep1[state])? == 0 { 1 } else { 2 + c.bit(&mut rep2[state])? };
                reps[..=i].rotate_right(1);
            }
            len = rep_lengths.read(&mut c, pos)?;
            state = if state < 7 { 8 } else { 11 };
        }
        let from = out.len().checked_sub(reps[0] + 1)?;
        for i in 0..len.min(size - out.len()) {
            out.push(out[from + i]);
        }
    }
    Some(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    /// "sonic " and a number, 3000 times, by Python's `lzma` module.
    const PACKED: &[u8] = include_bytes!("../tests/data/counter.lzma");

    #[test]
    fn reads_what_another_program_wrote() {
        let want: Vec<u8> = (0..3000u32).flat_map(|i| format!("sonic {} ", i * i % 977).into_bytes()).collect();
        assert_eq!(decode(PACKED, want.len()).unwrap(), want);
        assert_eq!(decode(PACKED, 100).unwrap(), want[..100]);
        assert!(decode(PACKED, want.len() + 1).is_none());
        assert!(decode(&PACKED[..200], want.len()).is_none());
        assert!(decode(&[255; 40], 9).is_none() && decode(&[], 1).is_none());
        // Damaged anywhere, it may give other bytes but must not stop the program.
        for i in 0..PACKED.len() {
            let mut b = PACKED.to_vec();
            b[i] ^= 0x55;
            let _ = decode(&b, want.len());
        }
    }
}
