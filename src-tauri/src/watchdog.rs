use std::sync::atomic::{AtomicBool, Ordering};
use std::time::Duration;
use tauri::{Manager, WindowEvent};

static STARTED: AtomicBool = AtomicBool::new(false);

unsafe extern "C" {
    fn pav_watchdog_host_beat();
    fn pav_watchdog_set_ui_visible(visible: i32);
    fn pav_watchdog_set_webkit(responsive: i32);
}

fn stamp_host(window: &tauri::WebviewWindow) {
    let visible = window.is_visible().unwrap_or(true) && !window.is_minimized().unwrap_or(false);
    unsafe {
        pav_watchdog_set_ui_visible(if visible { 1 } else { 0 });
        pav_watchdog_host_beat();
    }
    #[cfg(target_os = "linux")]
    {
        let responsive = webkit_responsive(window);
        unsafe { pav_watchdog_set_webkit(responsive) };
    }
    #[cfg(not(target_os = "linux"))]
    unsafe {
        pav_watchdog_set_webkit(-1);
    }
}

#[cfg(target_os = "linux")]
fn webkit_responsive(window: &tauri::WebviewWindow) -> i32 {
    use gtk::prelude::*;

    if let Ok(vbox) = window.default_vbox() {
        if let Some(flag) = responsive_in(vbox.upcast_ref::<gtk::Widget>()) {
            return flag;
        }
    }
    -1
}

#[cfg(target_os = "linux")]
fn responsive_in(widget: &gtk::Widget) -> Option<i32> {
    use gtk::prelude::*;
    use webkit2gtk::WebViewExt;

    if let Some(view) = widget.downcast_ref::<webkit2gtk::WebView>() {
        return Some(if view.is_web_process_responsive() { 1 } else { 0 });
    }
    let container = widget.downcast_ref::<gtk::Container>()?;
    for child in container.children() {
        if let Some(flag) = responsive_in(&child) {
            return Some(flag);
        }
    }
    None
}

pub fn start(app: &tauri::AppHandle) {
    if STARTED.swap(true, Ordering::SeqCst) {
        return;
    }
    let handle = app.clone();
    if let Some(window) = app.get_webview_window("main") {
        let watch = window.clone();
        window.on_window_event(move |event| {
            if matches!(
                event,
                WindowEvent::Focused(_) | WindowEvent::Resized(_) | WindowEvent::Moved(_)
            ) {
                let visible = watch.is_visible().unwrap_or(true) && !watch.is_minimized().unwrap_or(false);
                unsafe { pav_watchdog_set_ui_visible(if visible { 1 } else { 0 }) };
            }
        });
    }
    std::thread::Builder::new()
        .name("pav-watchdog-host".into())
        .spawn(move || loop {
            let tick = handle.clone();
            let posted = handle.run_on_main_thread(move || {
                if let Some(window) = tick.get_webview_window("main") {
                    stamp_host(&window);
                }
            });
            if posted.is_err() {
                break;
            }
            std::thread::sleep(Duration::from_secs(1));
        })
        .ok();
}
