# darling-engine

Cross-platform graphics engine with a backend-agnostic, WebGPU-shaped rendering API (RHI).
Planned backends: OpenGL 4.3+ (desktop) and WebGPU (web via Emscripten). See
[implementation-plan.md](implementation-plan.md).

## Status

Phase 0/1 scaffold:

- [x] CMake + presets, Conan recipe, clang-format
- [x] RHI public headers (`include/darling/rhi`): device, resources, pipelines, bind groups, command encoders, limits
- [x] Platform `App` interface and engine-owned input enum/state
- [x] OpenGL backend (`src/rhi/opengl`), GLFW platform (`src/platform/glfw`), triangle example
- [x] GL error checking (debug), async texture/buffer readback, offscreen render + dynamic-offset compute tests
- [x] Shader compiler (`darling/shader`): GLSL 450 → SPIR-V with `#include`, file-mapped errors, SPIR-V → GLSL 430, block reflection, file watcher
- [ ] Shader build-time embedding, WGSL output, pipeline rebuild on `ReloadableShader::version()` change in the apps
- [x] Camera, free/orbital controls, PropertySystem (JSON presets, shader-block output), `ReloadableShader`
- [x] ImGui (docking): `darling/ui` property panel, dockable scene viewport, `viewer` example (orbit camera, hot-reloaded shaders)
- [x] `ReloadableComputePipeline` / `ReloadableRenderPipeline`, combined texture+sampler bindings, cull mode, Y-up capable orbit controls
- [x] WebGPU backend (`src/rhi/webgpu`, emdawnwebgpu) and web platform (`src/platform/web`, emscripten GLFW port); `viewer` runs in the browser
- [x] Build-time shader path for the web: `darling-shaderc` (GLSL → SPIR-V + reflection JSON) and Naga (SPIR-V → WGSL)

## Build

Dependencies come from Conan (CMake 4 needs the policy override for some older recipes):

```
CMAKE_POLICY_VERSION_MINIMUM=3.5 conan install . -of build/conan -s build_type=Debug -s compiler.cppstd=20 --build=missing
cmake -S . -B build/desktop-debug -DCMAKE_TOOLCHAIN_FILE=build/conan/build/Debug/generators/conan_toolchain.cmake -DCMAKE_BUILD_TYPE=Debug
cmake --build build/desktop-debug
ctest --test-dir build/desktop-debug
build/desktop-debug/examples/triangle
```

`glm` and `nlohmann_json` are required for every configuration; `-DDARLING_BUILD_OPENGL=OFF` skips GLFW, GLEW, glslang and SPIRV-Cross.

Web presets (`web-debug`, `web-release`) require `EMSDK` to point at a pinned emsdk install.

## Web build

Needs [emsdk](https://github.com/emscripten-core/emsdk) 6.0.13 (pinned), `naga-cli` 29.x and a desktop build (it provides `darling-shaderc`):

```
source ~/emsdk/emsdk_env.sh                 # sets EMSDK
export NAGA_HOME=/path/to/naga              # contains bin/naga (cargo install naga-cli --version "^29" --root $NAGA_HOME)
./conan-install.sh Release                  # desktop dependencies, once (builds darling-shaderc)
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
