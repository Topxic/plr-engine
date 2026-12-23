# Web shell

`shell.html` is the page Emscripten wraps around every web build of the engine (`--shell-file`),
for the examples here and for the showcases. Other pages embed those builds, most notably the
portfolio site, which loads each demo's page in a same-origin `<iframe>`. This file is the contract
such a page can rely on. The current version is **3**, stated in the page as
`<meta name="plr-shell" content="3">` so an embedding site can check it.

## Contract, version 3

Everything in version 2 below holds, with these changes:

| Part | Guarantee |
| --- | --- |
| Marker | `<meta name="plr-shell" content="3">`. |
| Graphics API | The app runs on WebGPU. If the browser has none, or offers no adapter or device, it runs on WebGL 2 with `EXT_color_buffer_float`, unless the app needs compute shaders (`AppConfig::requiresCompute`). The first line in the console says when it is WebGL 2. |
| "Unsupported" | `reason` is `'unsupported'` only when neither will do. An embedding page must no longer refuse to load the demo because WebGPU is missing. |
| Tablets | A device with only a touch screen gets the "Settings" window of version 2 at every canvas size. |
| URL parameter | `?backend=webgl2` skips WebGPU, for testing. Nothing else is read from the URL. |

## Contract, version 2

Everything in version 1 below holds, with these changes:

| Part | Guarantee |
| --- | --- |
| Marker | `<meta name="plr-shell" content="2">`. |
| Messages | The page reports to its parent with `postMessage`, for the parent's own origin only: `{source: 'plr', state: 'ready'}` once the first frame has been drawn, or `{source: 'plr', state: 'failed', reason}` when the demo cannot start or has crashed. `reason` is `'unsupported'` without WebGPU, otherwise a technical text for the console. At most one of each is sent; nothing follows "failed". |
| `#status` | Also shows the error text when the demo aborts, or when one of its scripts cannot be loaded. |
| Touch | The app handles touches on the canvas itself (one finger turns the camera, two zoom), so a finger on the demo never scrolls the page around it. |
| Wheel | Apps with `AppConfig::captureWheel = false` leave the wheel over the scene to the page around them. |
| Small canvas | Below 500 pixels on the shorter side the scene fills the canvas and all panels move into one window behind a "Settings" button in the bottom right corner. While that window is open, the scene shrinks to the space above it (portrait) or beside it (landscape). |

## Contract, version 1

| Part | Guarantee |
| --- | --- |
| Marker | `<meta name="plr-shell" content="1">` in `<head>`. Survives Emscripten's HTML minifier. |
| Entry script | The generated `<app>.js` is loaded by the page (`{{{ SCRIPT }}}`), next to `<app>.wasm` and `<app>.data`, all with relative URLs, so the files can be moved together to any folder. |
| `#canvas` | One `<canvas id="canvas">` that fills the page (100% x 100%) and is the render target. `AppConfig::canvasSelector` defaults to `#canvas`. The context menu is suppressed (right drag orbits). |
| `#status` | One `<div id="status">` overlay. It shows "Loading…" and download progress, is hidden once the runtime is initialised, and shows an error text if a script error occurs. |
| No WebGPU | When `navigator.gpu` is missing, the module is not started and `#status` explains that WebGPU is required. The embedding page may check for WebGPU itself first. |
| Size and input | The app follows the canvas size; keyboard input goes to the canvas when it has focus. Nothing is read from the URL, cookies or storage. |
| Isolation | The generated script is not modularised and defines many globals, so each app needs its own page (or iframe). It requests only its own files. Removing the iframe frees the wasm module and its GPU resources. |

## Changing the contract

Any change an embedding page could notice (renaming or removing `#canvas`/`#status`, changing what
the status texts mean, needing a URL parameter) is a new version:

1. Bump `content` of the `plr-shell` meta tag and add a "Contract, version N" section here.
2. Rebuild the showcases and update the portfolio site's `scripts/check-demos.mjs`
   (`SUPPORTED_SHELL`) in the same round, or the site's CI rejects the new bundles.

Styling, wording of the texts and anything else invisible to the embedding page do not need a
new version.
