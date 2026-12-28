use png::ColorType;
use std::collections::HashMap;
use std::fs::{self, File, OpenOptions};
use std::io::{Cursor, Read, Seek, SeekFrom, Write};
use std::path::Path;
use std::time::{SystemTime, UNIX_EPOCH};

const OVERRIDE_SCHEMA_VERSION: u32 = 3;

const ICON_ACTION: &[u8] = include_bytes!("../../../android/app/src/main/res/raw/icon_action.png");
const ICON_ANALOG: &[u8] = include_bytes!("../../../android/app/src/main/res/raw/icon_analog.png");
const ICON_DPAD: &[u8] = include_bytes!("../../../android/app/src/main/res/raw/icon_dpd.png");
const ICON_JUMP: &[u8] = include_bytes!("../../../android/app/src/main/res/raw/icon_jump.png");
const ICON_PAUSE: &[u8] = include_bytes!("../../../android/app/src/main/res/raw/icon_pause.png");
const ICON_SUPER: &[u8] = include_bytes!("../../../android/app/src/main/res/raw/icon_super.png");

const UTF_MAGIC: &[u8; 4] = b"@UTF";
const CRILAYLA_MAGIC: &[u8; 8] = b"CRILAYLA";
const DDS_HEADER_SIZE: usize = 128;
const CRILAYLA_HEADER_SIZE: usize = 0x100;
const MAX_CONTAINER_SIZE: usize = 64 * 1024 * 1024;
const MAX_DECOMPRESSED_SIZE: usize = 64 * 1024 * 1024;
const CPK_ALIGN_DEFAULT: u64 = 2048;

const STAMP_MAGIC: &[u8; 8] = b"S4OVRS02";

#[derive(Debug, Clone, PartialEq)]
enum Value {
    U8(u8),
    I8(i8),
    U16(u16),
    I16(i16),
    U32(u32),
    I32(i32),
    U64(u64),
    I64(i64),
    F32(f32),
    F64(f64),
    String(String),
    Bytes(Vec<u8>),
    Guid(Vec<u8>),
}

#[derive(Clone)]
struct Column {
    name: String,
    kind: u8,
    flags: u8,
    default: Option<Value>,
}

struct Row {
    values: Vec<Value>,
    cells: Vec<Option<usize>>,
}

struct UtfTable {
    bytes: Vec<u8>,
    columns: Vec<Column>,
    rows: Vec<Row>,
}

struct Container {
    bytes: Vec<u8>,
    encrypted: bool,
    table: UtfTable,
}

struct CpkEntry {
    row: usize,
    directory: String,
    filename: String,
    file_offset: u64,
    file_size: u64,
    extract_size: u64,
}

enum ApplyResult {
    Updated,
    AlreadyCurrent,
}

fn invalid(message: impl Into<String>) -> String {
    message.into()
}

fn be_u16(bytes: &[u8], offset: usize) -> Result<u16, String> {
    let slice = bytes
        .get(offset..offset + 2)
        .ok_or_else(|| invalid("truncated big-endian u16"))?;
    Ok(u16::from_be_bytes([slice[0], slice[1]]))
}

fn be_u32(bytes: &[u8], offset: usize) -> Result<u32, String> {
    let slice = bytes
        .get(offset..offset + 4)
        .ok_or_else(|| invalid("truncated big-endian u32"))?;
    Ok(u32::from_be_bytes([slice[0], slice[1], slice[2], slice[3]]))
}

fn be_u64(bytes: &[u8], offset: usize) -> Result<u64, String> {
    let slice = bytes
        .get(offset..offset + 8)
        .ok_or_else(|| invalid("truncated big-endian u64"))?;
    Ok(u64::from_be_bytes([
        slice[0], slice[1], slice[2], slice[3], slice[4], slice[5], slice[6], slice[7],
    ]))
}

fn c_string(bytes: &[u8], offset: usize) -> Result<String, String> {
    let tail = bytes
        .get(offset..)
        .ok_or_else(|| invalid("string offset is outside the UTF table"))?;
    let end = tail
        .iter()
        .position(|byte| *byte == 0)
        .ok_or_else(|| invalid("unterminated string in UTF table"))?;
    std::str::from_utf8(&tail[..end])
        .map(str::to_owned)
        .map_err(|error| invalid(format!("invalid UTF-8 in UTF table: {error}")))
}

fn fnv1a_update(mut hash: u64, data: &[u8]) -> u64 {
    for &byte in data {
        hash ^= u64::from(byte);
        hash = hash.wrapping_mul(0x100000001b3);
    }
    hash
}

fn align_up(value: u64, align: u64) -> u64 {
    if align <= 1 {
        return value;
    }
    let rem = value % align;
    if rem == 0 {
        value
    } else {
        value + (align - rem)
    }
}

fn read_value(
    bytes: &[u8],
    kind: u8,
    offset: usize,
    strings: usize,
    data: usize,
) -> Result<(Value, usize), String> {
    let value = match kind {
        0 => (Value::U8(*bytes.get(offset).ok_or("truncated UTF u8")?), 1),
        1 => (
            Value::I8(*bytes.get(offset).ok_or("truncated UTF i8")? as i8),
            1,
        ),
        2 => (Value::U16(be_u16(bytes, offset)?), 2),
        3 => (
            Value::I16(i16::from_be_bytes(be_u16(bytes, offset)?.to_be_bytes())),
            2,
        ),
        4 => (Value::U32(be_u32(bytes, offset)?), 4),
        5 => (
            Value::I32(i32::from_be_bytes(be_u32(bytes, offset)?.to_be_bytes())),
            4,
        ),
        6 => (Value::U64(be_u64(bytes, offset)?), 8),
        7 => (
            Value::I64(i64::from_be_bytes(be_u64(bytes, offset)?.to_be_bytes())),
            8,
        ),
        8 => (Value::F32(f32::from_bits(be_u32(bytes, offset)?)), 4),
        9 => (Value::F64(f64::from_bits(be_u64(bytes, offset)?)), 8),
        10 => {
            let relative = be_u32(bytes, offset)? as usize;
            (
                Value::String(c_string(
                    bytes,
                    strings
                        .checked_add(relative)
                        .ok_or("UTF string offset overflow")?,
                )?),
                4,
            )
        }
        11 => {
            let relative = be_u32(bytes, offset)? as usize;
            let length = be_u32(bytes, offset + 4)? as usize;
            let start = data
                .checked_add(relative)
                .ok_or("UTF data offset overflow")?;
            let end = start
                .checked_add(length)
                .ok_or("UTF data length overflow")?;
            (
                Value::Bytes(
                    bytes
                        .get(start..end)
                        .ok_or("UTF binary value is outside the table")?
                        .to_vec(),
                ),
                8,
            )
        }
        12 => (
            Value::Guid(
                bytes
                    .get(offset..offset + 16)
                    .ok_or("truncated UTF GUID")?
                    .to_vec(),
            ),
            16,
        ),
        _ => return Err(invalid(format!("unsupported UTF column type {kind}"))),
    };
    Ok(value)
}

fn zero_value(kind: u8) -> Result<Value, String> {
    Ok(match kind {
        0 => Value::U8(0),
        1 => Value::I8(0),
        2 => Value::U16(0),
        3 => Value::I16(0),
        4 => Value::U32(0),
        5 => Value::I32(0),
        6 => Value::U64(0),
        7 => Value::I64(0),
        8 => Value::F32(0.0),
        9 => Value::F64(0.0),
        10 => Value::String(String::new()),
        11 => Value::Bytes(Vec::new()),
        12 => Value::Guid(vec![0; 16]),
        _ => return Err(invalid(format!("unsupported UTF column type {kind}"))),
    })
}

impl UtfTable {
    fn parse(bytes: Vec<u8>) -> Result<Self, String> {
        if bytes.get(..4) != Some(UTF_MAGIC) || bytes.len() < 0x20 {
            return Err(invalid("invalid or truncated @UTF table"));
        }
        let declared_size = be_u32(&bytes, 4)? as usize;
        if declared_size
            .checked_add(8)
            .is_none_or(|size| size > bytes.len())
        {
            return Err(invalid("@UTF declared size exceeds its container"));
        }

        let rows_offset = 8usize
            .checked_add(be_u32(&bytes, 8)? as usize)
            .ok_or("@UTF rows offset overflow")?;
        let strings_offset = 8usize
            .checked_add(be_u32(&bytes, 12)? as usize)
            .ok_or("@UTF string pool offset overflow")?;
        let data_offset = 8usize
            .checked_add(be_u32(&bytes, 16)? as usize)
            .ok_or("@UTF data pool offset overflow")?;
        let table_name_offset = be_u32(&bytes, 20)? as usize;
        let column_count = be_u16(&bytes, 24)? as usize;
        let row_width = be_u16(&bytes, 26)? as usize;
        let row_count = be_u32(&bytes, 28)? as usize;
        if strings_offset > bytes.len() || data_offset > bytes.len() {
            return Err(invalid("@UTF pool offset exceeds table bounds"));
        }
        c_string(
            &bytes,
            strings_offset
                .checked_add(table_name_offset)
                .ok_or("@UTF table name offset overflow")?,
        )?;

        let mut columns = Vec::with_capacity(column_count);
        let mut schema_offset = 0x20usize;
        for index in 0..column_count {
            let flags = *bytes.get(schema_offset).ok_or("@UTF schema is truncated")?;
            schema_offset += 1;
            let kind = flags & 0x0f;
            let name = if flags & 0x10 != 0 {
                let relative = be_u32(&bytes, schema_offset)? as usize;
                schema_offset += 4;
                c_string(
                    &bytes,
                    strings_offset
                        .checked_add(relative)
                        .ok_or("@UTF column name offset overflow")?,
                )?
            } else {
                format!("column_{index}")
            };
            let default = if flags & 0x20 != 0 {
                let (value, consumed) =
                    read_value(&bytes, kind, schema_offset, strings_offset, data_offset)?;
                schema_offset = schema_offset
                    .checked_add(consumed)
                    .ok_or("@UTF schema size overflow")?;
                Some(value)
            } else {
                None
            };
            columns.push(Column {
                name,
                kind,
                flags,
                default,
            });
        }

        let rows_end = rows_offset
            .checked_add(
                row_width
                    .checked_mul(row_count)
                    .ok_or("@UTF row size overflow")?,
            )
            .ok_or("@UTF rows end overflow")?;
        if rows_end > bytes.len() {
            return Err(invalid("@UTF rows exceed table bounds"));
        }
        let mut rows = Vec::with_capacity(row_count);
        for row_index in 0..row_count {
            let mut cursor = rows_offset + row_index * row_width;
            let row_end = cursor + row_width;
            let mut values = Vec::with_capacity(column_count);
            let mut cells = Vec::with_capacity(column_count);
            for column in &columns {
                if column.flags & 0x20 != 0 {
                    values.push(
                        column
                            .default
                            .clone()
                            .ok_or("@UTF default value is missing")?,
                    );
                    cells.push(None);
                } else if column.flags & 0x40 != 0 {
                    let cell = cursor;
                    let (value, consumed) =
                        read_value(&bytes, column.kind, cursor, strings_offset, data_offset)?;
                    cursor = cursor
                        .checked_add(consumed)
                        .ok_or("@UTF row cursor overflow")?;
                    values.push(value);
                    cells.push(Some(cell));
                } else {
                    values.push(zero_value(column.kind)?);
                    cells.push(None);
                }
            }
            if cursor > row_end {
                return Err(invalid("@UTF row exceeds its declared stride"));
            }
            rows.push(Row { values, cells });
        }

        Ok(Self {
            bytes,
            columns,
            rows,
        })
    }

    fn column_index(&self, name: &str) -> Option<usize> {
        self.columns.iter().position(|column| column.name == name)
    }

    fn value(&self, row: usize, name: &str) -> Option<&Value> {
        let column = self.column_index(name)?;
        self.rows.get(row)?.values.get(column)
    }

    fn set_u32(&mut self, row: usize, name: &str, value: u32) -> Result<(), String> {
        let column_index = self
            .column_index(name)
            .ok_or_else(|| invalid(format!("missing @UTF column {name}")))?;
        let column = &self.columns[column_index];
        if column.kind != 4 || column.flags & 0x40 == 0 || column.flags & 0x20 != 0 {
            return Err(invalid(format!("@UTF column {name} is not a stored u32")));
        }
        let cell = self.rows[row].cells[column_index]
            .ok_or_else(|| invalid(format!("@UTF column {name} has no row storage")))?;
        self.bytes[cell..cell + 4].copy_from_slice(&value.to_be_bytes());
        self.rows[row].values[column_index] = Value::U32(value);
        Ok(())
    }

    fn set_u64(&mut self, row: usize, name: &str, value: u64) -> Result<(), String> {
        let column_index = self
            .column_index(name)
            .ok_or_else(|| invalid(format!("missing @UTF column {name}")))?;
        let column = &self.columns[column_index];
        if column.kind != 6 || column.flags & 0x40 == 0 || column.flags & 0x20 != 0 {
            return Err(invalid(format!("@UTF column {name} is not a stored u64")));
        }
        let cell = self.rows[row].cells[column_index]
            .ok_or_else(|| invalid(format!("@UTF column {name} has no row storage")))?;
        self.bytes[cell..cell + 8].copy_from_slice(&value.to_be_bytes());
        self.rows[row].values[column_index] = Value::U64(value);
        Ok(())
    }
}

fn value_string(value: Option<&Value>) -> Option<&str> {
    match value {
        Some(Value::String(value)) => Some(value),
        _ => None,
    }
}

fn value_u64(value: Option<&Value>) -> Option<u64> {
    match value {
        Some(Value::U8(value)) => Some(*value as u64),
        Some(Value::U16(value)) => Some(*value as u64),
        Some(Value::U32(value)) => Some(*value as u64),
        Some(Value::U64(value)) => Some(*value),
        _ => None,
    }
}

fn xor_utf_table(bytes: &mut [u8]) {
    let mut key = 0x5fu8;
    for byte in bytes {
        *byte ^= key;
        key = key.wrapping_mul(0x15);
    }
}

fn read_container(file: &mut File, offset: u64) -> Result<Container, String> {
    let file_length = file
        .metadata()
        .map_err(|error| format!("read CPK metadata: {error}"))?
        .len();
    let header_end = offset
        .checked_add(16)
        .ok_or("CPK container offset overflow")?;
    if header_end > file_length {
        return Err(invalid("CPK table header is outside the file"));
    }
    file.seek(SeekFrom::Start(offset))
        .map_err(|error| format!("seek CPK table: {error}"))?;
    let mut header = [0u8; 16];
    file.read_exact(&mut header)
        .map_err(|error| format!("read CPK table header: {error}"))?;
    let table_size = u32::from_le_bytes([header[8], header[9], header[10], header[11]]) as usize;
    if table_size < 0x20 || table_size > MAX_CONTAINER_SIZE {
        return Err(invalid("CPK table size is outside the supported bounds"));
    }
    let total_size = 16usize
        .checked_add(table_size)
        .ok_or("CPK table size overflow")?;
    if offset
        .checked_add(total_size as u64)
        .is_none_or(|end| end > file_length)
    {
        return Err(invalid("CPK table exceeds file bounds"));
    }
    let mut bytes = vec![0u8; total_size];
    bytes[..16].copy_from_slice(&header);
    file.read_exact(&mut bytes[16..])
        .map_err(|error| format!("read CPK table data: {error}"))?;
    let encrypted = bytes[16..20] != *UTF_MAGIC;
    if encrypted {
        xor_utf_table(&mut bytes[16..]);
    }
    let table = UtfTable::parse(bytes[16..].to_vec())?;
    Ok(Container {
        bytes,
        encrypted,
        table,
    })
}

fn finish_container(container: &mut Container) -> Result<(), String> {
    let target = container
        .bytes
        .get_mut(16..)
        .ok_or_else(|| invalid("CPK table container is truncated"))?;
    if target.len() != container.table.bytes.len() {
        return Err(invalid("CPK table length unexpectedly changed"));
    }
    target.copy_from_slice(&container.table.bytes);
    if container.encrypted {
        xor_utf_table(target);
    }
    Ok(())
}

// ---- CRILAYLA codec (fixed-memory LZ77 hash chain) --------------------------

struct BitReader<'a> {
    input: &'a [u8],
    pointer: usize,
    bits_left: u8,
}

impl<'a> BitReader<'a> {
    fn new(input: &'a [u8], raw_block_start: usize) -> Self {
        Self {
            input,
            pointer: raw_block_start,
            bits_left: 0,
        }
    }

    fn read_bits(&mut self, count: u8) -> Result<u32, String> {
        let mut value = 0u32;
        for _ in 0..count {
            if self.bits_left == 0 {
                if self.pointer <= 0x10 {
                    return Err(invalid("CRILAYLA bitstream ended early"));
                }
                self.pointer -= 1;
                self.bits_left = 8;
            }
            self.bits_left -= 1;
            value = (value << 1) | u32::from((self.input[self.pointer] >> self.bits_left) & 1);
        }
        Ok(value)
    }
}

fn decompress_crilayla(input: &[u8]) -> Result<Vec<u8>, String> {
    if input.get(..8) != Some(CRILAYLA_MAGIC) || input.len() < 0x110 {
        return Err(invalid("invalid or truncated CRILAYLA data"));
    }
    let payload_size = u32::from_le_bytes(input[8..12].try_into().unwrap()) as usize;
    let header_offset = u32::from_le_bytes(input[12..16].try_into().unwrap()) as usize;
    let raw_start = 0x10usize
        .checked_add(header_offset)
        .ok_or("CRILAYLA header offset overflow")?;
    let raw_end = raw_start
        .checked_add(CRILAYLA_HEADER_SIZE)
        .ok_or("CRILAYLA raw header end overflow")?;
    let output_size = CRILAYLA_HEADER_SIZE
        .checked_add(payload_size)
        .ok_or("CRILAYLA output size overflow")?;
    if raw_end > input.len() || output_size > MAX_DECOMPRESSED_SIZE {
        return Err(invalid("CRILAYLA sizes exceed supported bounds"));
    }

    let mut output = vec![0u8; output_size];
    output[..CRILAYLA_HEADER_SIZE].copy_from_slice(&input[raw_start..raw_end]);
    let mut reader = BitReader::new(input, raw_start);
    let mut write_pos = output_size;
    while write_pos > CRILAYLA_HEADER_SIZE {
        if reader.read_bits(1)? == 0 {
            write_pos -= 1;
            output[write_pos] = reader.read_bits(8)? as u8;
            continue;
        }
        let distance = reader.read_bits(13)? as usize + 3;
        let mut length = 3usize + reader.read_bits(2)? as usize;
        if length == 6 {
            let next = reader.read_bits(3)? as usize;
            length += next;
            if next == 7 {
                let next = reader.read_bits(5)? as usize;
                length += next;
                if next == 31 {
                    loop {
                        let next = reader.read_bits(8)? as usize;
                        length = length.checked_add(next).ok_or("CRILAYLA length overflow")?;
                        if next != 255 {
                            break;
                        }
                    }
                }
            }
        }
        if length > write_pos - CRILAYLA_HEADER_SIZE {
            return Err(invalid("CRILAYLA back-reference exceeds output bounds"));
        }
        let destination_start = write_pos - length;
        if write_pos
            .checked_add(distance)
            .is_none_or(|source_end| source_end > output_size)
        {
            return Err(invalid(format!(
                "CRILAYLA back-reference source is outside output (write={write_pos}, distance={distance}, output={output_size})"
            )));
        }
        for destination in (destination_start..write_pos).rev() {
            output[destination] = output[destination + distance];
        }
        write_pos = destination_start;
    }
    Ok(output)
}

struct BitWriter {
    bytes: Vec<u8>,
    current: u8,
    used: u8,
}

impl BitWriter {
    fn new() -> Self {
        Self {
            bytes: Vec::new(),
            current: 0,
            used: 0,
        }
    }

    fn write_bits(&mut self, value: u32, count: u8) {
        for shift in (0..count).rev() {
            self.current = (self.current << 1) | ((value >> shift) as u8 & 1);
            self.used += 1;
            if self.used == 8 {
                self.bytes.push(self.current);
                self.current = 0;
                self.used = 0;
            }
        }
    }

    fn finish(mut self) -> Vec<u8> {
        if self.used != 0 {
            self.current <<= 8 - self.used;
            self.bytes.push(self.current);
        }
        self.bytes.reverse();
        self.bytes
    }
}

fn write_match_length(writer: &mut BitWriter, length: usize) {
    let mut remaining = length - 3;
    let small = remaining.min(3);
    writer.write_bits(small as u32, 2);
    remaining -= small;
    if small < 3 {
        return;
    }

    let medium = remaining.min(7);
    writer.write_bits(medium as u32, 3);
    remaining -= medium;
    if medium < 7 {
        return;
    }

    let large = remaining.min(31);
    writer.write_bits(large as u32, 5);
    remaining -= large;
    if large < 31 {
        return;
    }
    while remaining >= 255 {
        writer.write_bits(255, 8);
        remaining -= 255;
    }
    writer.write_bits(remaining as u32, 8);
}

#[inline]
fn hash_triple(bytes: &[u8], position: usize) -> usize {
    let v = (u32::from(bytes[position]) << 16)
        | (u32::from(bytes[position - 1]) << 8)
        | u32::from(bytes[position - 2]);
    ((v.wrapping_mul(0x9e3779b1)) >> 16) as usize
}

fn compress_crilayla(input: &[u8]) -> Result<Vec<u8>, String> {
    if input.len() <= CRILAYLA_HEADER_SIZE || input.len() > u32::MAX as usize {
        return Err(invalid("CRILAYLA input size is outside supported bounds"));
    }
    const HASH_SIZE: usize = 65536;
    const WIN_MASK: usize = 16384 - 1;
    const MAX_DIST: usize = 8194;
    const MAX_CHAIN: usize = 32;
    const GOOD_LEN: usize = 64;
    const MAX_LEN: usize = 4096;

    let mut head = vec![u32::MAX; HASH_SIZE];
    let mut prev = vec![u32::MAX; WIN_MASK + 1];
    let mut writer = BitWriter::new();

    let mut position = input.len() - 1;
    while position >= CRILAYLA_HEADER_SIZE {
        let mut best_length = 0usize;
        let mut best_distance = 0usize;
        if position >= CRILAYLA_HEADER_SIZE + 2 && position + 3 < input.len() {
            let h = hash_triple(input, position);
            let mut candidate = head[h];
            let max_length = (position - CRILAYLA_HEADER_SIZE + 1).min(MAX_LEN);
            let mut checked = 0usize;
            while candidate != u32::MAX && checked < MAX_CHAIN {
                let cand = candidate as usize;
                if cand <= position {
                    break;
                }
                let distance = cand - position;
                if distance > MAX_DIST {
                    break;
                }
                if distance >= 3
                    && input[cand] == input[position]
                    && input[cand - 1] == input[position - 1]
                    && input[cand - 2] == input[position - 2]
                {
                    let mut length = 3;
                    while length < max_length && input[position - length] == input[cand - length] {
                        length += 1;
                    }
                    if length > best_length {
                        best_length = length;
                        best_distance = distance;
                        if length == max_length || length >= GOOD_LEN {
                            break;
                        }
                    }
                }
                let next_cand = prev[cand & WIN_MASK];
                if next_cand == candidate || next_cand as usize >= cand {
                    break;
                }
                candidate = next_cand;
                checked += 1;
            }
        }

        let next_position = if best_length >= 3 {
            writer.write_bits(1, 1);
            writer.write_bits((best_distance - 3) as u32, 13);
            write_match_length(&mut writer, best_length);
            position - best_length
        } else {
            writer.write_bits(0, 1);
            writer.write_bits(u32::from(input[position]), 8);
            position - 1
        };

        for source_pos in (next_position + 1..=position).rev() {
            if source_pos >= CRILAYLA_HEADER_SIZE + 2 {
                let h = hash_triple(input, source_pos);
                prev[source_pos & WIN_MASK] = head[h];
                head[h] = source_pos as u32;
            }
        }
        if next_position < CRILAYLA_HEADER_SIZE {
            break;
        }
        position = next_position;
    }

    let bitstream = writer.finish();
    let header_offset =
        u32::try_from(bitstream.len()).map_err(|_| invalid("CRILAYLA stream is too large"))?;
    let payload_size = u32::try_from(input.len() - CRILAYLA_HEADER_SIZE)
        .map_err(|_| invalid("CRILAYLA payload is too large"))?;
    let mut output = Vec::with_capacity(0x10 + bitstream.len() + CRILAYLA_HEADER_SIZE);
    output.extend_from_slice(CRILAYLA_MAGIC);
    output.extend_from_slice(&payload_size.to_le_bytes());
    output.extend_from_slice(&header_offset.to_le_bytes());
    output.extend_from_slice(&bitstream);
    output.extend_from_slice(&input[..CRILAYLA_HEADER_SIZE]);
    Ok(output)
}

// ---- DXT5 (BC3) decoder / encoder -------------------------------------------

#[inline]
fn rgb565_to_rgb888(c: u16) -> [u8; 3] {
    let r = ((c >> 11) & 0x1f) as u32;
    let g = ((c >> 5) & 0x3f) as u32;
    let b = (c & 0x1f) as u32;
    [
        ((r << 3) | (r >> 2)) as u8,
        ((g << 2) | (g >> 4)) as u8,
        ((b << 3) | (b >> 2)) as u8,
    ]
}

#[inline]
fn rgb888_to_rgb565(r: u8, g: u8, b: u8) -> u16 {
    ((u16::from(r) >> 3) << 11) | ((u16::from(g) >> 2) << 5) | (u16::from(b) >> 3)
}

fn decode_dxt5_block(block: &[u8; 16], out: &mut [[u8; 4]; 16]) {
    let a0 = block[0];
    let a1 = block[1];
    let mut alphas = [0u8; 8];
    alphas[0] = a0;
    alphas[1] = a1;
    if a0 > a1 {
        for i in 1..7 {
            alphas[i + 1] = ((u16::from(a0) * (7 - i as u16) + u16::from(a1) * i as u16) / 7) as u8;
        }
    } else {
        for i in 1..5 {
            alphas[i + 1] = ((u16::from(a0) * (5 - i as u16) + u16::from(a1) * i as u16) / 5) as u8;
        }
        alphas[6] = 0;
        alphas[7] = 255;
    }
    let abits = u64::from(block[2])
        | (u64::from(block[3]) << 8)
        | (u64::from(block[4]) << 16)
        | (u64::from(block[5]) << 24)
        | (u64::from(block[6]) << 32)
        | (u64::from(block[7]) << 40);

    let c0 = u16::from_le_bytes([block[8], block[9]]);
    let c1 = u16::from_le_bytes([block[10], block[11]]);
    let rgb0 = rgb565_to_rgb888(c0);
    let rgb1 = rgb565_to_rgb888(c1);
    let mut colors = [[0u8; 3]; 4];
    colors[0] = rgb0;
    colors[1] = rgb1;
    if c0 > c1 {
        for ch in 0..3 {
            colors[2][ch] = ((2 * u16::from(rgb0[ch]) + u16::from(rgb1[ch])) / 3) as u8;
            colors[3][ch] = ((u16::from(rgb0[ch]) + 2 * u16::from(rgb1[ch])) / 3) as u8;
        }
    } else {
        for ch in 0..3 {
            colors[2][ch] = ((u16::from(rgb0[ch]) + u16::from(rgb1[ch])) / 2) as u8;
            colors[3][ch] = 0;
        }
    }
    let cbits = u32::from_le_bytes([block[12], block[13], block[14], block[15]]);

    for i in 0..16 {
        let ai = ((abits >> (i * 3)) & 0x7) as usize;
        let ci = ((cbits >> (i * 2)) & 0x3) as usize;
        out[i] = [colors[ci][0], colors[ci][1], colors[ci][2], alphas[ai]];
    }
}

fn encode_dxt5_block(pixels: &[[u8; 4]; 16], block: &mut [u8; 16]) {
    // 1. Alpha block
    let mut min_a = 255u8;
    let mut max_a = 0u8;
    let mut has_zero = false;
    let mut has_255 = false;
    for p in pixels {
        let a = p[3];
        if a == 0 {
            has_zero = true;
        } else if a == 255 {
            has_255 = true;
        } else {
            min_a = min_a.min(a);
            max_a = max_a.max(a);
        }
    }
    let mut alphas = [0u8; 8];
    let (a0, a1) = if has_zero && has_255 && max_a <= min_a {
        // Pure binary 0/255 block
        alphas[0] = 0;
        alphas[1] = 255;
        for i in 1..5 {
            alphas[i + 1] = (i as u16 * 255 / 5) as u8;
        }
        alphas[6] = 0;
        alphas[7] = 255;
        (0u8, 255u8)
    } else if has_zero || has_255 {
        let lo = if has_zero && min_a == 255 { 0 } else { min_a };
        let hi = if has_255 && max_a == 0 { 255 } else { max_a };
        if lo == 0 && hi == 255 {
            let a0 = 255u8;
            let a1 = 0u8;
            alphas[0] = a0;
            alphas[1] = a1;
            for i in 1..7 {
                alphas[i + 1] =
                    ((u16::from(a0) * (7 - i as u16) + u16::from(a1) * i as u16) / 7) as u8;
            }
            (a0, a1)
        } else {
            // Use 6-value mode with explicit 0 and 255
            let (a0, a1) = if lo <= hi { (lo, hi) } else { (hi, lo) };
            alphas[0] = a0;
            alphas[1] = a1;
            for i in 1..5 {
                alphas[i + 1] =
                    ((u16::from(a0) * (5 - i as u16) + u16::from(a1) * i as u16) / 5) as u8;
            }
            alphas[6] = 0;
            alphas[7] = 255;
            (a0, a1)
        }
    } else {
        let a0 = max_a;
        let a1 = min_a;
        alphas[0] = a0;
        alphas[1] = a1;
        for i in 1..7 {
            alphas[i + 1] = ((u16::from(a0) * (7 - i as u16) + u16::from(a1) * i as u16) / 7) as u8;
        }
        (a0, a1)
    };
    block[0] = a0;
    block[1] = a1;
    let mut abits = 0u64;
    for (i, p) in pixels.iter().enumerate() {
        let target = p[3];
        let mut best_idx = 0usize;
        let mut best_err = i32::MAX;
        for (idx, &av) in alphas.iter().enumerate() {
            let err = (i32::from(target) - i32::from(av)).abs();
            if err < best_err {
                best_err = err;
                best_idx = idx;
                if err == 0 {
                    break;
                }
            }
        }
        abits |= (best_idx as u64) << (i * 3);
    }
    for j in 0..6 {
        block[2 + j] = ((abits >> (j * 8)) & 0xff) as u8;
    }

    // 2. Color block (weight by non-transparent pixels so transparent junk doesn't ruin color)
    let mut min_rgb = [255u8; 3];
    let mut max_rgb = [0u8; 3];
    let mut any_opaque = false;
    for p in pixels {
        if p[3] > 0 {
            any_opaque = true;
            for ch in 0..3 {
                min_rgb[ch] = min_rgb[ch].min(p[ch]);
                max_rgb[ch] = max_rgb[ch].max(p[ch]);
            }
        }
    }
    if !any_opaque {
        min_rgb = [0, 0, 0];
        max_rgb = [0, 0, 0];
    }

    // Try bounding box diagonal endpoints (slightly better when picking opposite extremes)
    let mut c0 = rgb888_to_rgb565(max_rgb[0], max_rgb[1], max_rgb[2]);
    let mut c1 = rgb888_to_rgb565(min_rgb[0], min_rgb[1], min_rgb[2]);
    if any_opaque {
        // Also compare with farthest pixel pair in RGB space (often far better for red/blue mixes)
        let mut best_pair_dist = -1i32;
        let mut p_hi = [max_rgb[0], max_rgb[1], max_rgb[2]];
        let mut p_lo = [min_rgb[0], min_rgb[1], min_rgb[2]];
        for i in 0..16 {
            if pixels[i][3] == 0 {
                continue;
            }
            for j in (i + 1)..16 {
                if pixels[j][3] == 0 {
                    continue;
                }
                let dr = i32::from(pixels[i][0]) - i32::from(pixels[j][0]);
                let dg = i32::from(pixels[i][1]) - i32::from(pixels[j][1]);
                let db = i32::from(pixels[i][2]) - i32::from(pixels[j][2]);
                let d2 = dr * dr + dg * dg + db * db;
                if d2 > best_pair_dist {
                    best_pair_dist = d2;
                    p_hi = [pixels[i][0], pixels[i][1], pixels[i][2]];
                    p_lo = [pixels[j][0], pixels[j][1], pixels[j][2]];
                }
            }
        }
        let pc0 = rgb888_to_rgb565(p_hi[0], p_hi[1], p_hi[2]);
        let pc1 = rgb888_to_rgb565(p_lo[0], p_lo[1], p_lo[2]);
        if pc0 != pc1 {
            let e_bbox = color_block_error(pixels, c0.max(c1), c0.min(c1));
            let e_pair = color_block_error(pixels, pc0.max(pc1), pc0.min(pc1));
            if e_pair < e_bbox {
                c0 = pc0;
                c1 = pc1;
            }
        }
    }

    if c0 < c1 {
        std::mem::swap(&mut c0, &mut c1);
    }
    let rgb0 = rgb565_to_rgb888(c0);
    let rgb1 = rgb565_to_rgb888(c1);
    let colors = if c0 > c1 {
        [
            rgb0,
            rgb1,
            [
                ((2 * u16::from(rgb0[0]) + u16::from(rgb1[0])) / 3) as u8,
                ((2 * u16::from(rgb0[1]) + u16::from(rgb1[1])) / 3) as u8,
                ((2 * u16::from(rgb0[2]) + u16::from(rgb1[2])) / 3) as u8,
            ],
            [
                ((u16::from(rgb0[0]) + 2 * u16::from(rgb1[0])) / 3) as u8,
                ((u16::from(rgb0[1]) + 2 * u16::from(rgb1[1])) / 3) as u8,
                ((u16::from(rgb0[2]) + 2 * u16::from(rgb1[2])) / 3) as u8,
            ],
        ]
    } else {
        [rgb0, rgb0, rgb0, rgb0]
    };
    block[8..10].copy_from_slice(&c0.to_le_bytes());
    block[10..12].copy_from_slice(&c1.to_le_bytes());
    let mut cbits = 0u32;
    for (i, p) in pixels.iter().enumerate() {
        let mut best_idx = 0u32;
        if p[3] > 0 && c0 > c1 {
            let mut best_err = i32::MAX;
            for (idx, col) in colors.iter().enumerate() {
                let dr = i32::from(p[0]) - i32::from(col[0]);
                let dg = i32::from(p[1]) - i32::from(col[1]);
                let db = i32::from(p[2]) - i32::from(col[2]);
                let err = dr * dr + dg * dg + db * db;
                if err < best_err {
                    best_err = err;
                    best_idx = idx as u32;
                }
            }
        }
        cbits |= best_idx << (i * 2);
    }
    block[12..16].copy_from_slice(&cbits.to_le_bytes());
}

fn color_block_error(pixels: &[[u8; 4]; 16], c0: u16, c1: u16) -> i64 {
    let rgb0 = rgb565_to_rgb888(c0);
    let rgb1 = rgb565_to_rgb888(c1);
    let colors = [
        rgb0,
        rgb1,
        [
            ((2 * u16::from(rgb0[0]) + u16::from(rgb1[0])) / 3) as u8,
            ((2 * u16::from(rgb0[1]) + u16::from(rgb1[1])) / 3) as u8,
            ((2 * u16::from(rgb0[2]) + u16::from(rgb1[2])) / 3) as u8,
        ],
        [
            ((u16::from(rgb0[0]) + 2 * u16::from(rgb1[0])) / 3) as u8,
            ((u16::from(rgb0[1]) + 2 * u16::from(rgb1[1])) / 3) as u8,
            ((u16::from(rgb0[2]) + 2 * u16::from(rgb1[2])) / 3) as u8,
        ],
    ];
    let mut total = 0i64;
    for p in pixels {
        if p[3] == 0 {
            continue;
        }
        let mut best = i64::MAX;
        for col in &colors {
            let dr = i64::from(p[0]) - i64::from(col[0]);
            let dg = i64::from(p[1]) - i64::from(col[1]);
            let db = i64::from(p[2]) - i64::from(col[2]);
            best = best.min(dr * dr + dg * dg + db * db);
        }
        total += best;
    }
    total
}

// ---- Image / Icon rendering -------------------------------------------------

#[derive(Clone)]
struct RgbaImage {
    width: usize,
    height: usize,
    pixels: Vec<u8>, // RGBA
}

impl RgbaImage {
    fn new(width: usize, height: usize) -> Self {
        Self {
            width,
            height,
            pixels: vec![0u8; width * height * 4],
        }
    }

    #[inline]
    fn get(&self, x: usize, y: usize) -> [u8; 4] {
        let o = (y * self.width + x) * 4;
        [
            self.pixels[o],
            self.pixels[o + 1],
            self.pixels[o + 2],
            self.pixels[o + 3],
        ]
    }

    #[inline]
    fn set(&mut self, x: usize, y: usize, rgba: [u8; 4]) {
        if x >= self.width || y >= self.height {
            return;
        }
        let o = (y * self.width + x) * 4;
        self.pixels[o..o + 4].copy_from_slice(&rgba);
    }

    #[inline]
    fn blend(&mut self, x: usize, y: usize, src: [u8; 4]) {
        if x >= self.width || y >= self.height || src[3] == 0 {
            return;
        }
        let dst = self.get(x, y);
        let sa = f32::from(src[3]) / 255.0;
        let da = f32::from(dst[3]) / 255.0;
        let oa = sa + da * (1.0 - sa);
        if oa <= 0.0001 {
            self.set(x, y, [0, 0, 0, 0]);
            return;
        }
        let r = (f32::from(src[0]) * sa + f32::from(dst[0]) * da * (1.0 - sa)) / oa;
        let g = (f32::from(src[1]) * sa + f32::from(dst[1]) * da * (1.0 - sa)) / oa;
        let b = (f32::from(src[2]) * sa + f32::from(dst[2]) * da * (1.0 - sa)) / oa;
        self.set(
            x,
            y,
            [
                r.round().clamp(0.0, 255.0) as u8,
                g.round().clamp(0.0, 255.0) as u8,
                b.round().clamp(0.0, 255.0) as u8,
                (oa * 255.0).round().clamp(0.0, 255.0) as u8,
            ],
        );
    }

    fn clear_rect(&mut self, x0: usize, y0: usize, w: usize, h: usize) {
        let x1 = (x0 + w).min(self.width);
        let y1 = (y0 + h).min(self.height);
        for y in y0..y1 {
            for x in x0..x1 {
                self.set(x, y, [0, 0, 0, 0]);
            }
        }
    }

    fn resize_area(&self, dst_w: usize, dst_h: usize) -> Self {
        let mut out = Self::new(dst_w, dst_h);
        for oy in 0..dst_h {
            let sy0 = (oy * self.height) as f32 / dst_h as f32;
            let sy1 = ((oy + 1) * self.height) as f32 / dst_h as f32;
            let iy0 = sy0.floor() as usize;
            let iy1 = sy1.ceil().min(self.height as f32) as usize;
            for ox in 0..dst_w {
                let sx0 = (ox * self.width) as f32 / dst_w as f32;
                let sx1 = ((ox + 1) * self.width) as f32 / dst_w as f32;
                let ix0 = sx0.floor() as usize;
                let ix1 = sx1.ceil().min(self.width as f32) as usize;
                let mut sum_r = 0.0f32;
                let mut sum_g = 0.0f32;
                let mut sum_b = 0.0f32;
                let mut sum_a = 0.0f32;
                let mut weight = 0.0f32;
                for y in iy0..iy1 {
                    let wy = (sy1.min((y + 1) as f32) - sy0.max(y as f32)).max(0.0);
                    for x in ix0..ix1 {
                        let wx = (sx1.min((x + 1) as f32) - sx0.max(x as f32)).max(0.0);
                        let ww = wx * wy;
                        if ww <= 0.0 {
                            continue;
                        }
                        let p = self.get(x, y);
                        let a = f32::from(p[3]) / 255.0;
                        sum_r += f32::from(p[0]) * a * ww;
                        sum_g += f32::from(p[1]) * a * ww;
                        sum_b += f32::from(p[2]) * a * ww;
                        sum_a += a * ww;
                        weight += ww;
                    }
                }
                if weight > 0.0 && sum_a > 0.0001 {
                    let avg_a = sum_a / weight;
                    out.set(
                        ox,
                        oy,
                        [
                            (sum_r / sum_a).round().clamp(0.0, 255.0) as u8,
                            (sum_g / sum_a).round().clamp(0.0, 255.0) as u8,
                            (sum_b / sum_a).round().clamp(0.0, 255.0) as u8,
                            (avg_a * 255.0).round().clamp(0.0, 255.0) as u8,
                        ],
                    );
                }
            }
        }
        out
    }

    fn blit_fit(&mut self, src: &RgbaImage, x0: usize, y0: usize, w: usize, h: usize) {
        if src.width == 0 || src.height == 0 || w == 0 || h == 0 {
            return;
        }
        let scale = (w as f32 / src.width as f32).min(h as f32 / src.height as f32);
        let tw = (src.width as f32 * scale).round().max(1.0) as usize;
        let th = (src.height as f32 * scale).round().max(1.0) as usize;
        let scaled = src.resize_area(tw, th);
        let ox = x0 + (w.saturating_sub(tw)) / 2;
        let oy = y0 + (h.saturating_sub(th)) / 2;
        for y in 0..th {
            for x in 0..tw {
                self.blend(ox + x, oy + y, scaled.get(x, y));
            }
        }
    }

    fn region_mae(&self, other: &RgbaImage, x0: usize, y0: usize, w: usize, h: usize) -> f32 {
        let x1 = (x0 + w).min(self.width);
        let y1 = (y0 + h).min(self.height);
        let mut sum = 0u64;
        let mut count = 0u64;
        for y in y0..y1 {
            for x in x0..x1 {
                let a = self.get(x, y);
                let b = other.get(x - x0, y - y0);
                // Compare premultiplied-weighted difference so invisible transparent RGB doesn't trigger false diffs
                if a[3] < 8 && b[3] < 8 {
                    count += 4;
                    continue;
                }
                for ch in 0..4 {
                    sum += (i32::from(a[ch]) - i32::from(b[ch])).unsigned_abs() as u64;
                }
                count += 4;
            }
        }
        if count == 0 {
            0.0
        } else {
            sum as f32 / count as f32
        }
    }
}

fn decode_png_rgba(png_bytes: &[u8]) -> Result<RgbaImage, String> {
    let mut decoder = png::Decoder::new(Cursor::new(png_bytes));
    decoder.set_transformations(png::Transformations::EXPAND | png::Transformations::STRIP_16);
    let mut reader = decoder
        .read_info()
        .map_err(|error| format!("decode custom prompt PNG header: {error}"))?;
    let output_size = reader
        .output_buffer_size()
        .ok_or("custom prompt PNG dimensions overflow")?;
    let mut buffer = vec![0u8; output_size];
    let info = reader
        .next_frame(&mut buffer)
        .map_err(|error| format!("decode custom prompt PNG: {error}"))?;
    let source = &buffer[..info.buffer_size()];
    let samples = match info.color_type {
        ColorType::Grayscale => 1,
        ColorType::GrayscaleAlpha => 2,
        ColorType::Rgb => 3,
        ColorType::Rgba => 4,
        ColorType::Indexed => return Err(invalid("PNG palette was not expanded")),
    };
    let w = info.width as usize;
    let h = info.height as usize;
    if w == 0 || h == 0 || w * h * samples != source.len() {
        return Err(invalid("custom prompt PNG has inconsistent dimensions"));
    }
    let mut img = RgbaImage::new(w, h);
    for y in 0..h {
        for x in 0..w {
            let p = (y * w + x) * samples;
            let rgba = match info.color_type {
                ColorType::Grayscale => [source[p], source[p], source[p], 255],
                ColorType::GrayscaleAlpha => [source[p], source[p], source[p], source[p + 1]],
                ColorType::Rgb => [source[p], source[p + 1], source[p + 2], 255],
                ColorType::Rgba => [source[p], source[p + 1], source[p + 2], source[p + 3]],
                ColorType::Indexed => unreachable!(),
            };
            img.set(x, y, rgba);
        }
    }
    Ok(img)
}

struct IconBank {
    action: RgbaImage,
    analog: RgbaImage,
    dpad: RgbaImage,
    jump: RgbaImage,
    super_sonic: RgbaImage,
}

impl IconBank {
    fn load() -> Result<Self, String> {
        Ok(Self {
            action: decode_png_rgba(ICON_ACTION)?,
            analog: decode_png_rgba(ICON_ANALOG)?,
            dpad: decode_png_rgba(ICON_DPAD)?,
            jump: decode_png_rgba(ICON_JUMP)?,
            super_sonic: decode_png_rgba(ICON_SUPER)?,
        })
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum IconKind {
    Cross,
    CircleBack,
    Square,
    Triangle,
    Dpad,
    DpadDown,
    DpadLR,
    Analog,
    AnalogDown,
    L1,
    R1,
    L2,
    R2,
    Start,
    Select,
}

#[inline]
fn point_in_polygon(x: f32, y: f32, polygon: &[(f32, f32)]) -> bool {
    let mut inside = false;
    let mut prev = polygon.len() - 1;
    for curr in 0..polygon.len() {
        let (x1, y1) = polygon[curr];
        let (x2, y2) = polygon[prev];
        if (y1 > y) != (y2 > y) && x < (x2 - x1) * (y - y1) / (y2 - y1) + x1 {
            inside = !inside;
        }
        prev = curr;
    }
    inside
}

fn draw_circle_badge(w: usize, h: usize, accent_rgb: [u8; 3]) -> RgbaImage {
    let mut img = RgbaImage::new(w, h);
    let cx = w as f32 * 0.5;
    let cy = h as f32 * 0.5;
    let radius = w.min(h) as f32 * 0.46;
    let border = (radius * 0.14).max(1.2);
    for y in 0..h {
        for x in 0..w {
            let mut r_acc = 0.0f32;
            let mut g_acc = 0.0f32;
            let mut b_acc = 0.0f32;
            let mut a_acc = 0.0f32;
            for sy in 0..4 {
                for sx in 0..4 {
                    let px = x as f32 + (sx as f32 + 0.5) * 0.25 - cx;
                    let py = y as f32 + (sy as f32 + 0.5) * 0.25 - cy;
                    let d = (px * px + py * py).sqrt();
                    if d <= radius {
                        if d >= radius - border {
                            r_acc += f32::from(accent_rgb[0]);
                            g_acc += f32::from(accent_rgb[1]);
                            b_acc += f32::from(accent_rgb[2]);
                            a_acc += 1.0;
                        } else {
                            // Dark navy #0C1322
                            r_acc += 14.0;
                            g_acc += 22.0;
                            b_acc += 40.0;
                            a_acc += 0.94;
                        }
                    }
                }
            }
            if a_acc > 0.0 {
                img.set(
                    x,
                    y,
                    [
                        (r_acc / a_acc).round() as u8,
                        (g_acc / a_acc).round() as u8,
                        (b_acc / a_acc).round() as u8,
                        (a_acc / 16.0 * 255.0).round() as u8,
                    ],
                );
            }
        }
    }
    img
}

fn render_back_arrow(w: usize, h: usize) -> RgbaImage {
    let mut img = RgbaImage::new(w, h);
    let cx = w as f32 * 0.5;
    let cy = h as f32 * 0.5;
    let r = w.min(h) as f32 * 0.46;
    let border = (r * 0.13).max(1.2);
    // Exact geometry matching TouchButton.drawBackArrow
    let polygon = [
        (cx + r * 0.42, cy - r * 0.11),
        (cx - r * 0.06, cy - r * 0.11),
        (cx - r * 0.06, cy - r * 0.34),
        (cx - r * 0.46, cy),
        (cx - r * 0.06, cy + r * 0.34),
        (cx - r * 0.06, cy + r * 0.11),
        (cx + r * 0.42, cy + r * 0.11),
    ];
    for y in 0..h {
        for x in 0..w {
            let mut r_acc = 0.0f32;
            let mut g_acc = 0.0f32;
            let mut b_acc = 0.0f32;
            let mut a_acc = 0.0f32;
            for sy in 0..4 {
                for sx in 0..4 {
                    let px = x as f32 + (sx as f32 + 0.5) * 0.25;
                    let py = y as f32 + (sy as f32 + 0.5) * 0.25;
                    let dx = px - cx;
                    let dy = py - cy;
                    let d = (dx * dx + dy * dy).sqrt();
                    if point_in_polygon(px, py, &polygon) {
                        r_acc += 255.0;
                        g_acc += 255.0;
                        b_acc += 255.0;
                        a_acc += 1.0;
                    } else if d <= r {
                        if d >= r - border {
                            r_acc += 238.0;
                            g_acc += 244.0;
                            b_acc += 255.0;
                            a_acc += 1.0;
                        } else {
                            r_acc += 12.0;
                            g_acc += 19.0;
                            b_acc += 34.0;
                            a_acc += 0.94;
                        }
                    }
                }
            }
            if a_acc > 0.0 {
                img.set(
                    x,
                    y,
                    [
                        (r_acc / a_acc).round() as u8,
                        (g_acc / a_acc).round() as u8,
                        (b_acc / a_acc).round() as u8,
                        (a_acc / 16.0 * 255.0).round() as u8,
                    ],
                );
            }
        }
    }
    img
}

fn glyph_5x7(ch: char) -> [u8; 7] {
    match ch {
        'L' => [
            0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b11111,
        ],
        'R' => [
            0b11110, 0b10001, 0b10001, 0b11110, 0b10100, 0b10010, 0b10001,
        ],
        '1' => [
            0b00100, 0b01100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110,
        ],
        '2' => [
            0b01110, 0b10001, 0b00001, 0b00110, 0b01000, 0b10000, 0b11111,
        ],
        'S' => [
            0b01111, 0b10000, 0b10000, 0b01110, 0b00001, 0b00001, 0b11110,
        ],
        'T' => [
            0b11111, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100,
        ],
        'A' => [
            0b01110, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001,
        ],
        'E' => [
            0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b11111,
        ],
        'P' => [
            0b11110, 0b10001, 0b10001, 0b11110, 0b10000, 0b10000, 0b10000,
        ],
        'U' => [
            0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110,
        ],
        _ => [0; 7],
    }
}

fn render_pill_badge(w: usize, h: usize, label: &str, border_rgb: [u8; 3]) -> RgbaImage {
    let mut img = RgbaImage::new(w, h);
    let radius = (h as f32 * 0.28).min(w as f32 * 0.28).max(2.0);
    let border = 1.6f32;
    for y in 0..h {
        for x in 0..w {
            let mut r_acc = 0.0f32;
            let mut g_acc = 0.0f32;
            let mut b_acc = 0.0f32;
            let mut a_acc = 0.0f32;
            for sy in 0..4 {
                for sx in 0..4 {
                    let px = x as f32 + (sx as f32 + 0.5) * 0.25;
                    let py = y as f32 + (sy as f32 + 0.5) * 0.25;
                    let hx = w as f32 * 0.5 - radius;
                    let hy = h as f32 * 0.5 - radius;
                    let qx = (px - w as f32 * 0.5).abs() - hx;
                    let qy = (py - h as f32 * 0.5).abs() - hy;
                    let sdf =
                        qx.max(0.0).hypot(qy.max(0.0)) + qx.max(qy).min(0.0) - radius + 0.6;
                    if sdf <= 0.0 {
                        if sdf >= -border {
                            r_acc += f32::from(border_rgb[0]);
                            g_acc += f32::from(border_rgb[1]);
                            b_acc += f32::from(border_rgb[2]);
                            a_acc += 1.0;
                        } else {
                            r_acc += 16.0;
                            g_acc += 24.0;
                            b_acc += 44.0;
                            a_acc += 0.96;
                        }
                    }
                }
            }
            if a_acc > 0.0 {
                img.set(
                    x,
                    y,
                    [
                        (r_acc / a_acc).round() as u8,
                        (g_acc / a_acc).round() as u8,
                        (b_acc / a_acc).round() as u8,
                        (a_acc / 16.0 * 255.0).round() as u8,
                    ],
                );
            }
        }
    }

    // Draw crisp centered bitmap text
    let chars: Vec<char> = label.chars().collect();
    if !chars.is_empty() {
        let grid_w = chars.len() * 6 - 1;
        let grid_h = 7usize;
        let scale = ((w as f32 * 0.72) / grid_w as f32)
            .min((h as f32 * 0.66) / grid_h as f32)
            .max(1.0);
        let tw = grid_w as f32 * scale;
        let th = grid_h as f32 * scale;
        let ox = (w as f32 - tw) * 0.5;
        let oy = (h as f32 - th) * 0.5;
        for (ci, ch) in chars.iter().enumerate() {
            let rows = glyph_5x7(*ch);
            for (ry, row_bits) in rows.iter().enumerate() {
                for rx in 0..5 {
                    if (row_bits >> (4 - rx)) & 1 == 0 {
                        continue;
                    }
                    let px0 = (ox + (ci * 6 + rx) as f32 * scale).floor().max(0.0) as usize;
                    let py0 = (oy + ry as f32 * scale).floor().max(0.0) as usize;
                    let px1 = (ox + (ci * 6 + rx + 1) as f32 * scale)
                        .ceil()
                        .min(w as f32) as usize;
                    let py1 = (oy + (ry + 1) as f32 * scale).ceil().min(h as f32) as usize;
                    for py in py0..py1 {
                        for px in px0..px1 {
                            img.set(px, py, [255, 255, 255, 255]);
                        }
                    }
                }
            }
        }
    }
    img
}

fn draw_arrow_triangle(img: &mut RgbaImage, p0: (f32, f32), p1: (f32, f32), p2: (f32, f32), color: [u8; 4]) {
    let poly = [p0, p1, p2];
    let x0 = p0.0.min(p1.0).min(p2.0).floor().max(0.0) as usize;
    let x1 = p0.0.max(p1.0).max(p2.0).ceil().min(img.width as f32) as usize;
    let y0 = p0.1.min(p1.1).min(p2.1).floor().max(0.0) as usize;
    let y1 = p0.1.max(p1.1).max(p2.1).ceil().min(img.height as f32) as usize;
    for y in y0..y1 {
        for x in x0..x1 {
            let mut hits = 0u32;
            for sy in 0..4 {
                for sx in 0..4 {
                    if point_in_polygon(
                        x as f32 + (sx as f32 + 0.5) * 0.25,
                        y as f32 + (sy as f32 + 0.5) * 0.25,
                        &poly,
                    ) {
                        hits += 1;
                    }
                }
            }
            if hits > 0 {
                img.blend(
                    x,
                    y,
                    [color[0], color[1], color[2], (u32::from(color[3]) * hits / 16) as u8],
                );
            }
        }
    }
}

fn render_icon(bank: &IconBank, kind: IconKind, w: usize, h: usize) -> RgbaImage {
    match kind {
        IconKind::Cross => {
            let mut badge = draw_circle_badge(w, h, [238, 244, 255]);
            let pad_x = (w as f32 * 0.12).round() as usize;
            let pad_y = (h as f32 * 0.12).round() as usize;
            badge.blit_fit(
                &bank.jump,
                pad_x,
                pad_y,
                w.saturating_sub(pad_x * 2).max(1),
                h.saturating_sub(pad_y * 2).max(1),
            );
            badge
        }
        IconKind::CircleBack => render_back_arrow(w, h),
        IconKind::Square => {
            let mut badge = draw_circle_badge(w, h, [238, 244, 255]);
            let pad_x = (w as f32 * 0.10).round() as usize;
            let pad_y = (h as f32 * 0.10).round() as usize;
            badge.blit_fit(
                &bank.action,
                pad_x,
                pad_y,
                w.saturating_sub(pad_x * 2).max(1),
                h.saturating_sub(pad_y * 2).max(1),
            );
            badge
        }
        IconKind::Triangle => {
            let mut badge = draw_circle_badge(w, h, [238, 244, 255]);
            let pad_x = (w as f32 * 0.12).round() as usize;
            let pad_y = (h as f32 * 0.12).round() as usize;
            badge.blit_fit(
                &bank.super_sonic,
                pad_x,
                pad_y,
                w.saturating_sub(pad_x * 2).max(1),
                h.saturating_sub(pad_y * 2).max(1),
            );
            badge
        }
        IconKind::Dpad | IconKind::DpadDown | IconKind::DpadLR => {
            let mut img = RgbaImage::new(w, h);
            let sq = w.min(h);
            let sq_pad = if matches!(kind, IconKind::DpadDown) {
                (sq as f32 * 0.08).round() as usize
            } else {
                0
            };
            let draw_s = sq.saturating_sub(sq_pad).max(1);
            let ox = (w - draw_s) / 2;
            let oy = if matches!(kind, IconKind::DpadDown) {
                0
            } else {
                (h - draw_s) / 2
            };
            img.blit_fit(&bank.dpad, ox, oy, draw_s, draw_s);
            let yellow = [255, 224, 48, 255];
            let cx = ox as f32 + draw_s as f32 * 0.5;
            let cy = oy as f32 + draw_s as f32 * 0.5;
            let ds = draw_s as f32;
            match kind {
                IconKind::DpadDown => {
                    // Highlight lower D-pad arm + downward arrow
                    draw_arrow_triangle(
                        &mut img,
                        (cx - ds * 0.13, cy + ds * 0.24),
                        (cx + ds * 0.13, cy + ds * 0.24),
                        (cx, cy + ds * 0.44),
                        yellow,
                    );
                    let arrow_y = (h as f32 * 0.96).min(h as f32 - 0.5);
                    draw_arrow_triangle(
                        &mut img,
                        (cx - ds * 0.20, oy as f32 + ds * 0.80),
                        (cx + ds * 0.20, oy as f32 + ds * 0.80),
                        (cx, arrow_y),
                        yellow,
                    );
                }
                IconKind::DpadLR => {
                    draw_arrow_triangle(
                        &mut img,
                        (cx - ds * 0.24, cy - ds * 0.14),
                        (cx - ds * 0.24, cy + ds * 0.14),
                        (cx - ds * 0.45, cy),
                        yellow,
                    );
                    draw_arrow_triangle(
                        &mut img,
                        (cx + ds * 0.24, cy - ds * 0.14),
                        (cx + ds * 0.24, cy + ds * 0.14),
                        (cx + ds * 0.45, cy),
                        yellow,
                    );
                }
                _ => {}
            }
            img
        }
        IconKind::Analog | IconKind::AnalogDown => {
            let mut img = RgbaImage::new(w, h);
            let sq = w.min(h);
            let draw_s = if matches!(kind, IconKind::AnalogDown) {
                (sq as f32 * 0.88).round().max(1.0) as usize
            } else {
                sq
            };
            let ox = (w - draw_s) / 2;
            let oy = if matches!(kind, IconKind::AnalogDown) {
                0
            } else {
                (h - draw_s) / 2
            };
            let track = draw_circle_badge(draw_s, draw_s, [238, 244, 255]);
            for y in 0..draw_s {
                for x in 0..draw_s {
                    img.blend(ox + x, oy + y, track.get(x, y));
                }
            }
            let inner_pad = (draw_s as f32 * 0.18).round() as usize;
            img.blit_fit(
                &bank.analog,
                ox + inner_pad,
                oy + inner_pad,
                draw_s.saturating_sub(inner_pad * 2).max(1),
                draw_s.saturating_sub(inner_pad * 2).max(1),
            );
            if matches!(kind, IconKind::AnalogDown) {
                let cx = ox as f32 + draw_s as f32 * 0.5;
                let ds = draw_s as f32;
                let arrow_y = (h as f32 * 0.96).min(h as f32 - 0.5);
                draw_arrow_triangle(
                    &mut img,
                    (cx - ds * 0.22, oy as f32 + ds * 0.78),
                    (cx + ds * 0.22, oy as f32 + ds * 0.78),
                    (cx, arrow_y),
                    [255, 224, 48, 255],
                );
            }
            img
        }
        IconKind::L1 => render_pill_badge(w, h, "L1", [147, 197, 253]),
        IconKind::R1 => render_pill_badge(w, h, "R1", [147, 197, 253]),
        IconKind::L2 => render_pill_badge(w, h, "L2", [238, 244, 255]),
        IconKind::R2 => render_pill_badge(w, h, "R2", [238, 244, 255]),
        IconKind::Start => {
            let mut pill = render_pill_badge(w, h, "", [250, 204, 21]);
            let px = (w as f32 * 0.12).round() as usize;
            let py = (h as f32 * 0.14).round() as usize;
            if let Ok(pause) = decode_png_rgba(ICON_PAUSE) {
                pill.blit_fit(
                    &pause,
                    px,
                    py,
                    w.saturating_sub(px * 2).max(1),
                    h.saturating_sub(py * 2).max(1),
                );
            }
            pill
        }
        IconKind::Select => render_pill_badge(w, h, "SEL", [238, 244, 255]),
    }
}

fn draw_handheld_tilt_silhouette(img: &mut RgbaImage, cx: f32, cy: f32, tilt_rad: f32) {
    // Draw a sleek rounded dark-navy Android handheld gamepad silhouette at angle tilt_rad
    let hw = 54.0f32;
    let hh = 24.0f32;
    let corner = 9.0f32;
    let cos = tilt_rad.cos();
    let sin = tilt_rad.sin();
    let x0 = (cx - hw - 14.0).floor().max(0.0) as usize;
    let x1 = (cx + hw + 14.0).ceil().min(img.width as f32) as usize;
    let y0 = (cy - hh - 22.0).floor().max(0.0) as usize;
    let y1 = (cy + hh + 22.0).ceil().min(img.height as f32) as usize;
    for y in y0..y1 {
        for x in x0..x1 {
            let mut r_acc = 0.0f32;
            let mut g_acc = 0.0f32;
            let mut b_acc = 0.0f32;
            let mut a_acc = 0.0f32;
            for sy in 0..2 {
                for sx in 0..2 {
                    let dx = x as f32 + (sx as f32 + 0.5) * 0.5 - cx;
                    let dy = y as f32 + (sy as f32 + 0.5) * 0.5 - cy;
                    // inverse rotate into local body coords
                    let lx = dx * cos + dy * sin;
                    let ly = -dx * sin + dy * cos;
                    let qx = lx.abs() - (hw - corner);
                    let qy = ly.abs() - (hh - corner);
                    let sdf = qx.max(0.0).hypot(qy.max(0.0)) + qx.max(qy).min(0.0) - corner;
                    if sdf <= 0.0 {
                        // Inner screen bezel rectangle
                        let is_border = sdf >= -2.4;
                        let is_screen = lx.abs() < 34.0 && ly.abs() < 17.5;
                        let is_dpad = (lx + 44.0).abs() < 6.0 && ly.abs() < 2.2
                            || (lx + 44.0).abs() < 2.2 && ly.abs() < 6.0;
                        let is_btn = (lx - 43.0).hypot(ly + 4.0) < 3.0
                            || (lx - 47.0).hypot(ly - 4.0) < 3.0;
                        if is_border || is_dpad || is_btn {
                            r_acc += 230.0;
                            g_acc += 238.0;
                            b_acc += 255.0;
                            a_acc += 1.0;
                        } else if is_screen {
                            r_acc += 28.0;
                            g_acc += 48.0;
                            b_acc += 86.0;
                            a_acc += 1.0;
                        } else {
                            r_acc += 16.0;
                            g_acc += 22.0;
                            b_acc += 36.0;
                            a_acc += 1.0;
                        }
                    }
                }
            }
            if a_acc > 0.0 {
                img.blend(
                    x,
                    y,
                    [
                        (r_acc / a_acc).round() as u8,
                        (g_acc / a_acc).round() as u8,
                        (b_acc / a_acc).round() as u8,
                        (a_acc / 4.0 * 255.0).round() as u8,
                    ],
                );
            }
        }
    }
}

// ---- DDS helpers ------------------------------------------------------------

fn dds_info(dds: &[u8]) -> Result<(usize, usize, [u8; 4], u32), String> {
    if dds.len() < DDS_HEADER_SIZE || dds.get(..4) != Some(b"DDS ") {
        return Err(invalid("invalid DDS header"));
    }
    let height = u32::from_le_bytes(dds[12..16].try_into().unwrap()) as usize;
    let width = u32::from_le_bytes(dds[16..20].try_into().unwrap()) as usize;
    let fourcc: [u8; 4] = dds[84..88].try_into().unwrap();
    let bpp = u32::from_le_bytes(dds[88..92].try_into().unwrap());
    Ok((width, height, fourcc, bpp))
}

fn validate_bgra32_dds(dds: &[u8], expected_w: usize, expected_h: usize) -> Result<(), String> {
    let (w, h, fourcc, bpp) = dds_info(dds)?;
    if w != expected_w
        || h != expected_h
        || fourcc != [0, 0, 0, 0]
        || bpp != 32
        || DDS_HEADER_SIZE + w * h * 4 != dds.len()
    {
        return Err(invalid(format!(
            "unexpected BGRA32 DDS format: {w}x{h} fourcc={fourcc:?} bpp={bpp} len={}",
            dds.len()
        )));
    }
    Ok(())
}

fn validate_dxt5_dds(dds: &[u8], expected_w: usize, expected_h: usize) -> Result<(), String> {
    let (w, h, fourcc, _) = dds_info(dds)?;
    let blocks_x = w.div_ceil(4);
    let blocks_y = h.div_ceil(4);
    if w != expected_w
        || h != expected_h
        || &fourcc != b"DXT5"
        || DDS_HEADER_SIZE + blocks_x * blocks_y * 16 != dds.len()
    {
        return Err(invalid(format!(
            "unexpected DXT5 DDS format: {w}x{h} fourcc={fourcc:?} len={}",
            dds.len()
        )));
    }
    Ok(())
}

fn write_bgra_image_to_dds(dds: &mut [u8], x0: usize, y0: usize, img: &RgbaImage, stride_w: usize) -> bool {
    let mut changed = false;
    for y in 0..img.height {
        for x in 0..img.width {
            let rgba = img.get(x, y);
            let bgra = [rgba[2], rgba[1], rgba[0], rgba[3]];
            let off = DDS_HEADER_SIZE + ((y0 + y) * stride_w + (x0 + x)) * 4;
            if dds[off..off + 4] != bgra {
                dds[off..off + 4].copy_from_slice(&bgra);
                changed = true;
            }
        }
    }
    changed
}

fn patch_bgra32_rects(
    dds: &mut [u8],
    width: usize,
    height: usize,
    rects: &[(usize, usize, usize, usize, IconKind)],
    bank: &IconBank,
) -> Result<bool, String> {
    validate_bgra32_dds(dds, width, height)?;
    let mut changed = false;
    for &(x, y, rw, rh, kind) in rects {
        let icon = render_icon(bank, kind, rw, rh);
        changed |= write_bgra_image_to_dds(dds, x, y, &icon, width);
    }
    Ok(changed)
}

fn patch_dxt5_rects(
    dds: &mut [u8],
    width: usize,
    height: usize,
    rects: &[(usize, usize, usize, usize, IconKind)],
    bank: &IconBank,
) -> Result<bool, String> {
    validate_dxt5_dds(dds, width, height)?;
    let blocks_x = width.div_ceil(4);
    let mut work: Vec<(usize, usize, usize, usize, RgbaImage)> = Vec::with_capacity(rects.len());
    for &(x, y, rw, rh, kind) in rects {
        work.push((x, y, rw, rh, render_icon(bank, kind, rw, rh)));
    }

    // Check if already patched by measuring decoded error inside every rect
    let mut all_match = true;
    for (x0, y0, rw, rh, target) in &work {
        let bx0 = x0 / 4;
        let by0 = y0 / 4;
        let bx1 = (x0 + rw).div_ceil(4).min(blocks_x);
        let by1 = (y0 + rh).div_ceil(4).min(height.div_ceil(4));
        let mut region = RgbaImage::new(*rw, *rh);
        let mut decoded = [[0u8; 4]; 16];
        for by in by0..by1 {
            for bx in bx0..bx1 {
                let boff = DDS_HEADER_SIZE + (by * blocks_x + bx) * 16;
                let block: &[u8; 16] = dds[boff..boff + 16].try_into().unwrap();
                decode_dxt5_block(block, &mut decoded);
                for py in 0..4 {
                    let gy = by * 4 + py;
                    if gy < *y0 || gy >= y0 + rh {
                        continue;
                    }
                    for px in 0..4 {
                        let gx = bx * 4 + px;
                        if gx < *x0 || gx >= x0 + rw {
                            continue;
                        }
                        region.set(gx - x0, gy - y0, decoded[py * 4 + px]);
                    }
                }
            }
        }
        if region.region_mae(target, 0, 0, *rw, *rh) > 10.0 {
            all_match = false;
            break;
        }
    }
    if all_match {
        return Ok(false);
    }

    // Collect unique 4x4 blocks overlapping any rect and re-encode only those blocks
    let mut touched: HashMap<(usize, usize), [[u8; 4]; 16]> = HashMap::new();
    for (x0, y0, rw, rh, target) in &work {
        let bx0 = x0 / 4;
        let by0 = y0 / 4;
        let bx1 = (x0 + rw).div_ceil(4).min(blocks_x);
        let by1 = (y0 + rh).div_ceil(4).min(height.div_ceil(4));
        for by in by0..by1 {
            for bx in bx0..bx1 {
                let entry = touched.entry((bx, by)).or_insert_with(|| {
                    let boff = DDS_HEADER_SIZE + (by * blocks_x + bx) * 16;
                    let block: &[u8; 16] = dds[boff..boff + 16].try_into().unwrap();
                    let mut dec = [[0u8; 4]; 16];
                    decode_dxt5_block(block, &mut dec);
                    dec
                });
                for py in 0..4 {
                    let gy = by * 4 + py;
                    if gy < *y0 || gy >= y0 + rh {
                        continue;
                    }
                    for px in 0..4 {
                        let gx = bx * 4 + px;
                        if gx < *x0 || gx >= x0 + rw {
                            continue;
                        }
                        entry[py * 4 + px] = target.get(gx - x0, gy - y0);
                    }
                }
            }
        }
    }
    for ((bx, by), pixels) in touched {
        let boff = DDS_HEADER_SIZE + (by * blocks_x + bx) * 16;
        let mut out_block = [0u8; 16];
        encode_dxt5_block(&pixels, &mut out_block);
        dds[boff..boff + 16].copy_from_slice(&out_block);
    }
    Ok(true)
}

fn decode_dxt5_full(dds: &[u8], width: usize, height: usize) -> RgbaImage {
    let blocks_x = width.div_ceil(4);
    let blocks_y = height.div_ceil(4);
    let mut img = RgbaImage::new(width, height);
    let mut dec = [[0u8; 4]; 16];
    for by in 0..blocks_y {
        for bx in 0..blocks_x {
            let boff = DDS_HEADER_SIZE + (by * blocks_x + bx) * 16;
            let block: &[u8; 16] = dds[boff..boff + 16].try_into().unwrap();
            decode_dxt5_block(block, &mut dec);
            for py in 0..4 {
                for px in 0..4 {
                    img.set(bx * 4 + px, by * 4 + py, dec[py * 4 + px]);
                }
            }
        }
    }
    img
}

fn encode_dxt5_full(img: &RgbaImage, dds: &mut [u8]) {
    let blocks_x = img.width.div_ceil(4);
    let blocks_y = img.height.div_ceil(4);
    let mut pixels = [[0u8; 4]; 16];
    let mut out_block = [0u8; 16];
    for by in 0..blocks_y {
        for bx in 0..blocks_x {
            for py in 0..4 {
                for px in 0..4 {
                    let gx = (bx * 4 + px).min(img.width - 1);
                    let gy = (by * 4 + py).min(img.height - 1);
                    pixels[py * 4 + px] = img.get(gx, gy);
                }
            }
            encode_dxt5_block(&pixels, &mut out_block);
            let boff = DDS_HEADER_SIZE + (by * blocks_x + bx) * 16;
            dds[boff..boff + 16].copy_from_slice(&out_block);
        }
    }
}

fn patch_controller_diagram_dxt5(
    dds: &mut [u8],
    width: usize,
    height: usize,
    overlays: &[(usize, usize, usize, usize, IconKind)],
    bank: &IconBank,
) -> Result<bool, String> {
    validate_dxt5_dds(dds, width, height)?;
    let mut img = decode_dxt5_full(dds, width, height);
    // Idempotency check: compare opaque interior pixels (alpha > 180) of every overlay
    // so preserved yellow glow rings around circular/D-Pad badges do not cause false diffs.
    let mut already = true;
    for &(x0, y0, rw, rh, kind) in overlays {
        let icon = render_icon(bank, kind, rw, rh);
        let mut sum = 0u64;
        let mut count = 0u64;
        for y in 0..rh {
            for x in 0..rw {
                let exp = icon.get(x, y);
                if exp[3] < 180 {
                    continue;
                }
                let act = img.get(x0 + x, y0 + y);
                for ch in 0..4 {
                    sum += (i32::from(act[ch]) - i32::from(exp[ch])).unsigned_abs() as u64;
                }
                count += 4;
            }
        }
        if count > 0 && (sum as f32 / count as f32) > 10.0 {
            already = false;
            break;
        }
    }
    if already {
        return Ok(false);
    }
    for &(x0, y0, rw, rh, kind) in overlays {
        let icon = render_icon(bank, kind, rw, rh);
        // Only clear interior for pill buttons (shoulder/start/select) to remove original text cleanly.
        // For circular badges and D-Pad, blend directly so the original yellow callout glow rings stay intact!
        if matches!(
            kind,
            IconKind::L1
                | IconKind::R1
                | IconKind::L2
                | IconKind::R2
                | IconKind::Start
                | IconKind::Select
        ) {
            img.clear_rect(x0, y0, rw, rh);
        }
        for y in 0..rh {
            for x in 0..rw {
                img.blend(x0 + x, y0 + y, icon.get(x, y));
            }
        }
    }
    encode_dxt5_full(&img, dds);
    Ok(true)
}

fn patch_tilt_diagram_dxt5(dds: &mut [u8]) -> Result<bool, String> {
    validate_dxt5_dds(dds, 256, 256)?;
    let orig = decode_dxt5_full(dds, 256, 256);
    // Idempotency check: check if center of top handheld screen is dark blue (28, 48, 86)
    let p = orig.get(128, 38);
    if (i32::from(p[0]) - 28).abs() < 14
        && (i32::from(p[1]) - 48).abs() < 14
        && (i32::from(p[2]) - 86).abs() < 14
        && p[3] > 200
    {
        return Ok(false);
    }
    // Extract yellow/orange curved arrows from original (preserve them intact on top)
    let mut arrows = RgbaImage::new(256, 256);
    for y in 0..256 {
        for x in 0..256 {
            let px = orig.get(x, y);
            if px[3] > 40 && px[0] > 170 && px[1] > 95 && px[2] < 110 {
                arrows.set(x, y, px);
            }
        }
    }
    let mut out = RgbaImage::new(256, 256);
    // Top tilt body (tilted counter-clockwise / left) and bottom tilt body (tilted right)
    draw_handheld_tilt_silhouette(&mut out, 128.0, 42.0, -0.22);
    draw_handheld_tilt_silhouette(&mut out, 128.0, 174.0, 0.22);
    for y in 0..256 {
        for x in 0..256 {
            let ap = arrows.get(x, y);
            if ap[3] > 0 {
                out.blend(x, y, ap);
            }
        }
    }
    encode_dxt5_full(&out, dds);
    Ok(true)
}

// ---- Recursive #AMB parser --------------------------------------------------

struct AmbDdsRef {
    name: String,
    offset: usize,
    size: usize,
}

fn collect_amb_dds(bytes: &[u8], start: usize, end: usize, out: &mut Vec<AmbDdsRef>) {
    if end.saturating_sub(start) < 0x20 || bytes.get(start..start + 4) != Some(b"#AMB") {
        return;
    }
    let Ok(header_size) = be_u32(bytes, start + 4) else {
        return;
    };
    let Ok(count) = be_u32(bytes, start + 0x10) else {
        return;
    };
    let Ok(table_offset) = be_u32(bytes, start + 0x14) else {
        return;
    };
    let Ok(name_offset) = be_u32(bytes, start + 0x1c) else {
        return;
    };
    if header_size != 0x20 || count == 0 || count > 4096 || table_offset < 0x20 {
        return;
    }
    let count = count as usize;
    let table_offset = table_offset as usize;
    let name_offset = name_offset as usize;
    let Some(table_end) = start
        .checked_add(table_offset)
        .and_then(|o| o.checked_add(count.checked_mul(16)?))
    else {
        return;
    };
    if table_end > end {
        return;
    }
    for i in 0..count {
        let rec = start + table_offset + i * 16;
        let Ok(rel) = be_u32(bytes, rec) else {
            continue;
        };
        let Ok(size) = be_u32(bytes, rec + 4) else {
            continue;
        };
        let (Some(child_start), Some(child_end)) = (
            start.checked_add(rel as usize),
            start
                .checked_add(rel as usize)
                .and_then(|s| s.checked_add(size as usize)),
        ) else {
            continue;
        };
        if size == 0 || child_end > end || child_start < start + 0x20 {
            continue;
        }
        let magic = &bytes[child_start..child_start + 4.min(size as usize)];
        if magic == b"#AMB" {
            collect_amb_dds(bytes, child_start, child_end, out);
        } else if magic == b"DDS " {
            let name = if name_offset != 0 {
                let noff = start + name_offset + i * 32;
                c_string(bytes, noff).unwrap_or_default()
            } else {
                String::new()
            };
            out.push(AmbDdsRef {
                name,
                offset: child_start,
                size: size as usize,
            });
        }
    }
}

// ---- Exact inline icon tables (verified against all 6 languages) ------------

fn inline_rects_for_dds(name_upper: &str) -> Option<(usize, usize, bool /* is_dxt5 */, &'static [(usize, usize, usize, usize, IconKind)])> {
    use IconKind::*;
    match name_upper {
        // Special Stage tutorial (BGRA32 512x256) - Circle uses Back Arrow matching Android touch overlay.
        // Left icon = Analog stick (with 'L'), right icon = D-Pad.
        "G_MSG_TEX_SS_2_US.DDS" => Some((512, 256, false, &[
            (102, 24, 27, 27, Analog),
            (166, 26, 34, 28, Dpad),
            (284, 56, 28, 28, CircleBack),
            (350, 56, 28, 28, Cross),
        ])),
        "G_MSG_TEX_SS_2_FR.DDS" => Some((512, 256, false, &[
            (154, 25, 27, 27, Analog),
            (224, 24, 34, 28, Dpad),
            (141, 86, 28, 28, CircleBack),
            (208, 86, 28, 28, Cross),
        ])),
        "G_MSG_TEX_SS_2_GE.DDS" => Some((512, 256, false, &[
            (350, 24, 27, 27, Analog),
            (153, 54, 34, 28, Dpad),
            (240, 87, 28, 28, CircleBack),
            (329, 87, 28, 28, Cross),
        ])),
        "G_MSG_TEX_SS_2_IT.DDS" => Some((512, 256, false, &[
            (103, 26, 27, 27, Analog),
            (164, 25, 34, 28, Dpad),
            (169, 86, 28, 28, CircleBack),
            (223, 86, 28, 28, Cross),
        ])),
        "G_MSG_TEX_SS_2_JP.DDS" => Some((512, 256, false, &[
            (186, 0, 27, 27, Analog),
            (270, 0, 34, 28, Dpad),
            (66, 59, 28, 28, CircleBack),
            (101, 59, 28, 28, Cross),
        ])),
        "G_MSG_TEX_SS_2_SP.DDS" => Some((512, 256, false, &[
            (110, 25, 27, 27, Analog),
            (176, 24, 34, 28, Dpad),
            (176, 86, 28, 28, CircleBack),
            (229, 86, 28, 28, Cross),
        ])),

        // Options Controls explanation (BGRA32) - NOTE: outer icon is DpadDown, parenthesized (L) icon is AnalogDown!
        "D_OPT_S_TEX_EX_US.DDS" => Some((256, 256, false, &[
            (118, 61, 28, 28, Cross),
            (156, 61, 28, 28, CircleBack),
            (4, 181, 30, 33, DpadDown),
            (46, 181, 28, 33, AnalogDown),
            (111, 185, 28, 28, Cross),
            (151, 186, 28, 28, CircleBack),
            (140, 217, 30, 33, DpadDown),
            (182, 217, 28, 33, AnalogDown),
        ])),
        "D_OPT_S_TEX_EX_FR.DDS" => Some((512, 256, false, &[
            (111, 81, 25, 25, Cross),
            (146, 81, 25, 25, CircleBack),
            (124, 188, 25, 27, DpadDown),
            (159, 187, 23, 27, AnalogDown),
            (208, 189, 25, 25, Cross),
            (240, 189, 25, 25, CircleBack),
            (157, 221, 25, 27, DpadDown),
            (193, 223, 23, 27, AnalogDown),
        ])),
        "D_OPT_S_TEX_EX_GE.DDS" => Some((256, 256, false, &[
            (79, 44, 28, 28, Cross),
            (120, 44, 28, 28, CircleBack),
            (142, 150, 30, 33, DpadDown),
            (186, 151, 28, 33, AnalogDown),
            (6, 190, 28, 28, Cross),
            (52, 190, 28, 28, CircleBack),
            (5, 221, 30, 33, DpadDown),
            (54, 221, 28, 33, AnalogDown),
        ])),
        "D_OPT_S_TEX_EX_IT.DDS" => Some((256, 256, false, &[
            (68, 80, 28, 28, Cross),
            (108, 80, 28, 28, CircleBack),
            (71, 183, 30, 33, DpadDown),
            (110, 183, 28, 33, AnalogDown),
            (171, 186, 28, 28, Cross),
            (208, 186, 28, 28, CircleBack),
            (125, 216, 30, 33, DpadDown),
            (165, 217, 28, 33, AnalogDown),
        ])),
        "D_OPT_S_TEX_EX_JP.DDS" => Some((256, 256, false, &[
            (0, 44, 28, 28, Cross),
            (53, 44, 28, 28, CircleBack),
            (3, 156, 30, 33, DpadDown),
            (49, 156, 28, 33, AnalogDown),
            (118, 158, 28, 28, Cross),
            (161, 158, 28, 28, CircleBack),
            (3, 192, 30, 33, DpadDown),
            (49, 190, 28, 33, AnalogDown),
        ])),
        "D_OPT_S_TEX_EX_SP.DDS" => Some((512, 256, false, &[
            (102, 79, 28, 28, Cross),
            (142, 79, 28, 28, CircleBack),
            (0, 182, 30, 33, DpadDown),
            (42, 183, 28, 33, AnalogDown),
            (112, 184, 28, 28, Cross),
            (156, 184, 28, 28, CircleBack),
            (96, 217, 30, 33, DpadDown),
            (139, 218, 28, 33, AnalogDown),
        ])),

        // Stage Select Super Sonic unlock dialog (BGRA32 512x128)
        "D_STGSLCT_TEX_MES05_US.DDS" => Some((512, 128, false, &[
            (315, 88, 28, 28, Square),
            (364, 88, 28, 28, Triangle),
        ])),
        "D_STGSLCT_TEX_MES05_FR.DDS" => Some((512, 128, false, &[
            (300, 88, 28, 28, Square),
            (349, 88, 28, 28, Triangle),
        ])),
        "D_STGSLCT_TEX_MES05_GE.DDS" => Some((512, 128, false, &[
            (281, 88, 28, 28, Square),
            (330, 88, 28, 28, Triangle),
        ])),
        "D_STGSLCT_TEX_MES05_IT.DDS" => Some((512, 128, false, &[
            (302, 88, 28, 28, Square),
            (351, 88, 28, 28, Triangle),
        ])),
        "D_STGSLCT_TEX_MES05_JP.DDS" => Some((512, 128, false, &[
            (107, 88, 28, 28, Square),
            (152, 88, 28, 28, Triangle),
        ])),
        "D_STGSLCT_TEX_MES05_SP.DDS" => Some((512, 128, false, &[
            (304, 89, 28, 28, Square),
            (353, 89, 28, 28, Triangle),
        ])),

        // Manual EX03 (DXT5 512x128) - Move with D-Pad LR or Analog, Spin Jump with Cross or Back Arrow
        "D_MANUAL_TEX_EX03_US.DDS" => Some((512, 128, true, &[
            (116, 3, 34, 28, DpadLR),
            (180, 2, 34, 28, Analog),
            (181, 65, 28, 28, Cross),
            (246, 65, 28, 28, CircleBack),
        ])),
        "D_MANUAL_TEX_EX03_FR.DDS" => Some((512, 128, true, &[
            (192, 4, 34, 28, DpadLR),
            (260, 3, 34, 28, Analog),
            (176, 96, 28, 28, Cross),
            (243, 96, 28, 28, CircleBack),
        ])),
        "D_MANUAL_TEX_EX03_GE.DDS" => Some((512, 128, true, &[
            (111, 5, 34, 28, DpadLR),
            (204, 4, 34, 28, Analog),
            (166, 65, 28, 28, Cross),
            (256, 65, 28, 28, CircleBack),
        ])),
        "D_MANUAL_TEX_EX03_IT.DDS" => Some((512, 128, true, &[
            (131, 4, 34, 28, DpadLR),
            (185, 3, 34, 28, Analog),
            (148, 96, 28, 28, Cross),
            (203, 96, 28, 28, CircleBack),
        ])),
        "D_MANUAL_TEX_EX03_JP.DDS" => Some((512, 128, true, &[
            (1, 6, 34, 28, DpadLR),
            (65, 5, 34, 28, Analog),
            (0, 65, 28, 28, Cross),
            (59, 65, 28, 28, CircleBack),
        ])),
        "D_MANUAL_TEX_EX03_SP.DDS" => Some((512, 128, true, &[
            (148, 3, 34, 28, DpadLR),
            (203, 2, 34, 28, Analog),
            (48, 96, 28, 28, Cross),
            (102, 96, 28, 28, CircleBack),
        ])),

        // Manual EX05 (DXT5 512x256) - Homing Attack & Spin Dash (outer=DpadDown, (L)=AnalogDown!)
        "D_MANUAL_TEX_EX05_US.DDS" => Some((512, 256, true, &[
            (129, 31, 28, 28, Cross),
            (177, 31, 28, 28, CircleBack),
            (3, 158, 30, 33, DpadDown),
            (50, 158, 28, 33, AnalogDown),
            (121, 160, 28, 28, Cross),
            (171, 160, 28, 28, CircleBack),
            (155, 195, 30, 33, DpadDown),
            (198, 195, 28, 33, AnalogDown),
        ])),
        "D_MANUAL_TEX_EX05_FR.DDS" => Some((512, 256, true, &[
            (5, 66, 28, 28, Cross),
            (55, 66, 28, 28, CircleBack),
            (174, 157, 30, 33, DpadDown),
            (218, 157, 28, 33, AnalogDown),
            (293, 159, 28, 28, Cross),
            (341, 160, 28, 28, CircleBack),
            (187, 193, 30, 33, DpadDown),
            (230, 193, 28, 33, AnalogDown),
        ])),
        "D_MANUAL_TEX_EX05_GE.DDS" => Some((512, 256, true, &[
            (83, 32, 28, 28, Cross),
            (132, 32, 28, 28, CircleBack),
            (136, 130, 30, 33, DpadDown),
            (180, 130, 28, 33, AnalogDown),
            (5, 166, 28, 28, Cross),
            (56, 166, 28, 28, CircleBack),
            (4, 199, 30, 33, DpadDown),
            (48, 199, 28, 33, AnalogDown),
        ])),
        "D_MANUAL_TEX_EX05_IT.DDS" => Some((512, 256, true, &[
            (5, 67, 28, 28, Cross),
            (54, 67, 28, 28, CircleBack),
            (80, 157, 30, 33, DpadDown),
            (125, 157, 28, 33, AnalogDown),
            (201, 159, 28, 28, Cross),
            (249, 159, 28, 28, CircleBack),
            (147, 193, 30, 33, DpadDown),
            (192, 193, 28, 33, AnalogDown),
        ])),
        "D_MANUAL_TEX_EX05_JP.DDS" => Some((512, 256, true, &[
            (247, 0, 28, 28, Cross),
            (286, 0, 28, 28, CircleBack),
            (2, 130, 30, 33, DpadDown),
            (49, 130, 28, 33, AnalogDown),
            (125, 131, 28, 28, Cross),
            (176, 133, 28, 28, CircleBack),
            (273, 130, 30, 33, DpadDown),
            (320, 130, 28, 33, AnalogDown),
        ])),
        "D_MANUAL_TEX_EX05_SP.DDS" => Some((512, 256, true, &[
            (103, 32, 28, 28, Cross),
            (152, 32, 28, 28, CircleBack),
            (4, 158, 30, 33, DpadDown),
            (49, 158, 28, 33, AnalogDown),
            (123, 160, 28, 28, Cross),
            (169, 160, 28, 28, CircleBack),
            (95, 193, 30, 33, DpadDown),
            (140, 193, 28, 33, AnalogDown),
        ])),
        _ => None,
    }
}

fn patch_amb_archive(amb: &mut [u8], bank: &IconBank, archive_label: &str) -> Result<usize, String> {
    let mut dds_refs = Vec::new();
    collect_amb_dds(amb, 0, amb.len(), &mut dds_refs);
    if dds_refs.is_empty() {
        return Err(invalid(format!("{archive_label}: no DDS entries found in AMB")));
    }

    let mut patched_count = 0usize;
    for dref in dds_refs {
        let name_upper = dref.name.to_ascii_uppercase();
        let slice = &mut amb[dref.offset..dref.offset + dref.size];
        let changed = match name_upper.as_str() {
            // Pause menu buttons (G_COM/MENU/G_PAUSE_P.AMB)
            "G_PAUSE_BUT01_O.DDS" => {
                patch_bgra32_rects(slice, 32, 32, &[(0, 0, 32, 32, IconKind::CircleBack)], bank)?
            }
            "G_PAUSE_BUT01_X.DDS" => {
                patch_bgra32_rects(slice, 32, 32, &[(0, 0, 32, 32, IconKind::Cross)], bank)?
            }
            // Shared menu buttons (DEMO/CMN/D_CMN_BTN.AMB)
            "D_CMN_BTN_X.DDS" => {
                patch_bgra32_rects(slice, 32, 32, &[(0, 0, 32, 32, IconKind::Square)], bank)?
            }
            "D_CMN_BTN_Y.DDS" => {
                patch_bgra32_rects(slice, 32, 32, &[(0, 0, 32, 32, IconKind::Triangle)], bank)?
            }
            "D_CMN_CANCEL_BTN.DDS" => patch_bgra32_rects(
                slice,
                32,
                64,
                &[
                    (0, 0, 32, 32, IconKind::Cross),
                    (0, 32, 32, 32, IconKind::CircleBack),
                ],
                bank,
            )?,
            "D_CMN_BTN_LB.DDS" => {
                patch_dxt5_rects(slice, 64, 32, &[(0, 0, 35, 25, IconKind::L1)], bank)?
            }
            "D_CMN_BTN_LR.DDS" => patch_dxt5_rects(
                slice,
                128,
                32,
                &[
                    (1, 0, 41, 27, IconKind::L1),
                    (65, 0, 40, 27, IconKind::R1),
                ],
                bank,
            )?,
            // Stage Results "Play the next Act" button (G_COM/CPIT/CPIT_MAIN.AMB -> G_RSLT.AMB)
            "G_RSLT_BUTTON.DDS" => {
                patch_bgra32_rects(slice, 32, 32, &[(0, 0, 32, 32, IconKind::Triangle)], bank)?
            }
            // Leaderboards L1/R1 (DEMO/RANKING/D_RANK.AMB)
            "D_RANK_BUT04.DDS" => patch_dxt5_rects(
                slice,
                128,
                32,
                &[
                    (0, 0, 41, 26, IconKind::L1),
                    (65, 0, 41, 26, IconKind::R1),
                ],
                bank,
            )?,
            // Manual Cross/Back buttons (DEMO/MANUAL/D_MANUAL.AMB)
            "D_MANUAL_BUT01.DDS" => patch_bgra32_rects(
                slice,
                32,
                64,
                &[
                    (0, 0, 32, 32, IconKind::Cross),
                    (0, 32, 32, 32, IconKind::CircleBack),
                ],
                bank,
            )?,
            // Manual page turn D-Pad icon (preserve right yellow arrow!)
            "D_MANUAL_ICON_PAGE.DDS" => {
                patch_dxt5_rects(slice, 64, 32, &[(0, 0, 32, 32, IconKind::Dpad)], bank)?
            }
            // Controls DualShock 3 diagram (DEMO/OPTION/D_OPTION.AMB)
            "D_OPT_CONT01.DDS" => patch_controller_diagram_dxt5(
                slice,
                512,
                512,
                &[
                    (38, 74, 60, 60, IconKind::Dpad),
                    (102, 138, 44, 44, IconKind::Analog),
                    (190, 138, 44, 44, IconKind::Analog),
                    (124, 96, 26, 16, IconKind::Select),
                    (172, 94, 34, 18, IconKind::Start),
                    (254, 64, 28, 28, IconKind::Triangle),
                    (224, 94, 28, 28, IconKind::Square),
                    (284, 94, 28, 28, IconKind::CircleBack),
                    (254, 124, 28, 28, IconKind::Cross),
                    (48, 0, 50, 18, IconKind::L2),
                    (48, 19, 50, 18, IconKind::L1),
                    (238, 0, 50, 18, IconKind::R2),
                    (238, 19, 50, 18, IconKind::R1),
                ],
                bank,
            )?,
            // Manual DualShock 3 diagram (DEMO/MANUAL/D_MANUAL.AMB)
            "D_MANUAL_CNT01.DDS" => patch_controller_diagram_dxt5(
                slice,
                256,
                256,
                &[
                    (28, 66, 40, 40, IconKind::Dpad),
                    (76, 110, 32, 32, IconKind::Analog),
                    (140, 110, 32, 32, IconKind::Analog),
                    (92, 76, 22, 13, IconKind::Select),
                    (128, 75, 28, 14, IconKind::Start),
                    (191, 52, 22, 22, IconKind::Triangle),
                    (170, 74, 22, 22, IconKind::Square),
                    (212, 74, 22, 22, IconKind::CircleBack),
                    (191, 96, 22, 22, IconKind::Cross),
                    (32, 0, 38, 14, IconKind::L2),
                    (32, 15, 38, 14, IconKind::L1),
                    (182, 0, 38, 14, IconKind::R2),
                    (182, 15, 38, 14, IconKind::R1),
                ],
                bank,
            )?,
            // Manual motion-tilt diagram (preserve yellow curved arrows!)
            "D_MANUAL_CNT03.DDS" => patch_tilt_diagram_dxt5(slice)?,
            other => {
                if let Some((ew, eh, is_dxt5, rects)) = inline_rects_for_dds(other) {
                    if is_dxt5 {
                        patch_dxt5_rects(slice, ew, eh, rects, bank)?
                    } else {
                        patch_bgra32_rects(slice, ew, eh, rects, bank)?
                    }
                } else {
                    false
                }
            }
        };
        if changed {
            patched_count += 1;
        }
    }
    Ok(patched_count)
}

// ---- CPK multi-entry patcher ------------------------------------------------

const TARGET_ARCHIVES: &[(&str, &str)] = &[
    ("G_COM/MENU", "G_PAUSE_P.AMB"),
    ("DEMO/CMN", "D_CMN_BTN.AMB"),
    ("G_COM/CPIT", "CPIT_MAIN.AMB"),
    ("DEMO/RANKING", "D_RANK.AMB"),
    ("DEMO/MANUAL", "D_MANUAL.AMB"),
    ("DEMO/OPTION", "D_OPTION.AMB"),
    ("G_SS/MSG", "G_MSG_SS.AMB"),
    ("DEMO/OPTION", "D_OPTION_US.AMB"),
    ("DEMO/OPTION", "D_OPTION_FR.AMB"),
    ("DEMO/OPTION", "D_OPTION_GE.AMB"),
    ("DEMO/OPTION", "D_OPTION_IT.AMB"),
    ("DEMO/OPTION", "D_OPTION_JP.AMB"),
    ("DEMO/OPTION", "D_OPTION_SP.AMB"),
    ("DEMO/STGSLCT", "D_STGSLCT_US.AMB"),
    ("DEMO/STGSLCT", "D_STGSLCT_FR.AMB"),
    ("DEMO/STGSLCT", "D_STGSLCT_GE.AMB"),
    ("DEMO/STGSLCT", "D_STGSLCT_IT.AMB"),
    ("DEMO/STGSLCT", "D_STGSLCT_JP.AMB"),
    ("DEMO/STGSLCT", "D_STGSLCT_SP.AMB"),
    ("DEMO/MANUAL", "D_MANUAL_US.AMB"),
    ("DEMO/MANUAL", "D_MANUAL_FR.AMB"),
    ("DEMO/MANUAL", "D_MANUAL_GE.AMB"),
    ("DEMO/MANUAL", "D_MANUAL_IT.AMB"),
    ("DEMO/MANUAL", "D_MANUAL_JP.AMB"),
    ("DEMO/MANUAL", "D_MANUAL_SP.AMB"),
];

fn read_cpk_entries(table: &UtfTable) -> Result<Vec<CpkEntry>, String> {
    let mut entries = Vec::with_capacity(table.rows.len());
    for (row_index, row) in table.rows.iter().enumerate() {
        let get = |name| table.value(row_index, name);
        let Some(filename) = value_string(get("FileName")) else {
            continue;
        };
        let directory = value_string(get("DirName")).unwrap_or("").to_owned();
        let file_offset = value_u64(get("FileOffset"))
            .ok_or_else(|| invalid(format!("CPK entry {filename} has no FileOffset")))?;
        let file_size = value_u64(get("FileSize"))
            .ok_or_else(|| invalid(format!("CPK entry {filename} has no FileSize")))?;
        let extract_size = value_u64(get("ExtractSize"))
            .ok_or_else(|| invalid(format!("CPK entry {filename} has no ExtractSize")))?;
        entries.push(CpkEntry {
            row: row_index,
            directory,
            filename: filename.to_owned(),
            file_offset,
            file_size,
            extract_size,
        });
        if row.values.len() != table.columns.len() {
            return Err(invalid("CPK TOC row has an inconsistent number of values"));
        }
    }
    Ok(entries)
}

fn cpk_header_value<'a>(table: &'a UtfTable, name: &str) -> Result<&'a Value, String> {
    table
        .value(0, name)
        .ok_or_else(|| invalid(format!("CPK header is missing {name}")))
}

fn compute_cpk_fingerprint(path: &Path) -> Result<(u64, u64), String> {
    let mut file = File::open(path).map_err(|error| format!("open CPK for fingerprint: {error}"))?;
    let len = file
        .metadata()
        .map_err(|error| format!("stat CPK for fingerprint: {error}"))?
        .len();
    let header = read_container(&mut file, 0)?;
    if header.bytes.get(..4) != Some(b"CPK ") {
        return Err(invalid("Android data.cpk has no CPK header"));
    }
    let toc_offset = value_u64(Some(cpk_header_value(&header.table, "TocOffset")?))
        .ok_or_else(|| invalid("CPK TocOffset is invalid"))?;
    let toc = read_container(&mut file, toc_offset)?;
    let mut hash = 0xcbf29ce484222325u64;
    hash = fnv1a_update(hash, &OVERRIDE_SCHEMA_VERSION.to_le_bytes());
    hash = fnv1a_update(hash, &len.to_le_bytes());
    hash = fnv1a_update(hash, &header.bytes);
    hash = fnv1a_update(hash, &toc.bytes);
    Ok((len, hash))
}

fn stamp_path_for(cpk_path: &Path) -> Option<std::path::PathBuf> {
    let parent = cpk_path.parent()?;
    let name = cpk_path.file_name()?.to_str()?;
    Some(parent.join(format!(".{name}.prompt-overrides.stamp")))
}

fn stamp_matches(cpk_path: &Path) -> bool {
    let Some(sp) = stamp_path_for(cpk_path) else {
        return false;
    };
    let Ok(bytes) = fs::read(&sp) else {
        return false;
    };
    if bytes.len() != 28 || bytes.get(..8) != Some(STAMP_MAGIC) {
        return false;
    }
    let stored_ver = u32::from_le_bytes(bytes[8..12].try_into().unwrap());
    let stored_len = u64::from_le_bytes(bytes[12..20].try_into().unwrap());
    let stored_hash = u64::from_le_bytes(bytes[20..28].try_into().unwrap());
    if stored_ver != OVERRIDE_SCHEMA_VERSION {
        return false;
    }
    let Ok((actual_len, actual_hash)) = compute_cpk_fingerprint(cpk_path) else {
        return false;
    };
    stored_len == actual_len && stored_hash == actual_hash
}

fn write_stamp(cpk_path: &Path) -> Result<(), String> {
    let Some(sp) = stamp_path_for(cpk_path) else {
        return Ok(());
    };
    let (len, hash) = compute_cpk_fingerprint(cpk_path)?;
    let mut buf = Vec::with_capacity(28);
    buf.extend_from_slice(STAMP_MAGIC);
    buf.extend_from_slice(&OVERRIDE_SCHEMA_VERSION.to_le_bytes());
    buf.extend_from_slice(&len.to_le_bytes());
    buf.extend_from_slice(&hash.to_le_bytes());
    let tmp = sp.with_extension("stamp.tmp");
    {
        let mut f = File::create(&tmp).map_err(|e| format!("create prompt stamp: {e}"))?;
        f.write_all(&buf).map_err(|e| format!("write prompt stamp: {e}"))?;
        f.sync_all().map_err(|e| format!("sync prompt stamp: {e}"))?;
    }
    fs::rename(&tmp, &sp).map_err(|e| format!("rename prompt stamp: {e}"))?;
    Ok(())
}

struct PendingWrite {
    row: usize,
    old_offset: u64,
    old_size: u64,
    slot_capacity: u64,
    compressed: Vec<u8>,
}

fn apply_to_cpk_uncached(path: &Path) -> Result<ApplyResult, String> {
    let metadata =
        fs::symlink_metadata(path).map_err(|error| format!("inspect Android data.cpk: {error}"))?;
    if !metadata.file_type().is_file() {
        return Err(invalid("Android data.cpk must be a regular file"));
    }
    let bank = IconBank::load()?;

    let mut source = File::open(path).map_err(|error| format!("open Android data.cpk: {error}"))?;
    let mut header = read_container(&mut source, 0)?;
    if header.bytes.get(..4) != Some(b"CPK ") {
        return Err(invalid("Android data.cpk has no CPK header"));
    }
    let toc_offset = value_u64(Some(cpk_header_value(&header.table, "TocOffset")?))
        .ok_or_else(|| invalid("CPK TocOffset is invalid"))?;
    let content_offset = value_u64(Some(cpk_header_value(&header.table, "ContentOffset")?))
        .ok_or_else(|| invalid("CPK ContentOffset is invalid"))?;
    let etoc_offset = value_u64(Some(cpk_header_value(&header.table, "EtocOffset")?))
        .ok_or_else(|| invalid("CPK EtocOffset is invalid"))?;
    let align = value_u64(header.table.value(0, "Align"))
        .filter(|&a| a > 0)
        .unwrap_or(CPK_ALIGN_DEFAULT);
    let mut toc = read_container(&mut source, toc_offset)?;
    if toc.bytes.get(..4) != Some(b"TOC ") {
        return Err(invalid("CPK TOC container has an invalid signature"));
    }
    let entries = read_cpk_entries(&toc.table)?;

    let min_file_offset = entries
        .iter()
        .filter(|entry| entry.file_size != 0)
        .map(|entry| entry.file_offset)
        .min()
        .ok_or_else(|| invalid("CPK contains no payload entries"))?;
    let payload_base = content_offset
        .checked_sub(min_file_offset)
        .ok_or_else(|| invalid("CPK content offset precedes its first file offset"))?;
    if payload_base != toc_offset {
        return Err(invalid(format!(
            "unsupported CPK payload base: derived {payload_base:#x}, TOC {toc_offset:#x}"
        )));
    }

    // Read raw ETOC bytes in case any entry overflows and needs relocation
    let mut all_offsets: Vec<u64> = entries
        .iter()
        .filter(|e| e.file_size != 0)
        .map(|e| payload_base + e.file_offset)
        .collect();
    all_offsets.push(etoc_offset);
    all_offsets.sort_unstable();
    all_offsets.dedup();

    let mut pending: Vec<PendingWrite> = Vec::new();
    for &(dir, fname) in TARGET_ARCHIVES {
        let Some(entry) = entries.iter().find(|e| {
            e.directory.eq_ignore_ascii_case(dir) && e.filename.eq_ignore_ascii_case(fname)
        }) else {
            continue;
        };
        if entry.file_size == 0 || entry.extract_size == 0 || entry.file_size > usize::MAX as u64 {
            return Err(invalid(format!("{dir}/{fname} has invalid CPK sizes")));
        }
        let abs_off = payload_base
            .checked_add(entry.file_offset)
            .ok_or("CPK entry offset overflow")?;
        let next_off = all_offsets
            .iter()
            .copied()
            .find(|&o| o > abs_off)
            .unwrap_or(etoc_offset);
        let slot_capacity = next_off.saturating_sub(abs_off);
        if abs_off + entry.file_size > next_off || abs_off + entry.file_size > etoc_offset {
            return Err(invalid(format!("{dir}/{fname} overlaps the next CPK payload")));
        }

        source
            .seek(SeekFrom::Start(abs_off))
            .map_err(|error| format!("seek {dir}/{fname}: {error}"))?;
        let mut stored = vec![0u8; entry.file_size as usize];
        source
            .read_exact(&mut stored)
            .map_err(|error| format!("read {dir}/{fname}: {error}"))?;
        let was_compressed = stored.get(..8) == Some(CRILAYLA_MAGIC);
        let mut amb = if was_compressed {
            decompress_crilayla(&stored)?
        } else {
            stored
        };
        if amb.len() as u64 != entry.extract_size {
            return Err(invalid(format!(
                "{dir}/{fname} expanded size {} differs from TOC {}",
                amb.len(),
                entry.extract_size
            )));
        }

        let label = format!("{dir}/{fname}");
        let changed = patch_amb_archive(&mut amb, &bank, &label)?;
        if changed == 0 {
            continue;
        }
        let compressed = if was_compressed {
            compress_crilayla(&amb)?
        } else {
            amb
        };
        pending.push(PendingWrite {
            row: entry.row,
            old_offset: abs_off,
            old_size: entry.file_size,
            slot_capacity,
            compressed,
        });
    }

    if pending.is_empty() {
        return Ok(ApplyResult::AlreadyCurrent);
    }

    let needs_relocation = pending
        .iter()
        .any(|p| p.compressed.len() as u64 > p.slot_capacity);
    let mut etoc_bytes = Vec::new();
    if needs_relocation {
        let file_len = source
            .metadata()
            .map_err(|e| format!("read CPK length: {e}"))?
            .len();
        let etoc_len = file_len
            .checked_sub(etoc_offset)
            .ok_or("CPK EtocOffset exceeds file length")? as usize;
        etoc_bytes.resize(etoc_len, 0);
        source
            .seek(SeekFrom::Start(etoc_offset))
            .map_err(|e| format!("seek ETOC: {e}"))?;
        source
            .read_exact(&mut etoc_bytes)
            .map_err(|e| format!("read ETOC: {e}"))?;
    }

    let parent = path
        .parent()
        .ok_or_else(|| invalid("Android data.cpk has no parent directory"))?;
    let name = path
        .file_name()
        .and_then(|name| name.to_str())
        .ok_or_else(|| invalid("Android data.cpk path is not valid UTF-8"))?;
    let nonce = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map_err(|error| format!("read system clock for CPK temp name: {error}"))?
        .as_nanos();
    let temp_path = parent.join(format!(
        ".{name}.prompt-overrides-{}-{nonce}.tmp",
        std::process::id()
    ));

    let write_result = (|| -> Result<(), String> {
        let mut temp = OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(&temp_path)
            .map_err(|error| format!("create temporary CPK: {error}"))?;
        source
            .seek(SeekFrom::Start(0))
            .map_err(|error| format!("rewind Android data.cpk: {error}"))?;
        std::io::copy(&mut source, &mut temp)
            .map_err(|error| format!("copy Android data.cpk: {error}"))?;

        let mut append_cursor = align_up(etoc_offset, align);
        let mut relocated_any = false;
        let zero_pad = vec![0u8; 65536];

        for item in &pending {
            let new_size = u32::try_from(item.compressed.len())
                .map_err(|_| invalid("patched AMB exceeds CPK u32 FileSize"))?;
            if item.compressed.len() as u64 <= item.slot_capacity {
                // Write in-place and zero-pad remainder of old payload
                temp.seek(SeekFrom::Start(item.old_offset))
                    .map_err(|e| format!("seek patched payload: {e}"))?;
                temp.write_all(&item.compressed)
                    .map_err(|e| format!("write patched payload: {e}"))?;
                let mut rem = item.old_size.saturating_sub(item.compressed.len() as u64);
                while rem > 0 {
                    let chunk = (rem as usize).min(zero_pad.len());
                    temp.write_all(&zero_pad[..chunk])
                        .map_err(|e| format!("pad patched payload: {e}"))?;
                    rem -= chunk as u64;
                }
                toc.table.set_u32(item.row, "FileSize", new_size)?;
            } else {
                // Relocate to end of content area (before moved ETOC)
                relocated_any = true;
                let write_off = align_up(append_cursor, align);
                // Zero-fill any alignment gap between old etoc_offset / previous entry and write_off
                if write_off > append_cursor {
                    temp.seek(SeekFrom::Start(append_cursor))
                        .map_err(|e| format!("seek alignment gap: {e}"))?;
                    let mut gap = write_off - append_cursor;
                    while gap > 0 {
                        let chunk = (gap as usize).min(zero_pad.len());
                        temp.write_all(&zero_pad[..chunk])
                            .map_err(|e| format!("fill alignment gap: {e}"))?;
                        gap -= chunk as u64;
                    }
                }
                temp.seek(SeekFrom::Start(write_off))
                    .map_err(|e| format!("seek relocated payload: {e}"))?;
                temp.write_all(&item.compressed)
                    .map_err(|e| format!("write relocated payload: {e}"))?;
                let new_rel = write_off
                    .checked_sub(payload_base)
                    .ok_or("relocated offset precedes payload base")?;
                toc.table.set_u64(item.row, "FileOffset", new_rel)?;
                toc.table.set_u32(item.row, "FileSize", new_size)?;
                append_cursor = write_off + item.compressed.len() as u64;
            }
        }

        if relocated_any {
            let new_etoc_off = align_up(append_cursor, align);
            if new_etoc_off > append_cursor {
                temp.seek(SeekFrom::Start(append_cursor))
                    .map_err(|e| format!("seek ETOC gap: {e}"))?;
                let mut gap = new_etoc_off - append_cursor;
                while gap > 0 {
                    let chunk = (gap as usize).min(zero_pad.len());
                    temp.write_all(&zero_pad[..chunk])
                        .map_err(|e| format!("fill ETOC gap: {e}"))?;
                    gap -= chunk as u64;
                }
            }
            temp.seek(SeekFrom::Start(new_etoc_off))
                .map_err(|e| format!("seek moved ETOC: {e}"))?;
            temp.write_all(&etoc_bytes)
                .map_err(|e| format!("write moved ETOC: {e}"))?;
            let new_content_size = new_etoc_off
                .checked_sub(content_offset)
                .ok_or("new ContentSize underflow")?;
            header.table.set_u64(0, "EtocOffset", new_etoc_off)?;
            header.table.set_u64(0, "ContentSize", new_content_size)?;
            finish_container(&mut header)?;
            temp.seek(SeekFrom::Start(0))
                .map_err(|e| format!("seek CPK header: {e}"))?;
            temp.write_all(&header.bytes)
                .map_err(|e| format!("write CPK header: {e}"))?;
        }

        finish_container(&mut toc)?;
        temp.seek(SeekFrom::Start(toc_offset))
            .map_err(|error| format!("seek temporary CPK TOC: {error}"))?;
        temp.write_all(&toc.bytes)
            .map_err(|error| format!("write updated CPK TOC: {error}"))?;
        temp.set_permissions(metadata.permissions())
            .map_err(|error| format!("preserve CPK permissions: {error}"))?;
        temp.sync_all()
            .map_err(|error| format!("flush updated CPK: {error}"))?;
        drop(temp); // the Switch refuses to rename a file that is open
        fs::rename(&temp_path, path)
            .map_err(|error| format!("replace Android data.cpk: {error}"))?;
        File::open(parent)
            .map_err(|error| format!("open CPK directory: {error}"))?
            .sync_all()
            .map_err(|error| format!("flush CPK directory: {error}"))?;
        Ok(())
    })();
    if write_result.is_err() {
        let _ = fs::remove_file(&temp_path);
    }
    write_result?;
    Ok(ApplyResult::Updated)
}

pub fn apply_android_prompt_overrides(path: &Path) -> Result<String, String> {
    if stamp_matches(path) {
        return Ok("Android controller prompts already up to date (cached)".to_owned());
    }
    let result = apply_to_cpk_uncached(path)?;
    let _ = write_stamp(path);
    match result {
        ApplyResult::Updated => Ok("Android controller prompts updated".to_owned()),
        ApplyResult::AlreadyCurrent => {
            Ok("Android controller prompts already up to date".to_owned())
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn compressed_crilayla_round_trips_repeated_and_varied_bytes() {
        let mut input = vec![0x31; CRILAYLA_HEADER_SIZE];
        input.extend(std::iter::repeat_n(0u8, 5000));
        input.extend((0..6000).map(|index| ((index / 17) % 13) as u8));
        input.extend((0..2000).map(|index| ((index * 37) ^ (index >> 3)) as u8));
        let compressed = compress_crilayla(&input).expect("compress");
        assert!(compressed.len() < input.len());
        assert_eq!(decompress_crilayla(&compressed).expect("decompress"), input);
    }

    #[test]
    fn match_length_extensions_round_trip_at_each_sentinel() {
        for expected in [3, 5, 6, 12, 13, 43, 44, 298, 299, 300, 555, 556, 900, 4096] {
            let mut writer = BitWriter::new();
            write_match_length(&mut writer, expected);
            let bytes = writer.finish();
            let mut stream = vec![0; 0x10];
            stream.extend_from_slice(&bytes);
            let mut reader = BitReader::new(&stream, stream.len());
            let mut actual = 3 + reader.read_bits(2).expect("small length") as usize;
            if actual == 6 {
                let next = reader.read_bits(3).expect("medium length") as usize;
                actual += next;
                if next == 7 {
                    let next = reader.read_bits(5).expect("large length") as usize;
                    actual += next;
                    if next == 31 {
                        loop {
                            let next = reader.read_bits(8).expect("extended length") as usize;
                            actual += next;
                            if next != 255 {
                                break;
                            }
                        }
                    }
                }
            }
            assert_eq!(actual, expected, "length {expected}");
        }
    }

    #[test]
    fn all_seven_icons_decode_and_render_badges() {
        let bank = IconBank::load().expect("load all 7 PNG icons");
        for kind in [
            IconKind::Cross,
            IconKind::CircleBack,
            IconKind::Square,
            IconKind::Triangle,
            IconKind::Dpad,
            IconKind::DpadDown,
            IconKind::DpadLR,
            IconKind::Analog,
            IconKind::AnalogDown,
            IconKind::L1,
            IconKind::R1,
            IconKind::L2,
            IconKind::R2,
            IconKind::Start,
            IconKind::Select,
        ] {
            let img = render_icon(&bank, kind, 32, 32);
            assert_eq!(img.pixels.len(), 32 * 32 * 4);
            let any_opaque = img.pixels.chunks_exact(4).any(|p| p[3] > 200);
            assert!(any_opaque, "icon {kind:?} rendered empty");
        }
    }

    #[test]
    fn circle_back_renders_arrow_distinct_from_cross_and_b() {
        let bank = IconBank::load().expect("load icons");
        let back = render_icon(&bank, IconKind::CircleBack, 32, 32);
        let cross = render_icon(&bank, IconKind::Cross, 32, 32);
        assert_ne!(back.pixels, cross.pixels);
        let mut inner_cross = RgbaImage::new(20, 20);
        for y in 0..20 {
            for x in 0..20 {
                inner_cross.set(x, y, cross.get(6 + x, 6 + y));
            }
        }
        assert!(back.region_mae(&inner_cross, 6, 6, 20, 20) > 25.0);
        let mut b_badge = draw_circle_badge(32, 32, [238, 244, 255]);
        let b_png = decode_png_rgba(include_bytes!(
            "../../../android/app/src/main/res/raw/icon_b_button.png"
        ))
        .expect("decode icon_b_button.png");
        b_badge.blit_fit(&b_png, 4, 4, 24, 24);
        let mut inner_b = RgbaImage::new(20, 20);
        for y in 0..20 {
            for x in 0..20 {
                inner_b.set(x, y, b_badge.get(6 + x, 6 + y));
            }
        }
        assert!(back.region_mae(&inner_b, 6, 6, 20, 20) > 25.0);
    }

    #[test]
    fn dxt5_partial_rect_preserves_untouched_blocks() {
        // 16x16 DXT5 = 4x4 blocks = 256 bytes payload
        let mut dds = vec![0u8; DDS_HEADER_SIZE + 4 * 4 * 16];
        dds[0..4].copy_from_slice(b"DDS ");
        dds[12..16].copy_from_slice(&16u32.to_le_bytes());
        dds[16..20].copy_from_slice(&16u32.to_le_bytes());
        dds[84..88].copy_from_slice(b"DXT5");
        // Fill bottom-right block with distinctive sentinel pattern
        let untouched_off = DDS_HEADER_SIZE + (3 * 4 + 3) * 16;
        dds[untouched_off..untouched_off + 16].fill(0x5a);
        let orig_untouched = dds[untouched_off..untouched_off + 16].to_vec();

        let bank = IconBank::load().expect("load icons");
        let rects = [(0, 0, 8, 8, IconKind::Cross)];
        assert!(patch_dxt5_rects(&mut dds, 16, 16, &rects, &bank).expect("patch pass 1"));
        assert_eq!(&dds[untouched_off..untouched_off + 16], &orig_untouched[..]);
        assert!(!patch_dxt5_rects(&mut dds, 16, 16, &rects, &bank).expect("patch pass 2"));
    }

    #[test]
    #[ignore = "set SONIC4_TEST_CPK to a disposable copy of the Android data.cpk"]
    fn transforms_real_game_cpk_and_is_idempotent() {
        let path = std::env::var_os("SONIC4_TEST_CPK")
            .map(std::path::PathBuf::from)
            .expect("SONIC4_TEST_CPK must point to a disposable CPK copy");
        let t0 = std::time::Instant::now();
        assert!(matches!(
            apply_to_cpk_uncached(&path).expect("transform real CPK"),
            ApplyResult::Updated
        ));
        println!("Pass 1 (Updated) finished in {:.2}s", t0.elapsed().as_secs_f32());
        let t1 = std::time::Instant::now();
        assert!(matches!(
            apply_to_cpk_uncached(&path).expect("verify transformed CPK"),
            ApplyResult::AlreadyCurrent
        ));
        println!("Pass 2 (AlreadyCurrent) finished in {:.2}s", t1.elapsed().as_secs_f32());
    }
}
