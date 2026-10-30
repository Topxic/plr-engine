#include "darling/shader/ReloadablePipeline.h"

#include <cstdio>

namespace darling::shader {

ReloadableComputePipeline::ReloadableComputePipeline(rhi::Device& device,
                                                     std::filesystem::path path,
                                                     std::vector<std::filesystem::path> includeDirs,
                                                     std::vector<rhi::BindGroupLayout*> layouts)
    : device_(device), shader_(device, std::move(path), std::move(includeDirs)),
      layouts_(std::move(layouts)) {
    if (!build()) throw std::runtime_error("compute pipeline link failed");
}

bool ReloadableComputePipeline::build() {
    try {
        rhi::ComputePipelineDesc desc;
        desc.compute = &shader_.module();
        desc.bindGroupLayouts = layouts_;
        pipeline_ = device_.createComputePipeline(desc);
        ++version_;
        return true;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[darling:shader] pipeline build failed: %s\n", e.what());
        return false;
    }
}

bool ReloadableComputePipeline::update() {
    if (!shader_.needsReload()) return false;
    return shader_.reload() && build();
}

ReloadableRenderPipeline::ReloadableRenderPipeline(rhi::Device& device,
                                                   std::filesystem::path vertexPath,
                                                   std::filesystem::path fragmentPath,
                                                   std::vector<std::filesystem::path> includeDirs,
                                                   rhi::RenderPipelineDesc base)
    : device_(device), vertex_(device, std::move(vertexPath), includeDirs),
      fragment_(device, std::move(fragmentPath), includeDirs), base_(std::move(base)) {
    if (!build()) throw std::runtime_error("render pipeline link failed");
}

bool ReloadableRenderPipeline::build() {
    try {
        rhi::RenderPipelineDesc desc = base_;
        desc.vertex = &vertex_.module();
        desc.fragment = &fragment_.module();
        pipeline_ = device_.createRenderPipeline(desc);
        ++version_;
        return true;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[darling:shader] pipeline build failed: %s\n", e.what());
        return false;
    }
}

bool ReloadableRenderPipeline::update() {
    bool reloaded = false;
    // Either stage may have changed; check both so each watcher is drained.
    const bool v = vertex_.needsReload(), f = fragment_.needsReload();
    if (v) reloaded |= vertex_.reload();
    if (f) reloaded |= fragment_.reload();
    return reloaded && build();
}

} // namespace darling::shader
