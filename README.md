# Portable-lightweight-rendering-engine

Cross-platform graphics engine with a backend-agnostic, WebGPU-shaped rendering API (RHI).
The same application code builds for OpenGL 4.3+ on the desktop (GLFW) and for the browser, on
WebGPU (Emscripten + emdawnwebgpu) or, where there is none, WebGL 2. The design and its history are in
[.agent/plans/implementation-plan.md](.agent/plans/implementation-plan.md).

## Features

- RHI (`include/plr/rhi`): device, buffers, textures, samplers, bind groups, render and compute
  pipelines, command encoders, async readback, WebGPU-baseline limits
- Backends: OpenGL (`src/rhi/opengl`, GL error checking in debug builds), WebGPU
  (`src/rhi/webgpu`) and WebGL 2 (`src/rhi/webgl`, no compute shaders or storage buffers)
- Platforms: GLFW (`src/platform/glfw`) and web (`src/platform/web`) behind one `App` interface;
  engine-owned input enum and state
- Shaders (`plr/shader`): GLSL 450 with `#include` to SPIR-V, file-mapped errors, block reflection.
  Desktop compiles at runtime with hot reload (`ReloadableShader`, `ReloadableComputePipeline`,
  `ReloadableRenderPipeline`); web compiles at build time with `plr-shaderc` and Naga to WGSL
  and GLSL ES 3.00
- Core: perspective/orthographic camera, free-fly and orbit controls, `PropertySystem` (JSON
  presets, std140 shader-block output validated against reflection)
- Quality presets: `core::QualityPresets` (JSON, low / medium / high) and `platform::suggestQuality`,
  which picks one by the name of the GPU; see [Quality presets](#quality-presets)
- UI (`plr/ui`): ImGui docking, property panels, dockable scene viewport, ImGuizmo gizmos, file dialog
- Phones: the scene fills the screen, `ui::beginPanel` / `propertyPanel` panels share one "Settings"
  window that the scene makes room for, one finger turns the camera and two zoom (`plr/platform/Touch.h`;
  with `AppConfig::touchIsMouse` a finger is the left mouse button instead),
  and `ui::textField` opens the on-screen keyboard, which the panels stay clear of (`plr/ui/TextField.h`)
- Examples: `triangle` (desktop), `viewer` and `first-app` (desktop and web)

New to the engine? [docs/first-app.md](docs/first-app.md) builds a small compute + render app step
by step. For an API reference of the public headers, run `doxygen` in the repository root and
open `build/docs/html/index.html`.

Not done yet: build-time shader embedding for desktop release builds.

## Build

Dependencies come from Conan, pinned in `conan.lock`. `conan-install.sh` installs them for the
desktop presets (it sets the CMake 4 policy override some older recipes need):

```
./conan-install.sh Debug                    # or Release, or no argument for both
cmake --preset desktop-debug
cmake --build --preset desktop-debug
ctest --preset desktop-debug
build/desktop-debug/examples/triangle
```

On Linux, Conan's `opengl/system` and `xorg/system` packages expect the distribution's GL and X11
development packages (`libgl-dev`, `libx11-dev`, ...). Let Conan install them with
`-c tools.system.package_manager:mode=install`, or see the CI workflow for the apt list.

`glm` and `nlohmann_json` are required for every configuration; `-DPLR_BUILD_OPENGL=OFF` skips GLFW, GLEW, glslang and SPIRV-Cross.

Web presets (`web-debug`, `web-release`) require `EMSDK` to point at a pinned emsdk install.

### Updating dependencies

Versions and recipe revisions are pinned in `conan.lock`, which both install scripts use. After
changing a requirement in `conanfile.py`, regenerate it for both targets:

```
conan lock create . -s compiler.cppstd=20 -s build_type=Release --lockfile-out=conan.lock
conan lock create . -pr:h profiles/emscripten -pr:b default --lockfile=conan.lock --lockfile-out=conan.lock
```

## Testing

`ctest --preset desktop-release` (or `desktop-debug`) runs:

| Test | What it covers | Needs |
| --- | --- | --- |
| `plr_tests`, `plr_core_tests` | RHI helpers, input, `PropertySystem`, camera and controls | nothing |
| `plr_shader_tests` | GLSL compile, includes, GLSL 430 output, reflection, file watching | glslang, SPIRV-Cross |
| `plr_ui_tests` | `plr::ui` layout and file dialog on a headless ImGui context | nothing |
| `plr_gl_tests` | OpenGL backend: offscreen render, readback, compute, hot reload, golden images | an OpenGL 4.3 context |
| `shader:<group>/<file>` | Each engine shader through GLSL 430 and, with Naga, WGSL | `plr-shaderc`; Naga optional |

The tests use [doctest](https://github.com/doctest/doctest); pass doctest options through the
binary, e.g. `build/desktop-release/tests/plr_core_tests -tc="*orbital*"`. Run one group with
`ctest --preset desktop-release -L shader` or `-R plr_gl`.

**Without a display**, `plr_gl_tests` exits 77 and ctest reports it as skipped. To run it headless
on Mesa's software renderer, as CI does:

```
PLR_REQUIRE_GL=1 LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a ctest --preset desktop-release
```

`PLR_REQUIRE_GL=1` turns the skip into a failure, so a broken setup cannot pass silently.

**Golden images.** Render tests compare their readback with PNGs in `tests/golden/` using
`plr::testing::compareGolden` (`testing/include/plr/testing/GoldenImage.h`). On a mismatch the test
writes `<name>.actual.png` and `<name>.diff.png` to `build/<preset>/tests/golden-out/` (CI uploads
them as the `golden-out` artifact). After an intended visual change, regenerate the references and
commit them:

```
PLR_UPDATE_GOLDEN=1 LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a build/desktop-release/tests/plr_gl_tests
```

References are rendered with Mesa llvmpipe; a hardware driver may differ by more than the
tolerance, so compare against llvmpipe when in doubt.

**Whole-app render tests.** The desktop platform can capture a frame deterministically:
`PLR_FIXED_DT=<s>` fixes the frame time, and `PLR_CAPTURE_FRAME=<n>` with `PLR_CAPTURE_OUT=<file.pam>`
writes frame n (the scene viewport's texture, or the window) and exits
(`include/plr/platform/Capture.h`). `plr_add_render_test(<name> APP <target> FRAME <n> GOLDEN_DIR <dir>)`
(`cmake/PlrRenderTest.cmake`) wraps this in a ctest that compares the frame with `<dir>/<name>.png`;
the engine uses it for `viewer` and `first-app` (`ctest -L render`). The same
`PLR_UPDATE_GOLDEN=1` rule applies, and the tests need the same Xvfb setup as the GL tests.

**Shader checks.** `plr_add_shader_check(<name> SRC <dir> [INCLUDES <dirs>] FILES <files>)`
(`cmake/PlrShaderCheck.cmake`) adds one test per shader. Naga is found through `-DPLR_NAGA`,
`NAGA_HOME` or `PATH`; without it only the GLSL 430 half runs.

**Web tests** (`tests/web`) run in a browser: the `web-tests` preset builds one wasm page that
renders the golden triangle (compared with the OpenGL reference) and runs a compute pass with
dynamic offsets. `run.mjs` serves it and runs it in headless Chromium on SwiftShader, on WebGPU and
then on WebGL 2 (without the compute pass), so no GPU or display is needed:

```
cmake --preset web-tests && cmake --build --preset web-tests     # after the web build setup below
cd tests/web && npm install && npx playwright install chromium && npm test
```

**CI** (`.github/workflows/ci.yml`) runs the desktop build and all native tests on every push and
pull request, plus the web build of the examples and the web tests.

## Web build

Needs [emsdk](https://github.com/emscripten-core/emsdk) 6.0.13 (pinned), `naga-cli` 29.x and a desktop build (it provides `plr-shaderc`):

```
source ~/emsdk/emsdk_env.sh                 # sets EMSDK
export NAGA_HOME=/path/to/naga              # contains bin/naga (cargo install naga-cli --version "^29" --root $NAGA_HOME)
./conan-install.sh Release                  # desktop dependencies, once (builds plr-shaderc)
cmake --preset desktop-release && cmake --build --preset desktop-release
./conan-install-web.sh                      # wasm dependencies (profiles/emscripten)
cmake --preset web-release && cmake --build --preset web-release
```

Serve `build/web-release/examples/` over HTTP and open `viewer.html`. It uses WebGPU, or WebGL 2
in a browser without it or with `?backend=webgl2` in the address.
`web-debug` reuses the Release dependencies.

### Quality presets

`core::QualityPresets` holds what an app changes between low, medium and high: values for some of its
`PropertySystem` properties and the scale of its render target. `platform::suggestQuality(
platform::detectHardware(device))` says which one to start with. It goes by the GPU's name, since
browsers tell nothing about speed or memory; the rules and examples for each maker are in
`src/platform/Hardware.cpp` and `tests/core_tests.cpp`. `platform::requestedQuality()` is what the
user asks for instead: `PLR_QUALITY=low|medium|high` on the desktop, `?quality=` in the address on the web.
The showcases put this together in `common/QualityControl.h`.

### Writing shaders that work on both backends

Shaders are GLSL 450 compiled to SPIR-V, then to GLSL 430 (OpenGL), WGSL (WebGPU) or GLSL
ES 3.00 (WebGL 2). WGSL is stricter, so:

- **Separate textures and samplers**: `uniform texture3D t; uniform sampler s;` and
  `sampler3D(t, s)` at the use site. Combined `sampler3D` has no WGSL equivalent.
- **`textureLod`, not `texture`, in non-uniform control flow** (loops with per-pixel exits).
- **No signed `%` on vectors** (Naga lowers it to a float `floor`): use scalar helpers.
- **Storage buffers in fragment/vertex stages are read-only**: declare them `readonly`, and use a
  separate bind group layout (`ReadOnlyStorageBuffer`) from the compute pass.
- **No `r16float` storage images** in core WebGPU: use `rgba16f`/`rgba8`/`r32f`.
- **Uniform blocks**: bind `BlockInfo::alignedSize()` (WGSL rounds structs up to 16 bytes).
- **WebGL 2 has no compute shaders, storage buffers or storage textures.** Check
  `device.features().compute`. Without it, do the same work in fragment passes that draw into float
  textures (`ColorAttachment::depthSlice` selects a slice of a 3D texture) and read them with
  `texelFetch`, or set `AppConfig::requiresCompute`. `PLR_NO_COMPUTE=1` turns the feature off on the
  desktop, and `plr_add_render_test(... REFERENCE <name> ENVIRONMENT PLR_NO_COMPUTE=1)` checks that
  both ways draw the same picture. The showcases do this.
- A uniform block may have at most 16 KB on WebGL 2 (`Limits::maxUniformBufferBindingSize`).
- No `bool` in blocks (use `uint`), as before.

OpenGL clip space (y up, depth -1..1) is kept: Naga runs with `--keep-coordinate-space` and the web
build defines `GLM_FORCE_DEPTH_ZERO_TO_ONE` so projections produce WebGPU's 0..1 depth.
