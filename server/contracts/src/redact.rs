//! Removes secrets and personal data from log text.
//!
//! The launcher runs this before showing and sending a report, and the server runs it again
//! on arrival: a modified client cannot store what the filter is meant to stop.

/// Keys whose value is dropped, wherever they appear as `key=value`, `key: value` or JSON.
const SECRET_KEYS: &[&str] = &[
    "password",
    "passwd",
    "senha",
    "secret",
    "token",
    "authorization",
    "api_key",
    "apikey",
    "access_key",
    "private_key",
    "cookie",
    "session_id",
    "sessionid",
    "rifkey",
    "klicensee",
    "rap_key",
    "idps",
    "psid",
];
const MASK: &str = "[redacted]";

pub fn redact_log(text: &str) -> String {
    let mut out = String::with_capacity(text.len());
    for line in text.lines() {
        out.push_str(&redact_line(line));
        out.push('\n');
    }
    out
}

fn redact_line(line: &str) -> String {
    let clean: String = line
        .chars()
        .filter(|c| *c == '\t' || !c.is_control())
        .collect();
    let s = mask_secret_values(&clean);
    let s = mask_home(&s);
    mask_words(&s)
}

fn mask_secret_values(line: &str) -> String {
    let lower = line.to_ascii_lowercase();
    let cut = SECRET_KEYS
        .iter()
        .flat_map(|key| lower.match_indices(key).map(move |(i, _)| i + key.len()))
        .filter_map(|end| {
            // Allow a quote or a suffix like "_id" between the key and its separator.
            let rest = &lower[end..];
            let gap = rest.find(['=', ':'])?;
            let between = &rest[..gap];
            (between.len() <= 12
                && between.chars().all(|c| {
                    c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '"' | '\'' | ' ')
                }))
            .then_some(end + gap + 1)
        })
        .min();
    match cut {
        // The rest of the line goes too: the value may contain spaces.
        Some(at) => format!("{} {MASK}", &line[..at]),
        None => line.to_string(),
    }
}

/// `/home/ana/x` -> `/home/~/x`; the same for macOS and Windows profile folders.
fn mask_home(line: &str) -> String {
    let mut s = line.to_string();
    for marker in [
        "/home/",
        "/Users/",
        "\\Users\\",
        "/Users\\",
        "\\\\Users\\\\",
    ] {
        let mut from = 0;
        while let Some(i) = s[from..].find(marker) {
            let start = from + i + marker.len();
            let end = s[start..]
                .find(['/', '\\', '"', '\'', ':', ')'])
                .map_or(s.len(), |e| start + e);
            s.replace_range(start..end, "~");
            from = start + 1;
        }
    }
    s
}

fn mask_words(line: &str) -> String {
    line.split_inclusive([
        ' ', '\t', ',', ';', '"', '\'', '(', ')', '<', '>', '[', ']', '=',
    ])
    .map(|piece| {
        let word = piece.trim_end_matches([
            ' ', '\t', ',', ';', '"', '\'', '(', ')', '<', '>', '[', ']', '=',
        ]);
        if is_email(word) || is_public_ip(word) || is_long_secret(word) {
            format!("{MASK}{}", &piece[word.len()..])
        } else {
            piece.to_string()
        }
    })
    .collect()
}

fn is_email(w: &str) -> bool {
    w.split_once('@').is_some_and(|(a, b)| {
        !a.is_empty()
            && b.contains('.')
            && !b.starts_with('.')
            && b.chars()
                .all(|c| c.is_ascii_alphanumeric() || ".-".contains(c))
    })
}

fn is_public_ip(w: &str) -> bool {
    let host = w.split_once(':').map_or(w, |(h, _)| h);
    // Driver versions such as 595.71.05.00 are not addresses.
    host.parse::<std::net::Ipv4Addr>()
        .is_ok_and(|ip| !ip.is_loopback() && !ip.is_unspecified() && ip.octets()[0] != 0)
}

/// Exactly 32 hex digits is a key-sized value. SHA-256 (64) hashes stay: they identify builds.
fn is_long_secret(w: &str) -> bool {
    (w.len() == 32 && w.bytes().all(|b| b.is_ascii_hexdigit()))
        || (w.len() > 40 && w.starts_with("ey") && w.matches('.').count() == 2)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn removes_secrets_and_identity() {
        let log = "Authorization: Bearer abc def\n{\"password\": \"x y\"}\nopen /home/ana/.local/share/f\n\
                   C:\\Users\\Ana Maria\\AppData ok\nmail ana@example.com sent\nkey 00112233445566778899aabbccddeeff end\n\
                   peer 203.0.113.9:443 up";
        let r = redact_log(log);
        for leaked in ["abc", "x y", "ana", "Ana", "example.com", "0011", "203.0"] {
            assert!(!r.contains(leaked), "{leaked} leaked in {r}");
        }
        assert!(r.contains("/home/~/.local/share/f"));
        assert!(r.contains("\\Users\\~\\AppData ok"));
    }

    #[test]
    fn keeps_what_diagnosis_needs() {
        let log = "[rsx] using device 0: NVIDIA GeForce RTX 5060 api 1.4.357\n[cellSaveData] result=0 at 0x001FC290";
        assert_eq!(redact_log(log).trim_end(), log);
        let sha = format!("runtime {}", "ab".repeat(32));
        assert_eq!(redact_log(&sha).trim_end(), sha);
    }
}
