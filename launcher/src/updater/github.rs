//! GitHub Releases selection for this repository.
//!
//! Owner and name come from the git remote
//! `https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled`.
//! Asset names follow the files already published on `v0.1.0-alpha.1`.

use crate::updater::version::SemVer;
use serde::Deserialize;

pub const GITHUB_OWNER: &str = "GustavoCaruzoGoncalves";
pub const GITHUB_REPO: &str = "sonic-4-episode-1-definitive-edition-recompiled";
pub const CHECKSUM_ASSET_NAME: &str = "SHA256SUMS.txt";

pub fn releases_api_url() -> String {
    format!("https://api.github.com/repos/{GITHUB_OWNER}/{GITHUB_REPO}/releases?per_page=30")
}

pub fn windows_asset_name(version: &str) -> String {
    format!("Sonic4RecompLauncher_Windows_x64_v{version}.zip")
}

pub fn release_page_for_tag(tag: &str) -> Option<String> {
    if !tag
        .chars()
        .all(|c| c.is_ascii_alphanumeric() || matches!(c, '.' | '-' | '_' | '+'))
        || tag.contains("..")
    {
        return None;
    }
    Some(format!(
        "https://github.com/{GITHUB_OWNER}/{GITHUB_REPO}/releases/tag/{tag}"
    ))
}

pub fn is_trusted_download_url(url: &str) -> bool {
    let Some(rest) = url.strip_prefix("https://github.com/") else {
        return false;
    };
    let prefix = format!("{GITHUB_OWNER}/{GITHUB_REPO}/releases/download/");
    rest.starts_with(&prefix) && !rest.contains("..") && !rest.contains('\\') && !rest.contains('@')
}

pub fn is_trusted_release_page(url: &str) -> bool {
    let prefix = format!("https://github.com/{GITHUB_OWNER}/{GITHUB_REPO}/releases/tag/");
    url.starts_with(&prefix) && !url.contains("..") && !url.contains('\\')
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RemoteFile {
    pub name: String,
    pub url: String,
    pub size: u64,
    pub sha256: Option<[u8; 32]>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ReleaseOffer {
    pub tag: String,
    pub version: SemVer,
    pub title: String,
    pub body: String,
    pub published_at: String,
    pub html_url: String,
    pub experimental: bool,
    /// Stable install would be replaced by a prerelease.
    pub replaces_stable: bool,
    pub asset: Option<RemoteFile>,
    pub sums: Option<RemoteFile>,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum DecisionKind {
    UpToDate,
    UpdateAvailable,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct UpdateDecision {
    pub kind: DecisionKind,
    pub release: Option<ReleaseOffer>,
    pub skipped_prerelease: Option<ReleaseOffer>,
    pub status_line: &'static str,
    pub detail: String,
}

#[derive(Debug, Deserialize)]
struct GhRelease {
    tag_name: String,
    name: Option<String>,
    body: Option<String>,
    published_at: Option<String>,
    #[serde(default)]
    draft: bool,
    #[serde(default)]
    prerelease: bool,
    html_url: Option<String>,
    #[serde(default)]
    assets: Vec<GhAsset>,
}

#[derive(Debug, Deserialize)]
struct GhAsset {
    name: String,
    browser_download_url: String,
    #[serde(default)]
    size: u64,
    digest: Option<String>,
}

#[derive(Debug)]
pub struct ParseReleasesError(pub String);

pub fn evaluate_releases(
    json: &str,
    installed: &SemVer,
    allow_prerelease: bool,
) -> Result<UpdateDecision, ParseReleasesError> {
    let releases: Vec<GhRelease> = serde_json::from_str(json).map_err(|e| {
        ParseReleasesError(format!(
            "Resposta do GitHub não é uma lista de releases: {e}"
        ))
    })?;
    Ok(decide(&releases, installed, allow_prerelease))
}

fn decide(releases: &[GhRelease], installed: &SemVer, allow_prerelease: bool) -> UpdateDecision {
    let mut stable: Vec<ReleaseOffer> = Vec::new();
    let mut experimental: Vec<ReleaseOffer> = Vec::new();
    for rel in releases {
        if rel.draft {
            continue;
        }
        let Ok(version) = SemVer::parse(&rel.tag_name) else {
            continue;
        };
        let is_experimental = rel.prerelease || version.is_prerelease();
        let mut offer = offer_from(rel, version);
        offer.experimental = is_experimental;
        if is_experimental {
            experimental.push(offer);
        } else {
            stable.push(offer);
        }
    }

    let newer_pre = experimental
        .iter()
        .filter(|o| o.version > *installed)
        .max_by(|a, b| a.version.cmp(&b.version))
        .cloned();

    if allow_prerelease {
        let best = stable
            .iter()
            .chain(experimental.iter())
            .max_by(|a, b| a.version.cmp(&b.version))
            .cloned();
        return match best {
            Some(mut offer) if offer.version > *installed => {
                offer.replaces_stable = offer.experimental && !installed.is_prerelease();
                let detail = if offer.replaces_stable {
                    format!(
                        "A release {} é experimental e substituiria a instalação estável {}.",
                        offer.tag,
                        installed.display()
                    )
                } else if offer.experimental {
                    format!("Release experimental {}.", offer.tag)
                } else {
                    format!("Release estável {}.", offer.tag)
                };
                UpdateDecision {
                    kind: DecisionKind::UpdateAvailable,
                    release: Some(offer),
                    skipped_prerelease: None,
                    status_line: "Atualização disponível.",
                    detail,
                }
            }
            _ => up_to_date(installed, None, true),
        };
    }

    let best_stable = stable
        .iter()
        .max_by(|a, b| a.version.cmp(&b.version))
        .cloned();
    match best_stable {
        Some(offer) if offer.version > *installed => UpdateDecision {
            kind: DecisionKind::UpdateAvailable,
            release: Some(offer),
            skipped_prerelease: None,
            status_line: "Atualização disponível.",
            detail: "Há uma release estável mais nova.".to_string(),
        },
        _ => up_to_date(installed, newer_pre, false),
    }
}

fn up_to_date(
    installed: &SemVer,
    skipped: Option<ReleaseOffer>,
    prerelease_channel: bool,
) -> UpdateDecision {
    let mut detail = if prerelease_channel {
        "Canal experimental ligado. Nenhuma release mais nova.".to_string()
    } else if installed.is_prerelease() {
        format!(
            "Canal estável. Esta instalação é experimental ({}). Prereleases mais novas ficam ocultas até você ligar o canal experimental.",
            installed.display()
        )
    } else {
        "Canal estável. Versões experimentais estão desligadas.".to_string()
    };
    if let Some(ref pre) = skipped {
        detail = format!(
            "Há uma versão experimental mais nova ({}), mas ela não substitui esta instalação enquanto o canal experimental estiver desligado.",
            pre.tag
        );
    }
    UpdateDecision {
        kind: DecisionKind::UpToDate,
        release: None,
        skipped_prerelease: skipped,
        status_line: "Você está atualizado.",
        detail,
    }
}

fn offer_from(rel: &GhRelease, version: SemVer) -> ReleaseOffer {
    let version_text = version.display();
    let expected = windows_asset_name(&version_text);
    let asset = rel
        .assets
        .iter()
        .find(|a| a.name.eq_ignore_ascii_case(&expected))
        .and_then(|a| {
            if !is_trusted_download_url(&a.browser_download_url) {
                return None;
            }
            Some(RemoteFile {
                name: a.name.clone(),
                url: a.browser_download_url.clone(),
                size: a.size,
                sha256: a.digest.as_deref().and_then(parse_sha256_digest),
            })
        });
    let sums = rel
        .assets
        .iter()
        .find(|a| a.name.eq_ignore_ascii_case(CHECKSUM_ASSET_NAME))
        .and_then(|a| {
            if !is_trusted_download_url(&a.browser_download_url) {
                return None;
            }
            Some(RemoteFile {
                name: a.name.clone(),
                url: a.browser_download_url.clone(),
                size: a.size,
                sha256: a.digest.as_deref().and_then(parse_sha256_digest),
            })
        });
    let html_url = rel
        .html_url
        .clone()
        .filter(|u| is_trusted_release_page(u))
        .or_else(|| release_page_for_tag(&rel.tag_name))
        .unwrap_or_default();
    ReleaseOffer {
        tag: rel.tag_name.clone(),
        version,
        title: rel
            .name
            .clone()
            .filter(|s| !s.trim().is_empty())
            .unwrap_or_else(|| rel.tag_name.clone()),
        body: rel.body.clone().unwrap_or_default(),
        published_at: rel.published_at.clone().unwrap_or_default(),
        html_url,
        experimental: false,
        replaces_stable: false,
        asset,
        sums,
    }
}

pub fn parse_sha256_digest(digest: &str) -> Option<[u8; 32]> {
    let trimmed = digest.trim();
    let hexpart = trimmed
        .strip_prefix("sha256:")
        .or_else(|| trimmed.strip_prefix("SHA256:"))?;
    decode_sha256_hex(hexpart.trim())
}

pub fn decode_sha256_hex(hex_text: &str) -> Option<[u8; 32]> {
    let bytes = hex::decode(hex_text).ok()?;
    if bytes.len() != 32 {
        return None;
    }
    let mut out = [0u8; 32];
    out.copy_from_slice(&bytes);
    Some(out)
}

pub fn format_published(raw: &str) -> String {
    if raw.is_empty() {
        return "data não informada".to_string();
    }
    chrono::DateTime::parse_from_rfc3339(raw)
        .map(|dt| {
            dt.with_timezone(&chrono::Local)
                .format("%d/%m/%Y %H:%M")
                .to_string()
        })
        .unwrap_or_else(|_| raw.to_string())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn release_json(tag: &str, prerelease: bool, draft: bool, asset: bool) -> String {
        let version = tag.trim_start_matches('v');
        let asset_json = if asset {
            format!(
                r#"{{"name":"{}","browser_download_url":"https://github.com/{}/{}/releases/download/{}/{}","size":120,"digest":"sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}}"#,
                windows_asset_name(version),
                GITHUB_OWNER,
                GITHUB_REPO,
                tag,
                windows_asset_name(version)
            )
        } else {
            String::new()
        };
        let sums = format!(
            r#"{{"name":"SHA256SUMS.txt","browser_download_url":"https://github.com/{}/{}/releases/download/{}/SHA256SUMS.txt","size":64,"digest":null}}"#,
            GITHUB_OWNER, GITHUB_REPO, tag
        );
        let assets = if asset {
            format!("{asset_json},{sums}")
        } else {
            sums
        };
        format!(
            r#"{{"tag_name":"{tag}","name":"Release {tag}","body":"notas","published_at":"2026-12-04T12:17:59Z","draft":{draft},"prerelease":{prerelease},"html_url":"https://github.com/{}/{}/releases/tag/{tag}","assets":[{assets}]}}"#,
            GITHUB_OWNER, GITHUB_REPO
        )
    }

    #[test]
    fn asset_name_matches_published_alpha() {
        assert_eq!(
            windows_asset_name("0.1.0-alpha.1"),
            "Sonic4RecompLauncher_Windows_x64_v0.1.0-alpha.1.zip"
        );
        assert!(is_trusted_download_url(
            "https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/releases/download/v0.1.0-alpha.1/Sonic4RecompLauncher_Windows_x64_v0.1.0-alpha.1.zip"
        ));
        assert!(!is_trusted_download_url(
            "https://example.com/Sonic4RecompLauncher_Windows_x64_v0.1.0-alpha.1.zip"
        ));
        assert!(!is_trusted_download_url(
            "https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/releases/download/v0.1.0-alpha.1/../../evil.zip"
        ));
    }

    #[test]
    fn same_version_is_up_to_date() {
        let installed = SemVer::parse("0.1.0-alpha.1").unwrap();
        let json = format!("[{}]", release_json("v0.1.0-alpha.1", true, false, true));
        let d = evaluate_releases(&json, &installed, false).unwrap();
        assert_eq!(d.kind, DecisionKind::UpToDate);
        assert!(d.release.is_none());
    }

    #[test]
    fn newer_stable_is_offered() {
        let installed = SemVer::parse("0.1.0-alpha.1").unwrap();
        let json = format!(
            "[{},{}]",
            release_json("v0.1.0-alpha.1", true, false, true),
            release_json("v0.2.0", false, false, true)
        );
        let d = evaluate_releases(&json, &installed, false).unwrap();
        assert_eq!(d.kind, DecisionKind::UpdateAvailable);
        let rel = d.release.unwrap();
        assert_eq!(rel.tag, "v0.2.0");
        assert!(!rel.experimental);
        assert_eq!(
            rel.asset.unwrap().name,
            "Sonic4RecompLauncher_Windows_x64_v0.2.0.zip"
        );
    }

    #[test]
    fn prerelease_hidden_unless_enabled() {
        let installed = SemVer::parse("0.1.0").unwrap();
        let json = format!("[{}]", release_json("v0.2.0-alpha.1", true, false, true));
        let hidden = evaluate_releases(&json, &installed, false).unwrap();
        assert_eq!(hidden.kind, DecisionKind::UpToDate);
        assert_eq!(hidden.skipped_prerelease.unwrap().tag, "v0.2.0-alpha.1");
        assert!(hidden.status_line.contains("atualizado"));

        let shown = evaluate_releases(&json, &installed, true).unwrap();
        assert_eq!(shown.kind, DecisionKind::UpdateAvailable);
        let rel = shown.release.unwrap();
        assert!(rel.experimental);
        assert!(rel.replaces_stable);
    }

    #[test]
    fn drafts_hashes_and_equal_prerelease_are_ignored() {
        let installed = SemVer::parse("1.0.0").unwrap();
        let json = format!(
            r#"[{},{{"tag_name":"deadbeefcafebabe","name":"hash","body":"","draft":false,"prerelease":false,"assets":[]}},{{"tag_name":"20261204","name":"time","body":"","draft":false,"prerelease":false,"assets":[]}}]"#,
            release_json("v1.1.0", false, true, true)
        );
        let d = evaluate_releases(&json, &installed, true).unwrap();
        assert_eq!(d.kind, DecisionKind::UpToDate);
    }

    #[test]
    fn live_public_release_api() {
        let response = match crate::updater::http::https_get(
            &releases_api_url(),
            &[
                ("Accept", "application/vnd.github+json"),
                ("X-GitHub-Api-Version", "2022-11-28"),
                ("User-Agent", crate::updater::http::USER_AGENT),
            ],
            2_000_000,
            20_000,
        ) {
            Ok(response) => response,
            Err(crate::updater::http::NetError::RateLimited) => return,
            Err(err) => panic!("consulta ao GitHub falhou: {err}"),
        };
        assert_eq!(
            response.status, 200,
            "a API pública deve responder sem token"
        );
        let body = String::from_utf8(response.body).expect("utf-8");
        assert!(
            body.contains(GITHUB_REPO),
            "a resposta não é deste repositório"
        );
        assert!(body.contains("v0.1.0-alpha.1"));
        let installed = SemVer::parse("0.1.0-alpha.1").unwrap();
        let stable = evaluate_releases(&body, &installed, false).unwrap();
        assert_eq!(stable.kind, DecisionKind::UpToDate);
        if let Some(skipped) = &stable.skipped_prerelease {
            assert!(skipped.experimental);
            assert!(skipped.version > installed);
        }
        let with_pre = evaluate_releases(&body, &installed, true).unwrap();
        if let Some(rel) = &with_pre.release {
            assert!(rel.version > installed);
            if let Some(asset) = &rel.asset {
                assert!(is_trusted_download_url(&asset.url));
                assert!(asset.name.starts_with("Sonic4RecompLauncher_Windows_x64_v"));
            }
        }
    }

    #[test]
    fn semver_prerelease_flag_is_not_treated_as_stable() {
        let installed = SemVer::parse("0.1.0").unwrap();
        // GitHub prerelease flag false, but the tag itself is a prerelease.
        let json = format!("[{}]", release_json("v0.2.0-rc.1", false, false, true));
        let d = evaluate_releases(&json, &installed, false).unwrap();
        assert_eq!(d.kind, DecisionKind::UpToDate);
        assert!(d.skipped_prerelease.is_some());
    }
}
