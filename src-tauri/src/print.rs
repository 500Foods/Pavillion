//! Print webview. The page asks with pav-print. The shell opens a hidden
//! window that is not in capabilities, loads a pav-html document, prints it
//! to a PDF, and opens that PDF in the system viewer. Fedora is the v1 window.

use serde_json::Value;
use std::ffi::{CStr, CString, c_char};
use std::sync::atomic::{AtomicBool, Ordering};
use tauri::{Listener, Manager, WebviewUrl, WebviewWindowBuilder};

static PRINT_OPEN: AtomicBool = AtomicBool::new(false);
static PRINT_RAN: AtomicBool = AtomicBool::new(false);

unsafe extern "C" {
    fn pav_print_pdf_path(out: *mut c_char, len: usize) -> i32;
    fn pav_open_path(path: *const c_char) -> i32;
    fn pav_file_private(path: *const c_char) -> i32;
}

fn allowed_nav(url: &tauri::Url) -> bool {
    matches!(url.scheme(), "pav-html" | "pav-cid" | "pav-link")
}

fn print_url_ok(url: &str) -> bool {
    url.starts_with("pav-html://")
        && url.len() < 512
        && !url.bytes().any(|b| b <= b' ' || b == b'\\' || b == b'"')
}

fn payload_url(payload: &str) -> Option<String> {
    let value: Value = serde_json::from_str(payload).ok()?;
    let url = value.get("url").and_then(Value::as_str)?;
    if print_url_ok(url) {
        Some(url.to_string())
    } else {
        None
    }
}

fn finish_print(window: &tauri::WebviewWindow) {
    let _ = window.close();
    PRINT_OPEN.store(false, Ordering::SeqCst);
}

fn next_pdf_path() -> Option<CString> {
    let mut buf = vec![0u8; 4096];
    let rc = unsafe { pav_print_pdf_path(buf.as_mut_ptr() as *mut c_char, buf.len()) };
    if rc != 0 {
        return None;
    }
    CStr::from_bytes_until_nul(&buf)
        .ok()
        .and_then(|text| CString::new(text.to_bytes()).ok())
}

#[cfg(target_os = "linux")]
fn mark_print_cors(view: &webkit2gtk::WebView) -> bool {
    use webkit2gtk::{SecurityManagerExt, WebContextExt, WebViewExt};
    let Some(context) = view.web_context() else {
        return false;
    };
    let Some(manager) = context.security_manager() else {
        return false;
    };
    manager.register_uri_scheme_as_cors_enabled("pav-html");
    true
}

#[cfg(target_os = "linux")]
thread_local! {
    static PRINT_OP: std::cell::RefCell<Option<webkit2gtk::PrintOperation>> =
        std::cell::RefCell::new(None);
}

#[cfg(target_os = "linux")]
fn run_print(window: &tauri::WebviewWindow) {
    use webkit2gtk::PrintOperationExt;
    if !PRINT_OPEN.load(Ordering::SeqCst) || PRINT_RAN.swap(true, Ordering::SeqCst) {
        return;
    }
    let Some(path) = next_pdf_path() else {
        crate::core_log(1, "cannot print: the PDF path was not made");
        finish_print(window);
        return;
    };
    let closer = window.clone();
    let printed = window.with_webview(move |webview| {
        let view = webview.inner();
        if !mark_print_cors(&view) {
            crate::core_log(1, "print pav-html fetch stays blocked: the print view has no security manager");
        }
        let settings = gtk::PrintSettings::new();
        settings.set_printer("Print to File");
        settings.set(
            gtk::PRINT_SETTINGS_OUTPUT_FILE_FORMAT.as_str(),
            Some("pdf"),
        );
        let uri = format!("file://{}", path.to_string_lossy());
        settings.set(gtk::PRINT_SETTINGS_OUTPUT_URI.as_str(), Some(&uri));
        let op = webkit2gtk::PrintOperation::new(&view);
        op.set_print_settings(&settings);
        let done = closer.clone();
        let failed = closer.clone();
        let pdf = path.clone();
        op.connect_finished(move |_| {
            let raw = pdf.as_ptr();
            if unsafe { pav_file_private(raw) } != 0 {
                crate::core_log(1, "print PDF mode was not set");
            }
            if unsafe { pav_open_path(raw) } != 0 {
                crate::core_log(1, "cannot open the print PDF");
            }
            PRINT_OP.with(|slot| slot.borrow_mut().take());
            finish_print(&done);
        });
        op.connect_failed(move |_, err| {
            crate::core_log(1, &format!("print PDF failed: {err}"));
            PRINT_OP.with(|slot| slot.borrow_mut().take());
            finish_print(&failed);
        });
        PRINT_OP.with(|slot| *slot.borrow_mut() = Some(op.clone()));
        op.print();
    });
    if printed.is_err() {
        crate::core_log(1, "cannot print: the print view was not found");
        finish_print(window);
    }
}

#[cfg(not(target_os = "linux"))]
fn run_print(window: &tauri::WebviewWindow) {
    if !PRINT_OPEN.load(Ordering::SeqCst) {
        return;
    }
    crate::core_log(1, "print is the Fedora window");
    finish_print(window);
}

pub fn open(app: &tauri::AppHandle, payload: &str) {
    let Some(url) = payload_url(payload) else {
        crate::core_log(1, "print url refused");
        return;
    };
    if PRINT_OPEN.swap(true, Ordering::SeqCst) {
        crate::core_log(1, "print already open");
        return;
    }
    PRINT_RAN.store(false, Ordering::SeqCst);
    if let Some(old) = app.get_webview_window("print") {
        let _ = old.close();
    }
    let parsed: tauri::Url = match url.parse() {
        Ok(parsed) => parsed,
        Err(_) => {
            crate::core_log(1, "print url refused");
            PRINT_OPEN.store(false, Ordering::SeqCst);
            PRINT_RAN.store(false, Ordering::SeqCst);
            return;
        }
    };
    let built = WebviewWindowBuilder::new(app, "print", WebviewUrl::External(parsed))
        .title("Print")
        .inner_size(900.0, 1100.0)
        .visible(false)
        .focused(false)
        .skip_taskbar(true)
        .on_navigation(allowed_nav)
        .on_page_load(|window, payload| {
            if payload.event() != tauri::webview::PageLoadEvent::Finished {
                return;
            }
            let Ok(url) = window.url() else {
                return;
            };
            let pav_html = url.scheme() == "pav-html" || url.host_str() == Some("pav-html.localhost");
            if !pav_html {
                return;
            }
            run_print(&window);
        })
        .build();
    if built.is_err() {
        crate::core_log(1, "cannot open the print window");
        PRINT_OPEN.store(false, Ordering::SeqCst);
        PRINT_RAN.store(false, Ordering::SeqCst);
    }
}

pub fn listen(app: &tauri::AppHandle) {
    let handle = app.clone();
    app.listen("pav-print", move |event| {
        open(&handle, event.payload());
    });
}
