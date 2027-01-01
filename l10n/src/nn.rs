//! Models, animations and effects of the PC version as the console's.
//!
//! Both versions use Sega's NN library: the same structures, little endian with the
//! constants of Direct3D there (`NZIF`), big endian with those of the RSX here (`NCIF`).
//! Positions in a file count from the end of its 32-byte header.

use std::collections::{BTreeMap, BTreeSet};

pub(crate) const BASE: usize = 0x20;

fn u32le(b: &[u8], o: usize) -> Option<u32> {
    Some(u32::from_le_bytes(b.get(o..o.checked_add(4)?)?.try_into().ok()?))
}

/// The chunks of a file: identifier, where the contents start, how long they are.
pub(crate) fn chunks(b: &[u8]) -> Option<Vec<([u8; 4], usize, usize)>> {
    let (mut at, mut out) = (0, Vec::new());
    loop {
        let id: [u8; 4] = b.get(at..at + 4)?.try_into().ok()?;
        let len = u32le(b, at + 4)? as usize;
        if id == *b"NEND" {
            return Some(out);
        }
        b.get(at + 8..(at + 8).checked_add(len)?)?;
        out.push((id, at + 8, len));
        at += 8 + len;
    }
}

/// The console's version of a file of the PC version, or `None` when it is not one or
/// has something the console's version of the game does not know.
pub fn convert(b: &[u8]) -> Option<Vec<u8>> {
    if b.get(..4)? == b"#AME" {
        return effect(b);
    }
    if b.get(..4)? != b"NZIF" {
        return None;
    }
    let list = chunks(b)?;
    if list.iter().any(|c| c.0 == *b"NZOB") {
        model(b, &list)
    } else {
        motion(b, &list)
    }
}

/// The names of the textures a model or a `#TXB` uses, in capitals.
pub fn textures(b: &[u8]) -> Vec<String> {
    let text = |o: usize| {
        let s = b.get(o..)?;
        let s = &s[..s.iter().position(|c| *c == 0)?];
        Some(String::from_utf8_lossy(s).to_ascii_uppercase())
    };
    if b.starts_with(b"#TXB") {
        let be = |o: usize| Some(u32::from_be_bytes(b.get(o..o + 4)?.try_into().ok()?) as usize);
        let (Some(n), Some(at)) = (be(0x10), be(0x14)) else { return vec![] };
        return (0..n.min(4096)).filter_map(|i| text(be(at + 20 * i + 4)?)).collect();
    }
    if !b.starts_with(b"NZIF") {
        return vec![];
    }
    let names = || {
        let (_, at, _) = chunks(b)?.into_iter().find(|c| c.0 == *b"NZTL")?;
        let main = u32le(b, at)? as usize + BASE;
        let (n, list) = (u32le(b, main)? as usize, u32le(b, main + 4)? as usize + BASE);
        (0..n.min(4096)).map(|i| text(u32le(b, list + 20 * i + 4)? as usize + BASE)).collect::<Option<Vec<_>>>()
    };
    names().unwrap_or_default()
}

/// A model of the console for textures that have light and shadow painted in: the parts
/// that get a second texture with steps of light (`..toon..`) and whose own one is in
/// `painted` show it as it is. Gives the model and the names of those second textures,
/// which have to be black for this.
pub fn painted(b: &[u8], painted: impl Fn(&str) -> bool) -> Option<(Vec<u8>, BTreeSet<String>)> {
    if !b.starts_with(b"NCIF") {
        return None;
    }
    let u = |o: usize| Some(u32::from_be_bytes(b.get(o..o.checked_add(4)?)?.try_into().ok()?) as usize);
    let at = |o: usize| u(o)?.checked_add(BASE);
    let list = chunks(b)?;
    let main = |id: &[u8; 4]| at(list.iter().find(|c| c.0 == *id)?.1);
    let (names, model) = (main(b"NCTL")?, main(b"NCOB")?);
    let name = |i: usize| {
        let s = b.get(at(at(names + 4)?.checked_add(i.checked_mul(20)?)? + 4)?..)?;
        Some(String::from_utf8_lossy(&s[..s.iter().position(|c| *c == 0)?]).to_ascii_uppercase())
    };
    let (mut out, mut steps) = (b.to_vec(), BTreeSet::new());
    for i in 0..u(model + 16)?.min(4096) {
        let m = at(at(model + 20)? + 8 * i + 4)?;
        if u(m + 20)? != 2 {
            continue;
        }
        let (tex, colour) = (at(m + 24)?, at(m + 8)?);
        let (own, second) = (name(u(tex + 4)?)?, name(u(tex + 64 + 4)?)?);
        if !second.contains("TOON") || !painted(&own) {
            continue;
        }
        // Ambient, diffuse (its fourth is how solid it is), specular, and what it has
        // without any light.
        for (o, v) in [(4, 0f32), (20, 0.), (36, 0.), (52, 1.)] {
            for c in 0..3 {
                out.get_mut(colour + o + 4 * c..colour + o + 4 * c + 4)?.copy_from_slice(&v.to_be_bytes());
            }
        }
        steps.insert(second);
    }
    (!steps.is_empty()).then_some((out, steps))
}

/// Animations have the same layout in both versions: only the byte order changes.
fn motion(b: &[u8], list: &[([u8; 4], usize, usize)]) -> Option<Vec<u8>> {
    let &(id, at, len) = list.iter().find(|c| matches!(&c.0, b"NZMO" | b"NZMA" | b"NZCA" | b"NZLI" | b"NZMC"))?;
    let mut out = b.to_vec();
    // What has been turned already: tracks may share their keys.
    let mut done = vec![false; b.len()];
    let end = at + len;
    let mut turn = |o: usize, width: usize| -> Option<()> {
        if o < at || o + width > end {
            return None;
        }
        if !done[o] {
            out[o..o + width].reverse();
            done[o..o + width].fill(true);
        }
        Some(())
    };
    turn(at, 4)?;
    turn(at + 4, 4)?;
    let main = u32le(b, at)? as usize + BASE;
    for i in 0..6 {
        turn(main + 4 * i, 4)?;
    }
    let (tracks, first) = (u32le(b, main + 12)? as usize, u32le(b, main + 16)? as usize + BASE);
    for t in 0..tracks {
        let o = first.checked_add(40 * t)?;
        for i in 0..10 {
            turn(o + 4 * i, 4)?;
        }
        let (kind, n, size, keys) = (u32le(b, o)?, u32le(b, o + 28)? as usize, u32le(b, o + 32)? as usize, u32le(b, o + 36)? as usize + BASE);
        // The time and the angles are whole numbers of 16 bits, or everything is a float.
        let width = match kind & 0x13 {
            0x12 if size % 2 == 0 => 2,
            1 if size % 4 == 0 => 4,
            _ => return None,
        };
        for o in (keys..keys.checked_add(n.checked_mul(size)?)?).step_by(width) {
            turn(o, width)?;
        }
    }
    out[at - 8..at - 4].copy_from_slice(&[b'N', b'C', id[2], id[3]]);
    rest(b, &mut out, list)?;
    Some(out)
}

/// The header, the list of pointers and the name, where they are.
fn rest(b: &[u8], out: &mut [u8], list: &[([u8; 4], usize, usize)]) -> Option<()> {
    let mut turn = |o: usize| Some(out.get_mut(o..o + 4)?.reverse());
    for i in 2..8 {
        turn(4 * i)?;
    }
    for (id, at, len) in list {
        if id == b"NOF0" {
            let n = u32le(b, *at)? as usize;
            if 8 + 4 * n > *len {
                return None;
            }
            turn(*at)?;
            turn(at + 4)?;
            (0..n).try_for_each(|i| turn(at + 8 + 4 * i))?;
        }
    }
    out[1] = b'C';
    if let Some((_, at, len)) = list.iter().find(|c| c.0 == *b"NFN0") {
        name(&mut out[*at + 8..*at + *len]);
    }
    Some(())
}

/// `SON_MODEL.ZNO` as `SON_MODEL.CNO`.
fn name(b: &mut [u8]) {
    let end = b.iter().position(|c| *c == 0).unwrap_or(b.len());
    if end >= 4 && b[end - 4] == b'.' && b[end - 3].eq_ignore_ascii_case(&b'Z') {
        b[end - 3] -= b'Z' - b'C';
    }
}

pub(crate) struct In<'a>(pub(crate) &'a [u8]);

impl In<'_> {
    pub(crate) fn u(&self, o: usize) -> Option<u32> {
        u32le(self.0, o.checked_add(BASE)?)
    }

    pub(crate) fn at(&self, o: usize) -> Option<usize> {
        self.u(o).map(|v| v as usize)
    }

    pub(crate) fn bytes(&self, o: usize, n: usize) -> Option<&[u8]> {
        let o = o.checked_add(BASE)?;
        self.0.get(o..o.checked_add(n)?)
    }

    /// A list of `n` pairs of a kind and a position.
    pub(crate) fn pairs(&self, o: usize, n: usize) -> Option<Vec<(u32, usize)>> {
        self.bytes(o, n.checked_mul(8)?)?;
        (0..n).map(|i| Some((self.u(o + 8 * i)?, self.at(o + 8 * i + 4)?))).collect()
    }
}

/// The file being written, without its header.
#[derive(Default)]
pub(crate) struct Out {
    pub(crate) b: Vec<u8>,
    pointers: BTreeSet<u32>,
}

impl Out {
    pub(crate) fn u(&mut self, v: u32) {
        self.b.extend(v.to_be_bytes());
    }

    pub(crate) fn pointer(&mut self, to: usize) {
        self.pointers.insert(self.b.len() as u32);
        self.u(to as u32);
    }

    /// As many words as they are, in the other byte order.
    pub(crate) fn words(&mut self, i: &In, o: usize, n: usize) -> Option<()> {
        let s = i.bytes(o, 4 * n)?;
        self.b.extend(s.chunks_exact(4).flat_map(|w| [w[3], w[2], w[1], w[0]]));
        Some(())
    }

    pub(crate) fn halves(&mut self, i: &In, o: usize, n: usize) -> Option<()> {
        let s = i.bytes(o, 2 * n)?;
        self.b.extend(s.chunks_exact(2).flat_map(|w| [w[1], w[0]]));
        Some(())
    }

    pub(crate) fn align(&mut self, n: usize) {
        self.b.resize(self.b.len().div_ceil(n) * n, 0);
    }

    pub(crate) fn open(&mut self, id: &[u8; 4]) -> usize {
        self.align(16);
        self.b.extend(id);
        self.b.extend([0; 12]);
        self.b.len() - 16
    }

    pub(crate) fn close(&mut self, chunk: usize, main: usize) {
        self.align(16);
        let len = (self.b.len() - chunk - 8) as u32;
        self.b[chunk + 4..chunk + 8].copy_from_slice(&len.to_le_bytes());
        self.b[chunk + 8..chunk + 12].copy_from_slice(&(main as u32).to_be_bytes());
    }

    /// A list of pairs of a kind and a position; gives where it is.
    pub(crate) fn pairs(&mut self, list: &[(u32, usize)]) -> usize {
        let at = self.b.len();
        for (kind, to) in list {
            self.u(*kind);
            self.pointer(*to);
        }
        at
    }
}

/// D3DBLEND, D3DBLENDOP and D3DCMPFUNC as the RSX has them.
fn factor(d: u32) -> Option<u32> {
    Some(match d {
        1 => 0,
        2 => 1,
        3..=11 => 0x300 + d - 3,
        _ => return None,
    })
}

fn equation(d: u32) -> Option<u32> {
    Some(match d {
        0 | 1 => 0x8006,
        2 => 0x800a,
        3 => 0x800b,
        4 => 0x8007,
        5 => 0x8008,
        _ => return None,
    })
}

fn test(d: u32) -> Option<u32> {
    (1..=8).contains(&d).then(|| 0x200 + d - 1)
}

/// D3DTEXTUREADDRESS: repeat, mirror, clamp, border.
fn wrap(d: u32) -> Option<u32> {
    Some(match d {
        1 | 2 => d,
        3 => 5,
        4 => 4,
        _ => return None,
    })
}

fn material(i: &In, o: &mut Out, at: usize) -> Option<usize> {
    let (colour, state, n, tex) = (i.at(at + 8)?, i.at(at + 12)?, i.at(at + 20)?, i.at(at + 24)?);
    let colour_at = o.b.len();
    o.words(i, colour, 19)?;

    let state_at = o.b.len();
    let s: Vec<u32> = (0..7).map(|k| i.u(state + 4 * k)).collect::<Option<_>>()?;
    let two = |v: u32, f: fn(u32) -> Option<u32>| Some(f(v & 0xffff)? << 16 | f(v >> 16)?);
    let blend = [two(s[1], factor)?, two(s[2], factor)?];
    let words = [s[0], blend[0], blend[1], 0, 0, 0, 0, equation(s[4] & 0xffff)? << 16 | s[4] >> 16, two(s[5], test)?, s[6]];
    words.into_iter().for_each(|w| o.u(w));

    if n > 16 {
        return None;
    }
    let wraps: Vec<(u32, u32)> = (0..n)
        .map(|t| i.u(tex + 64 * t + 32).and_then(|w| Some((wrap(w & 0xffff)?, wrap(w >> 16)?))))
        .collect::<Option<_>>()?;
    // The colour past the border of the texture, for those that do not repeat.
    let border = |w: &(u32, u32)| w.0 >= 4 || w.1 >= 4;
    let borders = o.b.len();
    o.b.resize(borders + 16 * wraps.iter().filter(|w| border(w)).count(), 0);
    let tex_at = o.b.len();
    let mut used = 0;
    for (t, w) in wraps.iter().enumerate() {
        o.u(i.u(tex + 64 * t)? & 0x1fff_ffff | 0x4000_0000);
        o.words(i, tex + 64 * t + 4, 7)?;
        o.u(w.0);
        o.u(w.1);
        if border(w) {
            o.pointer(borders + 16 * used);
            used += 1;
        } else {
            o.u(0);
        }
        (0..5).for_each(|_| o.u(0));
    }

    let main = o.b.len();
    o.words(i, at, 2)?;
    o.pointer(colour_at);
    o.pointer(state_at);
    o.u(i.u(at + 16)?);
    o.u(n as u32);
    if n > 0 {
        o.pointer(tex_at);
    } else {
        o.u(0);
    }
    Some(main)
}

/// Where the parts of a vertex are, and the kind the console calls it.
struct Vertex {
    kind: u32,
    weights: usize,
    index: bool,
    normal: bool,
    tangents: bool,
    colours: usize,
    coords: usize,
}

impl Vertex {
    fn new(kind: u32, fvf: u32, stride: usize) -> Option<Vertex> {
        let v = Vertex {
            kind,
            weights: match fvf & 0xe {
                2 => 0,
                w @ (6 | 8 | 0xa) => (w as usize - 4) / 2,
                _ => return None,
            },
            index: kind & 0x400 != 0,
            normal: fvf & 0x10 != 0,
            tangents: kind & 0x140 != 0,
            colours: (fvf >> 6 & 1) as usize + (fvf >> 7 & 1) as usize,
            coords: (fvf >> 8 & 15) as usize,
        };
        let size = 12 + 4 * v.weights + 4 * v.index as usize + 12 * v.normal as usize + 24 * v.tangents as usize + 4 * v.colours + 8 * v.coords;
        (size == stride && v.coords <= 3).then_some(v)
    }

    /// Those that follow bones always have three weights, four bones and a normal: the
    /// console's game draws no other.
    fn full(&self) -> bool {
        self.weights > 0
    }

    fn console(&self) -> u32 {
        let coords = (self.coords as u32) << 16 | if self.coords > 0 { 0x10_0000 } else { 0 };
        coords | self.kind & 0x15b | if self.full() { 0xc03 } else { 0 }
    }

    fn stride(&self) -> usize {
        let bones = if self.full() { 28 } else { 12 * self.normal as usize };
        12 + bones + 24 * self.tangents as usize + 4 * self.colours + 8 * self.coords
    }

    fn write(&self, s: &[u8], out: &mut Vec<u8>) {
        let mut at = 0;
        let mut floats = |out: &mut Vec<u8>, n: usize| {
            out.extend(s[at..at + 4 * n].chunks_exact(4).flat_map(|w| [w[3], w[2], w[1], w[0]]));
            at += 4 * n;
            at
        };
        floats(out, 3);
        if self.full() {
            let o = floats(out, self.weights);
            out.resize(out.len() + 12 - 4 * self.weights, 0);
            out.extend_from_slice(if self.index { &s[o..o + 4] } else { &[0, 1, 2, 3] });
            if self.index {
                // Four bytes, not a number.
                floats(&mut Vec::new(), 1);
            }
        }
        if self.normal {
            floats(out, 3);
        } else if self.full() {
            out.extend([0, 0, 0x80, 0x3f].iter().rev().chain(&[0; 8]));
        }
        if self.tangents {
            floats(out, 6);
        }
        for _ in 0..self.colours {
            let o = floats(&mut Vec::new(), 1);
            out.extend([s[o - 2], s[o - 3], s[o - 4], s[o - 1]]);
        }
        floats(out, 2 * self.coords);
    }
}

/// The strips of a mesh as one, with triangles of no area between them: how the
/// console's models are.
fn strips(i: &In, at: usize) -> Option<Vec<u16>> {
    if i.u(at)? != 0x4810 {
        return None;
    }
    let (n, lens, mut from) = (i.at(at + 8)?, i.at(at + 12)?, i.at(at + 16)?);
    let mut out: Vec<u16> = Vec::new();
    for k in 0..n {
        let len = u16::from_le_bytes(i.bytes(lens + 2 * k, 2)?.try_into().ok()?) as usize;
        let strip: Vec<u16> = i.bytes(from, 2 * len)?.chunks_exact(2).map(|b| u16::from_le_bytes([b[0], b[1]])).collect();
        from += 2 * len;
        let (Some(first), last) = (strip.first(), out.last().copied()) else { continue };
        if let Some(last) = last {
            out.extend([last, *first]);
            // A strip starts on an even place, or its triangles face the other way.
            if out.len() % 2 == 1 {
                out.push(*first);
            }
        }
        out.extend(strip);
    }
    Some(out)
}

fn model(b: &[u8], list: &[([u8; 4], usize, usize)]) -> Option<Vec<u8>> {
    let find = |id: &[u8; 4]| list.iter().find(|c| c.0 == *id).map(|c| c.1);
    let i = In(b);
    let mut o = Out::default();
    let mut parts = 1;

    if let Some(at) = find(b"NZTL") {
        parts += 1;
        let main = u32le(b, at)? as usize;
        let (n, from) = (i.at(main)?, i.at(main + 4)?);
        let chunk = o.open(b"NCTL");
        let entries = o.b.len();
        i.bytes(from, n.checked_mul(20)?)?;
        let mut names = entries + 20 * n + 8;
        let mut text = Vec::new();
        for k in 0..n {
            let e = from + 20 * k;
            let s = i.0.get(i.at(e + 4)? + BASE..)?;
            let s = &s[..=s.iter().position(|c| *c == 0)?];
            o.u(i.u(e)?);
            o.pointer(names);
            o.halves(&i, e + 8, 2)?;
            o.words(&i, e + 12, 2)?;
            names += s.len();
            text.extend_from_slice(s);
        }
        let to = o.b.len();
        o.u(n as u32);
        o.pointer(entries);
        o.b.extend(text);
        o.close(chunk, to);
    }

    let chunk = o.open(b"NCOB");
    let obj = u32le(b, find(b"NZOB")?)? as usize;
    let w: Vec<usize> = (4..16).map(|k| i.at(obj + 4 * k)).collect::<Option<_>>()?;
    let [materials, mat_at, vertices, vtx_at, prims, pri_at, nodes, depth, node_at, bones, subs, sub_at] = w[..] else { return None };

    let nodes_to = o.b.len();
    for k in 0..nodes {
        let e = node_at + 0x90 * k;
        o.words(&i, e, 1)?;
        o.halves(&i, e + 4, 4)?;
        o.words(&i, e + 12, 33)?;
    }

    let mut list = Vec::new();
    for (_, at) in i.pairs(mat_at, materials)? {
        list.push((2, material(&i, &mut o, at)?));
    }
    let materials_to = o.pairs(&list);

    // The vertices themselves go last.
    let mut data: Vec<(usize, Vec<u8>)> = Vec::new();
    let mut list = Vec::new();
    for (_, at) in i.pairs(vtx_at, vertices)? {
        let w: Vec<usize> = (0..7).map(|k| i.at(at + 4 * k)).collect::<Option<_>>()?;
        let [kind, fvf, stride, n, from, palette, bones] = w[..] else { return None };
        let v = Vertex::new(kind as u32, fvf as u32, stride)?;
        if palette > 16 {
            return None;
        }
        let mut new = Vec::with_capacity(n.min(0x1_0000) * v.stride());
        i.bytes(from, n.checked_mul(stride)?)?.chunks_exact(stride).for_each(|s| v.write(s, &mut new));
        let palette_to = o.b.len();
        for k in 0..palette {
            o.b.extend((i.u(bones + 4 * k)? as u16).to_be_bytes());
        }
        o.align(4);
        let to = o.b.len();
        o.u(v.console());
        o.u(v.stride() as u32);
        o.u(n as u32);
        data.push((o.b.len(), new));
        o.pointer(0);
        o.u(palette as u32);
        if palette > 0 {
            o.pointer(palette_to);
        } else {
            o.u(0);
        }
        (0..5).for_each(|_| o.u(0));
        list.push((1, to));
    }
    let vertices_to = o.pairs(&list);

    let mut list = Vec::new();
    for (_, at) in i.pairs(pri_at, prims)? {
        let index = strips(&i, at)?;
        o.align(16);
        let index_to = o.b.len();
        index.iter().for_each(|v| o.b.extend(v.to_be_bytes()));
        o.align(4);
        let count = o.b.len();
        o.u(index.len() as u32);
        o.pointer(index_to);
        let to = o.b.len();
        o.u(6); // CELL_GCM_PRIMITIVE_TRIANGLE_STRIP
        o.pointer(count);
        o.u(0x1403); // GL_UNSIGNED_SHORT
        o.pointer(count + 4);
        o.u(1);
        o.u(2 * index.len() as u32);
        o.pointer(index_to);
        o.u(0);
        list.push((1, to));
    }
    let prims_to = o.pairs(&list);

    let mut all = Vec::new();
    i.bytes(sub_at, subs.checked_mul(20)?)?;
    for k in 0..subs {
        let e = sub_at + 20 * k;
        let (n, mesh, tex, tex_at) = (i.at(e + 4)?, i.at(e + 8)?, i.at(e + 12)?, i.at(e + 16)?);
        let mesh_to = o.b.len();
        i.bytes(mesh, n.checked_mul(40)?)?;
        for m in 0..n {
            o.words(&i, mesh + 40 * m, 9)?;
            (0..3).for_each(|_| o.u(0));
        }
        let tex_to = o.b.len();
        o.words(&i, tex_at, tex)?;
        all.push((i.u(e)?, n, mesh_to, tex, tex_to));
    }
    let subs_to = o.b.len();
    for (kind, n, mesh, tex, tex_to) in all {
        o.u(kind);
        o.u(n as u32);
        o.pointer(mesh);
        o.u(tex as u32);
        o.pointer(tex_to);
    }

    let to = o.b.len();
    o.words(&i, obj, 4)?;
    for (n, at) in [(materials, materials_to), (vertices, vertices_to), (prims, prims_to)] {
        o.u(n as u32);
        o.pointer(at);
    }
    o.u(nodes as u32);
    o.u(depth as u32);
    o.pointer(nodes_to);
    o.u(bones as u32);
    o.u(subs as u32);
    o.pointer(subs_to);
    o.words(&i, obj + 64, 6)?;

    for (pointer, vertices) in data {
        o.align(16);
        let at = o.b.len() as u32;
        o.b[pointer..pointer + 4].copy_from_slice(&at.to_be_bytes());
        o.b.extend(vertices);
    }
    o.close(chunk, to);
    let file = find(b"NFN0").and_then(|at| {
        let s = b.get(at + 8..)?;
        Some(s[..s.iter().position(|c| *c == 0)?].to_vec())
    });
    Some(finish(o, parts, file.unwrap_or_default()))
}

pub(crate) fn finish(o: Out, parts: u32, mut file: Vec<u8>) -> Vec<u8> {
    let body = o.b.len() as u32;
    let mut list = Out::default();
    let chunk = list.open(b"NOF0");
    list.b.truncate(8);
    list.u(o.pointers.len() as u32);
    list.u(0);
    o.pointers.iter().for_each(|p| list.u(*p));
    list.close(chunk, o.pointers.len());

    let mut out = b"NCIF".to_vec();
    out.extend(24u32.to_le_bytes());
    for v in [parts, BASE as u32, body, BASE as u32 + body, list.b.len() as u32, 1] {
        out.extend(v.to_be_bytes());
    }
    out.extend(o.b);
    out.extend(list.b);
    let mut last = Out::default();
    let chunk = last.open(b"NFN0");
    file.push(0);
    name(&mut file);
    last.b.extend(file);
    last.close(chunk, 0);
    last.b.extend(b"NEND");
    last.b.extend(8u32.to_le_bytes());
    last.b.extend([0; 8]);
    out.extend(last.b);
    out
}

/// Effects: a tree of nodes of words, but for names, colours and pairs of 16 bits.
fn effect(b: &[u8]) -> Option<Vec<u8>> {
    // The console's own have this field the other way round.
    if b.get(4..8)? != [0, 0, 2, 0] {
        return None;
    }
    let mut fixed: BTreeMap<usize, bool> = BTreeMap::from([(0, false)]);
    let mut todo = vec![u32le(b, 12)? as usize];
    while let Some(at) = todo.pop() {
        if at == 0 || fixed.contains_key(&at) {
            continue;
        }
        let kind = u16::from_le_bytes(b.get(at + 2..at + 4)?.try_into().ok()?);
        let (colours, pair): (&[usize], usize) = match kind {
            0x200 | 0x201 => (&[0x74, 0x78], 0x80),
            0x202 => (&[0x68, 0x6c, 0x70, 0x74], 0x7c),
            0x203 => (&[0x78, 0x7c], 0x84),
            0x204 => (&[0x8c, 0x90], 0),
            0x100..=0x103 | 0x300..=0x305 => (&[], 0),
            _ => return None,
        };
        fixed.extend([8, 12, 16].iter().chain(colours).map(|o| (at + o, false)));
        fixed.insert(at + pair, true);
        fixed.insert(at, true);
        todo.extend([u32le(b, at + 20)? as usize, u32le(b, at + 24)? as usize]);
    }
    let words = b.chunks(4).enumerate().flat_map(|(i, w)| match (fixed.get(&(4 * i)), w) {
        (None, [a, b, c, d]) => vec![*d, *c, *b, *a],
        (Some(true), [a, b, c, d]) => vec![*b, *a, *d, *c],
        _ => w.to_vec(),
    });
    Some(words.collect())
}

/// Sprite layouts (`#AMA`) as the console's, given the console's own file of that name:
/// names and colours are what both have the same way, everything else is words.
pub fn layout(b: &[u8], own: &[u8]) -> Option<Vec<u8>> {
    if b.len() != own.len() || !b.starts_with(b"#AMA") || u32le(b, 12)?.to_be_bytes() != own[12..16] {
        return None;
    }
    let same = |(x, y): (&[u8], &[u8])| if x == y { x.to_vec() } else { x.iter().rev().copied().collect() };
    Some(b.chunks(4).zip(own.chunks(4)).flat_map(same).collect())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn what_is_not_of_the_pc_version_is_left_out() {
        for b in [&b""[..], b"NZIF", b"NCIF\x18\0\0\0", b"#AME\0\x02\0\0", b"NZIF\xff\xff\xff\xff\0\0\0\0", &[0; 64]] {
            assert!(convert(b).is_none());
            assert!(textures(b).is_empty());
        }
    }

    #[test]
    fn a_track_of_an_animation() {
        let le = |v: &[u32]| v.iter().flat_map(|v| v.to_le_bytes()).collect::<Vec<u8>>();
        let mut b = b"NZIF".to_vec();
        b.extend(le(&[24, 1, 0x20, 0x60, 0x80, 0x10, 1]));
        b.extend(b"NZMO");
        // Main at 0x3c, one track at 0x14 with a key of 16 bits at 0x10.
        b.extend(le(&[0x58, 0x3c, 0]));
        b.extend([1, 0, 2, 3]);
        b.extend(le(&[0x812, 0x20002, 7, 0, 0, 0, 0, 1, 4, 0x10]));
        b.extend(le(&[0x1001_0001, 0, 0, 1, 0x14, 0x4270_0000, 0, 0, 0]));
        b.extend(b"NEND");
        b.extend(le(&[8, 0, 0]));
        let c = convert(&b).unwrap();
        assert_eq!(c.len(), b.len());
        assert_eq!((&c[..4], &c[0x20..0x24]), (&b"NCIF"[..], &b"NCMO"[..]));
        assert_eq!(c[0x24..0x28], b[0x24..0x28]);
        assert_eq!(c[0x30..0x38], [0, 1, 3, 2, 0, 0, 8, 0x12]);
        assert!(convert(&c).is_none());
    }

    #[test]
    fn strips_are_joined_without_turning_them() {
        let mut b = vec![0; BASE];
        for v in [0x4810u32, 7, 2, 0x14, 0x18] {
            b.extend(v.to_le_bytes());
        }
        for v in [3u16, 4, 0, 1, 2, 5, 6, 7, 8] {
            b.extend(v.to_le_bytes());
        }
        assert_eq!(strips(&In(&b), 0).unwrap(), [0, 1, 2, 2, 5, 5, 5, 6, 7, 8]);
    }

    /// Two parts with a second texture each: `A` with steps of light, `B` with a reflection.
    #[test]
    fn painted_textures_lose_the_light_of_the_console() {
        const NAMES: usize = 0x100;
        const MODEL: usize = 0x200;
        let mut d = vec![0u8; 0x600];
        let mut put = |at: usize, v: &[u32]| v.iter().enumerate().for_each(|(i, v)| d[at + 4 * i..at + 4 * i + 4].copy_from_slice(&v.to_be_bytes()));
        put(0, &[NAMES as u32]);
        put(NAMES, &[4, 0x110]);
        (0..4).for_each(|i| put(0x110 + 20 * i, &[0, 0x180 + 16 * i as u32]));
        put(MODEL + 16, &[2, 0x240]);
        for i in 0..2u32 {
            let m = 0x280 + 0x40 * i as usize;
            put(0x240 + 8 * i as usize, &[0, m as u32]);
            put(m, &[0, 0, 0x300 + 0x80 * i, 0, 0, 2, 0x400 + 0x80 * i]);
            put(0x300 + 0x80 * i as usize, &[0x3f00_0000; 16]);
            (0..2).for_each(|t| put(0x400 + 0x80 * i as usize + 64 * t, &[0, 2 * i + t as u32]));
        }
        for (i, n) in ["a.dds", "a_toon.dds", "b.dds", "b_env.dds"].iter().enumerate() {
            d[0x180 + 16 * i..][..n.len()].copy_from_slice(n.as_bytes());
        }
        // Positions count from the end of the header. The names come first, and the chunk of
        // the model has nothing but where it is.
        let mut b = b"NCIF\x18\0\0\0".to_vec();
        b.resize(BASE, 0);
        let first = b.len() + 8;
        b.extend(b"NCOB\x04\0\0\0");
        b.extend((MODEL as u32 + 0x14).to_be_bytes());
        b.extend(b"NCTL");
        b.extend((d.len() as u32).to_le_bytes());
        let shift = b.len() - BASE;
        assert_eq!((first, shift), (0x28, 0x14));
        // Every position moves by the two chunk headers before it.
        let moved = |d: &mut Vec<u8>, at: usize| {
            let v = u32::from_be_bytes(d[at..at + 4].try_into().unwrap()) + shift as u32;
            d[at..at + 4].copy_from_slice(&v.to_be_bytes());
        };
        for at in [0, NAMES + 4, 0x114, 0x128, 0x13c, 0x150, MODEL + 20, 0x244, 0x24c, 0x288, 0x2c8, 0x298, 0x2d8] {
            moved(&mut d, at);
        }
        b.extend(&d);
        b.extend(b"NEND\0\0\0\0");
        let (new, steps) = painted(&b, |_| true).unwrap();
        assert_eq!(steps.into_iter().collect::<Vec<_>>(), ["A_TOON.DDS"]);
        let colour = |b: &[u8], i: usize| (0..16).map(|k| f32::from_be_bytes(b[BASE + shift + 0x300 + 0x80 * i + 4 * k..][..4].try_into().unwrap())).collect::<Vec<_>>();
        assert_eq!(colour(&new, 0), [0.5, 0., 0., 0., 0.5, 0., 0., 0., 0.5, 0., 0., 0., 0.5, 1., 1., 1.]);
        assert_eq!(colour(&new, 1), [0.5; 16]);
        assert_eq!(new.iter().zip(&b).filter(|(a, b)| a != b).count() > 0, new.len() == b.len());
        // Only for textures that are painted, and never outside of the file.
        assert!(painted(&b, |n| n == "B.DDS").is_none());
        (0..b.len()).for_each(|n| assert!(painted(&b[..n], |_| true).is_none()));
    }
}
