//! Prepares a problem report. Nothing is sent here: the caller shows the notice, and only an
//! accepted notice yields a request.

use crate::http::{Client, Error};
use sonic4_online_contracts::api::*;
use sonic4_online_contracts::{redact, DIAGNOSTICS_POLICY_VERSION};
use std::path::Path;

/// Proof that the player accepted the current notice. Only the confirmation button makes one.
pub struct Accepted(());

impl Accepted {
    pub fn by_the_player() -> Self {
        Self(())
    }
}

/// The end of a log, without secrets or personal paths, within the size the server accepts.
pub fn attach_log(name: &str, path: &Path) -> Option<LogAttachment> {
    use std::io::{Read, Seek, SeekFrom};
    let mut file = std::fs::File::open(path).ok()?;
    let length = file.metadata().ok()?.len();
    let window = MAX_LOG_BYTES as u64;
    file.seek(SeekFrom::Start(length.saturating_sub(window))).ok()?;
    let mut bytes = Vec::new();
    file.take(window).read_to_end(&mut bytes).ok()?;
    let mut text = String::from_utf8_lossy(&bytes).replace('\0', "");
    if length > window {
        // The first line was cut; half a secret would not be recognised.
        text = text.split_once('\n').map(|(_, rest)| rest.to_string())?;
    }
    let mut content = redact::redact_log(&text);
    while content.len() > MAX_LOG_BYTES {
        content = content.split_once('\n').map(|(_, rest)| rest.to_string())?;
    }
    (!content.trim().is_empty()).then(|| LogAttachment { name: name.into(), content })
}

pub struct Draft {
    pub title: String,
    pub description: String,
    pub category: ReportCategory,
    pub severity: Severity,
}

pub fn build(
    client: &Client,
    draft: Draft,
    mut technical: TechnicalInfo,
    mut logs: Vec<LogAttachment>,
    _accepted: Accepted,
) -> Result<CreateReportRequest, Error> {
    technical.details.retain(|k, v| HARDWARE_KEYS.contains(&k.as_str()) && !v.trim().is_empty());
    for value in technical.details.values_mut() {
        *value = redact::redact_log(value).trim_end().into();
        while value.len() > MAX_DETAIL_BYTES {
            value.pop();
        }
    }
    logs.truncate(MAX_LOGS);
    Ok(CreateReportRequest {
        title: draft.title.trim().into(),
        description: draft.description.trim().into(),
        category: draft.category,
        severity: draft.severity,
        install_id: client.installation()?.report_id,
        consent: ReportConsent { accepted: true, policy_version: DIAGNOSTICS_POLICY_VERSION },
        technical,
        logs,
    })
}
