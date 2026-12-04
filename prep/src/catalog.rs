//! Supported releases. Only the EU retail PSN release is supported in this Alpha.

#[derive(Debug, Clone)]
pub struct TitleSpec {
    pub title_id: &'static str,
    pub content_id: &'static str,
    pub display_title: &'static str,
    pub region_code: &'static str,
    pub expected_rap_filename: &'static str,
    /// SHA-256 of the EBOOT ELF that the shipped native runtime was recompiled from.
    pub expected_elf_sha256: &'static str,
    pub expected_audio_notify_key: &'static str,
    pub required_files: &'static [&'static str],
}

pub const SONIC4_EU: TitleSpec = TitleSpec {
    title_id: "NPEB00153",
    content_id: "EP0177-NPEB00153_00-SONICDL000000000",
    display_title: "Sonic the Hedgehog 4: Episode I",
    region_code: "EU",
    expected_rap_filename: "EP0177-NPEB00153_00-SONICDL000000000.rap",
    expected_elf_sha256: "d212badebbeb2eb0ea0f08604fb44a7c7fb1953d69f7a4b58879cec54e7221ce",
    expected_audio_notify_key: "0x8000CAFE02460300",
    required_files: &["PARAM.SFO", "USRDIR/EBOOT.BIN", "USRDIR/data.cpk"],
};

pub const SUPPORTED: &[TitleSpec] = &[SONIC4_EU];

pub fn find_by_content_id(content_id: &str) -> Option<&'static TitleSpec> {
    let c = content_id.trim();
    SUPPORTED.iter().find(|s| s.content_id.eq_ignore_ascii_case(c))
}

pub fn find_by_title_id(title_id: &str) -> Option<&'static TitleSpec> {
    let t = title_id.trim();
    SUPPORTED.iter().find(|s| s.title_id.eq_ignore_ascii_case(t))
}

/// `EP0177-NPEB00153_00-SONICDL000000000` -> `NPEB00153`.
pub fn title_id_from_content_id(cid: &str) -> String {
    cid.split('-')
        .nth(1)
        .and_then(|s| s.split('_').next())
        .map(|s| s.to_ascii_uppercase())
        .unwrap_or_default()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn title_id_parsing() {
        assert_eq!(title_id_from_content_id(SONIC4_EU.content_id), "NPEB00153");
        assert_eq!(title_id_from_content_id("garbage"), "");
        assert!(find_by_content_id("ep0177-npeb00153_00-sonicdl000000000").is_some());
        assert!(find_by_title_id("NPUB30127").is_none());
    }
}
