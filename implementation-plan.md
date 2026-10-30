# Implementation Plan: Interactive Portfolio & Cross-Platform Graphics Engine

## 1. Goals

1. **Portfolio website**: an English-only, static, fast site that presents your profile, professional experience (computer graphics, automotive computer vision, pre-development), skills and hobby projects, with a downloadable PDF CV.
2. **Live showcases**: the 2D/3D grid-based smoke simulation and the compute-shader ray tracer run interactively in the browser.
3. **Reusable engine**: one engine repository with a backend-agnostic rendering API. It has two backends:
   - **OpenGL 4.3+** for native desktop builds
   - **WebGPU** for the web, via Emscripten / WebAssembly

   The same application code compiles for both targets.

There is no hard deadline, so the plan favours a clean architecture over shortcuts. It is still ordered so that something presentable exists early.

### Decisions made

| Topic | Decision |
|---|---|
| Rendering backends | OpenGL (desktop) + WebGPU (web) behind one engine API |
| Web toolchain | C++ → WebAssembly via Emscripten |
| Website framework | Astro (static site, demos as lazy-loaded islands) |
| Site language | English only |
| Timeline | No hard deadline; phased delivery |

### Assumptions to confirm

- The existing code is **C++** (C++17 or newer) and builds with **CMake**. If not, Phase 1 includes migrating to CMake.
- Hosting is a free static host (GitHub Pages or Cloudflare Pages). See §6.3 for why the choice matters.
- Your employer's NDA allows you to describe your automotive work only at a high level. The site never shows proprietary code, data or screenshots.

---

## 2. Why WebGPU on the Web (and Not WebGL2)

- **WebGL2 has no compute shaders.** Both showcases depend on compute: the fluid solver's advection, pressure projection and divergence steps, and the ray tracer itself. With WebGL2, every compute pass would have to be rewritten as a fragment-shader-plus-framebuffer trick.
- WebGPU supports compute shaders, storage buffers and storage textures natively, so your algorithms port almost one-to-one.
- WebGPU is the modern API. Having an engine that targets it is a strong signal for graphics roles.
- Browser support is broad but not universal. Every demo needs a fallback (§6.2).

---

## 3. Repository Structure

Use three repositories with a clear direction of dependency: the apps depend on the engine, and the site consumes build artifacts from the apps.

```
gfx-engine/                  # the engine (library)
├── CMakeLists.txt
├── cmake/                   # toolchain helpers, Emscripten presets, shader compile rules
├── include/engine/          # public API (backend-agnostic)
│   ├── rhi/                 # Device, Buffer, Texture, Pipeline, BindGroup, CommandEncoder...
│   ├── platform/            # Window, Input, Time, FileSystem, App/main loop
│   └── util/                # math, logging, assertions
├── src/
│   ├── rhi/opengl/          # OpenGL 4.3+ backend
│   ├── rhi/webgpu/          # WebGPU backend
│   ├── platform/glfw/       # desktop window/input
│   └── platform/web/        # Emscripten canvas/input/main loop
├── shaders/common/          # shared shader includes
├── tools/shaderc/           # build-time shader cross-compilation
├── examples/                # triangle, compute-to-texture, textured quad
└── tests/                   # unit tests + cross-backend image tests

showcases/                   # applications (one repo, several apps)
├── CMakeLists.txt           # pulls gfx-engine via FetchContent or a git submodule
├── smoke/                   # 2D + 3D grid fluid solver
├── raytracer/               # compute-shader ray tracer
└── web/                     # per-app HTML shells / JS glue for embedding

portfolio-site/              # Astro website
├── src/pages/ components/ content/
└── public/demos/<app>/      # .wasm + .js + assets, published by CI from showcases
```

**Why separate repos:** Recruiters can open `gfx-engine` and immediately see a focused, well-documented library. Combining the apps in one repo keeps their shared CI simple. A monorepo is also acceptable if you prefer less overhead; the internal layout stays the same.

---

## 4. Engine Architecture

### 4.1 Layers

```
 Application (smoke, raytracer)
        │  uses only engine/ public headers
 ┌──────┴────────────────────────────┐
 │  Engine core: App loop, resources, │
 │  camera, math, ImGui integration   │
 ├───────────────┬───────────────────┤
 │  RHI (abstract rendering API)      │
 ├───────────────┼───────────────────┤
 │ OpenGL backend│  WebGPU backend   │
 ├───────────────┼───────────────────┤
 │ GLFW platform │ Emscripten platform│
 └───────────────┴───────────────────┘
```

### 4.2 RHI design principle: shape it like WebGPU

Design the abstract API around **explicit pipelines, bind groups and command encoders**, which is the WebGPU and Vulkan model. Mapping that model onto OpenGL is straightforward. Going the other way does not work well: GL's global state machine cannot be retrofitted onto WebGPU's immutable pipeline objects.

Your existing OpenGL abstraction will therefore be **refactored, not wrapped**. Plan for that work.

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
| `CommandEncoder`, `RenderPass`, `ComputePass` | same | recorded command list replayed immediately, or executed eagerly |
| `Surface` / swapchain | canvas context | default framebuffer |

Rules that keep both backends sane:

- Bindings are referenced as **(group, binding)** everywhere. The GL backend maps these to flat binding indices with a fixed scheme, for example `index = group * 16 + binding`.
- Synchronisation is **implicit at pass boundaries**. The GL backend inserts `glMemoryBarrier` between compute and render passes based on declared resource usage.
- Resources are created with **usage flags** up front, as WebGPU requires. GL ignores most of them.
- Expose a `Limits` / `Features` query. Apps adapt to device limits (workgroup size, storage-buffer count, texture formats) instead of assuming desktop GL limits.

### 4.3 Platform layer

| Concern | Desktop | Web |
|---|---|---|
| Window/surface | GLFW | HTML `<canvas>` (selector passed from JS) |
| Main loop | `while (!shouldClose)` | `emscripten_set_main_loop` / `requestAnimationFrame` |
| Input | GLFW callbacks | Emscripten HTML5 event API (mouse, touch, keyboard) |
| File/assets | filesystem | `--preload-file` / `--embed-file`, or async fetch for large assets |
| Device init | synchronous | **asynchronous** (adapter/device requests are async). The `App` API must support an async startup phase. |
| Resize / DPI | framebuffer callbacks | `ResizeObserver` + `devicePixelRatio` |

Expose a small `App` interface (`onInit`, `onUpdate(dt)`, `onRender`, `onResize`, `onEvent`). Each platform then owns the loop, and app code never sees the difference.

### 4.4 WebGPU implementation details

- Use **Dawn's Emscripten bindings (`emdawnwebgpu`)** with the standard `webgpu.h` C API. Emscripten's older built-in `-sUSE_WEBGPU` path is deprecated. Verify the current recommended flag when you start.
- **Optional but valuable:** also build the WebGPU backend natively against Dawn or wgpu-native. You can then debug the WebGPU path on desktop with native tools and run cross-backend image tests in CI without a browser.

### 4.5 UI / parameter controls

- Integrate **Dear ImGui** in the engine. It ships both OpenGL3 and WebGPU backends, so the debug and parameter UI is identical on desktop and web.
- On the website, also expose a few key parameters through **embind**, such as viscosity, resolution and samples per pixel. Styled HTML controls around the canvas then look polished and work on touch devices. ImGui can be hidden behind an "Advanced" toggle.

---

## 5. Shader Strategy

This is the hardest cross-backend problem. OpenGL consumes GLSL and WebGPU consumes WGSL.

**Recommended pipeline (build time, via CMake custom commands):**

```
GLSL 450 source (your existing shaders, Vulkan-style layout qualifiers)
   └─ glslang ──► SPIR-V
                    ├─ SPIRV-Cross ──► GLSL 430 core   (OpenGL backend)
                    └─ Tint or Naga ──► WGSL           (WebGPU backend)
```

- You keep writing GLSL, so existing shaders migrate with modest edits: add explicit `layout(set=, binding=)` qualifiers and remove GL-only built-ins.
- Generated shaders are embedded as C++ string headers. No runtime compilation dependency ships to the web.
- Use **reflection** (SPIRV-Cross or Tint) to auto-generate or validate bind-group layouts. This catches mismatches between app code and shaders at build time.

Alternatives to evaluate in Phase 1 with a one-day spike each:

- **WGSL as the source language**, with Naga generating GLSL. This is simpler, but your existing shaders would need porting.
- **Slang**, which targets both GLSL and WGSL from one modern language. It is the most elegant option but adds a newer, larger dependency.

### Known WebGPU constraints to design around

- **Float32 texture filtering is optional** (the `float32-filterable` feature). Smoke advection usually relies on hardware trilinear sampling. Use `rgba16float` for velocity and density, or do manual interpolation in the shader.
- **Storage-texture formats are limited**, and read-write storage textures are allowed only for a few formats. Prefer **ping-pong textures** (read from A, write to B) for the solver iterations. This is clean on both backends anyway.
- **Default limits** (workgroup invocations, storage buffers per stage, maximum buffer size) are lower than typical desktop GL limits. Request higher limits only if the adapter offers them, and query them at startup.
- WebGPU has no geometry shaders and no `glMapBuffer`-style synchronous readback. Readbacks are async. This mostly affects debugging and tests.

---

## 6. Website (Astro)

### 6.1 Content and pages

| Section | Content |
|---|---|
| **Hero** | Name, title (e.g. "Software Engineer: Computer Graphics & Computer Vision"), one-line pitch, a live but lightweight background visual (optional, see performance notes), CTA buttons (Projects, CV PDF, Contact) |
| **About** | Short narrative: graphics specialisation, about 2 years in automotive CV and pre-development, what you're looking for |
| **Experience** | Timeline: role, company, period, focus areas, technologies, outcomes (NDA-safe wording) |
| **Skills** | Grouped (Graphics APIs, GPU compute, CV, languages, tooling), linked to the projects that demonstrate each one rather than shown as percentage bars |
| **Showcases** | One card per project → detail page with live demo, technical write-up (algorithms, architecture diagram, challenges), and GitHub link |
| **Engine** | Architecture page: backend abstraction, shader pipeline, cross-backend testing. This is a portfolio piece in its own right. |
| **Hobby projects** | Smaller projects in a lighter format |
| **Contact** | Email, LinkedIn, GitHub. No contact form needed for a static site. |
| **CV (PDF)** | Downloadable, generated from the same content source (see §6.4) |

### 6.2 Demo integration

- Each demo is an Astro **island component** (`<DemoCanvas app="smoke" />`), loaded with `client:visible` or on an explicit **"Launch demo" click**. WASM and assets are never downloaded on initial page load.
- Before loading anything, check `navigator.gpu` and request an adapter.
  - **If WebGPU is available:** load the `.js` glue and `.wasm`, and show a progress indicator.
  - **If WebGPU is unavailable:** show a looping video or GIF of the demo, a short "your browser doesn't support WebGPU" note, and a link to the desktop build or GitHub.
- Pass the canvas element into the Emscripten module so several demos can coexist on one page. Destroy the module when navigating away to free GPU memory.
- Provide sensible **default quality presets** (lower grid resolution or samples on mobile, or when the adapter reports low limits).

### 6.3 Hosting and headers

- If the demos use **WASM threads** (pthreads / `SharedArrayBuffer`), the pages need `Cross-Origin-Opener-Policy` and `Cross-Origin-Embedder-Policy` headers. **GitHub Pages cannot set custom headers; Cloudflare Pages and Netlify can.**
- Recommendation: start **without** WASM threads, since the heavy work runs on the GPU anyway. Host on Cloudflare Pages so that threads remain an option later.
- Use a custom domain (e.g. `yourname.dev`) for a professional impression.

### 6.4 Single source of truth for CV data

- Store experience, skills and projects as structured content in **Astro content collections** (Markdown or YAML with a schema).
- The website renders from it. A small script (e.g. Astro page + Playwright "print to PDF", or a Typst template) produces the PDF CV from the same data, so the site and PDF never drift apart.

### 6.5 Quality bar

- Lighthouse performance ≥ 90 on pages without a running demo, and accessible markup (semantic HTML, contrast, keyboard navigation).
- Dark/light theme, mobile-responsive layout, and Open Graph meta tags for nice link previews on LinkedIn.
- Optional privacy-friendly analytics (e.g. Plausible or Cloudflare Web Analytics), with no cookie banner needed.

---

## 7. Build, CI and Deployment

| Pipeline | Steps |
|---|---|
| **gfx-engine CI** | Build desktop (Linux GCC/Clang, Windows MSVC) → run unit tests → build Emscripten target → (optional) run headless native WebGPU image tests |
| **showcases CI** | Build desktop executables (attach to GitHub Releases) → Emscripten release build (`-O3`, `-flto`, `wasm-opt`) → upload `public/demos/<app>/` artifacts → trigger site deploy |
| **portfolio-site CI** | Fetch the latest demo artifacts → `astro build` → deploy to Cloudflare Pages |

- Use **CMake presets**: `desktop-debug`, `desktop-release`, `web-debug`, `web-release`.
- Pin the Emscripten version (e.g. via `emsdk` in CI) so builds are reproducible.
- Track **WASM size** per build and fail CI on large regressions.

---

## 8. Testing Strategy

- **Unit tests** (doctest or GoogleTest) for math, resource management and the bind-group-to-GL mapping.
- **Cross-backend image tests:** render a fixed scene or simulation step on both backends into an offscreen texture, read it back, and compare it against golden images with a tolerance. This is the key safety net for the abstraction, and it makes a strong story on the Engine page.
- **Shader build checks:** every shader must cross-compile to both targets in CI.
- **Manual browser matrix** before each site release: Chrome/Edge, Safari, Firefox, plus one mobile device.

---

## 9. Phased Roadmap

There is no deadline, but each phase ends in a usable, showable state.

### Phase 0: Foundations
- Write down the NDA-safe description of your automotive work.
- Collect content: CV data, project descriptions, screenshots and recordings from the existing desktop builds (these become the fallback videos).
- Set up the repositories, CMake presets, formatting (clang-format) and licence.
- **Exit:** repos exist, the current OpenGL projects still build from the new structure.

### Phase 1: Engine API and OpenGL backend refactor
- Design the RHI headers (§4.2) and write the API doc first.
- Run the shader-pipeline spikes (§5) and pick the approach.
- Port your existing OpenGL abstraction onto the new RHI as the OpenGL backend.
- Implement the platform layer for GLFW and the `App` interface.
- Write the examples: triangle, textured quad, compute-writes-texture.
- **Exit:** the examples run on desktop through the new API.

### Phase 2: Port the showcases to the new API (desktop)
- Port the smoke sim (2D first, then 3D) and the ray tracer to the RHI, using ping-pong textures and WebGPU-compatible formats and limits from the start.
- Integrate Dear ImGui.
- **Exit:** both showcases run on desktop with feature parity to the old versions.

### Phase 3: WebGPU backend and web platform
- Implement the WebGPU backend, either natively against Dawn first for easier debugging or directly via Emscripten.
- Implement the Emscripten platform layer (async init, canvas, input, resize).
- Get the examples running in the browser, then the 2D smoke, 3D smoke and ray tracer.
- Add cross-backend image tests.
- **Exit:** all three showcases run in Chrome from a minimal HTML shell.

### Phase 4: Portfolio website
- Set up the Astro project, design system/theme, content collections and all sections (§6.1).
- Add the `DemoCanvas` island with lazy loading, capability detection and fallback.
- Write the showcase detail pages and the Engine architecture write-up.
- Generate the PDF CV from the shared data.
- **Exit:** the site is deployed on a custom domain with live demos.

> Optional reordering: Phase 4's static parts (everything except live demos) can run in parallel with Phases 1–3, using the fallback videos. The site can then go online early and the demos switch on when ready.

### Phase 5: Polish and outreach
- Performance tuning (WASM size, quality presets, mobile), accessibility pass and browser matrix.
- READMEs with GIFs, architecture diagrams and build instructions for all repos.
- Optional: a blog post or detailed write-up per showcase, which is great content for applications and LinkedIn.
- **Exit:** a link you can confidently put at the top of every application.

---

## 10. Risks and Mitigations

| Risk | Impact | Mitigation |
|---|---|---|
| RHI abstraction leaks GL-isms and blocks the WebGPU port | High | Design WebGPU-shaped from day one; build the native WebGPU backend early to validate |
| Shader cross-compilation edge cases (bindings, built-ins, formats) | Medium | Spike in Phase 1; reflection-based validation; CI compiles every shader to both targets |
| Missing float32 filtering or storage formats on the web | Medium | `rgba16float` + ping-pong; query features and choose formats at runtime |
| Browsers without WebGPU (some mobile, older versions) | Medium | Capability detection + video fallback + desktop downloads |
| Demo performance on weak or mobile GPUs | Medium | Quality presets chosen from adapter limits; adjustable resolution |
| Large WASM downloads slow the site | Low–Med | Lazy loading on click, `-O3 -flto`, `wasm-opt`, Brotli compression, size budgets in CI |
| Scope creep (the engine becomes the project) | High | Phase exit criteria; only build engine features the two showcases need |
| NDA issues with automotive content | High | High-level wording, no proprietary visuals; have it reviewed if unsure |

---

## 11. Definition of Done

- [ ] `gfx-engine` builds for desktop (OpenGL) and web (WebGPU) from one codebase, with docs, examples and CI.
- [ ] Smoke (2D and 3D) and the ray tracer run natively and in the browser with comparable output, verified by image tests.
- [ ] The portfolio site is live on a custom domain, covering profile, experience, skills, showcases with live demos and fallbacks, hobby projects, contact and the PDF CV.
- [ ] Every repository has a polished README with visuals and build instructions.
