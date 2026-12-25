//! The embedded web frontend. Serves files only; the API lives in `api`.

use axum::{Router, http::header::CONTENT_TYPE, routing::get};

struct Asset {
    route: &'static str,
    content_type: &'static str,
    body: &'static [u8],
}

const HTML: &str = "text/html; charset=utf-8";
const JAVASCRIPT: &str = "application/javascript";
const CSS: &str = "text/css";
const PNG: &str = "image/png";

/// Embeds a file from `static/`, served at its path below that directory.
macro_rules! asset {
    ($path:literal, $content_type:expr) => {
        asset!($path, $path, $content_type)
    };
    ($route:literal, $path:literal, $content_type:expr) => {
        Asset {
            route: $route,
            content_type: $content_type,
            body: include_bytes!(concat!("../../static", $path)),
        }
    };
}

const ASSETS: &[Asset] = &[
    asset!("/", "/index.html", HTML),
    asset!("/app.js", JAVASCRIPT),
    asset!("/components/cards/card.js", JAVASCRIPT),
    asset!("/components/cards/status-card.js", JAVASCRIPT),
    asset!("/components/dialogs/clear-history-dialog.js", JAVASCRIPT),
    asset!("/components/filters.js", JAVASCRIPT),
    asset!("/components/modify/modify-fields.js", JAVASCRIPT),
    asset!("/components/modify/modify-form.js", JAVASCRIPT),
    asset!("/components/modify/modify-preview.js", JAVASCRIPT),
    asset!("/components/modify/modify-state.js", JAVASCRIPT),
    asset!("/components/modify/modify-validation.js", JAVASCRIPT),
    asset!("/components/packet/column-filter.js", JAVASCRIPT),
    asset!("/components/packet/packet-history-view.js", JAVASCRIPT),
    asset!("/components/packet/packet-schema.js", JAVASCRIPT),
    asset!("/components/packet/packet-table.js", JAVASCRIPT),
    asset!("/components/packet/select-filter.js", JAVASCRIPT),
    asset!("/components/packet/text-filter.js", JAVASCRIPT),
    asset!("/components/panels/listen-panel.js", JAVASCRIPT),
    asset!("/components/panels/mode-panel.js", JAVASCRIPT),
    asset!("/components/panels/modify-panel.js", JAVASCRIPT),
    asset!("/components/panels/relay-panel.js", JAVASCRIPT),
    asset!("/components/select-control.js", JAVASCRIPT),
    asset!("/components/tooltip.js", JAVASCRIPT),
    asset!("/controllers/app-controller.js", JAVASCRIPT),
    asset!("/controllers/packet-history-controller.js", JAVASCRIPT),
    asset!("/models/modify-model.js", JAVASCRIPT),
    asset!("/models/packet-model.js", JAVASCRIPT),
    asset!("/services/api.js", JAVASCRIPT),
    asset!("/services/events.js", JAVASCRIPT),
    asset!("/services/modification-service.js", JAVASCRIPT),
    asset!("/styles/base.css", CSS),
    asset!("/styles/forms.css", CSS),
    asset!("/styles/modify.css", CSS),
    asset!("/styles/packet-table.css", CSS),
    asset!("/styles/pause-icon-32x32.png", PNG),
    asset!("/styles/play-icon-32x32.png", PNG),
    asset!("/styles/status-card.css", CSS),
    asset!("/styles/style.css", CSS),
];

/// Routes for every frontend file.
pub fn router<S: Clone + Send + Sync + 'static>() -> Router<S> {
    ASSETS.iter().fold(Router::new(), |router, asset| {
        router.route(
            asset.route,
            get(|| async { ([(CONTENT_TYPE, asset.content_type)], asset.body) }),
        )
    })
}
