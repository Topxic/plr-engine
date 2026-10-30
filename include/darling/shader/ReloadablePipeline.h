#pragma once

#include "darling/shader/ReloadableShader.h"

namespace darling::shader {

/// A compute pipeline that follows its shader file (and includes) while the app runs. When a
/// reload fails the previous pipeline stays active and the error is logged.
class ReloadableComputePipeline {
public:
    ReloadableComputePipeline(rhi::Device& device, std::filesystem::path path,
                              std::vector<std::filesystem::path> includeDirs,
                              std::vector<rhi::BindGroupLayout*> layouts);

    rhi::ComputePipeline& pipeline() { return *pipeline_; }
    const std::vector<BlockInfo>& blocks() const { return shader_.blocks(); }
    uint32_t version() const { return version_; }

    /// Hot-reload check; call once per frame (desktop debug). True if the pipeline was replaced.
    bool update();

private:
    bool build();

    rhi::Device& device_;
    ReloadableShader shader_;
    std::vector<rhi::BindGroupLayout*> layouts_;
    std::unique_ptr<rhi::ComputePipeline> pipeline_;
    uint32_t version_ = 0;
};

class ReloadableRenderPipeline {
public:
    /// `base` supplies everything except the shader modules (layouts, vertex buffers, formats).
    ReloadableRenderPipeline(rhi::Device& device, std::filesystem::path vertexPath,
                             std::filesystem::path fragmentPath,
                             std::vector<std::filesystem::path> includeDirs,
                             rhi::RenderPipelineDesc base);

    rhi::RenderPipeline& pipeline() { return *pipeline_; }
    const std::vector<BlockInfo>& fragmentBlocks() const { return fragment_.blocks(); }
    uint32_t version() const { return version_; }
    bool update();

private:
    bool build();

    rhi::Device& device_;
    ReloadableShader vertex_, fragment_;
    rhi::RenderPipelineDesc base_;
    std::unique_ptr<rhi::RenderPipeline> pipeline_;
    uint32_t version_ = 0;
};

} // namespace darling::shader
