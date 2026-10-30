# Implementation Plan: Interactive Portfolio & Cross-Platform Graphics Engine

## 1. Goals

1. **Portfolio website**: an English-only, static, fast site that presents your profile, professional experience (computer graphics, automotive computer vision, pre-development), skills and hobby projects, with a downloadable PDF CV.
2. **Live showcases**: the 3D grid-based smoke simulation (plus a 2D variant), the volumetric cloud renderer and the compute-shader path tracer run interactively in the browser.
3. **Reusable engine**: `darling-engine`, a fresh engine repository with a backend-agnostic rendering API. It has two backends:
   - **OpenGL 4.3+** for native desktop builds
   - **WebGPU** for the web, via Emscripten / WebAssembly

   The same application code compiles for both targets.

There is no hard deadline, so the plan favours a clean architecture over shortcuts. It is still ordered so that something presentable exists early.

### Decisions made

| Topic | Decision |
|---|---|
| Rendering backends | OpenGL (desktop) + WebGPU (web) behind one engine API |
| Web toolchain | C++ → WebAssembly via Emscripten |
| Engine repo | `../darling-engine`: **engine only** (library, examples, tests). Fresh start, not a continuation of EasyOpenGL's history. |
| Showcases repo | New repo `../showcases` holding all demo apps |
| Website | New repo `../portfolio-site`, Astro (static site, demos as lazy-loaded islands) |
| Dependency management | **Hybrid**: Conan 2 for regular dependencies; Emscripten ports and FetchContent where Conan has no package (Dawn / emdawnwebgpu) |
| Shader hot reload | Kept on desktop (runtime shader compilation in desktop builds) |
| Smoke reference | The **3D** smoke solver is the reference implementation; the 2D variant is derived from it |
| Cloud renderer | Becomes its own showcase |
| Site language | English only |
| Timeline | No hard deadline; phased delivery |

### Verified facts (from reading the existing code)

- All existing code is **C++** with **CMake**. EasyOpenGL is already C++20 and uses Conan 2. SimplePathTracer is C++14 and uses git submodules.
- Shaders are GLSL `#version 450` with `#include` handled by EasyOpenGL's own preprocessor.
- Desktop OpenGL 4.3+ is required by the existing code (compute shaders, SSBOs).

### Remaining assumptions to confirm

- Hosting is a free static host (Cloudflare Pages recommended, see §7.3).
- Your employer's NDA allows you to describe your automotive work only at a high level. The site never shows proprietary code, data or screenshots.

---

## 2. Existing Code Inventory

This section records what exists today and what each part becomes. Nothing is ported verbatim: the code is refactored onto the new RHI (§5.2).

### 2.1 EasyOpenGL (`../EasyOpenGL`, the predecessor engine)

Thin, object-oriented wrappers over OpenGL (`graphics::` namespace) plus input, camera and GUI helpers (`controls::` namespace). About 1,600 lines of C++. Dependencies via Conan: glfw, glew, glm, imgui (docking), nlohmann_json, stb, tinyobjloader, spdlog.

| Component | Today | Fate in darling-engine |
|---|---|---|
| `Shader` | Compiles a program from file list (type by extension), sets loose uniforms **by name**, `dispatch()` issues `glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT)` after every dispatch, `reload()` for hot reload | Replaced by `ShaderModule` + `RenderPipeline`/`ComputePipeline`. Hot-reload concept kept (§6.2). Per-dispatch barrier becomes pass-boundary barriers. |
| Shader include preprocessor | Recursive `#include "..."`, inserts `#line` directives, rewrites driver error logs to file names | Superseded by glslang's `GL_GOOGLE_include_directive` with a custom includer, which gives the same file-mapped errors. Keep the error-reporting UX. |
| `SSBO<T>` | Templated buffer, bound to a **global binding point at construction**, sync upload/download | Replaced by `Buffer` with usage flags; binding moves into `BindGroup`. Readback becomes async (§6.3). |
| `Texture2D` / `Texture3D` | Always `GL_RGBA32F` + `GL_LINEAR` + mipmaps for data textures; `bind(unit)` | Replaced by `Texture` / `TextureView` / `Sampler` with explicit format. RGBA32F+linear is not portable (§6.3). |
| `FrameBuffer` | Color + depth, resizable; used to render the scene into an ImGui docking viewport | Becomes an offscreen render target texture + render pass. Keep the "scene in a dockable ImGui window" workflow on desktop. |
| `Mesh` / `InstancedMesh` / `Particles` | VAO/VBO/EBO, OBJ+MTL loading via tinyobjloader, `draw(Shader&)` binds diffuse/normal textures itself | Split into geometry data (CPU, engine core) and GPU buffers + vertex layout in the pipeline. Only the fullscreen quad and a cube are needed by the showcases; OBJ loading stays as an optional utility. |
| `Window` | GLFW window + context, owns `Mouse`/`Keyboard`; no GLEW init (each app calls `glewInit` itself) | Moves to `platform/glfw`. Device init moves into the OpenGL backend. |
| `Mouse` / `Keyboard` | GLFW callbacks, per-frame pressed/released state; API uses **GLFW key codes** | Kept as concept, but behind an engine-owned key/button enum so the web platform can feed the same API. |
| `Camera`, `PerspectiveCamera`, `OrthographicCamera` | Eye/center/up, projection matrices, expose `Property` lists | **Keep** (backend-independent; glm only). |
| `FreeControls`, `OrbitalControls` | Camera controllers driven by mouse/keyboard | **Keep**, rewire to the engine input API; add touch input for web. |
| `PropertySystem` | Typed properties (`bool/int/float/vec2/vec3/ivec2/ivec3`) with min/max/role, loaded/saved as JSON, builds its own ImGui UI, `setUniforms(Shader&)` pushes each as a loose uniform | **Keep and extend**: it is the natural backbone for both ImGui and the embind/HTML controls (§5.5). `setUniforms` is replaced by writing into a std140 uniform block whose layout is checked against shader reflection (§6.1). |
| `GUI` | ImGui init/new-frame/render, docking layout with collapsible scene framebuffer | Moves into engine core with ImGui's OpenGL3 and WebGPU backends. |

Known defects not to carry over: `example/main.cpp` no longer compiles against the current API; `.gitmodules` still lists an ImGui submodule although Conan provides ImGui; a stale `libs/tinylogger` include path remains; `Window::getAspectRatio()` uses integer division.

### 2.2 RealtimeSmokeSimulation (`../RealtimeSmokeSimulation`)

Three executables on top of EasyOpenGL, pinned as a submodule at an **older commit (`d55cdb1`, pre-Conan, uses `tlog` instead of spdlog)**. It does not build against current EasyOpenGL.

**3D smoke (reference implementation)**
- Staggered MAC grid. Each field is a **raw `float` SSBO**, and sampling uses **manual trilinear interpolation** in the shader (no textures, no hardware filtering).
- 10 SSBOs: `u, v, w, nextU, nextV, nextW, obstacle, pressure, smoke, nextSmoke` (bindings 0–9).
- Per-frame passes: `applyGravity` → `forceIncompressibility` × `2 × totalIterations` (red-black Gauss-Seidel with over-relaxation, writing velocities **in place**; the parity and a running pressure average come from `uniform int currentIteration`) → `extrapolate` → `advectVelocities` → `copyVelocityBuffer` → `advectSmoke` → `copySmokeBuffer`.
- Workgroup size 8×8×16 (1,024 invocations).
- Rendering: `cube.vert/frag` ray-march the smoke grid from the SSBOs with a DDA (`ddaDepth`, `thickness`).
- All parameters (`gridResolution`, `gridSpacing`, `overrelaxation`, `gravity`, `density`, `simDeltaTime`, debug toggles…) are loose `uniform`s fed from `smokeProperties3d.json` via `PropertySystem`. Default grid 32×32×128, UI maximum 256 per axis.

**2D smoke**: same structure with 8 SSBOs and 16×16 workgroups, but all solver dispatches after `applyGravity` are commented out. It will be **rebuilt from the 3D reference** rather than ported.

**Cloud renderer**: fragment-only ray marcher (Henyey-Greenstein phase function, absorption, exposure/gamma). Uses two `sampler3D` noise textures (Worley and FBM) that are **generated on the CPU** in `util.h` and uploaded as `RGBA32F` with linear filtering; regenerated when parameters change.

### 2.3 SimplePathTracer (`../SimplePathTracer`)

Standalone (does not use EasyOpenGL; its own earlier copies of window/shader/mesh/GUI code). C++14, git submodules for glfw/glm/imgui/stb, system GLEW. Last change February 2024.
- `calculateScene.comp` (16×16 workgroups): SDF scene **hard-coded in the shader** (planes, boxes, spheres; 8 hard-coded materials with emission, roughness, IOR). Ray marching, path tracing with diffuse/glossy reflection, refraction (Fresnel-Schlick), depth of field (`aperture`, `focalLength`, auto focus). Progressive accumulation into one `vec4` SSBO.
- `renderScene.frag` reads that SSBO **directly in the fragment shader** (column-major index).
- Image resolution is a **compile-time constant 1920×1080**, independent of the window.
- "Save image" does a synchronous `glGetBufferSubData` and writes PNG via stb.
- All parameters are loose uniforms set from a hand-written ImGui panel.

### 2.4 What the inventory changes in this plan

- **The smoke solver uses storage buffers, not textures.** Float32 filtering is therefore irrelevant for smoke; the hard limit is **storage buffers per shader stage** (§6.3).
- **Every shader relies on loose (non-block) uniforms**, which WebGPU does not have. Converting all parameters into uniform blocks is a mandatory migration step and drives the `PropertySystem` redesign.
- **Changing a uniform between dispatches** (red-black iterations) needs explicit RHI support on WebGPU (§6.3).
- **Float32 filtering does matter for the cloud renderer** (3D noise textures).
- **CPU-side work** (noise generation, PNG export) needs a web-friendly path.

---

## 3. Why WebGPU on the Web (and Not WebGL2)

- **WebGL2 has no compute shaders and no storage buffers.** The smoke solver and the path tracer are built entirely on compute + SSBOs. With WebGL2, every pass would have to be rewritten as a fragment-shader-plus-framebuffer trick.
- WebGPU supports compute shaders, storage buffers and storage textures natively, so the algorithms port almost one-to-one.
- WebGPU is the modern API. Having an engine that targets it is a strong signal for graphics roles.
- Browser support is broad but not universal. Every demo needs a fallback (§7.2).

---

## 4. Repository Structure

Three new repositories with a clear direction of dependency: the showcases depend on the engine, and the site consumes build artifacts from the showcases.

```
darling-engine/              # the engine (library) — engine only
├── CMakeLists.txt
├── CMakePresets.json        # desktop-debug/-release, web-debug/-release
├── conanfile.py             # Conan 2 recipe; also packages the engine for consumers
├── profiles/                # Conan profiles: linux-gcc, linux-clang, windows-msvc, emscripten
├── cmake/                   # Emscripten helpers, shader compile rules, Dawn FetchContent
├── include/darling/         # public API (backend-agnostic)
│   ├── rhi/                 # Device, Buffer, Texture, Pipeline, BindGroup, CommandEncoder...
│   ├── platform/            # Window, Input (engine key enum), Time, FileSystem, App/main loop
│   ├── core/                # Camera, Controls, PropertySystem, GUI
│   └── util/                # math, logging, assertions
├── src/
│   ├── rhi/opengl/          # OpenGL 4.3+ backend
│   ├── rhi/webgpu/          # WebGPU backend
│   ├── platform/glfw/       # desktop window/input
│   ├── platform/web/        # Emscripten canvas/input/main loop
│   └── shader/              # runtime shader compiler (desktop only, for hot reload)
├── shaders/common/          # shared shader includes (fullscreen quad, camera, math)
├── tools/shaderc/           # build-time shader cross-compilation (GLSL → SPIR-V → GLSL/WGSL)
├── examples/                # triangle, compute-to-texture, textured quad, dynamic-offset compute
└── tests/                   # unit tests + cross-backend image tests

showcases/                   # applications (one repo, several apps)
├── CMakeLists.txt
├── conanfile.py             # requires darling-engine/<version>
├── smoke3d/                 # reference solver (ported from RealtimeSmokeSimulation/3d)
├── smoke2d/                 # 2D variant derived from smoke3d
├── cloud/                   # volumetric cloud renderer
├── pathtracer/              # SDF path tracer (ported from SimplePathTracer)
├── common/                  # fullscreen quad, shared UI panels (FPS graph), asset helpers
└── web/                     # per-app HTML shells / JS glue for embedding

portfolio-site/              # Astro website
├── src/pages/ components/ content/
└── public/demos/<app>/      # .wasm + .js + assets, published by CI from showcases
```

**Engine consumption.** `darling-engine` is a Conan package. During local development use `conan editable add ../darling-engine` so `showcases` builds against your working copy without re-packaging. CI uses `conan create` on the engine and a version requirement in `showcases`.

**Old repos.** `EasyOpenGL`, `RealtimeSmokeSimulation` and `SimplePathTracer` stay untouched until the new showcases reach feature parity (Phase 2 exit). Then archive them on GitHub and add a README pointer to the new repos.

**Why separate repos:** Recruiters can open `darling-engine` and immediately see a focused, well-documented library. Combining the apps in one repo keeps their shared CI simple.

---

## 5. Engine Architecture

### 5.1 Layers

```
 Application (smoke3d, smoke2d, cloud, pathtracer)
        │  uses only darling/ public headers
 ┌──────┴─────────────────────────────────┐
 │  Engine core: App loop, camera/controls,│
 │  PropertySystem, ImGui integration      │
 ├────────────────────────────────────────┤
 │  RHI (abstract rendering API)           │
 ├───────────────────┬────────────────────┤
 │ OpenGL backend    │  WebGPU backend    │
 ├───────────────────┼────────────────────┤
 │ GLFW platform     │ Emscripten platform│
 └───────────────────┴────────────────────┘
```

### 5.2 RHI design principle: shape it like WebGPU

Design the abstract API around **explicit pipelines, bind groups and command encoders**, which is the WebGPU and Vulkan model. Mapping that model onto OpenGL is straightforward. Going the other way does not work well: GL's global state machine cannot be retrofitted onto WebGPU's immutable pipeline objects.

EasyOpenGL's classes bind resources globally at construction and set uniforms by name (§2.1), so they are **refactored, not wrapped**.

Core types:

| Type | WebGPU mapping | OpenGL mapping |
|---|---|---|
| `Device` | `WGPUDevice` + queue | GL context + capability query |
| `Buffer` (vertex/index/uniform/storage) | `WGPUBuffer` | buffer object (SSBO/UBO/VBO) |
| `Texture` / `TextureView` (2D, 3D, storage) | `WGPUTexture` / view | texture object, `glBindImageTexture` for storage |
| `Sampler` | `WGPUSampler` | sampler object |
| `ShaderModule` | WGSL module | compiled GLSL program stages |
| `RenderPipeline` / `ComputePipeline` | pipeline objects | program + cached state block applied on bind |
| `BindGroupLayout` / `BindGroup` | same | table of (binding → buffer/texture/sampler) applied on bind |
| `CommandEncoder`, `RenderPass`, `ComputePass` | same | recorded command list replayed at submit |
| `Surface` / swapchain | canvas context | default framebuffer |

Rules that keep both backends sane:

- Bindings are referenced as **(group, binding)** everywhere. The GL backend maps these to flat binding indices with a fixed scheme, for example `index = group * 16 + binding`.
- Synchronisation is **implicit at pass boundaries**. The GL backend inserts `glMemoryBarrier` between dispatches and passes based on declared resource usage (today EasyOpenGL issues a storage barrier after every dispatch; keep that as the conservative default inside a compute pass).
- **Dynamic uniform-buffer offsets** are supported in `BindGroupLayout` and `setBindGroup`. The red-black pressure solve needs a different `currentIteration` per dispatch inside one command buffer (§6.3). GL maps this to `glBindBufferRange`.
- **Bind groups are cheap to swap.** Ping-pong (current/next) is expressed as two prebuilt bind groups that are alternated, which also removes the existing `copyVelocityBuffer` / `copySmokeBuffer` passes.
- Resources are created with **usage flags** up front, as WebGPU requires. GL ignores most of them.
- Expose a `Limits` / `Features` query. Apps adapt to device limits (workgroup size, storage-buffer count and binding size, texture formats) instead of assuming desktop GL limits.

### 5.3 Platform layer

| Concern | Desktop | Web |
|---|---|---|
| Window/surface | GLFW | HTML `<canvas>` (selector passed from JS) |
| Main loop | `while (!shouldClose)` | `emscripten_set_main_loop` / `requestAnimationFrame` |
| Input | GLFW callbacks → engine key enum | Emscripten HTML5 event API (mouse, touch, keyboard) → same enum |
| File/assets | filesystem (paths relative to an assets root, not to the working directory as today) | `--preload-file` / `--embed-file`, or async fetch for large assets |
| Device init | synchronous | **asynchronous** (adapter/device requests are async). The `App` API must support an async startup phase. |
| Resize / DPI | framebuffer callbacks | `ResizeObserver` + `devicePixelRatio` |

Expose a small `App` interface (`onInit`, `onUpdate(dt)`, `onRender`, `onResize`, `onEvent`). Each platform then owns the loop, and app code never sees the difference. This replaces the hand-written `main()` loops that each existing app duplicates.

### 5.4 WebGPU implementation details

- Use **Dawn's Emscripten bindings (`emdawnwebgpu`)** with the standard `webgpu.h` C API, enabled via `--use-port=emdawnwebgpu`. Emscripten's older built-in `-sUSE_WEBGPU` path is deprecated. Verify the current recommended flag and the minimum Emscripten version when you start.
- **Optional but valuable:** also build the WebGPU backend natively against Dawn. You can then debug the WebGPU path on desktop with native tools and run cross-backend image tests in CI without a browser. Dawn is not on ConanCenter, so it comes in via CMake `FetchContent` (or a prebuilt release) behind an `DARLING_NATIVE_WEBGPU` option.

### 5.5 UI / parameter controls

- Integrate **Dear ImGui** (docking branch, as today) in the engine. It ships both OpenGL3 and WebGPU backends, so the debug and parameter UI is identical on desktop and web. The Conan `imgui` package ships the backend sources; compile the ones needed per target.
- `PropertySystem` stays the single source of parameters. It already carries name, type, default, min/max and UI role, which is exactly the metadata needed to:
  - build the ImGui panel (as today),
  - fill the shader uniform block (§6.1),
  - export the parameter list to JavaScript via **embind**, so the website renders styled HTML controls (viscosity, resolution, samples per pixel…) that work on touch devices. ImGui can be hidden behind an "Advanced" toggle.
- JSON presets (`smokeProperties3d.json` etc.) carry over unchanged in format and become the demo quality presets (§7.2).

---

## 6. Shader Strategy

This is the hardest cross-backend problem. OpenGL consumes GLSL and WebGPU consumes WGSL. The existing shaders are GLSL 450 with loose uniforms and a custom `#include`.

**Pipeline:**

```
GLSL 450 source (Vulkan-style: layout(set=, binding=), uniform blocks, #include)
   └─ glslang ──► SPIR-V
                    ├─ SPIRV-Cross ──► GLSL 430 core   (OpenGL backend)
                    └─ Tint or Naga ──► WGSL           (WebGPU backend)
```

| Build | When shaders compile | How |
|---|---|---|
| Desktop debug | **At runtime**, on start and on hot reload (key or file watcher) | glslang + SPIRV-Cross linked as libraries (both on ConanCenter). Same pipeline as build time, so no behavioural drift. Compile errors are logged with file names, and the previous pipeline stays active, as in EasyOpenGL today. |
| Desktop release | At build time | Same tools as CMake custom commands; output embedded as C++ string headers. Runtime compiler can be compiled out. |
| Web | At build time | glslang → SPIR-V → Tint or Naga → WGSL, embedded as headers. No shader compiler ships to the browser. Hot reload is not available on web. |

- Use **reflection** (SPIRV-Cross) to auto-generate or validate bind-group layouts and uniform-block layouts. This catches mismatches between app code and shaders at build time.
- Tint (part of Dawn) and Naga (Rust, via `cargo install naga-cli` or prebuilt binary) are not on ConanCenter. Treat them as build tools fetched by CMake or installed in CI. This is part of the accepted hybrid setup.

Alternatives to evaluate in Phase 1 with a one-day spike each:

- **WGSL as the source language**, with Naga generating GLSL. Simpler toolchain, but ~2,000 lines of existing GLSL would need porting and you lose the GLSL hot-reload workflow.
- **Slang**, which targets both GLSL and WGSL from one modern language and has a runtime compiler library (hot reload works). The most elegant option but adds a newer, larger dependency.

### 6.1 Uniform migration (applies to every existing shader)

1. Group all loose `uniform`s of a shader family into one `layout(std140, set=0, binding=0) uniform Params { ... };` block, e.g. a `SmokeParams` block shared by all smoke passes via `smokeHeader.glsl`.
2. Replace `bool` with `uint`/`int` (std140 and WGSL both dislike `bool` in host-shareable memory).
3. Replace `vec3` members by `vec4` or reorder fields to avoid std140/WGSL alignment surprises.
4. `PropertySystem` writes each property into a CPU-side byte block at the offset reported by reflection; the engine uploads the block once per frame instead of one `glUniform*` call per property per shader.

### 6.2 Hot reload on desktop

- Keep EasyOpenGL's behaviour: a reload key rebuilds all pipelines; on failure, log the error and keep the old pipeline.
- New: optional file watcher in debug builds, and reflection re-validation on reload so a changed uniform block shows a clear error instead of garbage values.

### 6.3 WebGPU constraints found in the existing code

| Constraint | Where it bites | Plan |
|---|---|---|
| **`maxStorageBuffersPerShaderStage` default is 8** | 3D smoke binds 10 SSBOs in one stage | Pack fields: one velocity buffer (u, v, w at offsets) + one next-velocity buffer, plus obstacle, pressure, smoke, next-smoke = **6 bindings**. Alternatively request a higher limit if the adapter offers it, but don't depend on it. |
| **`maxStorageBufferBindingSize` default is 128 MiB** | At 256³, one float field is 64 MiB; a packed u/v/w buffer exceeds 128 MiB | Cap grid resolution on web via presets, or keep u/v/w separate at high resolution (still ≤ 8 bindings without "next" copies thanks to ping-pong bind groups). Query the limit at startup. |
| **`maxComputeInvocationsPerWorkgroup` default is 256** | 3D smoke uses 8×8×16 = 1,024 | Use 4×4×16 or 8×8×4 (256). Make workgroup size a specialization constant / override. |
| **`queue.writeBuffer` contents apply at submit, not per dispatch** | Red-black Gauss-Seidel changes `currentIteration` between dispatches | Dynamic uniform offsets: one buffer with `2 × totalIterations` 256-byte-aligned entries written once per frame; each dispatch binds a different offset. |
| **Float32 textures are not filterable by default** (`float32-filterable`) | Cloud noise textures are `RGBA32F` + linear | Use `rgba16float` or `r16float`/`r8unorm` per channel (noise is in [0,1]); request `float32-filterable` only as an optional upgrade. |
| **No synchronous readback** | Path tracer "save image" (`glGetBufferSubData`); EasyOpenGL `SSBO::downloadFromGPU` | RHI readback is async (`mapAsync`). On web, "save image" uses `canvas.toBlob()` instead of a GPU readback. |
| **Storage buffers in fragment shaders** | Path tracer display pass and smoke `cube.frag` read SSBOs in the fragment stage | Allowed in core WebGPU (read-only). Not allowed in WebGPU *compatibility mode*; target core only. |
| **Single-threaded WASM** (no threads planned, §7.3) | Cloud Worley/FBM noise generated on CPU | Move noise generation to a compute shader (better showcase anyway), or bake the default noise textures at build time and ship them. |
| No geometry shaders | Not used by any showcase | Keep the `.geom` support out of the new engine. |

---

## 7. Website (`../portfolio-site`, Astro)

### 7.1 Content and pages

| Section | Content |
|---|---|
| **Hero** | Name, title (e.g. "Software Engineer: Computer Graphics & Computer Vision"), one-line pitch, a live but lightweight background visual (optional, see performance notes), CTA buttons (Projects, CV PDF, Contact) |
| **About** | Short narrative: graphics specialisation, about 2 years in automotive CV and pre-development, what you're looking for |
| **Experience** | Timeline: role, company, period, focus areas, technologies, outcomes (NDA-safe wording) |
| **Skills** | Grouped (Graphics APIs, GPU compute, CV, languages, tooling), linked to the projects that demonstrate each one rather than shown as percentage bars |
| **Showcases** | One card per showcase (3D smoke, 2D smoke, cloud renderer, path tracer) → detail page with live demo, technical write-up (algorithms, architecture diagram, challenges), and GitHub link |
| **Engine** | darling-engine architecture page: backend abstraction, shader pipeline, cross-backend testing. This is a portfolio piece in its own right. |
| **Hobby projects** | Smaller projects in a lighter format |
| **Contact** | Email, LinkedIn, GitHub. No contact form needed for a static site. |
| **CV (PDF)** | Downloadable, generated from the same content source (see §7.4) |

### 7.2 Demo integration

- Each demo is an Astro **island component** (`<DemoCanvas app="smoke3d" />`), loaded with `client:visible` or on an explicit **"Launch demo" click**. WASM and assets are never downloaded on initial page load.
- Before loading anything, check `navigator.gpu` and request an adapter.
  - **If WebGPU is available:** load the `.js` glue and `.wasm`, and show a progress indicator.
  - **If WebGPU is unavailable:** show a looping video of the demo, a short "your browser doesn't support WebGPU" note, and a link to the desktop build or GitHub.
- Pass the canvas element into the Emscripten module so several demos can coexist on one page. Destroy the module when navigating away to free GPU memory.
- Provide **quality presets** (JSON property files, §5.5): lower grid resolution, fewer pressure iterations or bounces on mobile, or when the adapter reports low limits.

### 7.3 Hosting and headers

- If the demos use **WASM threads** (pthreads / `SharedArrayBuffer`), the pages need `Cross-Origin-Opener-Policy` and `Cross-Origin-Embedder-Policy` headers. **GitHub Pages cannot set custom headers; Cloudflare Pages and Netlify can.**
- Recommendation: start **without** WASM threads, since the heavy work runs on the GPU (after moving cloud noise generation to the GPU, §6.3). Host on Cloudflare Pages so that threads remain an option later.
- Use a custom domain (e.g. `yourname.dev`) for a professional impression.

### 7.4 Single source of truth for CV data

- Store experience, skills and projects as structured content in **Astro content collections** (Markdown or YAML with a schema).
- The website renders from it. A small script (e.g. Astro page + Playwright "print to PDF", or a Typst template) produces the PDF CV from the same data, so the site and PDF never drift apart.

### 7.5 Quality bar

- Lighthouse performance ≥ 90 on pages without a running demo, and accessible markup (semantic HTML, contrast, keyboard navigation).
- Dark/light theme, mobile-responsive layout, and Open Graph meta tags for nice link previews on LinkedIn.
- Optional privacy-friendly analytics (e.g. Plausible or Cloudflare Web Analytics), with no cookie banner needed.

---

## 8. Build, CI and Deployment

### 8.1 Dependency management (hybrid)

| Dependency | Desktop | Web |
|---|---|---|
| glm, nlohmann_json, stb, spdlog, imgui (docking), tinyobjloader | Conan | Conan with an Emscripten profile (header-only or pure C++; build with `--build=missing`) |
| glfw, glew | Conan | not used (Emscripten platform layer instead) |
| glslang, spirv-cross | Conan (runtime hot reload + build tool) | build tool only (host profile) |
| WebGPU headers / implementation | Dawn via FetchContent (optional native WebGPU backend) | `emdawnwebgpu` Emscripten port |
| Tint or Naga | build tool, FetchContent / CI install | same |
| Emscripten | — | `emsdk`, pinned version |

- Pin Conan dependency versions with a **lockfile** (EasyOpenGL currently uses version ranges, which makes builds non-reproducible).
- Replace EasyOpenGL's `build_linux.sh` / `buid_windows.sh` with **CMake presets**: `desktop-debug`, `desktop-release`, `web-debug`, `web-release`, each pointing to the matching Conan-generated toolchain.

### 8.2 Pipelines

| Pipeline | Steps |
|---|---|
| **darling-engine CI** | Build desktop (Linux GCC/Clang, Windows MSVC) → unit tests → compile every shader to both targets → Emscripten build of examples → (optional) headless native WebGPU image tests → `conan create` + upload to a Conan remote (or GitHub Packages / Artifactory free tier) |
| **showcases CI** | Resolve `darling-engine` from the remote → build desktop executables (attach to GitHub Releases) → Emscripten release build (`-O3`, `-flto`, `wasm-opt`) → upload `demos/<app>/` artifacts → trigger site deploy |
| **portfolio-site CI** | Fetch the latest demo artifacts → `astro build` → deploy to Cloudflare Pages |

- Pin the Emscripten version (via `emsdk` in CI) so builds are reproducible.
- Track **WASM size** per build and fail CI on large regressions.

---

## 9. Testing Strategy

- **Unit tests** (doctest or GoogleTest) for math, `PropertySystem` (JSON round-trip, std140 packing), resource management and the bind-group-to-GL mapping.
- **Cross-backend image tests:** render a fixed scene or simulation step on both backends into an offscreen texture, read it back, and compare it against golden images with a tolerance. This is the key safety net for the abstraction, and it makes a strong story on the Engine page.
- **Solver regression tests:** run N steps of the 3D smoke solver from a fixed initial state on both backends and compare the pressure/smoke buffers numerically. The old EasyOpenGL-based build can produce the first reference data.
- **Shader build checks:** every shader must cross-compile to both targets in CI, and reflected layouts must match the C++ uniform structs.
- **Manual browser matrix** before each site release: Chrome/Edge, Safari, Firefox, plus one mobile device.

---

## 10. Phased Roadmap

There is no deadline, but each phase ends in a usable, showable state.

### Phase 0: Foundations
- Write down the NDA-safe description of your automotive work.
- Collect content: CV data, project descriptions.
- **Record reference material from the existing builds** before anything changes: screenshots and videos (these become the website fallbacks) and, for 3D smoke, dumped buffers after N steps (solver regression reference). RealtimeSmokeSimulation must be built with its pinned EasyOpenGL submodule (`d55cdb1`); SimplePathTracer builds with its own submodules + system GLEW.
- Create `darling-engine`, `showcases` and `portfolio-site` repos: CMake presets, Conan profiles (desktop + Emscripten), lockfiles, clang-format, licence, CI skeletons.
- **Exit:** the three repos exist and build an empty app on desktop and web; reference media and data are recorded.

### Phase 1: Engine API and OpenGL backend
- Design the RHI headers (§5.2), including dynamic uniform offsets and limits/features queries, and write the API doc first.
- Run the shader-pipeline spikes (§6) and pick the approach. Implement runtime compilation + hot reload for desktop.
- Implement the OpenGL backend from scratch against the RHI, reusing ideas (not classes) from EasyOpenGL.
- Implement the GLFW platform layer, engine input enum and the `App` interface.
- Port the backend-independent parts: cameras, controls, `PropertySystem` (with uniform-block output), ImGui integration with docking.
- Write the examples: triangle, textured quad, compute-writes-texture, compute with per-dispatch dynamic offsets.
- **Exit:** the examples run on desktop through the new API; hot reload works.

### Phase 2: Port the showcases to the new API (desktop)
- **smoke3d first** (reference): migrate uniforms to a block (§6.1), pack SSBOs to ≤ 8 bindings, ping-pong bind groups instead of copy passes, 256-invocation workgroups, dynamic offsets for red-black iterations. Validate against the Phase 0 regression data.
- **smoke2d**: derive from the ported 3D solver (same pass structure, 2D indexing), replacing the unfinished 2D code.
- **pathtracer**: move to the engine, make the image resolution follow the window/canvas, port the ImGui panel to `PropertySystem` + JSON presets, async image export.
- **cloud**: switch noise textures to filterable formats; move Worley/FBM generation to compute shaders (or bake defaults).
- **Exit:** all four showcases run on desktop with feature parity to the old versions. Archive the old repos with README pointers.

### Phase 3: WebGPU backend and web platform
- Implement the WebGPU backend, either natively against Dawn first for easier debugging or directly via Emscripten.
- Implement the Emscripten platform layer (async init, canvas, input incl. touch, resize).
- Get the examples running in the browser, then cloud (simplest, fragment-only), path tracer, smoke2d, smoke3d.
- Add cross-backend image tests and solver regression tests on both backends.
- Expose `PropertySystem` parameters through embind.
- **Exit:** all four showcases run in Chrome from a minimal HTML shell.

### Phase 4: Portfolio website
- Set up the Astro project, design system/theme, content collections and all sections (§7.1).
- Add the `DemoCanvas` island with lazy loading, capability detection, fallback videos and HTML parameter controls.
- Write the showcase detail pages and the darling-engine architecture write-up.
- Generate the PDF CV from the shared data.
- **Exit:** the site is deployed on a custom domain with live demos.

> Optional reordering: Phase 4's static parts (everything except live demos) can run in parallel with Phases 1–3, using the fallback videos recorded in Phase 0. The site can then go online early and the demos switch on when ready.

### Phase 5: Polish and outreach
- Performance tuning (WASM size, quality presets, mobile), accessibility pass and browser matrix.
- READMEs with GIFs, architecture diagrams and build instructions for all repos.
- Optional: a blog post or detailed write-up per showcase, which is great content for applications and LinkedIn.
- **Exit:** a link you can confidently put at the top of every application.

---

## 11. Risks and Mitigations

| Risk | Impact | Mitigation |
|---|---|---|
| RHI abstraction leaks GL-isms and blocks the WebGPU port | High | Design WebGPU-shaped from day one; build the native WebGPU backend early to validate |
| Shader cross-compilation edge cases (bindings, built-ins, std140 vs WGSL layout) | Medium | Spike in Phase 1; reflection-based validation; CI compiles every shader to both targets |
| Uniform migration silently breaks parameters (wrong offsets, `bool`/`vec3` alignment) | Medium | Reflection-checked `PropertySystem` layout; unit tests for packing |
| 3D smoke exceeds WebGPU default limits (storage buffers, binding size, workgroup size) | Medium | Buffer packing, ping-pong bind groups, 256-invocation workgroups, resolution caps from queried limits |
| Solver behaves differently after porting (barriers, ping-pong, red-black ordering) | Medium | Phase 0 reference dumps; numeric regression tests on both backends |
| Missing float32 filtering on the web (cloud noise) | Low | 16-bit / 8-bit filterable formats; optional feature request |
| Hybrid dependency setup (Conan + FetchContent + emsdk ports) becomes fragile | Medium | Lockfiles, pinned emsdk and Dawn revisions, CMake presets as the only entry point, CI on every push |
| Browsers without WebGPU (some mobile, older versions) | Medium | Capability detection + video fallback + desktop downloads |
| Demo performance on weak or mobile GPUs | Medium | Quality presets chosen from adapter limits; adjustable resolution |
| Large WASM downloads slow the site | Low–Med | Lazy loading on click, `-O3 -flto`, `wasm-opt`, Brotli compression, size budgets in CI |
| Scope creep (the engine becomes the project) | High | Phase exit criteria; only build engine features the four showcases need |
| NDA issues with automotive content | High | High-level wording, no proprietary visuals; have it reviewed if unsure |

---

## 12. Definition of Done

- [ ] `darling-engine` builds for desktop (OpenGL) and web (WebGPU) from one codebase, with docs, examples, Conan package and CI; desktop debug builds support shader hot reload.
- [ ] smoke3d, smoke2d, cloud and pathtracer (in `showcases`) run natively and in the browser with comparable output, verified by image and solver regression tests.
- [ ] The portfolio site (`portfolio-site`) is live on a custom domain, covering profile, experience, skills, showcases with live demos and fallbacks, hobby projects, contact and the PDF CV.
- [ ] EasyOpenGL, RealtimeSmokeSimulation and SimplePathTracer are archived with pointers to the new repos.
- [ ] Every repository has a polished README with visuals and build instructions.
