#pragma once

#include "plr/rhi/Pipeline.h"

#include <array>
#include <span>

namespace plr::rhi {

/// Records compute dispatches. Obtained from CommandEncoder::beginComputePass; call end().
class ComputePass {
public:
    virtual ~ComputePass() = default;
    virtual void setPipeline(ComputePipeline& pipeline) = 0;
    /// `dynamicOffsets` has one entry per layout entry with hasDynamicOffset, in binding order.
    /// GL maps this to glBindBufferRange; the red-black solver uses it for per-dispatch params.
    virtual void setBindGroup(uint32_t group, BindGroup& bg,
                              std::span<const uint32_t> dynamicOffsets = {}) = 0;
    /// Number of workgroups per axis (not invocations): ceil(size / local_size).
    virtual void dispatch(uint32_t x, uint32_t y = 1, uint32_t z = 1) = 0;
    /// The same with the three numbers read from `counts` when the GPU gets there, so that an earlier
    /// dispatch can decide them. The buffer needs BufferUsage::Indirect and must not be bound for
    /// writing in this dispatch.
    virtual void dispatchIndirect(Buffer& counts, uint64_t offset = 0) = 0;
    virtual void end() = 0;
};

struct ColorAttachment {
    Texture* target = nullptr; // nullptr = surface's current texture
    LoadOp loadOp = LoadOp::Clear;
    std::array<float, 4> clearValue{0, 0, 0, 1};
    uint32_t depthSlice = 0; // which slice of a 3D texture to render into
};

struct RenderPassDesc {
    std::vector<ColorAttachment> colorAttachments;
    Texture* depth = nullptr;
    LoadOp depthLoadOp = LoadOp::Clear;
    float clearDepth = 1.0f;
};

/// Records draws into the attachments of a RenderPassDesc. Call end() before submitting.
class RenderPass {
public:
    virtual ~RenderPass() = default;
    virtual void setPipeline(RenderPipeline& pipeline) = 0;
    virtual void setBindGroup(uint32_t group, BindGroup& bg,
                              std::span<const uint32_t> dynamicOffsets = {}) = 0;
    virtual void setVertexBuffer(uint32_t slot, Buffer& buffer, uint64_t offset = 0) = 0;
    virtual void setIndexBuffer(Buffer& buffer, IndexFormat format, uint64_t offset = 0) = 0;
    virtual void draw(uint32_t vertexCount, uint32_t instanceCount = 1, uint32_t firstVertex = 0,
                      uint32_t firstInstance = 0) = 0;
    virtual void drawIndexed(uint32_t indexCount, uint32_t instanceCount = 1,
                             uint32_t firstIndex = 0) = 0;
    virtual void end() = 0;
};

/// Synchronisation is implicit at pass boundaries; the GL backend inserts memory barriers
/// between dispatches/passes based on declared resource usage.
class CommandEncoder {
public:
    virtual ~CommandEncoder() = default;
    virtual std::unique_ptr<ComputePass> beginComputePass() = 0;
    virtual std::unique_ptr<RenderPass> beginRenderPass(const RenderPassDesc& desc) = 0;
    virtual void copyBufferToBuffer(Buffer& src, uint64_t srcOffset, Buffer& dst,
                                    uint64_t dstOffset, uint64_t size) = 0;
};

} // namespace plr::rhi
