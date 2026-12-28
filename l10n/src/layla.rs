//! CRILAYLA, the compression used inside the CPK.

const RAW: usize = 0x100;

pub fn decompress(b: &[u8]) -> Result<Vec<u8>, String> {
    if b.len() < 16 || &b[..8] != b"CRILAYLA" {
        return Ok(b.to_vec());
    }
    let le = |o: usize| u32::from_le_bytes([b[o], b[o + 1], b[o + 2], b[o + 3]]) as usize;
    let (us, cs) = (le(8), le(12));
    if b.len() < 16 + cs + RAW || us > 1 << 28 {
        return Err("truncated CRILAYLA".into());
    }
    let mut out = vec![0u8; us + RAW];
    out[..RAW].copy_from_slice(&b[16 + cs..16 + cs + RAW]);
    let src = &b[16..16 + cs];
    let (mut ip, mut cur, mut left) = (cs, 0u32, 0u32);
    let mut bits = |mut n: u32| -> Result<usize, String> {
        let mut r = 0;
        while n > 0 {
            if left == 0 {
                ip = ip.checked_sub(1).ok_or("CRILAYLA stream ended early")?;
                cur = src[ip] as u32;
                left = 8;
            }
            let k = n.min(left);
            r = r << k | (cur >> (left - k) & ((1 << k) - 1));
            left -= k;
            n -= k;
        }
        Ok(r as usize)
    };
    let mut op = us + RAW;
    while op > RAW {
        if bits(1)? == 0 {
            op -= 1;
            out[op] = bits(8)? as u8;
            continue;
        }
        let dist = bits(13)? + 3;
        let mut len = 3;
        let mut open = true;
        for v in [2, 3, 5, 8] {
            let t = bits(v)?;
            len += t;
            if t != (1 << v) - 1 {
                open = false;
                break;
            }
        }
        while open {
            let t = bits(8)?;
            len += t;
            open = t == 255;
        }
        for _ in 0..len.min(op - RAW) {
            op -= 1;
            out[op] = *out.get(op + dist).ok_or("CRILAYLA offset out of range")?;
        }
    }
    Ok(out)
}

struct Bits {
    out: Vec<u8>,
    cur: u32,
    n: u32,
}

impl Bits {
    fn put(&mut self, v: usize, n: u32) {
        for i in (0..n).rev() {
            self.cur = self.cur << 1 | (v >> i & 1) as u32;
            self.n += 1;
            if self.n == 8 {
                self.out.push(self.cur as u8);
                self.cur = 0;
                self.n = 0;
            }
        }
    }
}

/// `None` when the data is too short to carry the raw 256-byte prefix.
pub fn compress(input: &[u8]) -> Option<Vec<u8>> {
    if input.len() <= RAW + 16 {
        return None;
    }
    // The stream is written back to front, so matching runs on the reversed body.
    let rev: Vec<u8> = input[RAW..].iter().rev().copied().collect();
    let n = rev.len();
    let mut head = vec![u32::MAX; 1 << 16];
    let mut prev = vec![u32::MAX; n];
    let hash = |p: usize| {
        let v = rev[p] as u32 | (rev[p + 1] as u32) << 8 | (rev[p + 2] as u32) << 16;
        (v.wrapping_mul(0x9E37_79B1) >> 16) as usize
    };
    let mut w = Bits { out: Vec::with_capacity(n / 4), cur: 0, n: 0 };
    let mut i = 0;
    while i < n {
        let (mut best, mut dist) = (0, 0);
        if i + 3 <= n {
            let mut c = head[hash(i)];
            let mut tries = 48;
            while c != u32::MAX && tries > 0 {
                let p = c as usize;
                let d = i - p;
                if d > 8191 + 3 {
                    break;
                }
                if d >= 3 && (best == 0 || (i + best < n && rev[p + best] == rev[i + best])) {
                    let len = (0..n - i).take_while(|&k| rev[p + k] == rev[i + k]).count();
                    if len > best {
                        best = len;
                        dist = d;
                    }
                }
                c = prev[p];
                tries -= 1;
            }
        }
        let step = if best >= 3 {
            w.put(1, 1);
            w.put(dist - 3, 13);
            let mut rest = best - 3;
            let mut open = true;
            for v in [2u32, 3, 5, 8] {
                let m = (1usize << v) - 1;
                w.put(rest.min(m), v);
                if rest < m {
                    open = false;
                    break;
                }
                rest -= m;
            }
            while open {
                w.put(rest.min(255), 8);
                open = rest >= 255;
                rest = rest.saturating_sub(255);
            }
            best
        } else {
            w.put(0, 1);
            w.put(rev[i] as usize, 8);
            1
        };
        for p in i..i + step {
            if p + 3 <= n {
                let h = hash(p);
                prev[p] = head[h];
                head[h] = p as u32;
            }
        }
        i += step;
    }
    if w.n > 0 {
        let pad = 8 - w.n;
        w.put(0, pad);
    }
    while w.out.len() % 4 != 0 {
        w.out.push(0);
    }
    let mut out = Vec::with_capacity(16 + w.out.len() + RAW);
    out.extend_from_slice(b"CRILAYLA");
    out.extend_from_slice(&(n as u32).to_le_bytes());
    out.extend_from_slice(&(w.out.len() as u32).to_le_bytes());
    out.extend(w.out.iter().rev());
    out.extend_from_slice(&input[..RAW]);
    Some(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn round_trip() {
        let mut data: Vec<u8> = (0..70_000u32).map(|i| (i.wrapping_mul(i) >> 7) as u8).collect();
        data.extend(std::iter::repeat(0).take(40_000));
        data.extend((0..5000u32).map(|i| (i % 7) as u8));
        let packed = compress(&data).unwrap();
        assert!(packed.len() < data.len());
        assert!(decompress(&packed).unwrap() == data);
    }

    #[test]
    fn truncated_stream_is_an_error() {
        let packed = compress(&vec![7u8; 5000]).unwrap();
        assert!(decompress(&packed[..packed.len() - 40]).is_err());
    }
}
