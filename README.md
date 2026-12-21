# Portable-lightweight-rendering-engine

Cross-platform graphics engine with a backend-agnostic, WebGPU-shaped rendering API (RHI).
The same application code builds for two backends: OpenGL 4.3+ on the desktop (GLFW) and WebGPU in
the browser (Emscripten + emdawnwebgpu). The design and its history are in
[.agent/plans/implementation-plan.md](.agent/plans/implementation-plan.md).

## Features

- RHI (`include/plr/rhi`): device, buffers, textures, samplers, bind groups, render and compute
  pipelines, command encoders, async readback, WebGPU-baseline limits
- Backends: OpenGL (`src/rhi/opengl`, GL error checking in debug builds) and WebGPU
  (`src/rhi/webgpu`)
- Platforms: GLFW (`src/platform/glfw`) and web (`src/platform/web`) behind one `App` interface;
  engine-owned input enum and state
- Shaders (`plr/shader`): GLSL 450 with `#include` to SPIR-V, file-mapped errors, block reflection.
  Desktop compiles at runtime with hot reload (`ReloadableShader`, `ReloadableComputePipeline`,
  `ReloadableRenderPipeline`); web compiles at build time with `plr-shaderc` and Naga to WGSL
- Core: perspective/orthographic camera, free-fly and orbit controls, `PropertySystem` (JSON
  presets, std140 shader-block output validated against reflection)
- UI (`plr/ui`): ImGui docking, property panels, dockable scene viewport, ImGuizmo gizmos, file dialog
- Examples: `triangle` (desktop) and `viewer` (desktop and web)

Not done yet: build-time shader embedding for desktop release builds.

## Build

Dependencies come from Conan (CMake 4 needs the policy override for some older recipes):

```
CMAKE_POLICY_VERSION_MINIMUM=3.5 conan install . -of build/conan -s build_type=Debug -s compiler.cppstd=20 --build=missing
cmake -S . -B build/desktop-debug -DCMAKE_TOOLCHAIN_FILE=build/conan/build/Debug/generators/conan_toolchain.cmake -DCMAKE_BUILD_TYPE=Debug
cmake --build build/desktop-debug
ctest --test-dir build/desktop-debug
build/desktop-debug/examples/triangle
```

`glm` and `nlohmann_json` are required for every configuration; `-DPLR_BUILD_OPENGL=OFF` skips GLFW, GLEW, glslang and SPIRV-Cross.

Web presets (`web-debug`, `web-release`) require `EMSDK` to point at a pinned emsdk install.

### Updating dependencies

Versions and recipe revisions are pinned in `conan.lock`, which both install scripts use. After
changing a requirement in `conanfile.py`, regenerate it for both targets:

```
conan lock create . -s compiler.cppstd=20 -s build_type=Release --lockfile-out=conan.lock
conan lock create . -pr:h profiles/emscripten -pr:b default --lockfile=conan.lock --lockfile-out=conan.lock
```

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

Serve `build/web-release/examples/` over HTTP and open `viewer.html` in a WebGPU-capable browser.
`web-debug` reuses the Release dependencies.

### Writing shaders that work on both backends

Shaders are GLSL 450 compiled to SPIR-V, then to GLSL 430 (OpenGL) or WGSL (WebGPU). WGSL is
stricter, so:

- **Separate textures and samplers**: `uniform texture3D t; uniform sampler s;` and
  `sampler3D(t, s)` at the use site. Combined `sampler3D` has no WGSL equivalent.
- **`textureLod`, not `texture`, in non-uniform control flow** (loops with per-pixel exits).
- **No signed `%` on vectors** (Naga lowers it to a float `floor`): use scalar helpers.
- **Storage buffers in fragment/vertex stages are read-only**: declare them `readonly`, and use a
  separate bind group layout (`ReadOnlyStorageBuffer`) from the compute pass.
- **No `r16float` storage images** in core WebGPU: use `rgba16f`/`rgba8`/`r32f`.
- **Uniform blocks**: bind `BlockInfo::alignedSize()` (WGSL rounds structs up to 16 bytes).
- No `bool` in blocks (use `uint`), as before.

OpenGL clip space (y up, depth -1..1) is kept: Naga runs with `--keep-coordinate-space` and the web
build defines `GLM_FORCE_DEPTH_ZERO_TO_ONE` so projections produce WebGPU's 0..1 depth.
