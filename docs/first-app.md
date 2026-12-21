# Your first app

This walkthrough builds [`examples/first-app`](../examples/first-app): a compute shader writes an
animated pattern into a texture, a render pass draws it to the window, and an ImGui panel edits
its parameters. It touches each main part of the engine once. The same code runs on the desktop
(OpenGL 4.3+) and in the browser (WebGPU).

Build and run it after the steps in the [README](../README.md#build):

```
cmake --build --preset desktop-release --target first-app
build/desktop-release/examples/first-app
```

## The pieces

| Part | Header | Role in the app |
| --- | --- | --- |
| `platform::App`, `platform::run` | `plr/platform/App.h` | Owns the main loop and calls your `onInit`, `onUpdate`, `onRender`, `onGui` |
| `rhi::Device` | `plr/rhi/Device.h` | Creates buffers, textures, bind groups and pipelines; submits work |
| `CommandEncoder`, passes | `plr/rhi/Commands.h` | Records compute and render passes |
| `ReloadableComputePipeline`, `ReloadableRenderPipeline` | `plr/shader/ReloadablePipeline.h` | Pipelines from GLSL files; recompile when the files change (desktop) |
| `core::PropertySystem` | `plr/core/PropertySystem.h` | Named parameters; fill a shader's uniform block by member name |
| `ui::propertyPanel` | `plr/ui/Gui.h` | One ImGui widget per property |

## 1. The app and its lifecycle

An app derives from `platform::App` and is handed to `platform::run`, which never returns until
the window closes. The platform calls, in order:

1. `onInit(device)` once the GPU device exists. On the web this happens asynchronously after
   the page loads, so create every GPU resource here and not in a constructor.
2. Each frame: `onUpdate(dt, input)`, then `onRender()`, then `onGui()`.
3. `onResize(width, height)` when the window changes size, and `onShutdown()` at the end.

```cpp
int main() {
    platform::AppConfig config;
    config.title = "plr: first app";
    return platform::run(config, std::make_unique<FirstApp>());
}
```

## 2. Resources and the compute pipeline

The RHI follows WebGPU: usage flags are declared when a resource is created, and shaders see
resources through **bind groups** (the GLSL `set`) built against a **bind group layout**.

```cpp
td.usage = rhi::TextureUsage::Storage | rhi::TextureUsage::Sampled; // written by compute, read by render
pattern_ = device.createTexture(td);

computeLayout_ = device.createBindGroupLayout(
    {{{0, rhi::BindingType::UniformBuffer, S::Compute, false},
      {1, rhi::BindingType::StorageTexture, S::Compute, false, rhi::TextureDimension::D2,
       rhi::Format::RGBA8Unorm}}});
```

The layout's entries match the shader's bindings in
[`pattern.comp`](../examples/first-app/pattern.comp):

```glsl
layout(std140, set = 0, binding = 0) uniform Params { vec3 color; float scale; float speed; float time; };
layout(set = 0, binding = 1, rgba8) uniform writeonly image2D outImage;
```

`ReloadableComputePipeline` compiles the file (GLSL 450, `#include` allowed), reflects its blocks
and creates the pipeline. On the desktop, calling `update()` each frame recompiles it when the
file or one of its includes changes; a compile error is logged and the old pipeline stays.

## 3. The render pipeline

[`show.frag`](../examples/first-app/show.frag) samples the texture. Texture and sampler are
**separate bindings**, because WGSL has no combined sampler type:

```glsl
layout(set = 0, binding = 0) uniform texture2D pattern;
layout(set = 0, binding = 1) uniform sampler patternSampler;
... texture(sampler2D(pattern, patternSampler), uv)
```

`ReloadableRenderPipeline` takes a `RenderPipelineDesc` with everything except the shader modules:
bind group layouts, vertex buffer layouts (none here: [`show.vert`](../examples/first-app/show.vert)
makes a full-screen triangle from `gl_VertexIndex`) and the color formats.

## 4. Parameters

A `PropertySystem` holds named, typed, bounded values. `ui::propertyPanel` shows them, and
`writeToBlock` copies each one into a uniform block at the offset reflected from the shader, so
the C++ code never hard-codes the std140 layout:

```cpp
for (const auto& block : compute_->blocks()) {
    if (block.binding != 0) continue;
    std::vector<std::byte> bytes(block.alignedSize());   // WGSL rounds blocks up to 16 bytes
    for (const auto& problem : params_.writeToBlock(block, bytes))
        std::fprintf(stderr, "[first-app] %s\n", problem.c_str());
    device_->writeBuffer(*paramsBuffer_, 0, bytes);
}
```

If a shader member has no property, or the types disagree, `writeToBlock` returns a message
instead of writing garbage. Presets can be saved and loaded as JSON
(`PropertySystem::fromJsonFile`, `saveJsonFile`); the showcases keep theirs in `config/*.json`.

## 5. Recording work

Each frame, `onRender` records a compute pass and a render pass into one encoder and submits it.
Synchronisation between the passes is implicit: the OpenGL backend inserts the memory barrier,
WebGPU tracks it itself.

```cpp
auto cp = encoder->beginComputePass();
cp->setPipeline(compute_->pipeline());
cp->setBindGroup(0, *computeGroup_);
cp->dispatch((kSize + 7) / 8, (kSize + 7) / 8);       // local_size 8x8
cp->end();

pass.colorAttachments = {{nullptr, rhi::LoadOp::Clear, {0, 0, 0, 1}}}; // nullptr = the window
auto rp = encoder->beginRenderPass(pass);
...
device_->submit(*encoder);
```

To render into a texture instead (for a dockable scene window, see `ui::sceneViewport` and the
`viewer` example), pass a texture created with `TextureUsage::RenderTarget` as the target.

Reading results back to the CPU is always asynchronous (`readBufferAsync`, `readTextureAsync`):
the callback runs on a later frame, because WebGPU has no synchronous readback.

## 6. Input and UI

`onUpdate` receives the frame's `InputState`; key and mouse codes are engine enums, the same on
both platforms. Mouse events over ImGui windows are not forwarded. `onGui` runs between
`ImGui::NewFrame` and `ImGui::Render`, so any ImGui call works there.

## 7. Building for the web

The web build has no shader compiler at runtime. Shaders are compiled at build time to WGSL and
reflection JSON with `plr_add_web_shaders`, and preloaded into the wasm file system:

```cmake
if(EMSCRIPTEN)
    target_compile_definitions(first-app PRIVATE FIRST_APP_SHADERS="/shaders")
    plr_add_web_shaders(first-app MOUNT /shaders OUT ${CMAKE_CURRENT_BINARY_DIR}/first-app-shaders
        SRC ${CMAKE_CURRENT_SOURCE_DIR}/first-app FILES pattern.comp show.vert show.frag)
    set_target_properties(first-app PROPERTIES SUFFIX ".html")
    target_link_options(first-app PRIVATE "SHELL:--shell-file ${PROJECT_SOURCE_DIR}/web/shell.html")
else()
    target_compile_definitions(first-app PRIVATE FIRST_APP_SHADERS="${CMAKE_CURRENT_SOURCE_DIR}/first-app")
endif()
```

The app code is unchanged: `ReloadableShader` loads `<file>.wgsl` and `<file>.json` on the web
and the GLSL source on the desktop. Build with the `web-release` preset (see the
[README](../README.md#web-build)) and serve `build/web-release/examples/` over HTTP.

Before you rely on a shader in the browser, check it the way the web build will:
`plr_add_shader_check` (README, Testing) runs it through GLSL 430 and Naga in `ctest`. The README
section "Writing shaders that work on both backends" lists the WGSL restrictions.

## Next steps

- `examples/viewer`: depth buffer, indexed drawing, camera controls, a scene in a dock window,
  transform gizmos.
- [showcases](https://github.com/Topxic/showcases): larger apps (fluid solvers, volumetric clouds,
  a path tracer) that use ping-pong bind groups, dynamic uniform offsets and 3D textures.
- `web/README.md`: what a page that embeds a web build can rely on.
