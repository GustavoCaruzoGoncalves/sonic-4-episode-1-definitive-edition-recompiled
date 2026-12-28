//! HTTPS via platform-native backends.
//! Windows: WinHTTP (existing).
//! Linux: ureq (no TLS config needed).
//! Public GitHub metadata needs no token.

use std::fs::File;
use std::io::Write;
use std::path::Path;
use std::sync::atomic::{AtomicBool, Ordering};

pub const USER_AGENT: &str = concat!("Sonic4RecompLauncher/", env!("CARGO_PKG_VERSION"));

#[derive(Debug)]
pub enum NetError {
    Offline,
    Timeout,
    RateLimited,
    Unavailable { status: Option<u16>, detail: String },
    Cancelled,
    UnsafeUrl,
}

impl std::fmt::Display for NetError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::Offline => write!(f, "{}", crate::i18n::t("net.offline")),
            Self::Timeout => write!(f, "{}", crate::i18n::t("net.timeout")),
            Self::RateLimited => write!(f, "{}", crate::i18n::t("net.rate_limited")),
            Self::Unavailable { status, detail } => write!(
                f,
                "{}",
                crate::i18n::tf(
                    "net.unavailable",
                    &[
                        ("status", &format!("{status:?}")),
                        ("detail", detail),
                    ],
                )
            ),
            Self::Cancelled => write!(f, "{}", crate::i18n::t("net.cancelled")),
            Self::UnsafeUrl => write!(f, "{}", crate::i18n::t("net.unsafe_url")),
        }
    }
}

#[derive(Debug)]
pub struct HttpResponse {
    pub status: u16,
    pub headers: Vec<(String, String)>,
    pub body: Vec<u8>,
    pub final_url: String,
}

pub fn https_get(
    url: &str,
    headers: &[(&str, &str)],
    max_body: usize,
    receive_ms: i32,
) -> Result<HttpResponse, NetError> {
    let mut response = platform_exchange(url, headers, receive_ms, None, max_body)?;
    if response.body.len() > max_body {
        return Err(NetError::Unavailable {
            status: Some(response.status),
            detail: "resposta grande demais".into(),
        });
    }
    classify_status(response.status, &response.headers, &response.body)?;
    if response.final_url.is_empty() {
        response.final_url = url.to_string();
    }
    Ok(response)
}

pub fn download_file(
    url: &str,
    dest: &Path,
    headers: &[(&str, &str)],
    cancel: &AtomicBool,
    progress: &mut dyn FnMut(u64, Option<u64>),
) -> Result<(), NetError> {
    if cancel.load(Ordering::Relaxed) {
        let _ = std::fs::remove_file(dest);
        return Err(NetError::Cancelled);
    }
    if let Some(parent) = dest.parent() {
        std::fs::create_dir_all(parent).map_err(|e| NetError::Unavailable {
            status: None,
            detail: e.to_string(),
        })?;
    }
    let mut file = File::create(dest).map_err(|e| NetError::Unavailable {
        status: None,
        detail: e.to_string(),
    })?;
    let result = platform_exchange(
        url,
        headers,
        120_000,
        Some(Download {
            file: &mut file,
            cancel,
            progress,
        }),
        512 * 1024 * 1024,
    );
    if result.is_err() {
        drop(file);
        let _ = std::fs::remove_file(dest);
    }
    result.map(|_| ())
}

struct Download<'a> {
    file: &'a mut File,
    cancel: &'a AtomicBool,
    progress: &'a mut dyn FnMut(u64, Option<u64>),
}

pub fn classify_status(
    status: u16,
    headers: &[(String, String)],
    body: &[u8],
) -> Result<(), NetError> {
    if status == 200 || status == 304 {
        return Ok(());
    }
    if is_rate_limited(status, headers, body) {
        return Err(NetError::RateLimited);
    }
    let detail = String::from_utf8_lossy(&body[..body.len().min(180)])
        .trim()
        .to_string();
    Err(NetError::Unavailable {
        status: Some(status),
        detail,
    })
}

pub fn is_rate_limited(status: u16, headers: &[(String, String)], body: &[u8]) -> bool {
    if status != 403 && status != 429 {
        return false;
    }
    if header(headers, "x-ratelimit-remaining") == Some("0")
        || header(headers, "retry-after").is_some() && status == 429
    {
        return true;
    }
    let text = String::from_utf8_lossy(body).to_ascii_lowercase();
    text.contains("rate limit") || text.contains("secondary rate")
}

pub fn host_allowed(host: &str) -> bool {
    let host = host.to_ascii_lowercase();
    host == "github.com"
        || host == "www.github.com"
        || host == "api.github.com"
        || host.ends_with(".githubusercontent.com")
}

fn header<'a>(headers: &'a [(String, String)], name: &str) -> Option<&'a str> {
    headers
        .iter()
        .find(|(k, _)| k.eq_ignore_ascii_case(name))
        .map(|(_, v)| v.as_str())
}

fn parse_https(url: &str) -> Result<(String, u16, String), NetError> {
    let rest = url.strip_prefix("https://").ok_or(NetError::UnsafeUrl)?;
    if rest.is_empty() || rest.contains('@') || rest.contains('\\') {
        return Err(NetError::UnsafeUrl);
    }
    let (hostport, path) = match rest.split_once('/') {
        Some((host, path)) => (host, format!("/{path}")),
        None => (rest, "/".to_string()),
    };
    if hostport.is_empty() || hostport.contains('@') {
        return Err(NetError::UnsafeUrl);
    }
    let (host, port) = if let Some((host, port)) = hostport.rsplit_once(':') {
        if host.is_empty() || host.contains(':') {
            return Err(NetError::UnsafeUrl);
        }
        let port = port.parse::<u16>().map_err(|_| NetError::UnsafeUrl)?;
        (host.to_string(), port)
    } else {
        (hostport.to_string(), 443)
    };
    if !host_allowed(&host) {
        return Err(NetError::UnsafeUrl);
    }
    Ok((host, port, path))
}

// ===== Platform dispatch =====

fn platform_exchange(
    url: &str,
    headers: &[(&str, &str)],
    receive_ms: i32,
    download: Option<Download<'_>>,
    max_body: usize,
) -> Result<HttpResponse, NetError> {
    #[cfg(target_os = "windows")]
    return winhttp_exchange(url, headers, receive_ms, download, max_body);
    #[cfg(not(target_os = "windows"))]
    return ureq_exchange(url, headers, receive_ms, download, max_body);
}

#[cfg(target_os = "windows")]
fn winhttp_exchange(
    url: &str,
    headers: &[(&str, &str)],
    receive_ms: i32,
    mut download: Option<Download<'_>>,
    max_body: usize,
) -> Result<HttpResponse, NetError> {
    use windows_sys::Win32::Foundation::GetLastError;
    use windows_sys::Win32::Networking::WinHttp::*;
    unsafe {

    let (host, port, path) = parse_https(url)?;
    let agent = wide(USER_AGENT);

    let session_raw = WinHttpOpen(
        agent.as_ptr(),
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        std::ptr::null(),
        std::ptr::null(),
        0,
    );
    let session_raw = if session_raw.is_null() {
        WinHttpOpen(
            agent.as_ptr(),
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            std::ptr::null(),
            std::ptr::null(),
            0,
        )
    } else {
        session_raw
    };
    if session_raw.is_null() {
        return Err(classify_winhttp(GetLastError()));
    }
    let session = WinHttpHandle(session_raw);
    if WinHttpSetTimeouts(session.0, 10_000, 15_000, 30_000, receive_ms) == 0 {
        return Err(classify_winhttp(GetLastError()));
    }

    let host_w = wide(&host);
    let connection_raw = WinHttpConnect(session.0, host_w.as_ptr(), port, 0);
    if connection_raw.is_null() {
        return Err(classify_winhttp(GetLastError()));
    }
    let connection = WinHttpHandle(connection_raw);

    let verb = wide("GET");
    let object = wide(&path);
    let request_raw = WinHttpOpenRequest(
        connection.0,
        verb.as_ptr(),
        object.as_ptr(),
        std::ptr::null(),
        std::ptr::null(),
        std::ptr::null_mut(),
        WINHTTP_FLAG_SECURE,
    );
    if request_raw.is_null() {
        return Err(classify_winhttp(GetLastError()));
    }
    let request = WinHttpHandle(request_raw);

    let decompress: u32 = 0x0000_0003;
    let _ = WinHttpSetOption(
        request.0,
        118,
        &decompress as *const u32 as *const _,
        std::mem::size_of::<u32>() as u32,
    );

    let block = header_block(headers);
    let block_w = wide(&block);
    let sent = if block.is_empty() {
        WinHttpSendRequest(request.0, std::ptr::null(), 0, std::ptr::null(), 0, 0, 0)
    } else {
        WinHttpSendRequest(
            request.0,
            block_w.as_ptr(),
            u32::MAX,
            std::ptr::null(),
            0,
            0,
            0,
        )
    };
    if sent == 0 || WinHttpReceiveResponse(request.0, std::ptr::null_mut()) == 0 {
        return Err(classify_winhttp(GetLastError()));
    }

    let mut status_code: u32 = 0;
    let mut status_len = std::mem::size_of::<u32>() as u32;
    if WinHttpQueryHeaders(
        request.0,
        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        std::ptr::null(),
        &mut status_code as *mut u32 as *mut _,
        &mut status_len,
        std::ptr::null_mut(),
    ) == 0
    {
        return Err(classify_winhttp(GetLastError()));
    }

    let header_pairs = read_raw_headers(request.0);
    let final_url = query_option_string(request.0, 34).unwrap_or_else(|| url.to_string());
    if !final_host_ok(&final_url) {
        return Err(NetError::UnsafeUrl);
    }
    let content_length =
        header(&header_pairs, "content-length").and_then(|v| v.parse::<u64>().ok());

    let mut body = Vec::new();
    let mut received = 0u64;
    let mut buf = vec![0u8; 64 * 1024];
    loop {
        if download
            .as_ref()
            .map(|d| d.cancel.load(Ordering::Relaxed))
            .unwrap_or(false)
        {
            return Err(NetError::Cancelled);
        }
        let mut read = 0u32;
        if WinHttpReadData(
            request.0,
            buf.as_mut_ptr() as *mut _,
            buf.len() as u32,
            &mut read,
        ) == 0
        {
            return Err(classify_winhttp(GetLastError()));
        }
        if read == 0 {
            break;
        }
        let chunk = &buf[..read as usize];
        received += chunk.len() as u64;
        if received as usize > max_body {
            return Err(NetError::Unavailable {
                status: Some(status_code as u16),
                detail: "download maior que o limite".into(),
            });
        }
        if let Some(dl) = download.as_mut() {
            dl.file
                .write_all(chunk)
                .map_err(|e| NetError::Unavailable {
                    status: Some(status_code as u16),
                    detail: e.to_string(),
                })?;
            (dl.progress)(received, content_length);
        } else {
            body.extend_from_slice(chunk);
        }
    }
    if let Some(dl) = download.as_mut() {
        dl.file.flush().ok();
        let _ = dl.file.sync_all();
    }

    Ok(HttpResponse {
        status: status_code as u16,
        headers: header_pairs,
        body,
        final_url,
    })
    }
}

#[cfg(target_os = "windows")]
struct WinHttpHandle(*mut core::ffi::c_void);
#[cfg(target_os = "windows")]
impl Drop for WinHttpHandle {
    fn drop(&mut self) {
        if !self.0.is_null() {
            unsafe {
                windows_sys::Win32::Networking::WinHttp::WinHttpCloseHandle(self.0);
            }
        }
    }
}

#[cfg(target_os = "windows")]
pub fn classify_winhttp(code: u32) -> NetError {
    match code {
        12002 => NetError::Timeout,
        12007 | 12029 | 12030 => NetError::Offline,
        other => NetError::Unavailable {
            status: None,
            detail: format!("WinHTTP {other}"),
        },
    }
}

#[cfg(target_os = "windows")]
unsafe fn read_raw_headers(request: *mut core::ffi::c_void) -> Vec<(String, String)> {
    use windows_sys::Win32::Networking::WinHttp::{
        WinHttpQueryHeaders, WINHTTP_QUERY_RAW_HEADERS_CRLF,
    };
    let mut len = 0u32;
    let _ = WinHttpQueryHeaders(
        request,
        WINHTTP_QUERY_RAW_HEADERS_CRLF,
        std::ptr::null(),
        std::ptr::null_mut(),
        &mut len,
        std::ptr::null_mut(),
    );
    if len < 2 {
        return Vec::new();
    }
    let mut buf = vec![0u16; (len as usize / 2) + 2];
    let mut len2 = (buf.len() * 2) as u32;
    if WinHttpQueryHeaders(
        request,
        WINHTTP_QUERY_RAW_HEADERS_CRLF,
        std::ptr::null(),
        buf.as_mut_ptr() as *mut _,
        &mut len2,
        std::ptr::null_mut(),
    ) == 0
    {
        return Vec::new();
    }
    let text = String::from_utf16_lossy(&buf);
    let mut pairs = Vec::new();
    for line in text.split("\r\n") {
        if let Some((name, value)) = line.split_once(':') {
            pairs.push((name.trim().to_string(), value.trim().to_string()));
        }
    }
    pairs
}

#[cfg(target_os = "windows")]
unsafe fn query_option_string(handle: *mut core::ffi::c_void, option: u32) -> Option<String> {
    use windows_sys::Win32::Networking::WinHttp::WinHttpQueryOption;
    let mut len = 0u32;
    let _ = WinHttpQueryOption(handle, option, std::ptr::null_mut(), &mut len);
    if len < 2 {
        return None;
    }
    let mut buf = vec![0u16; (len as usize / 2) + 2];
    let mut len2 = (buf.len() * 2) as u32;
    if WinHttpQueryOption(handle, option, buf.as_mut_ptr() as *mut _, &mut len2) == 0 {
        return None;
    }
    let end = buf.iter().position(|c| *c == 0).unwrap_or(buf.len());
    Some(String::from_utf16_lossy(&buf[..end]))
}

// ===== Linux implementation via ureq =====

#[cfg(not(target_os = "windows"))]
fn ureq_exchange(
    url: &str,
    headers: &[(&str, &str)],
    receive_ms: i32,
    mut download: Option<Download<'_>>,
    max_body: usize,
) -> Result<HttpResponse, NetError> {
    use std::io::Read;

    // Same rule as the WinHTTP path: refuse non-HTTPS / non-GitHub hosts
    // before any connection is attempted.
    parse_https(url)?;
    let timeout = std::time::Duration::from_millis(receive_ms.max(1) as u64);

    let agent = ureq::AgentBuilder::new()
        .timeout_connect(timeout)
        .timeout_read(timeout)
        .timeout_write(timeout)
        .build();

    let mut req = agent.get(url);

    for (name, value) in headers {
        req = req.set(*name, *value);
    }
    req = req.set("User-Agent", USER_AGENT);

    let resp = match req.call() {
        Ok(r) => Ok(r),
        // HTTP 4xx/5xx: hand the response back so classify_status() can
        // recognise GitHub rate limits exactly like the WinHTTP path.
        Err(ureq::Error::Status(_, r)) => Ok(r),
        Err(e) => Err(e),
    }
    .map_err(|e| {
        let msg = e.to_string().to_ascii_lowercase();
        if msg.contains("timed out") || msg.contains("timeout") {
            NetError::Timeout
        } else if msg.contains("connection")
            || msg.contains("dns failed")
            || msg.contains("resolve dns")
            || msg.contains("network is unreachable")
            || msg.contains("name or service not known")
        {
            NetError::Offline
        } else {
            NetError::Unavailable {
                status: None,
                detail: e.to_string(),
            }
        }
    })?;

    let status = resp.status();
    let mut resp_headers: Vec<(String, String)> = Vec::new();
    for name in resp.headers_names() {
        for value in resp.all(&name) {
            resp_headers.push((name.clone(), value.to_string()));
        }
    }

    if status >= 400 {
        let mut err_body = Vec::new();
        let _ = resp.into_reader().take(64 * 1024).read_to_end(&mut err_body);
        return Err(match classify_status(status, &resp_headers, &err_body) {
            Err(e) => e,
            Ok(()) => NetError::Unavailable {
                status: Some(status),
                detail: String::new(),
            },
        });
    }

    let content_length = resp
        .header("content-length")
        .and_then(|v| v.parse::<u64>().ok());

    let final_url = resp.get_url().to_string();
    if !final_host_ok(&final_url) {
        return Err(NetError::UnsafeUrl);
    }

    // "Not modified" has no body, but GitHub still labels it as gzip, and unpacking
    // nothing is an error.
    if status == 304 {
        return Ok(HttpResponse {
            status,
            headers: resp_headers,
            body: Vec::new(),
            final_url,
        });
    }

    let mut body = Vec::new();
    let mut received: u64 = 0;
    let cancel_ref = download.as_ref().map(|d| d.cancel);

    let mut reader = resp.into_reader();
    let mut buf = [0u8; 65536];
    loop {
        if let Some(cancel) = cancel_ref {
            if cancel.load(Ordering::Relaxed) {
                return Err(NetError::Cancelled);
            }
        }
        match reader.read(&mut buf) {
            Ok(0) => break,
            Ok(n) => {
                received += n as u64;
                if received as usize > max_body {
                    return Err(NetError::Unavailable {
                        status: Some(status),
                        detail: "download maior que o limite".into(),
                    });
                }
                if let Some(dl) = download.as_mut() {
                    dl.file
                        .write_all(&buf[..n])
                        .map_err(|e| NetError::Unavailable {
                            status: Some(status),
                            detail: e.to_string(),
                        })?;
                    (dl.progress)(received, content_length);
                } else {
                    body.extend_from_slice(&buf[..n]);
                }
            }
            Err(e) => {
                return Err(NetError::Unavailable {
                    status: Some(status),
                    detail: e.to_string(),
                });
            }
        }
    }
    if let Some(dl) = download.as_mut() {
        dl.file.flush().ok();
        let _ = dl.file.sync_all();
    }

    Ok(HttpResponse {
        status: status as u16,
        headers: resp_headers,
        body,
        final_url,
    })
}

// ===== Helpers (shared) =====

fn final_host_ok(url: &str) -> bool {
    parse_https(url).is_ok()
}

#[cfg(target_os = "windows")]
fn wide(text: &str) -> Vec<u16> {
    text.encode_utf16().chain(std::iter::once(0)).collect()
}

#[cfg(target_os = "windows")]
fn header_block(headers: &[(&str, &str)]) -> String {
    let mut block = String::new();
    for (name, value) in headers {
        block.push_str(name);
        block.push_str(": ");
        block.push_str(value);
        block.push_str("\r\n");
    }
    block
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn classifies_rate_limit_offline_and_forbidden_hosts() {
        let headers = vec![("X-RateLimit-Remaining".into(), "0".into())];
        assert!(matches!(
            classify_status(403, &headers, b"{}"),
            Err(NetError::RateLimited)
        ));
        assert!(matches!(
            classify_status(403, &[], b"API rate limit exceeded for 1.2.3.4"),
            Err(NetError::RateLimited)
        ));
        assert!(matches!(
            classify_status(429, &[], b"secondary rate limit"),
            Err(NetError::RateLimited)
        ));
        assert!(matches!(
            classify_status(503, &[], b"unavailable"),
            Err(NetError::Unavailable { .. })
        ));
        assert!(matches!(classify_status(200, &[], b"ok"), Ok(())));
        assert!(matches!(parse_https("http://github.com/a").is_err(), true));
        assert!(matches!(
            parse_https("https://evil.example/releases").is_err(),
            true
        ));
        assert!(matches!(
            parse_https("https://api.github.com/repos/x").is_ok(),
            true
        ));
        assert!(host_allowed("objects.githubusercontent.com"));
        assert!(!host_allowed("github.com.evil.test"));
    }

    #[test]
    fn cancelled_download_removes_partial_file() {
        let dir = std::env::temp_dir().join("sonic4_download_cancel");
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        let dest = dir.join("pkg.partial");
        let cancel = AtomicBool::new(true);
        let mut progress = |_: u64, _: Option<u64>| {};
        let err = download_file(
            "https://api.github.com/repos/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/releases?per_page=1",
            &dest,
            &[("Accept", "application/vnd.github+json")],
            &cancel,
            &mut progress,
        )
        .unwrap_err();
        assert!(matches!(err, NetError::Cancelled));
        assert!(!dest.exists());

        std::fs::write(dir.join("partial.bin"), b"incomplete-download").unwrap();
        let cancel = AtomicBool::new(false);
        let rejected = dir.join("rejected.partial");
        let err = download_file(
            "https://evil.example/Sonic4.zip",
            &rejected,
            &[],
            &cancel,
            &mut progress,
        )
        .unwrap_err();
        assert!(matches!(err, NetError::UnsafeUrl));
        assert!(
            !rejected.exists(),
            "partial file must not survive a rejected download"
        );
        assert_eq!(
            std::fs::read(dir.join("partial.bin")).unwrap(),
            b"incomplete-download"
        );
        let _ = std::fs::remove_dir_all(&dir);
    }
}
