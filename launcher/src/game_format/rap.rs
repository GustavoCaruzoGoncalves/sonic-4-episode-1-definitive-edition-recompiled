use std::fs;
use std::path::{Path, PathBuf};

/// Validated metadata about a user-supplied `.RAP` license file.
/// Intentionally NEVER stores or logs raw RAP bytes in diagnostics or UI strings.
#[derive(Debug, Clone)]
pub struct RapValidation {
    pub path: PathBuf,
    pub filename: String,
    pub size_bytes: u64,
    pub is_valid_structure: bool,
    pub matches_content_id: bool,
    pub summary: String,
    pub warning: Option<String>,
}

/// Validates a `.RAP` license file locally without exposing its raw bytes.
pub fn validate_rap(path: &Path, expected_content_id: &str) -> Result<RapValidation, String> {
    if !path.is_file() {
        return Err("O arquivo .RAP selecionado não existe.".to_string());
    }

    let filename = path
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or("unknown.rap")
        .to_string();

    let ext_ok = path
        .extension()
        .and_then(|e| e.to_str())
        .map(|e| e.eq_ignore_ascii_case("rap"))
        .unwrap_or(false);

    if !ext_ok {
        return Err(format!(
            "Arquivo '{}' não possui extensão .rap.",
            filename
        ));
    }

    let bytes = fs::read(path).map_err(|e| format!("Não foi possível ler o arquivo .RAP: {e}"))?;
    let size_bytes = bytes.len() as u64;

    if size_bytes != 16 {
        return Err(format!(
            "Estrutura .RAP inválida: tamanho esperado é 16 bytes, encontrado {} byte(s).",
            size_bytes
        ));
    }

    let all_zero = bytes.iter().all(|&b| b == 0);
    let all_ff = bytes.iter().all(|&b| b == 0xFF);
    if all_zero || all_ff {
        return Err("O arquivo .RAP parece vazio ou preenchido com bytes inválidos.".to_string());
    }

    let stem = path
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("");
    let matches_exact = stem.eq_ignore_ascii_case(expected_content_id);
    let matches_tid = stem
        .to_ascii_uppercase()
        .contains("NPEB00153");

    let matches_content_id = matches_exact || matches_tid;
    let warning = if !matches_content_id {
        Some(format!(
            "O nome do arquivo '{}' não corresponde ao Content ID esperado '{}'. Verifique se esta é a licença correta para Sonic 4 EU (NPEB00153).",
            filename, expected_content_id
        ))
    } else {
        None
    };

    let summary = if matches_exact {
        format!("Licença válida (16 bytes) — corresponde exatamente a {}", expected_content_id)
    } else if matches_tid {
        format!("Licença válida (16 bytes) — corresponde ao Title ID NPEB00153")
    } else {
        "Estrutura válida (16 bytes), mas o nome não corresponde ao Content ID esperado.".to_string()
    };

    Ok(RapValidation {
        path: path.to_path_buf(),
        filename,
        size_bytes,
        is_valid_structure: true,
        matches_content_id,
        summary,
        warning,
    })
}
