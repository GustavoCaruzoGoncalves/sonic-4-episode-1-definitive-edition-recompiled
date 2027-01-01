//! The first Sonic of the phone version: the model of few triangles that the application
//! for iPhone had before its HD version, with its own animations. While he waits he
//! listens to music with a phone in his hands. See docs/CLASSIC_SONIC.md.
//!
//! `extract` takes the player's own copy apart, `files` makes the console's files of it.
//!
//! His skeleton has 17 bones where the console's has 106. The game puts things in his
//! hands or on his head by the number of the bone, so the new model keeps all of the
//! console's, each fixed to the old bone that moves that part, and the old ones come after
//! them. The phone version changes the whole model for the one with the phone. Here both
//! pairs of hands are in one model, and the animations give one of them no size.

use crate::cpk::Cpk;
use crate::nn::{chunks, finish, In, Out, BASE};
use crate::{amb, dds, mobile, pvr};
use std::collections::{BTreeMap, BTreeSet};
use std::io::{Read, Seek};
use std::path::Path;

/// In the folder that `extract` writes.
pub const MARK: &str = "classic.ini";

/// The file that tells whether there is a Sonic to look at.
pub const MODEL: &str = "G_COM/PLY/SON_MDL.AMB";

const FOLDER: &str = "G_COM/PLY";
const TAKEN: [&str; 5] = ["SON_MDL.AMB", "SON_TEX.AMB", "SON_MTN.AMB", "SSON_MDL.AMB", "SSON_TEX.AMB"];

/// The bone each of the old ones hangs from, which tells the old skeleton from others.
const PARENTS: [i16; 17] = [-1, 0, 1, 2, 3, 4, 2, 6, 7, 2, 9, 10, 11, 9, 13, 14, 9];
/// The hands, the only part the model with the phone has in another form.
const HANDS: [usize; 2] = [12, 15];
/// How many bones the console's model has, and which old one moves each of them.
const BONES: usize = 106;

fn mover(bone: usize) -> usize {
    match bone {
        0..=1 => bone,
        3 => 6,
        4 | 8 => 7,
        5..=7 => 8,
        9 => 3,
        10 | 14 => 4,
        11..=13 => 5,
        2 | 15..=16 => 2,
        20..=56 => 16,
        58..=59 => 10,
        60..=61 => 11,
        62..=77 => 12,
        79 | 98 => 13,
        80 | 97 => 14,
        81..=96 => 15,
        17..=19 | 57 | 78 | 99..=100 => 9,
        _ => 1,
    }
}

/// Where an old bone is in the new model: after the console's, and after the hands of
/// the arms that come before it.
fn moved(old: usize) -> usize {
    if old < 2 { old } else { BONES + old - 2 + 2 * HANDS.iter().filter(|h| old > **h).count() }
}

/// The hands as they are, and those with the phone. Each follows the bone it hangs from:
/// the game goes from a bone to its children and through the tracks of an animation by
/// number, once, so hands at the end would take it past the other arm and the head.
const PLAIN: [usize; 2] = [BONES + 11, BONES + 16];
const PHONE: [usize; 2] = [BONES + 12, BONES + 17];

type Matrix = [[f64; 4]; 4];

fn times(a: &Matrix, b: &Matrix) -> Matrix {
    std::array::from_fn(|i| std::array::from_fn(|j| (0..4).map(|k| a[i][k] * b[k][j]).sum()))
}

/// The inverse of a matrix that turns and moves.
fn inverse(m: &Matrix) -> Matrix {
    std::array::from_fn(|i| {
        std::array::from_fn(|j| match (i, j) {
            (3, _) => (j == 3) as u8 as f64,
            (_, 3) => -(0..3).map(|k| m[k][i] * m[k][3]).sum::<f64>(),
            _ => m[j][i],
        })
    })
}

/// The angles of a turn around X, then Y, then Z, a whole one being 65536.
fn angles(m: &Matrix) -> [i32; 3] {
    let y = (-m[2][0]).clamp(-1.0, 1.0).asin();
    let (x, z) = if m[2][0].abs() < 0.999_999 { (m[2][1].atan2(m[2][2]), m[1][0].atan2(m[0][0])) } else { ((-m[1][2]).atan2(m[1][1]), 0.0) };
    [x, y, z].map(|a| (a / std::f64::consts::TAU * 65536.0).round() as i32)
}

/// Numbers in a model, in the order of the version it is of.
struct Model<'a> {
    b: &'a [u8],
    big: bool,
    main: usize,
    names: Vec<String>,
}

impl<'a> Model<'a> {
    fn open(b: &'a [u8]) -> Option<Model<'a>> {
        let big = b.starts_with(b"NCIF");
        if !big && !b.starts_with(b"NIIF") {
            return None;
        }
        let mut m = Model { b, big, main: 0, names: vec![] };
        // The header comes before the place the pointers count from.
        for (id, at, _) in chunks(b)?.into_iter().filter(|c| c.1 >= BASE) {
            let to = m.u(at - BASE)? as usize;
            match &id[2..] {
                b"OB" => m.main = to,
                b"TL" => {
                    let list = m.at(to + 4)?;
                    for i in 0..m.at(to)?.min(4096) {
                        let s = b.get(m.at(list + 20 * i + 4)?.checked_add(BASE)?..)?;
                        m.names.push(String::from_utf8_lossy(&s[..s.iter().position(|c| *c == 0)?]).into_owned());
                    }
                }
                _ => {}
            }
        }
        (m.main > 0).then_some(m)
    }

    fn four(&self, o: usize) -> Option<[u8; 4]> {
        self.b.get(o.checked_add(BASE)?..o.checked_add(BASE + 4)?)?.try_into().ok()
    }

    fn u(&self, o: usize) -> Option<u32> {
        self.four(o).map(|b| if self.big { u32::from_be_bytes(b) } else { u32::from_le_bytes(b) })
    }

    fn at(&self, o: usize) -> Option<usize> {
        self.u(o).map(|v| v as usize)
    }

    fn f(&self, o: usize) -> Option<f32> {
        self.u(o).map(f32::from_bits)
    }

    fn half(&self, o: usize) -> Option<u16> {
        let b = self.b.get(o.checked_add(BASE)?..o.checked_add(BASE + 2)?)?.try_into().ok()?;
        Some(if self.big { u16::from_be_bytes(b) } else { u16::from_le_bytes(b) })
    }

    fn bones(&self) -> Option<usize> {
        self.at(self.main + 40).filter(|n| *n <= 1024)
    }

    fn bone(&self, i: usize) -> Option<usize> {
        self.at(self.main + 48)?.checked_add(0x90 * i)
    }

    fn parent(&self, i: usize) -> Option<i16> {
        self.half(self.bone(i)? + 6).map(|v| v as i16)
    }

    /// Where a bone is before anything moves.
    fn rest(&self, i: usize) -> Option<Matrix> {
        let o = self.bone(i)? + 48;
        let mut m = [[0.0; 4]; 4];
        for (r, row) in m.iter_mut().enumerate() {
            for (c, v) in row.iter_mut().enumerate() {
                *v = self.f(o + 4 * (4 * c + r))? as f64;
            }
        }
        Some(inverse(&m))
    }

    /// The old Sonic and no other: the HD model has the same name.
    fn is_old(&self) -> bool {
        self.bones().is_some_and(|n| n >= PARENTS.len() && n < BONES) && PARENTS.iter().enumerate().all(|(i, p)| self.parent(i) == Some(*p))
    }

    /// The meshes with the bones by number, and the triangles with the front as it was.
    fn meshes(&self) -> Option<Vec<Mesh>> {
        let m = self.main;
        // The matrices of the vertices have their own numbers.
        let mut of = BTreeMap::new();
        for i in 0..self.bones()? {
            of.insert(self.half(self.bone(i)? + 4)?, i);
        }
        let (n, list, strips) = (self.at(m + 24)?.min(64), self.at(m + 28)?, self.at(m + 36)?);
        (0..n).map(|i| {
            let a = self.at(list + 8 * i + 4)?;
            let (count, parts, rows, palette, bones) = (self.at(a + 4)?, self.at(a + 8)?, self.at(a + 12)?, self.at(a + 24)?, self.at(a + 28)?);
            let part = |kind: usize| (0..parts.min(16)).map(|k| rows + 20 * k).find(|r| self.at(*r) == Some(kind));
            let get = |kind| part(kind).and_then(|r| Some((self.at(r + 4)?, self.at(r + 12)?, self.at(r + 16)?)));
            let (at, weights, index, normal, uv) = (get(1)?, get(2)?, get(4)?, get(8)?, get(0x100)?);
            if weights.0 > 3 || index.0 < weights.0 || count > 0xffff {
                return None;
            }
            let palette: Vec<usize> = (0..palette.min(64)).map(|k| of.get(&self.half(bones + 2 * k)?).copied()).collect::<Option<_>>()?;
            let vertices = (0..count).map(|v| {
                let floats = |p: (usize, usize, usize), k: usize| self.f(p.2 + p.1 * v + 4 * k);
                let mut out = Vertex { at: [floats(at, 0)?, floats(at, 1)?, floats(at, 2)?], normal: [floats(normal, 0)?, floats(normal, 1)?, floats(normal, 2)?], uv: [floats(uv, 0)?, floats(uv, 1)?], bones: vec![] };
                for k in 0..weights.0 {
                    let w = floats(weights, k)?;
                    if w > 0.0 {
                        let b = *self.b.get(BASE + index.2 + index.1 * v + k)?;
                        out.bones.push((*palette.get(b as usize)?, w));
                    }
                }
                Some(out)
            }).collect::<Option<Vec<_>>>()?;
            let p = self.at(strips + 8 * i + 4)?;
            let (len, from) = (self.at(self.at(p + 4)?)?, self.at(p + 24)?);
            let strip: Vec<u16> = (0..len.min(0x1_0000)).map(|k| self.half(from + 2 * k)).collect::<Option<_>>()?;
            let triangles: Vec<[u16; 3]> = strip.windows(3).enumerate()
                .map(|(k, t)| if k % 2 == 0 { [t[0], t[1], t[2]] } else { [t[1], t[0], t[2]] })
                .filter(|t| t[0] != t[1] && t[1] != t[2] && t[0] != t[2]).collect();
            triangles.iter().flatten().all(|v| (*v as usize) < count).then_some(Mesh { vertices, triangles })
        }).collect()
    }
}

#[derive(Clone)]
struct Vertex {
    at: [f32; 3],
    normal: [f32; 3],
    uv: [f32; 2],
    bones: Vec<(usize, f32)>,
}

struct Mesh {
    vertices: Vec<Vertex>,
    triangles: Vec<[u16; 3]>,
}

type Places = [[i32; 3]; 3];

impl Mesh {
    /// A triangle by where its corners are, whichever comes first.
    fn places(&self, t: &[u16; 3]) -> Places {
        let mut p = t.map(|v| self.vertices[v as usize].at.map(|c| (c * 256.0).round() as i32));
        p.sort();
        p
    }

    /// The hand all of a triangle belongs to.
    fn hand(&self, t: &[u16; 3]) -> Option<usize> {
        HANDS.into_iter().position(|h| t.iter().all(|v| self.vertices[*v as usize].bones.iter().all(|b| b.0 == h)))
    }

    /// Takes the triangles of the hands that `other` does not have, fixed to `bones`.
    fn split(&mut self, other: &BTreeSet<Places>, bones: [usize; 2], to: &mut Mesh) {
        let (out, keep): (Vec<[u16; 3]>, Vec<_>) = std::mem::take(&mut self.triangles).into_iter().partition(|t| self.hand(t).is_some() && !other.contains(&self.places(t)));
        self.triangles = keep;
        for t in out {
            let Some(hand) = self.hand(&t) else { continue };
            let Some(first) = u16::try_from(to.vertices.len()).ok().filter(|n| *n < 0xfff0) else { return };
            to.vertices.extend(t.iter().map(|v| Vertex { bones: vec![(bones[hand], 1.0)], ..self.vertices[*v as usize].clone() }));
            to.triangles.push([first, first + 1, first + 2]);
        }
    }
}

struct Bone {
    flags: u32,
    matrix: i16,
    parent: i16,
    at: [f32; 3],
    turn: [i32; 3],
    size: f32,
    /// Its matrix before anything moves, turned round, as it is in the file.
    rest: [u32; 16],
}

/// `with` is the model with the phone; without it this is the ball, whose bones are those
/// of the console. Gives the new model and the name of its texture.
fn model(old: &[u8], with: Option<&[u8]>, own: &[u8], file: &str) -> Option<(Vec<u8>, String)> {
    let (old, own) = (Model::open(old)?, Model::open(own)?);
    let mut meshes = old.meshes()?;
    let mut bones: Vec<Bone> = Vec::new();
    let read = |m: &Model, i: usize, matrix: i16, parent: i16| {
        let o = m.bone(i)?;
        let three = |at: usize| Some([m.u(o + at)?, m.u(o + at + 4)?, m.u(o + at + 8)?]);
        let mut rest = [0; 16];
        for (k, r) in rest.iter_mut().enumerate() {
            *r = m.u(o + 48 + 4 * k)?;
        }
        Some(Bone { flags: m.u(o)?, matrix, parent, at: three(12)?.map(f32::from_bits), turn: three(24)?.map(|v| v as i32), size: m.f(o + 36)?, rest })
    };
    if let Some(with) = with {
        let with = Model::open(with)?;
        if !old.is_old() || !with.is_old() || own.bones()? != BONES {
            return None;
        }
        // Everything but the hands is the same in both, so it is taken once.
        let places = |m: &[Mesh]| m.iter().flat_map(|m| m.triangles.iter().map(|t| m.places(t))).collect::<BTreeSet<_>>();
        let mut other = with.meshes()?;
        let (here, there) = (places(&meshes), places(&other));
        let (mut plain, mut phone) = (Mesh { vertices: vec![], triangles: vec![] }, Mesh { vertices: vec![], triangles: vec![] });
        meshes.iter_mut().for_each(|m| m.split(&there, PLAIN, &mut plain));
        other.iter_mut().for_each(|m| m.split(&here, PHONE, &mut phone));
        if meshes.iter().flat_map(|m| &m.vertices).flat_map(|v| &v.bones).any(|b| b.0 >= PARENTS.len()) {
            return None;
        }
        for v in meshes.iter_mut().flat_map(|m| &mut m.vertices) {
            v.bones.iter_mut().for_each(|b| b.0 = moved(b.0));
        }
        meshes.extend([plain, phone]);

        for i in 0..BONES {
            let by = mover(i);
            if i < 2 {
                bones.push(read(&own, i, -1, own.parent(i)?)?);
                continue;
            }
            // Where it is from the one that moves it.
            let from = times(&inverse(&old.rest(by)?), &own.rest(i)?);
            // The last ones have no part of him: they are what the game draws him with.
            let mut b = read(&own, i, -1, moved(by) as i16)?;
            if i <= 100 {
                b.flags = b.flags & !0xf | 4;
                b.at = [0, 1, 2].map(|k| from[k][3] as f32);
                b.turn = angles(&from);
            }
            bones.push(b);
        }
        let mut last = 0;
        for i in 2..PARENTS.len() {
            let matrix = old.half(old.bone(i)? + 4)? as i16;
            last = last.max(matrix + 1);
            bones.push(read(&old, i, matrix, moved(PARENTS[i] as usize) as i16)?);
        }
        let mut hands = Vec::new();
        for (k, (i, to)) in HANDS.iter().chain(&HANDS).zip(PLAIN.iter().chain(&PHONE)).enumerate() {
            let mut b = read(&old, *i, last + k as i16, moved(*i) as i16)?;
            b.flags = b.flags & !0x7 | if k < 2 { 7 } else { 3 };
            (b.at, b.turn, b.size) = ([0.0; 3], [0; 3], if k < 2 { 1.0 } else { 0.0 });
            hands.push((*to, b));
        }
        hands.sort_by_key(|h| h.0);
        hands.into_iter().for_each(|(to, b)| bones.insert(to, b));
    } else {
        if old.bones()? != own.bones()? {
            return None;
        }
        for i in 0..old.bones()? {
            bones.push(read(&old, i, old.half(old.bone(i)? + 4)? as i16, old.parent(i)?)?);
        }
    }
    write(&own, &bones, &meshes, if with.is_some() { 101 } else { own.u(own.at(own.at(own.main + 60)? + 8)? + 16)? }, file)
}

/// `own` gives what the console's drawing needs: the material and the list of textures.
fn write(own: &Model, bones: &[Bone], meshes: &[Mesh], node: u32, file: &str) -> Option<(Vec<u8>, String)> {
    let mut o = Out::default();
    let chunk = o.open(b"NCTL");
    let mut text = Vec::new();
    let entries = o.b.len();
    let list = own.at(own.names_at()? + 4)?;
    for (i, n) in own.names.iter().enumerate() {
        o.u(own.u(list + 20 * i)?);
        o.pointer(entries + 20 * own.names.len() + 8 + text.len());
        (2..5).try_for_each(|k| Some(o.u(own.u(list + 20 * i + 4 * k)?)))?;
        text.extend(n.bytes().chain([0]));
    }
    let to = o.b.len();
    o.u(own.names.len() as u32);
    o.pointer(entries);
    o.b.extend(text);
    o.close(chunk, to);

    let chunk = o.open(b"NCOB");
    let bones_to = o.b.len();
    let depth = |mut i: i16| {
        let mut n = 0;
        while let Some(b) = usize::try_from(i).ok().and_then(|i| bones.get(i)).filter(|_| n < 64) {
            (i, n) = (b.parent, n + 1);
        }
        n
    };
    for (i, b) in bones.iter().enumerate() {
        let next = |from: usize, parent: i16| (from..bones.len()).find(|k| bones[*k].parent == parent).map_or(-1, |k| k as i16);
        o.u(b.flags);
        for v in [b.matrix, b.parent, next(0, i as i16), if b.parent < 0 { -1 } else { next(i + 1, b.parent) }] {
            o.b.extend(v.to_be_bytes());
        }
        b.at.iter().for_each(|v| o.u(v.to_bits()));
        b.turn.iter().for_each(|v| o.u(*v as u32));
        (0..3).for_each(|_| o.u(b.size.to_bits()));
        b.rest.iter().for_each(|v| o.u(*v));
        (0..8).for_each(|_| o.u(0));
    }

    // The first material of the console's model, which is that of his body.
    let mat = own.at(own.at(own.main + 20)? + 4)?;
    let (colour, state, n, tex) = (own.at(mat + 8)?, own.at(mat + 12)?, own.at(mat + 20)?.min(8), own.at(mat + 24)?);
    let copy = |o: &mut Out, from: usize, n: usize| {
        let at = o.b.len();
        (0..n).try_for_each(|k| Some(o.u(own.u(from + 4 * k)?)))?;
        Some(at)
    };
    // With the old one, made for another light, he would be too dark.
    let colour_to = copy(&mut o, colour, 19)?;
    let state_to = copy(&mut o, state, 10)?;
    let tex_to = copy(&mut o, tex, 16 * n)?;
    for t in (0..n).map(|t| tex_to + 64 * t) {
        // Repeated in both directions, so there is no colour past the border.
        for (k, v) in [(8, 1u32), (9, 1), (10, 0)] {
            o.b[t + 4 * k..t + 4 * k + 4].copy_from_slice(&v.to_be_bytes());
        }
    }
    let picture = own.names.get(own.at(tex + 4)?)?.clone();
    let mat_to = copy(&mut o, mat, 2)?;
    o.pointer(colour_to);
    o.pointer(state_to);
    o.u(own.u(mat + 16)?);
    o.u(n as u32);
    o.pointer(tex_to);
    let materials = o.pairs(&[(own.u(own.at(own.main + 20)?)?, mat_to)]);

    let mut data = Vec::new();
    let mut lists = Vec::new();
    for m in meshes {
        let used: Vec<usize> = m.vertices.iter().flat_map(|v| v.bones.iter().map(|b| b.0)).collect::<BTreeSet<_>>().into_iter().collect();
        if used.len() > 16 {
            return None;
        }
        let palette = o.b.len();
        used.iter().for_each(|b| o.b.extend(bones[*b].matrix.to_be_bytes()));
        o.align(4);
        let mut new = Vec::with_capacity(48 * m.vertices.len());
        for v in &m.vertices {
            let mut four = [0u8; 4];
            let mut weights = [0f32; 3];
            for (k, (b, w)) in v.bones.iter().take(3).enumerate() {
                four[k] = used.iter().position(|u| u == b)? as u8;
                weights[k] = *w;
            }
            let mut floats = |f: &[f32]| new.extend(f.iter().flat_map(|f| f.to_be_bytes()));
            floats(&v.at);
            floats(&weights);
            new.extend(four);
            let mut floats = |f: &[f32]| new.extend(f.iter().flat_map(|f| f.to_be_bytes()));
            floats(&v.normal);
            floats(&v.uv);
        }
        lists.push((1, o.b.len()));
        // Three weights, four bones, a normal and one place in the texture.
        o.u(0x11_0c03);
        o.u(48);
        o.u(m.vertices.len() as u32);
        data.push((o.b.len(), new));
        o.pointer(0);
        o.u(used.len() as u32);
        o.pointer(palette);
        (0..5).for_each(|_| o.u(0));
    }
    let vertices = o.pairs(&lists);

    let mut lists = Vec::new();
    for m in meshes {
        // One strip, with triangles of no area in between.
        let mut strip: Vec<u16> = Vec::new();
        for t in &m.triangles {
            if let Some(last) = strip.last().copied() {
                strip.extend([last, t[0]]);
                if strip.len() % 2 == 1 {
                    strip.push(t[0]);
                }
            }
            strip.extend(t);
        }
        o.align(16);
        let index = o.b.len();
        strip.iter().for_each(|v| o.b.extend(v.to_be_bytes()));
        o.align(4);
        let count = o.b.len();
        o.u(strip.len() as u32);
        o.pointer(index);
        lists.push((1, o.b.len()));
        o.u(6); // CELL_GCM_PRIMITIVE_TRIANGLE_STRIP
        o.pointer(count);
        o.u(0x1403); // GL_UNSIGNED_SHORT
        o.pointer(count + 4);
        o.u(1);
        o.u(2 * strip.len() as u32);
        o.pointer(index);
        o.u(0);
    }
    let strips = o.pairs(&lists);

    // The first group whose parts move with several bones, not with one.
    let from = own.at(own.main + 60)?;
    let sub = (0..own.at(own.main + 56)?.min(16)).map(|k| from + 20 * k).find(|s| own.at(s + 8).and_then(|m| own.u(m + 20)) == Some(u32::MAX))?;
    let ball: Vec<u32> = (0..4).map(|k| own.u(own.main + 4 * k)).collect::<Option<_>>()?;
    let mesh_to = o.b.len();
    for i in 0..meshes.len() as u32 {
        ball.iter().for_each(|v| o.u(*v));
        [node, u32::MAX, 0, i, i, 0, 0, 0].into_iter().for_each(|v| o.u(v));
    }
    let used = own.at(sub + 12)?.min(64);
    let used_to = copy(&mut o, own.at(sub + 16)?, used)?;
    let subs = o.b.len();
    o.u(own.u(sub)?);
    o.u(meshes.len() as u32);
    o.pointer(mesh_to);
    o.u(used as u32);
    o.pointer(used_to);

    let to = o.b.len();
    ball.iter().for_each(|v| o.u(*v));
    for (n, at) in [(1, materials), (meshes.len(), vertices), (meshes.len(), strips)] {
        o.u(n as u32);
        o.pointer(at);
    }
    o.u(bones.len() as u32);
    o.u((0..bones.len()).map(|i| depth(i as i16)).max()?);
    o.pointer(bones_to);
    o.u(bones.iter().map(|b| b.matrix + 1).max()? as u32);
    o.u(1);
    o.pointer(subs);
    o.u(own.u(own.main + 64)?);
    o.u(0x31);
    copy(&mut o, own.main + 72, 4)?;
    for (pointer, vertices) in data {
        o.align(16);
        let at = o.b.len() as u32;
        o.b[pointer..pointer + 4].copy_from_slice(&at.to_be_bytes());
        o.b.extend(vertices);
    }
    o.close(chunk, to);
    Some((finish(o, 2, file.as_bytes().to_vec()), picture))
}

impl Model<'_> {
    fn names_at(&self) -> Option<usize> {
        let at = chunks(self.b)?.into_iter().find(|c| c.0[2..] == *b"TL")?.1;
        self.at(at.checked_sub(BASE)?)
    }
}

/// An animation for the new model. `phone`: with the hands that hold it.
fn motion(b: &[u8], phone: bool, file: &str) -> Option<Vec<u8>> {
    if !b.starts_with(b"NIIF") {
        return None;
    }
    let i = In(b);
    let (_, at, _) = chunks(b)?.into_iter().find(|c| c.0[2..] == *b"MO")?;
    let main = i.at(at.checked_sub(BASE)?)?;
    let (n, list) = (i.at(main + 12)?, i.at(main + 16)?);
    let mut o = Out::default();
    let chunk = o.open(b"NCMO");
    let mut tracks = Vec::new();
    for t in 0..n.min(4096) {
        let s = list + 40 * t;
        let bone = i.at(s + 8)?;
        if bone >= PARENTS.len() {
            continue;
        }
        let (kind, n, size) = (i.u(s)?, i.at(s + 28)?, i.at(s + 32)?);
        let keys = i.bytes(i.at(s + 36)?, n.checked_mul(size)?)?;
        let width = match kind & 0x13 {
            0x12 if size % 2 == 0 => 2,
            1 if size % 4 == 0 => 4,
            _ => return None,
        };
        let to = o.b.len();
        o.b.extend(keys.chunks_exact(width).flat_map(|w| w.iter().rev().copied()));
        o.align(4);
        let mut row: Vec<u32> = (0..9).map(|k| i.u(s + 4 * k)).collect::<Option<_>>()?;
        row[2] = moved(bone) as u32;
        tracks.push((row, to));
    }
    let (from, end) = (i.u(main + 4)?, i.u(main + 8)?);
    for (bones, size) in [(PLAIN, 0f32), (PHONE, 1.0)].into_iter().filter(|_| phone) {
        for bone in bones {
            for kind in [0x8001, 0x1_0001, 0x2_0001] {
                tracks.push((vec![kind, 0x2_0004, bone as u32, from, end, 0, 0, 1, 8], o.b.len()));
                o.u(0);
                o.u(size.to_bits());
            }
        }
    }
    // By bone, as the game reads them.
    tracks.sort_by_key(|t| t.0[2]);
    let rows = o.b.len();
    for (row, to) in &tracks {
        row.iter().for_each(|v| o.u(*v));
        o.pointer(*to);
    }
    let to = o.b.len();
    (0..3).try_for_each(|k| Some(o.u(i.u(main + 4 * k)?)))?;
    o.u(tracks.len() as u32);
    o.pointer(rows);
    o.u(i.u(main + 20)?);
    o.u(0);
    o.u(0);
    o.close(chunk, to);
    Some(finish(o, 1, file.as_bytes().to_vec()))
}

/// The old animation for one of the console's, by name. Those the phone did not have are of
/// the mine cart act with a torch in the hand, of the ending, or not used.
fn stands_for(name: &str) -> Vec<String> {
    if let Some((who, part)) = name.split_once("_FWWAIT") {
        let who = who.trim_end_matches("_TO");
        // His second and third ways of waiting follow the first without a passage, so there he
        // goes on dancing. Super Sonic has only one, which begins when he stands.
        let goes_on = who == "SON" && (part.starts_with('1') || part.starts_with('2'));
        let part = if goes_on || part.ends_with("_02") { "02" } else { "01" };
        return vec![format!("{who}_FWWAIT0_I_{part}"), format!("SON_FWWAIT0_I_{part}")];
    }
    let plain = name.replacen("_TO_", "_", 1);
    let mut out = vec![name.to_string(), plain.clone()];
    out.extend(plain.strip_prefix('S').filter(|p| p.starts_with("SON_")).map(str::to_string));
    out.push(match name {
        "SON_BALL_03" => "SON_BALL_02",
        n if n.starts_with("SON_HANG") => "SON_HANG",
        _ => "SON_FW",
    }.to_string());
    out
}

fn stem(name: &str) -> String {
    let n = name.rsplit('/').next().unwrap_or(name).to_ascii_uppercase();
    n.rsplit_once('.').map_or(n.clone(), |(s, _)| s.to_string())
}

type Parts = BTreeMap<String, Vec<u8>>;

fn parts(b: &[u8]) -> Option<Parts> {
    // In 1.0 some names are there more than once, always with the same animation.
    Some(mobile::inside(b)?.into_iter().map(|(n, at, len)| (stem(&n), b[at..at + len].to_vec())).collect())
}

/// Whether these are the old Sonic and his animations, whatever version they are from.
fn complete(get: impl Fn(&str) -> Option<Parts>) -> Result<(), String> {
    let need = |name: &str| get(name).ok_or(format!("no {name}"));
    let motions = need("SON_MTN.AMB")?;
    for n in ["SON_FW", "SON_WALK", "SON_RUN", "SON_DASH1", "SON_JUMP_F", "SON_FWWAIT0_I_01", "SON_FWWAIT0_I_02"] {
        motions.get(n).and_then(|b| motion(b, false, n)).ok_or(format!("no {n}"))?;
    }
    for who in ["SON", "SSON"] {
        let models = need(&format!("{who}_MDL.AMB"))?;
        for n in [format!("{who}_MODEL"), format!("{who}_MODEL_I")] {
            let m = models.get(&n).and_then(|b| Model::open(b)).ok_or(format!("no {n}"))?;
            if !m.is_old() || m.meshes().is_none() {
                return Err(format!("{n} is another model"));
            }
        }
        picture(&need(&format!("{who}_TEX.AMB"))?).ok_or(format!("no texture for {who}"))?;
    }
    Ok(())
}

/// His only texture. The pictures are stored the other way up.
fn picture(textures: &Parts) -> Option<Vec<u8>> {
    let (1, Some(b)) = (textures.len(), textures.values().next()) else { return None };
    let mut i = pvr::decode(b)?;
    let w = i.w;
    i.px = i.px.chunks_exact(w).rev().flatten().map(|p| [p[0], p[1], p[2], 255]).collect();
    Some(dds::compressed(&i, 1))
}

/// Takes the old Sonic out of an application, with his files loose or in an archive.
/// `read` gives a file by the end of its path.
pub fn extract(mut read: impl FnMut(&str) -> Option<Vec<u8>>, out: &Path) -> Result<(), mobile::Error> {
    let files: BTreeMap<&str, Vec<u8>> = TAKEN.iter().filter_map(|n| Some((*n, read(&format!("{FOLDER}/{n}"))?))).collect();
    complete(|n| parts(files.get(n)?)).map_err(mobile::Error::Wrong)?;
    let at = |p: &Path, e: std::io::Error| mobile::Error::Other(format!("{}: {e}", p.display()));
    std::fs::create_dir_all(out).map_err(|e| at(out, e))?;
    for (n, b) in &files {
        std::fs::write(out.join(n), b).map_err(|e| at(out, e))?;
    }
    std::fs::write(out.join(MARK), "; the first Sonic of the phone version\n").map_err(|e| at(out, e))
}

/// As `extract`, for the archive of a later version.
pub fn extract_archive(package: impl Read + Seek + Send, out: &Path) -> Result<(), mobile::Error> {
    let mut p = mobile::Package::open(package).ok_or_else(|| mobile::Error::Wrong("not a DTRZ archive".into()))?;
    extract(|n| p.read(n), out)
}

/// The console's files that change, with their paths.
pub(crate) fn files(cpk: &mut Cpk, dir: &Path) -> Result<Vec<(String, Vec<u8>)>, String> {
    let read = |n: &str| std::fs::read(dir.join(n)).ok().and_then(|b| parts(&b));
    complete(read)?;
    let motions = read("SON_MTN.AMB").unwrap_or_default();
    let mut out = Vec::new();
    let mut own = |n: &str| -> Result<Vec<(String, String, Vec<u8>)>, String> {
        let path = format!("{FOLDER}/{n}");
        let b = cpk.read(cpk.find(&path).ok_or(format!("{path} is not there"))?)?;
        Ok(amb::walk(&b)?.into_iter().map(|e| (format!("{path}/{}", e.name), stem(&e.name), b[e.start..e.start + e.len].to_vec())).collect())
    };
    for (path, name, _) in own("SON_MTN.AMB")? {
        // The ball is not a Sonic: its bones are the same in both versions.
        if ["SON_SPIN", "SON_SPIN01", "SON_SPIN02"].contains(&name.as_str()) || !path.to_ascii_uppercase().ends_with(".CNM") {
            continue;
        }
        let from = stands_for(&name).into_iter().find_map(|n| motions.get_key_value(&n));
        let new = from.and_then(|(n, b)| motion(b, n.contains("_FWWAIT0_I_"), &format!("{name}.CNM")));
        out.push((path, new.ok_or(format!("{name}: no animation"))?));
    }
    for who in ["SON", "SSON"] {
        let models = read(&format!("{who}_MDL.AMB")).unwrap_or_default();
        let mut pictures = BTreeSet::new();
        for (path, name, b) in own(&format!("{who}_MDL.AMB"))? {
            let Some(old) = models.get(&name) else { continue };
            let with = models.get(&format!("{name}_I")).map(|b| &b[..]);
            let (new, picture) = model(old, with, &b, &format!("{name}.CNO")).ok_or(format!("{name} does not fit"))?;
            pictures.insert(picture.to_ascii_uppercase());
            out.push((path, new));
        }
        let new = read(&format!("{who}_TEX.AMB")).and_then(|t| picture(&t)).ok_or("no texture")?;
        for (path, name, _) in own(&format!("{who}_TEX.AMB"))? {
            if pictures.contains(&format!("{name}.DDS")) {
                out.push((path, new.clone()));
            }
        }
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn close(a: &Matrix, b: &Matrix) -> bool {
        a.iter().flatten().zip(b.iter().flatten()).all(|(a, b)| (a - b).abs() < 1e-3)
    }

    /// X, then Y, then Z.
    fn turned(a: [i32; 3]) -> Matrix {
        let [x, y, z] = a.map(|v| (v as f64 * std::f64::consts::TAU / 65536.0).sin_cos());
        let rx = [[1.0, 0.0, 0.0, 0.0], [0.0, x.1, -x.0, 0.0], [0.0, x.0, x.1, 0.0], [0.0, 0.0, 0.0, 1.0]];
        let ry = [[y.1, 0.0, y.0, 0.0], [0.0, 1.0, 0.0, 0.0], [-y.0, 0.0, y.1, 0.0], [0.0, 0.0, 0.0, 1.0]];
        let rz = [[z.1, -z.0, 0.0, 0.0], [z.0, z.1, 0.0, 0.0], [0.0, 0.0, 1.0, 0.0], [0.0, 0.0, 0.0, 1.0]];
        times(&rz, &times(&ry, &rx))
    }

    #[test]
    fn turns_and_back() {
        for a in [[0, 0, 0], [1000, -2000, 30000], [-16384, 53, 32660], [500, 16384, 0], [500, -16384, 900]] {
            let mut m = turned(a);
            assert!(close(&turned(angles(&m)), &m), "{a:?}");
            (m[0][3], m[1][3], m[2][3]) = (1.5, -2.0, 7.0);
            let one = std::array::from_fn(|i| std::array::from_fn(|j| (i == j) as u8 as f64));
            assert!(close(&times(&inverse(&m), &m), &one));
        }
    }

    #[test]
    fn every_bone_has_one_that_moves_it() {
        assert!((0..BONES).all(|b| mover(b) < PARENTS.len()));
        let new: BTreeSet<usize> = (0..PARENTS.len()).map(moved).chain(PLAIN).chain(PHONE).collect();
        assert_eq!(new.len(), PARENTS.len() + 4);
        assert_eq!(new.last(), Some(&(BONES + 18)));
    }

    /// Going from each bone to its children never comes back to a lower number.
    #[test]
    fn bones_in_the_order_the_game_takes_them() {
        let mut parents = BTreeMap::new();
        (2..PARENTS.len()).for_each(|i| drop(parents.insert(moved(i), moved(PARENTS[i] as usize))));
        for (hands, k) in [(PLAIN, 0), (PLAIN, 1), (PHONE, 0), (PHONE, 1)] {
            assert!(parents.insert(hands[k], moved(HANDS[k])).is_none());
        }
        let all: Vec<usize> = parents.keys().copied().collect();
        assert_eq!(all, (BONES..BONES + PARENTS.len() + 2).collect::<Vec<_>>());
        let (mut seen, mut left) = (vec![], vec![moved(2)]);
        while let Some(b) = left.pop() {
            seen.push(b);
            left.extend(parents.iter().rev().filter(|(_, p)| **p == b).map(|(b, _)| *b));
        }
        assert_eq!(seen, all);
    }

    #[test]
    fn animations_by_name() {
        let first = |n: &str| stands_for(n)[0].clone();
        assert_eq!(first("SON_WALK"), "SON_WALK");
        assert_eq!(first("SON_FWWAIT2_02"), "SON_FWWAIT0_I_02");
        assert_eq!(first("SSON_FWWAIT1_01"), "SSON_FWWAIT0_I_01");
        assert_eq!(first("SON_TO_FWWAIT0_01"), "SON_FWWAIT0_I_01");
        assert_eq!([first("SON_FWWAIT1_01"), first("SON_FWWAIT2_01")], ["SON_FWWAIT0_I_02", "SON_FWWAIT0_I_02"]);
        assert!(stands_for("SON_TO_WALK").contains(&"SON_WALK".to_string()));
        assert!(stands_for("SSON_TO_RUN").contains(&"SON_RUN".to_string()));
        assert_eq!(stands_for("SON_LOOK").last().unwrap(), "SON_FW");
    }

    /// Two tracks: the hand on the right, and a bone that the old Sonic does not have.
    fn animation() -> Vec<u8> {
        let mut b = vec![0u8; BASE];
        b[..8].copy_from_slice(b"NIIF\x18\0\0\0");
        let mut put = |v: &[u32]| b.extend(v.iter().flat_map(|v| v.to_le_bytes()));
        put(&[u32::from_le_bytes(*b"NIMO"), 8 + 8 + 80 + 32, 96, 0]);
        put(&[0x0004_0002, 0xfffe_0006]); // at 16: two keys of 16 bits, time and angle
        for bone in [12, 40] {
            put(&[0x812, 0x2_0002, bone, 0, 0, 0, 0, 2, 4, 16]);
        }
        let main = [0x1001_0001, 0, 60f32.to_bits(), 2, 24, 60f32.to_bits(), 0, 0];
        put(&main);
        b[BASE + 8..BASE + 12].copy_from_slice(&104u32.to_le_bytes());
        b.extend(b"NEND\x08\0\0\0\0\0\0\0\0\0\0\0");
        b
    }

    #[test]
    fn an_animation() {
        for (phone, tracks) in [(false, 1), (true, 13)] {
            let new = motion(&animation(), phone, "A.CNM").unwrap();
            let main = u32::from_be_bytes(new[BASE + 8..BASE + 12].try_into().unwrap()) as usize;
            let u = |o: usize| u32::from_be_bytes(new[BASE + o..BASE + o + 4].try_into().unwrap());
            assert_eq!((u(main), u(main + 12)), (0x1001_0001, tracks));
            let first = u(main + 16) as usize;
            assert_eq!([u(first), u(first + 8)], [0x812, moved(12) as u32]);
            // Times and angles are turned one by one.
            let keys = u(first + 36) as usize;
            assert_eq!([u(keys), u(keys + 4)], [0x0002_0004, 0x0006_fffe]);
            let bones: Vec<u32> = (0..tracks as usize).map(|t| u(first + 40 * t + 8)).collect();
            assert!(bones.windows(2).all(|b| b[0] <= b[1]), "{bones:?}");
            if phone {
                let last = first + 40 * 12;
                assert_eq!((u(last + 8), u(u(last + 36) as usize + 4)), (PHONE[1] as u32, 1f32.to_bits()));
                assert_eq!((u(first + 48), u(u(first + 76) as usize + 4)), (PLAIN[0] as u32, 0));
            }
        }
        let b = animation();
        // All but the padding at the very end.
        (0..b.len() - 8).for_each(|n| assert!(motion(&b[..n], true, "A").is_none()));
        assert!(motion(b"NZIF", false, "A").is_none() && motion(b"NCIF", false, "A").is_none());
    }

    #[test]
    fn something_else_is_refused() {
        assert!(matches!(extract(|_| None, Path::new("/nowhere")), Err(mobile::Error::Wrong(_))));
        assert!(matches!(extract(|_| Some(b"#AMB".to_vec()), Path::new("/nowhere")), Err(mobile::Error::Wrong(_))));
        assert!(matches!(extract_archive(std::io::Cursor::new(b"PK".to_vec()), Path::new("/nowhere")), Err(mobile::Error::Wrong(_))));
    }

    /// With the player's own files: S4_CLASSIC=<the folder of an import>, S4_CPK=<data.cpk>
    #[test]
    fn the_real_one() {
        let (Some(dir), Some(cpk)) = (std::env::var_os("S4_CLASSIC"), std::env::var_os("S4_CPK")) else { return };
        let dir = Path::new(&dir);
        let mut cpk = Cpk::open(Path::new(&cpk)).unwrap();
        let new = files(&mut cpk, dir).unwrap();
        let count = |ext: &str| new.iter().filter(|(n, _)| n.ends_with(ext)).count();
        assert_eq!((count(".CNO"), count(".CNM"), count(".DDS")), (4, 209, 4));

        // Files with damage are refused or read, and nothing worse.
        let old = parts(&std::fs::read(dir.join("SON_MDL.AMB")).unwrap()).unwrap();
        let path = cpk.find(MODEL).unwrap();
        let own = cpk.read(path).unwrap();
        let e = amb::walk(&own).unwrap().into_iter().find(|e| stem(&e.name) == "SON_MODEL").unwrap();
        let own = &own[e.start..e.start + e.len];
        let (a, i) = (&old["SON_MODEL"], &old["SON_MODEL_I"]);
        assert!(model(a, Some(i), own, "A").is_some());
        for k in 0..400 {
            let mut b = a.clone();
            // The second half of the steps goes over the tables at the end.
            let at = if k < 200 { k * b.len() / 200 } else { b.len() - 1 - (k - 200) * 4 };
            b[at] ^= 0xff;
            let _ = model(&b, Some(i), own, "A");
            let _ = model(a, Some(&b), own, "A");
            let _ = model(&b[..at], Some(i), own, "A");
        }
    }
}
