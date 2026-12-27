//! Built-app composer assets. The sandboxed frame has an opaque origin, so
//! every module script, stylesheet, and font is a CORS request. The window
//! asset protocol answers with the window origin, which that frame cannot
//! use. This scheme serves the same frontend files with
//! Access-Control-Allow-Origin: *.

use tauri::http::{header, Request, Response, StatusCode};

const COMPOSE_CSP: &str = "default-src 'none'; script-src pav-compose:; style-src pav-compose: 'unsafe-inline'; font-src pav-compose: data:; img-src pav-compose: data: pav-asset: pav-system: pav-blob:; media-src pav-blob: data:; frame-src 'self'; connect-src 'none'";

fn asset_path(request: &Request<Vec<u8>>) -> Option<String> {
    let path = request.uri().path().trim_start_matches('/');
    if path.is_empty() || path.contains("..") || path.contains('\\') {
        return None;
    }
    if path == "compose.html" || path.starts_with("assets/") {
        Some(path.to_string())
    } else {
        None
    }
}

fn empty(status: StatusCode) -> Response<Vec<u8>> {
    Response::builder()
        .status(status)
        .header(header::ACCESS_CONTROL_ALLOW_ORIGIN, "*")
        .body(Vec::new())
        .unwrap_or_else(|_| Response::new(Vec::new()))
}

pub fn reply(app: &tauri::AppHandle, request: &Request<Vec<u8>>) -> Response<Vec<u8>> {
    if request.method() != tauri::http::Method::GET && request.method() != tauri::http::Method::HEAD {
        return empty(StatusCode::METHOD_NOT_ALLOWED);
    }
    let Some(path) = asset_path(request) else {
        return empty(StatusCode::NOT_FOUND);
    };
    let Some(asset) = app.asset_resolver().get(path.clone()) else {
        return empty(StatusCode::NOT_FOUND);
    };
    let mut builder = Response::builder()
        .status(StatusCode::OK)
        .header(header::CONTENT_TYPE, asset.mime_type)
        .header(header::ACCESS_CONTROL_ALLOW_ORIGIN, "*")
        .header(header::CACHE_CONTROL, "no-store");
    if path == "compose.html" {
        builder = builder.header(header::CONTENT_SECURITY_POLICY, COMPOSE_CSP);
    }
    let body = if request.method() == tauri::http::Method::HEAD {
        Vec::new()
    } else {
        asset.bytes
    };
    builder.body(body).unwrap_or_else(|_| empty(StatusCode::INTERNAL_SERVER_ERROR))
}
