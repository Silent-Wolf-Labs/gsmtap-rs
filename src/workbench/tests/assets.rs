use super::super::{config::Mode, network::build_router};
use super::{config, socket, store};
use axum::{
    body::Body,
    http::{Request, StatusCode},
};
use http_body_util::BodyExt;
use std::path::{Path, PathBuf};
use std::sync::Arc;
use tower::ServiceExt;

async fn router() -> axum::Router {
    let config = config(Mode::Listen, "127.0.0.1:4729".parse().unwrap(), None);
    build_router(config, store(), Arc::new(socket().await))
}

async fn get(router: &axum::Router, path: &str) -> axum::response::Response {
    let request = Request::get(path).body(Body::empty()).unwrap();
    router.clone().oneshot(request).await.unwrap()
}

fn files_below(directory: &Path) -> Vec<PathBuf> {
    let mut files = Vec::new();
    for entry in std::fs::read_dir(directory).unwrap() {
        let path = entry.unwrap().path();
        if path.is_dir() {
            files.extend(files_below(&path));
        } else {
            files.push(path);
        }
    }
    files
}

#[tokio::test]
async fn every_frontend_file_is_served() {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("static");
    let router = router().await;
    for file in files_below(&root) {
        let route = match file.strip_prefix(&root).unwrap().to_str().unwrap() {
            // Only tells Node that the components are ES modules.
            "components/package.json" => continue,
            "index.html" => "/".to_string(),
            path => format!("/{path}"),
        };
        let content_type = match file.extension().unwrap().to_str().unwrap() {
            "html" => "text/html; charset=utf-8",
            "js" => "application/javascript",
            "css" => "text/css",
            "png" => "image/png",
            other => panic!("no content type for .{other}: {route}"),
        };
        let response = get(&router, &route).await;
        assert_eq!(response.status(), StatusCode::OK, "{route}");
        assert_eq!(response.headers()["content-type"], content_type, "{route}");
        let body = response.into_body().collect().await.unwrap().to_bytes();
        assert!(body == std::fs::read(&file).unwrap(), "{route}");
    }
}

#[tokio::test]
async fn unknown_and_removed_paths_are_not_served() {
    let router = router().await;
    for path in [
        "/missing.js",
        "/components/package.json",
        // The conversion panels were removed.
        "/controllers/conversion-controller.js",
        "/controllers/navigation-controller.js",
        "/services/conversion-service.js",
        "/components/conversion/conversion-panel.js",
        "/models/conversion/input-model.js",
        "/api/conversions/hexparse",
    ] {
        let response = get(&router, path).await;
        assert_eq!(response.status(), StatusCode::NOT_FOUND, "{path}");
    }
}
