#ifndef PC_ASSISTANT_UI_THEME_H
#define PC_ASSISTANT_UI_THEME_H

static const char assistant_theme[] =
    ".pp-row { display: flex; flex-direction: row; align-items: center;"
    " box-sizing: border-box; }"
    ".pp-column { display: flex; flex-direction: column;"
    " box-sizing: border-box; }"
    ".pp-fill { flex-grow: 1; flex-basis: 0; min-width: 0px; }"
    ".pp-panel { width: 100%; box-sizing: border-box; flex-shrink: 0;"
    " background-color: #ffffff; border: 1px solid #dce3ef;"
    " border-radius: 14px; }"
    ".pp-resource-row { width: 100%; height: 39px; flex-shrink: 0;"
    " padding: 0 8px; margin-bottom: 4px; border-radius: 7px; overflow: hidden; }"
    ".pp-resource-thumb { width: 31px; height: 31px; margin-right: 8px;"
    " flex-shrink: 0; border-radius: 5px; background-color: #111417;"
    " background-size: contain; background-position: center; background-repeat: no-repeat;"
    " pointer-events: none; }"
    ".pp-page { padding: 24px 28px; }"
    ".pp-hero { width: 100%; height: 218px; padding: 24px 26px;"
    " flex-shrink: 0; border-radius: 16px; background-color: #202e5e; }"
    ".pp-hero-copy { justify-content: center; align-items: flex-start; }"
    ".pp-stat { flex-grow: 1; flex-basis: 0; min-width: 0px; height: 88px;"
    " padding: 12px 16px; }"
    ".pp-screen { width: 154px; height: 154px; flex-shrink: 0;"
    " align-items: center; justify-content: center;"
    " border: 2px solid #6175af; border-radius: 18px;"
    " background-color: #050811; background-position: center;"
    " background-repeat: no-repeat; background-size: contain; }"
    ".pp-status-dot { width: 7px; height: 7px; margin-right: 8px;"
    " border-radius: 4px; flex-shrink: 0; background-color: #8b9ab5; }"
    ".pp-check-row { min-height: 60px; width: 100%; padding: 8px 16px;"
    " border-bottom: 1px solid #edf1f7; flex-shrink: 0; }"
    ".pp-check-state { min-width: 80px; padding: 4px 9px; flex-shrink: 0;"
    " justify-content: center; border-radius: 8px; }"
    ".pp-touch-panel { margin-top: 10px; padding: 7px 12px; }"
    ".pp-touch-header { width: 100%; justify-content: space-between; flex-shrink: 0; }"
    ".pp-touch-cards { width: 100%; margin-top: 6px; flex-shrink: 0; }"
    ".pp-touch-card { flex-grow: 1; flex-basis: 0; min-width: 0px;"
    " border-radius: 8px; padding: 4px 9px; }"
    ".pp-touch-badge { height: 18px; min-width: 42px; justify-content: center;"
    " padding: 0 5px; flex-shrink: 0; border-radius: 6px; }"
    ".pp-touch-track { position: relative; width: 100%; height: 5px;"
    " margin: 2px 0 3px; border-radius: 3px; overflow: hidden; }"
    ".pp-touch-level { height: 100%; border-radius: 3px; }"
    ".pp-touch-mark { position: absolute; width: 1px; height: 100%; left: 50%; top: 0; }"
    ".pp-dark .pp-panel { background-color: #202122; border: 1px solid #333536; }"
    ".pp-dark .pp-hero { background-color: #242526; }"
    ".pp-dark .pp-screen { border: 2px solid #505355; background-color: #070809; }"
    ".pp-dark .pp-check-row { border-bottom: 1px solid #2a2b2c; }"
    ".pp-dark.fill-workspace { background-color: #121314; border-color: #333536; }"
    ".pp-dark.fill-surface { background-color: #202122; border-color: #333536; }"
    ".pp-theme-button { height: 28px; padding: 0 10px; margin-right: 10px;"
    " justify-content: center; flex-shrink: 0; border: 1px solid #c4cfde; border-radius: 7px; }"
    ".pp-theme-button:hover { background-color: #eaf0fa; }"
    ".pp-theme-button:focus { border: 1px solid #365bd5; }"
    ".pp-dark .pp-theme-button { border: 1px solid #505355; }"
    ".pp-dark .pp-theme-button:hover { background-color: #313233; }"
    ".pp-dark .pp-theme-button:focus { border: 1px solid #3994bc; }"
    ".pp-editor-control { width: 34px; height: 32px; margin-left: 5px;"
    " display: flex; align-items: center; justify-content: center; border-radius: 5px; }"
    ".pp-editor-control:hover { background-color: #eaf0fa; }"
    ".pp-editor-close:hover { background-color: #ffe2e5; }"
    ".pp-dark .pp-editor-control:hover { background-color: #313233; }"
    ".pp-dark .pp-editor-close:hover { background-color: #533133; }"
    ".pp-dark textcaret { background-color: #bbbebf; }"
    ".pp-dark textinput:focus { box-shadow: 0 0 5px #3994bc; }";

/* Each pair styles the same control state in light and Dark 2026. */
#define PAINT(name, property, light, dark) \
    "." name " { " property ": " light "; }" \
    ".pp-dark ." name " { " property ": " dark "; }"

static const char assistant_palette[] =
    PAINT("fg-title", "color", "#18243b", "#ededed")
    PAINT("fg-body", "color", "#333333", "#bfbfbf")
    PAINT("fg-muted", "color", "#52617b", "#a0a2a4")
    PAINT("fg-subtle", "color", "#7a889c", "#979a9c")
    PAINT("fg-white", "color", "#ffffff", "#ffffff")
    PAINT("fg-accent", "color", "#365bd5", "#48a0c7")
    PAINT("fg-hover", "color", "#f33195", "#78c1e0")
    PAINT("fg-success", "color", "#167053", "#72c892")
    PAINT("fg-warning", "color", "#934d16", "#e5ba7d")
    PAINT("fg-error", "color", "#a72a46", "#f48771")
    PAINT("fg-nav", "color", "#d2dcef", "#bfbfbf")
    PAINT("fg-nav-muted", "color", "#8393b0", "#8c8c8c")
    PAINT("fg-nav-icon", "color", "#94a9d1", "#bfbfbf")
    PAINT("fg-nav-active", "color", "#b3c7ff", "#82bfd8")
    PAINT("fg-hero-muted", "color", "#d5def7", "#bfbfbf")
    PAINT("fg-primary", "color", "#182a61", "#ffffff")
    PAINT("fill-workspace", "background-color", "#f3f5fa", "#121314")
    PAINT("fill-surface", "background-color", "#ffffff", "#202122")
    PAINT("fill-sidebar", "background-color", "#131d32", "#191a1b")
    PAINT("fill-chrome", "background-color", "#ffffff", "#191a1b")
    PAINT("fill-raised", "background-color", "#eef2f8", "#242526")
    PAINT("fill-hover", "background-color", "#eaf0fa", "#313233")
    PAINT("fill-selected", "background-color", "#293b68", "#313233")
    PAINT("fill-nav-hover", "background-color", "#202e4a", "#242526")
    PAINT("fill-nav-button", "background-color", "#1e2b46", "#202122")
    PAINT("fill-indicator", "background-color", "#9ab5ff", "#48a0c7")
    PAINT("fill-off", "background-color", "#d2d2d2", "#55585a")
    PAINT("fill-quiet", "background-color", "#8b9ab5", "#8c8c8c")
    PAINT("fill-white", "background-color", "#ffffff", "#ededed")
    PAINT("fill-primary", "background-color", "#dbe5ff", "#297aa0")
    PAINT("fill-primary-hover", "background-color", "#edf2ff", "#2b7da3")
    PAINT("fill-primary-press", "background-color", "#bcceff", "#206683")
    PAINT("fill-accent", "background-color", "#365bd5", "#297aa0")
    PAINT("fill-accent-hover", "background-color", "#5a8ff0", "#2b7da3")
    PAINT("fill-secondary", "background-color", "#e7edff", "#2a3338")
    PAINT("fill-secondary-hover", "background-color", "#dce6ff", "#33444c")
    PAINT("fill-secondary-press", "background-color", "#cbd9ff", "#395460")
    PAINT("fill-hero-button", "background-color", "#33467d", "#313233")
    PAINT("fill-hero-hover", "background-color", "#405998", "#424547")
    PAINT("fill-hero-press", "background-color", "#2b3d70", "#2a2b2c")
    PAINT("fill-danger", "background-color", "#fff0f0", "#3a2424")
    PAINT("fill-danger-hover", "background-color", "#ffe2e5", "#533133")
    PAINT("fill-danger-press", "background-color", "#ffced5", "#673637")
    PAINT("fill-danger-strong", "background-color", "#a80707", "#9f372b")
    PAINT("fill-good", "background-color", "#e6f6ef", "#22372b")
    PAINT("fill-warn", "background-color", "#fff0de", "#352a15")
    PAINT("fill-connected", "background-color", "#1d906c", "#72c892")
    PAINT("fill-wire", "background-color", "#7fa8e6", "#599bb9")
    PAINT("fill-wire-hot", "background-color", "#e67e22", "#b77539")
    PAINT("fill-radio-soft", "background-color", "rgba(243,49,149,0.55)", "#456779")
    PAINT("fill-radio-hover", "background-color", "#f33195", "#70b6d2")
    PAINT("fill-clear", "background-color", "transparent", "transparent")
    PAINT("edge-panel", "border", "1px solid #dce3ef", "1px solid #333536")
    PAINT("edge-input", "border", "1px solid #bdc9df", "1px solid #505355")
    PAINT("edge-muted", "border", "1px solid #666666", "1px solid #707375")
    PAINT("edge-accent", "border", "1px solid #2f6fed", "1px solid #3994bc")
    PAINT("edge-hover", "border", "1px solid #f33195", "1px solid #78c1e0")
    PAINT("edge-selected", "border", "2px solid #2f6fed", "2px solid #3994bc")
    PAINT("edge-port", "border", "2px solid #8aa9d6", "2px solid #56829a")
    PAINT("edge-connected", "border", "2px solid #1e8449", "2px solid #72c892")
    PAINT("edge-window", "border", "2px solid #111111", "2px solid #333536")
    PAINT("shadow-panel", "box-shadow", "3px 3px 10px #e1e8f2", "3px 3px 10px #101112")
    PAINT("shadow-active", "box-shadow", "0px 8px 20px #c9dcff", "0px 8px 20px #101516")
    PAINT("shadow-popup", "box-shadow", "6px 6px 20px #b8c7dd", "6px 6px 20px #101112")
    PAINT("top-divider", "border-top", "1px solid #e0e0e0", "1px solid #2a2b2c")
    PAINT("bottom-divider", "border-bottom", "1px solid #dce3ef", "1px solid #2a2b2c")
    PAINT("left-divider", "border-left", "2px solid #cfe0ff", "2px solid #395460");

#undef PAINT

#endif
