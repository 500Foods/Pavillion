//! Hidden browser fetch for a challenged remote picture. The view is not
//! shown, has no IPC, and may load one https image URL so a challenge
//! script can run. A pass cookie on that view is reused for later pictures.
//! Bytes are kept only when the loaded resource is that same URL.

use std::ffi::{CString, c_char, c_int};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::mpsc::{self, Sender};
use std::sync::Mutex;
use std::time::{Duration, Instant};
use tauri::{Manager, WebviewUrl, WebviewWindowBuilder};

static APP: Mutex<Option<tauri::AppHandle>> = Mutex::new(None);
static JOB: Mutex<Option<FetchJob>> = Mutex::new(None);
static JOB_SEQ: AtomicU64 = AtomicU64::new(1);

struct FetchJob {
    id: u64,
    url: String,
    tx: Sender<Option<(Vec<u8>, String)>>,
    deadline: Instant,
}

unsafe extern "C" {
    fn pav_browser_fetch_set(
        cb: Option<
            unsafe extern "C" fn(
                *const c_char,
                c_int,
                *mut *mut u8,
                *mut usize,
                *mut c_char,
                usize,
            ) -> c_int,
        >,
    );
}

fn url_ok(url: &str) -> bool {
    if !url.starts_with("https://") || url.len() > 2048 {
        return false;
    }
    let rest = &url[8..];
    let host = rest.split('/').next().unwrap_or("");
    !host.is_empty() && !host.contains('@') && !url.bytes().any(|b| b <= b' ' || b == b'\\')
}

fn picture_url_key(url: &str) -> Option<(String, String, String, Option<String>)> {
    let parsed: tauri::Url = url.parse().ok()?;
    Some((
        parsed.scheme().to_string(),
        parsed.host_str()?.to_ascii_lowercase(),
        parsed.path().to_string(),
        parsed.query().map(str::to_string),
    ))
}

fn same_picture_url(got: &str, want: &str) -> bool {
    match (picture_url_key(got), picture_url_key(want)) {
        (Some(a), Some(b)) => a == b,
        _ => false,
    }
}

fn image_mime(bytes: &[u8]) -> Option<&'static str> {
    if bytes.len() >= 8 && bytes.starts_with(&[0x89, b'P', b'N', b'G', 0x0d, 0x0a, 0x1a, 0x0a]) {
        return Some("image/png");
    }
    if bytes.len() >= 3 && bytes[0] == 0xff && bytes[1] == 0xd8 && bytes[2] == 0xff {
        return Some("image/jpeg");
    }
    if bytes.len() >= 6 && (bytes.starts_with(b"GIF87a") || bytes.starts_with(b"GIF89a")) {
        return Some("image/gif");
    }
    if bytes.len() >= 12 && bytes.starts_with(b"RIFF") && &bytes[8..12] == b"WEBP" {
        return Some("image/webp");
    }
    None
}

fn finish_job(id: u64, result: Option<(Vec<u8>, String)>) {
    let mut guard = JOB.lock().unwrap_or_else(|err| err.into_inner());
    if guard.as_ref().map(|job| job.id) != Some(id) {
        return;
    }
    if let Some(job) = guard.take() {
        let _ = job.tx.send(result);
    }
}

fn current_job() -> Option<(u64, String)> {
    JOB.lock()
        .unwrap_or_else(|err| err.into_inner())
        .as_ref()
        .map(|job| (job.id, job.url.clone()))
}

fn copy_out(
    bytes: &[u8],
    mime: &str,
    out: *mut *mut u8,
    out_n: *mut usize,
    mime_out: *mut c_char,
    mime_n: usize,
) -> c_int {
    if out.is_null() || out_n.is_null() || bytes.is_empty() {
        return 1;
    }
    let ptr = unsafe { libc::malloc(bytes.len()) as *mut u8 };
    if ptr.is_null() {
        return -1;
    }
    unsafe {
        std::ptr::copy_nonoverlapping(bytes.as_ptr(), ptr, bytes.len());
        *out = ptr;
        *out_n = bytes.len();
    }
    if !mime_out.is_null() && mime_n > 0 {
        let text = CString::new(mime).unwrap_or_default();
        let raw = text.as_bytes_with_nul();
        let n = raw.len().min(mime_n);
        unsafe {
            std::ptr::copy_nonoverlapping(raw.as_ptr() as *const c_char, mime_out, n);
            *mime_out.add(mime_n - 1) = 0;
        }
    }
    0
}

#[cfg(target_os = "linux")]
fn read_image(window: &tauri::WebviewWindow, id: u64, want: &str) {
    use webkit2gtk::{WebResourceExt, WebViewExt};
    let want = want.to_string();
    let ran = window.with_webview(move |webview| {
        let view = webview.inner();
        let Some(resource) = view.main_resource() else {
            return;
        };
        let Some(uri) = resource.uri() else {
            return;
        };
        if !same_picture_url(uri.as_str(), &want) {
            return;
        }
        resource.data(None::<&webkit2gtk::gio::Cancellable>, move |result| {
            let Ok(bytes) = result else {
                return;
            };
            if let Some(mime) = image_mime(&bytes) {
                finish_job(id, Some((bytes, mime.to_string())));
            }
        });
    });
    let _ = ran;
}

#[cfg(target_os = "linux")]
fn ensure_window(app: &tauri::AppHandle) -> Option<tauri::WebviewWindow> {
    if let Some(window) = app.get_webview_window("remote-fetch") {
        return Some(window);
    }
    let blank: tauri::Url = "about:blank".parse().ok()?;
    WebviewWindowBuilder::new(app, "remote-fetch", WebviewUrl::External(blank))
        .title("Remote picture")
        .inner_size(800.0, 600.0)
        .visible(false)
        .focused(false)
        .skip_taskbar(true)
        .on_navigation(|url| url.scheme() == "https" || url.as_str() == "about:blank")
        .on_page_load(|window, payload| {
            if payload.event() != tauri::webview::PageLoadEvent::Finished {
                return;
            }
            let Some((id, want)) = current_job() else {
                return;
            };
            read_image(&window, id, &want);
        })
        .build()
        .ok()
}

#[cfg(target_os = "linux")]
fn fetch_on_main(app: tauri::AppHandle, url: String, timeout_ms: i32, tx: Sender<Option<(Vec<u8>, String)>>) {
    let wait = if timeout_ms > 0 { timeout_ms as u64 } else { 8000 };
    let id = JOB_SEQ.fetch_add(1, Ordering::Relaxed);
    *JOB.lock().unwrap_or_else(|err| err.into_inner()) = Some(FetchJob {
        id,
        url: url.clone(),
        tx,
        deadline: Instant::now() + Duration::from_millis(wait),
    });
    let Some(window) = ensure_window(&app) else {
        finish_job(id, None);
        return;
    };
    let loaded = window.clone();
    let load_url = url.clone();
    let _ = window.with_webview(move |webview| {
        use webkit2gtk::WebViewExt;
        webview.inner().load_uri(&load_url);
    });
    gtk::glib::timeout_add_local(Duration::from_millis(250), move || {
        let expired = {
            let guard = JOB.lock().unwrap_or_else(|err| err.into_inner());
            match guard.as_ref() {
                Some(job) if job.id == id => Instant::now() >= job.deadline,
                Some(_) => return gtk::glib::ControlFlow::Break,
                None => true,
            }
        };
        if expired {
            finish_job(id, None);
            return gtk::glib::ControlFlow::Break;
        }
        read_image(&loaded, id, &url);
        gtk::glib::ControlFlow::Continue
    });
}

unsafe extern "C" fn host_fetch(
    url: *const c_char,
    timeout_ms: c_int,
    out: *mut *mut u8,
    out_n: *mut usize,
    mime: *mut c_char,
    mime_n: usize,
) -> c_int {
    if url.is_null() || out.is_null() || out_n.is_null() {
        return -1;
    }
    unsafe {
        *out = std::ptr::null_mut();
        *out_n = 0;
        if !mime.is_null() && mime_n > 0 {
            *mime = 0;
        }
    }
    let Ok(text) = (unsafe { std::ffi::CStr::from_ptr(url) }).to_str() else {
        return 1;
    };
    if !url_ok(text) {
        return 1;
    }
    let Some(app) = APP.lock().unwrap_or_else(|err| err.into_inner()).clone() else {
        return 1;
    };
    #[cfg(not(target_os = "linux"))]
    {
        let _ = (app, timeout_ms);
        return 1;
    }
    #[cfg(target_os = "linux")]
    {
        let (tx, rx) = mpsc::channel();
        let wait = if timeout_ms > 0 { timeout_ms as u64 } else { 8000 };
        let url = text.to_string();
        if app
            .run_on_main_thread({
                let app = app.clone();
                move || fetch_on_main(app, url, timeout_ms, tx)
            })
            .is_err()
        {
            return 1;
        }
        match rx.recv_timeout(Duration::from_millis(wait + 500)) {
            Ok(Some((bytes, kind))) => copy_out(&bytes, &kind, out, out_n, mime, mime_n),
            _ => 1,
        }
    }
}

pub fn install(app: &tauri::AppHandle) {
    *APP.lock().unwrap_or_else(|err| err.into_inner()) = Some(app.clone());
    unsafe { pav_browser_fetch_set(Some(host_fetch)) };
}

#[cfg(test)]
mod tests {
    use super::same_picture_url;

    #[test]
    fn same_picture_url_ignores_fragment_and_host_case() {
        assert!(same_picture_url(
            "https://www.memoryexpress.com/Products/MX00128288.red.png#pic",
            "https://WWW.MEMORYEXPRESS.COM/Products/MX00128288.red.png"
        ));
        assert!(!same_picture_url(
            "https://www.memoryexpress.com/Products/MX00128288.red.png",
            "https://www.memoryexpress.com/Products/MX00132887.red.png"
        ));
    }
}
