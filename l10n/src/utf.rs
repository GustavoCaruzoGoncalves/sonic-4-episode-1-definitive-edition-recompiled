//! `@UTF` tables of CRI, as used by the sound banks: read, change, write.

#[derive(Clone, Debug, PartialEq)]
pub enum Value {
    /// The raw bytes of a number.
    Num(Vec<u8>),
    Text(Vec<u8>),
    Data(Vec<u8>),
}

const ZERO: u8 = 1;
const CONST: u8 = 3;
const PER_ROW: u8 = 5;

#[derive(Clone, Debug)]
pub struct Column {
    pub name: Vec<u8>,
    storage: u8,
    kind: u8,
}

#[derive(Clone, Debug)]
pub struct Table {
    pub name: Vec<u8>,
    pub columns: Vec<Column>,
    pub rows: Vec<Vec<Value>>,
    /// Values of the constant columns, also when there are no rows.
    fixed: Vec<Option<Value>>,
}

fn width(kind: u8) -> Option<usize> {
    Some(match kind {
        0 | 1 => 1,
        2 | 3 => 2,
        4 | 5 | 8 | 10 => 4,
        6 | 7 | 11 => 8,
        _ => return None,
    })
}

fn num(b: &[u8]) -> usize {
    b.iter().fold(0, |a, b| a << 8 | *b as usize)
}

impl Table {
    pub fn read(b: &[u8]) -> Option<Table> {
        if b.get(..4)? != b"@UTF" {
            return None;
        }
        let a = b.get(8..8usize.checked_add(num(b.get(4..8)?))?)?;
        let u = |o: usize, n: usize| Some(num(a.get(o..o + n)?));
        let (rows, strings, data) = (u(0, 4)?, u(4, 4)?, u(8, 4)?);
        let text = |o: usize| {
            let s = a.get(strings.checked_add(o)?..)?;
            Some(s[..s.iter().position(|c| *c == 0)?].to_vec())
        };
        let value = |kind: u8, at: usize| {
            let raw = a.get(at..at + width(kind)?)?;
            Some(match kind {
                10 => Value::Text(text(num(raw))?),
                11 => {
                    let from = data.checked_add(num(&raw[..4]))?;
                    Value::Data(a.get(from..from.checked_add(num(&raw[4..]))?)?.to_vec())
                }
                _ => Value::Num(raw.to_vec()),
            })
        };
        let zero = |kind: u8| {
            Some(match kind {
                10 => Value::Text(b"<NULL>".to_vec()),
                11 => Value::Data(vec![]),
                _ => Value::Num(vec![0; width(kind)?]),
            })
        };
        let (count, wide, n) = (u(16, 2)?, u(18, 2)?, u(20, 4)?);
        let mut at = 24;
        let (mut columns, mut fixed) = (Vec::new(), Vec::new());
        for _ in 0..count {
            let c = Column { name: text(u(at + 1, 4)?)?, storage: a[at] >> 4, kind: a[at] & 15 };
            at += 5;
            fixed.push(match c.storage {
                ZERO => Some(zero(c.kind)?),
                CONST => {
                    let v = value(c.kind, at)?;
                    at += width(c.kind)?;
                    Some(v)
                }
                PER_ROW => None,
                _ => return None,
            });
            columns.push(c);
        }
        if n > a.len() {
            return None;
        }
        let mut out = Vec::new();
        for r in 0..n {
            let mut at = rows + r * wide;
            let mut row = Vec::new();
            for (c, f) in columns.iter().zip(&fixed) {
                row.push(match f {
                    Some(v) => v.clone(),
                    None => {
                        let v = value(c.kind, at)?;
                        at += width(c.kind)?;
                        v
                    }
                });
            }
            out.push(row);
        }
        Some(Table { name: text(u(12, 4)?)?, columns, rows: out, fixed })
    }

    pub fn column(&self, name: &str) -> Option<usize> {
        self.columns.iter().position(|c| c.name == name.as_bytes())
    }

    pub fn write(&self) -> Vec<u8> {
        let mut strings: Vec<u8> = b"<NULL>\0".to_vec();
        let mut known = std::collections::HashMap::from([(b"<NULL>".to_vec(), 0usize)]);
        let mut data: Vec<u8> = Vec::new();
        let mut text = |s: &[u8]| {
            *known.entry(s.to_vec()).or_insert_with(|| {
                let at = strings.len();
                strings.extend_from_slice(s);
                strings.push(0);
                at
            }) as u32
        };
        let name = text(&self.name);
        let mut cell = |out: &mut Vec<u8>, v: &Value, text: &mut dyn FnMut(&[u8]) -> u32| match v {
            Value::Num(b) => out.extend_from_slice(b),
            Value::Text(s) => out.extend(text(s).to_be_bytes()),
            Value::Data(d) => {
                // An empty one has no place.
                if !d.is_empty() {
                    data.resize(data.len().div_ceil(8) * 8, 0);
                }
                out.extend((if d.is_empty() { 0 } else { data.len() as u32 }).to_be_bytes());
                out.extend((d.len() as u32).to_be_bytes());
                data.extend_from_slice(d);
            }
        };
        // A column whose value no longer is the same everywhere moves into the rows.
        let storage: Vec<u8> = (0..self.columns.len())
            .map(|i| match &self.fixed[i] {
                Some(f) if self.rows.iter().all(|r| r[i] == *f) => self.columns[i].storage,
                _ => PER_ROW,
            })
            .collect();
        let mut head = Vec::new();
        for (i, c) in self.columns.iter().enumerate() {
            head.push(storage[i] << 4 | c.kind);
            head.extend(text(&c.name).to_be_bytes());
            if let (CONST, Some(v)) = (storage[i], &self.fixed[i]) {
                cell(&mut head, v, &mut text);
            }
        }
        let mut body = Vec::new();
        for r in &self.rows {
            for (v, s) in r.iter().zip(&storage) {
                if *s == PER_ROW {
                    cell(&mut body, v, &mut text);
                }
            }
        }
        let wide: usize = self.columns.iter().zip(&storage).filter(|c| *c.1 == PER_ROW).filter_map(|c| width(c.0.kind)).sum();
        let rows_at = 24 + head.len();
        let strings_at = rows_at + body.len();
        let data_at = (strings_at + strings.len()).div_ceil(8) * 8;
        let end = (data_at + data.len()).div_ceil(8) * 8;
        let mut out = b"@UTF".to_vec();
        for v in [end, rows_at, strings_at, data_at, name as usize] {
            out.extend((v as u32).to_be_bytes());
        }
        out.extend((self.columns.len() as u16).to_be_bytes());
        out.extend((wide as u16).to_be_bytes());
        out.extend((self.rows.len() as u32).to_be_bytes());
        out.extend(head);
        out.extend(body);
        out.extend(strings);
        out.resize(8 + data_at, 0);
        out.extend(data);
        out.resize(8 + end, 0);
        out
    }
}
