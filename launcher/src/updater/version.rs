//! Semantic versions for launcher releases.
//!
//! Tags may be `v1.2.0` or `1.2.0`. Git hashes and build timestamps are rejected
//! so they cannot be ordered as if they were versions.

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum PreIdent {
    Num(u64),
    Text(String),
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SemVer {
    pub major: u64,
    pub minor: u64,
    pub patch: u64,
    pub pre: Vec<PreIdent>,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum VersionReject {
    Empty,
    Hash,
    Timestamp,
    NotSemver,
}

impl SemVer {
    pub fn parse(input: &str) -> Result<Self, VersionReject> {
        let raw = input.trim();
        if raw.is_empty() {
            return Err(VersionReject::Empty);
        }
        let stripped = raw
            .strip_prefix('v')
            .or_else(|| raw.strip_prefix('V'))
            .unwrap_or(raw);
        let stripped = strip_platform_suffix(stripped);
        if looks_like_timestamp(raw) || looks_like_timestamp(stripped) {
            return Err(VersionReject::Timestamp);
        }
        if looks_like_git_hash(stripped) {
            return Err(VersionReject::Hash);
        }
        parse_semver(stripped).ok_or(VersionReject::NotSemver)
    }

    pub fn display(&self) -> String {
        let core = format!("{}.{}.{}", self.major, self.minor, self.patch);
        if self.pre.is_empty() {
            core
        } else {
            let pre = self
                .pre
                .iter()
                .map(|p| match p {
                    PreIdent::Num(n) => n.to_string(),
                    PreIdent::Text(t) => t.clone(),
                })
                .collect::<Vec<_>>()
                .join(".");
            format!("{core}-{pre}")
        }
    }

    pub fn is_prerelease(&self) -> bool {
        !self.pre.is_empty()
    }
}

fn strip_platform_suffix(input: &str) -> &str {
    for suffix in ["-linux", "-windows", "-android"] {
        if let Some(stripped) = input.strip_suffix(suffix) {
            return stripped;
        }
    }
    input
}

impl PartialOrd for SemVer {
    fn partial_cmp(&self, other: &Self) -> Option<std::cmp::Ordering> {
        Some(self.cmp(other))
    }
}

impl Ord for SemVer {
    fn cmp(&self, other: &Self) -> std::cmp::Ordering {
        self.major
            .cmp(&other.major)
            .then(self.minor.cmp(&other.minor))
            .then(self.patch.cmp(&other.patch))
            .then_with(|| cmp_pre(&self.pre, &other.pre))
    }
}

fn cmp_pre(a: &[PreIdent], b: &[PreIdent]) -> std::cmp::Ordering {
    match (a.is_empty(), b.is_empty()) {
        (true, true) => std::cmp::Ordering::Equal,
        (true, false) => std::cmp::Ordering::Greater,
        (false, true) => std::cmp::Ordering::Less,
        (false, false) => {
            let len = a.len().min(b.len());
            for i in 0..len {
                let ord = cmp_ident(&a[i], &b[i]);
                if ord != std::cmp::Ordering::Equal {
                    return ord;
                }
            }
            a.len().cmp(&b.len())
        }
    }
}

fn cmp_ident(a: &PreIdent, b: &PreIdent) -> std::cmp::Ordering {
    match (a, b) {
        (PreIdent::Num(x), PreIdent::Num(y)) => x.cmp(y),
        (PreIdent::Text(x), PreIdent::Text(y)) => x.cmp(y),
        (PreIdent::Num(_), PreIdent::Text(_)) => std::cmp::Ordering::Less,
        (PreIdent::Text(_), PreIdent::Num(_)) => std::cmp::Ordering::Greater,
    }
}

fn looks_like_git_hash(s: &str) -> bool {
    let n = s.len();
    (7..=40).contains(&n) && s.bytes().all(|b| b.is_ascii_hexdigit()) && !s.contains('.')
}

fn looks_like_timestamp(s: &str) -> bool {
    let b = s.as_bytes();
    if b.len() >= 8 && b.iter().take(8).all(|c| c.is_ascii_digit()) && !s.contains('.') {
        return true;
    }
    // 2026-12-04 or 2026-12-04T12:17:59Z
    b.len() >= 10
        && b[4] == b'-'
        && b[7] == b'-'
        && b.iter().take(4).all(|c| c.is_ascii_digit())
        && b[5..7].iter().all(|c| c.is_ascii_digit())
        && b[8..10].iter().all(|c| c.is_ascii_digit())
}

fn parse_semver(s: &str) -> Option<SemVer> {
    let (core, build) = match s.split_once('+') {
        Some((core, build)) => {
            if build.is_empty()
                || !build
                    .chars()
                    .all(|c| c.is_ascii_alphanumeric() || c == '.' || c == '-')
            {
                return None;
            }
            (core, true)
        }
        None => (s, false),
    };
    let _ = build;
    let (numbers, pre) = match core.split_once('-') {
        Some((numbers, pre)) => (numbers, Some(pre)),
        None => (core, None),
    };
    let mut parts = numbers.split('.');
    let major = parse_numeric(parts.next()?)?;
    let minor = parse_numeric(parts.next()?)?;
    let patch = parse_numeric(parts.next()?)?;
    if parts.next().is_some() {
        return None;
    }
    let pre = if let Some(pre) = pre {
        if pre.is_empty() {
            return None;
        }
        let mut idents = Vec::new();
        for ident in pre.split('.') {
            if ident.is_empty() || !ident.chars().all(|c| c.is_ascii_alphanumeric() || c == '-') {
                return None;
            }
            if ident.bytes().all(|b| b.is_ascii_digit()) {
                idents.push(PreIdent::Num(parse_numeric(ident)?));
            } else {
                idents.push(PreIdent::Text(ident.to_string()));
            }
        }
        idents
    } else {
        Vec::new()
    };
    Some(SemVer {
        major,
        minor,
        patch,
        pre,
    })
}

/// SemVer forbids leading zeros. A lone `0` is valid.
fn parse_numeric(s: &str) -> Option<u64> {
    if s.is_empty() || !s.bytes().all(|b| b.is_ascii_digit()) {
        return None;
    }
    if s.len() > 1 && s.starts_with('0') {
        return None;
    }
    s.parse().ok()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn v_prefix_and_plain_are_equal() {
        let a = SemVer::parse("v1.2.0").unwrap();
        let b = SemVer::parse("1.2.0").unwrap();
        assert_eq!(a, b);
        assert_eq!(a.display(), "1.2.0");
    }

    #[test]
    fn numeric_comparison_is_not_lexicographic() {
        let newer = SemVer::parse("1.10.0").unwrap();
        let older = SemVer::parse("1.9.0").unwrap();
        assert!(newer > older);
        assert!("1.9.0" > "1.10.0");
        let pre_newer = SemVer::parse("1.2.0-alpha.10").unwrap();
        let pre_older = SemVer::parse("v1.2.0-alpha.9").unwrap();
        assert!(pre_newer > pre_older);
    }

    #[test]
    fn release_outranks_prerelease() {
        let stable = SemVer::parse("1.2.0").unwrap();
        let alpha = SemVer::parse("1.2.0-alpha.1").unwrap();
        let alpha2 = SemVer::parse("1.2.0-alpha.2").unwrap();
        assert!(stable > alpha2);
        assert!(alpha2 > alpha);
        assert!(alpha.is_prerelease());
        assert!(!stable.is_prerelease());
    }

    #[test]
    fn current_alpha_parses() {
        let v = SemVer::parse("v0.1.0-alpha.1").unwrap();
        assert_eq!(v.display(), "0.1.0-alpha.1");
        assert!(v.is_prerelease());
    }

    #[test]
    fn platform_release_tags_parse_to_the_same_beta_version() {
        let linux = SemVer::parse("v0.9.0-beta.1-linux").unwrap();
        let windows = SemVer::parse("v0.9.0-beta.1-windows").unwrap();
        let android = SemVer::parse("v0.9.0-beta.1-android").unwrap();
        assert_eq!(linux.display(), "0.9.0-beta.1");
        assert_eq!(linux, windows);
        assert_eq!(windows, android);
        assert!(linux.is_prerelease());
    }

    #[test]
    fn rejects_hash_and_timestamp() {
        assert_eq!(
            SemVer::parse("a1b2c3d4e5f6a1b2c3d4e5f6a1b2c3d4e5f6a1b2"),
            Err(VersionReject::Hash)
        );
        assert_eq!(SemVer::parse("deadbeef"), Err(VersionReject::Hash));
        assert_eq!(SemVer::parse("20261204"), Err(VersionReject::Timestamp));
        assert_eq!(
            SemVer::parse("2026-12-04T12:17:59Z"),
            Err(VersionReject::Timestamp)
        );
        assert_eq!(SemVer::parse("2026-12-04"), Err(VersionReject::Timestamp));
    }
}
