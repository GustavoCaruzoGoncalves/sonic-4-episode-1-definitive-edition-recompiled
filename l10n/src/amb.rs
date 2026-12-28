//! `#AMB` archives: nested containers of textures (DDS) and sprite data (AMA).

fn be(b: &[u8], o: usize) -> Option<usize> {
    Some(u32::from_be_bytes(b.get(o..o + 4)?.try_into().ok()?) as usize)
}

pub struct Entry {
    /// Path through the nested archives, `/`-separated.
    pub name: String,
    pub start: usize,
    pub len: usize,
}

/// Every leaf file with its absolute position in `b`.
pub fn walk(b: &[u8]) -> Result<Vec<Entry>, String> {
    let mut out = Vec::new();
    level(b, 0, b.len(), "", 0, &mut out).ok_or("damaged AMB archive")?;
    Ok(out)
}

fn level(b: &[u8], at: usize, len: usize, pre: &str, depth: u32, out: &mut Vec<Entry>) -> Option<()> {
    let a = b.get(at..at.checked_add(len)?)?;
    if a.get(..4)? != b"#AMB" || depth > 6 {
        return None;
    }
    let (n, table, names) = (be(a, 0x10)?, be(a, 0x14)?, be(a, 0x1c)?);
    for i in 0..n {
        let (o, l) = (be(a, table + 16 * i)?, be(a, table + 16 * i + 4)?);
        let name = if names == 0 {
            i.to_string()
        } else {
            let raw = a.get(names + 32 * i..names + 32 * i + 32)?;
            let end = raw.iter().position(|&c| c == 0).unwrap_or(32);
            raw[..end].iter().map(|&c| c as char).collect()
        };
        let body = a.get(o..o.checked_add(l)?)?;
        let name = format!("{pre}{name}");
        if body.starts_with(b"#AMB") {
            level(b, at + o, l, &format!("{name}/"), depth + 1, out)?;
        } else {
            out.push(Entry { name, start: at + o, len: l });
        }
    }
    Some(())
}

/// A sprite action in an `#AMA`: where it is drawn and which part of a texture it shows.
struct Sprite {
    rect: usize,
    keys: Vec<usize>,
}

fn sprite(a: &[u8], name: &str) -> Option<Sprite> {
    let (count, table, names) = (be(a, 12)?, be(a, 20)?, be(a, 28)?);
    for i in 0..count {
        let n = be(a, names + 4 * i)?;
        let end = n + a.get(n..)?.iter().position(|&c| c == 0)?;
        if &a[n..end] != name.as_bytes() {
            continue;
        }
        let act = be(a, table + 4 * i)?;
        let anm = be(a, act + 36)?;
        if anm == 0 {
            return None;
        }
        let (keys, uv) = (be(a, anm + 4)?, be(a, anm + 16)?);
        if keys == 0 || keys > 64 || uv == 0 || a.len() < uv + 32 * keys {
            return None;
        }
        return Some(Sprite { rect: act + 16, keys: (0..keys).map(|k| uv + 32 * k).collect() });
    }
    None
}

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Anchor {
    Center,
    /// Keeps the right edge. A button icon sits right before the official word, so a
    /// longer one is narrowed to its place instead of running into the icon.
    Right,
    /// The whole texture, keeping the centre (or the left edge when it starts at 0).
    Full,
}

/// Moves a sprite sideways.
pub fn shift(ama: &mut [u8], action: &str, by: f32) -> bool {
    let Some(s) = sprite(ama, action) else { return false };
    for o in [s.rect, s.rect + 8] {
        let v = f32::from_be_bytes(ama[o..o + 4].try_into().unwrap()) + by;
        ama[o..o + 4].copy_from_slice(&v.to_be_bytes());
    }
    true
}

/// Makes a sprite show `width` pixels of its texture, one texel per pixel, instead
/// of the width of the official word. Returns `false` when the action is absent.
pub fn widen(ama: &mut [u8], action: &str, anchor: Anchor, width: f32, tex: (usize, usize)) -> bool {
    let Some(s) = sprite(ama, action) else { return false };
    let get = |a: &[u8], o: usize| f32::from_be_bytes(a[o..o + 4].try_into().unwrap());
    let put = |a: &mut [u8], o: usize, v: f32| a[o..o + 4].copy_from_slice(&v.to_be_bytes());
    let (tw, th) = (tex.0 as f32, tex.1 as f32);
    let (x0, x1) = (get(ama, s.rect), get(ama, s.rect + 8));
    let u0 = if anchor == Anchor::Full { 0.0 } else { (get(ama, s.keys[0] + 16) * tw).max(0.0) };
    let w = if anchor == Anchor::Full { tw } else { width.clamp(8.0, tw - u0).round() };
    let (n0, n1) = match anchor {
        Anchor::Right => (x1 - w.min(x1 - x0 + 3.0), x1),
        _ if x0 >= 0.0 => (x0, x0 + w),
        _ => {
            let c = ((x0 + x1) / 2.0).round();
            (c - (w / 2.0).floor(), c - (w / 2.0).floor() + w)
        }
    };
    put(ama, s.rect, n0);
    put(ama, s.rect + 8, n1);
    let full_height = anchor == Anchor::Full && s.keys.len() == 1 && th <= 32.0;
    if full_height {
        let y0 = get(ama, s.rect + 4);
        put(ama, s.rect + 12, y0 + th);
    }
    for k in s.keys {
        put(ama, k + 16, u0 / tw);
        put(ama, k + 24, (u0 + w) / tw);
        if full_height {
            put(ama, k + 20, 0.0);
            put(ama, k + 28, 1.0);
        }
    }
    true
}
