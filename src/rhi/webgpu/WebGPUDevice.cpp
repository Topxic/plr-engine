#include "WebGPUDevice.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace plr::rhi::webgpu {
namespace {

WGPUStringView sv(const char* s) { return WGPUStringView{s, WGPU_STRLEN}; }
WGPUStringView sv(const std::string& s) { return WGPUStringView{s.data(), s.size()}; }

WGPUTextureFormat toWGPU(Format f) {
    switch (f) {
    case Format::R8Unorm: return WGPUTextureFormat_R8Unorm;
    case Format::RG8Unorm: return WGPUTextureFormat_RG8Unorm;
    case Format::RGBA8Unorm: return WGPUTextureFormat_RGBA8Unorm;
    case Format::RGBA8UnormSrgb: return WGPUTextureFormat_RGBA8UnormSrgb;
    case Format::BGRA8Unorm: return WGPUTextureFormat_BGRA8Unorm;
    case Format::R16Float: return WGPUTextureFormat_R16Float;
    case Format::RGBA16Float: return WGPUTextureFormat_RGBA16Float;
    case Format::R32Float: return WGPUTextureFormat_R32Float;
    case Format::RG32Float: return WGPUTextureFormat_RG32Float;
    case Format::RGBA32Float: return WGPUTextureFormat_RGBA32Float;
    case Format::Depth24Plus: return WGPUTextureFormat_Depth24Plus;
    case Format::Depth32Float: return WGPUTextureFormat_Depth32Float;
    case Format::RGB32Float:
    case Format::Undefined: break;
    }
    return WGPUTextureFormat_Undefined;
}

WGPUVertexFormat toVertexFormat(Format f) {
    switch (f) {
    case Format::R32Float: return WGPUVertexFormat_Float32;
    case Format::RG32Float: return WGPUVertexFormat_Float32x2;
    case Format::RGB32Float: return WGPUVertexFormat_Float32x3;
    case Format::RGBA32Float: return WGPUVertexFormat_Float32x4;
    case Format::RGBA8Unorm: return WGPUVertexFormat_Unorm8x4;
    default: throw std::runtime_error("unsupported vertex format");
    }
}

WGPUShaderStage toStages(ShaderStage s) {
    WGPUShaderStage r = WGPUShaderStage_None;
    if (any(s & ShaderStage::Vertex)) r |= WGPUShaderStage_Vertex;
    if (any(s & ShaderStage::Fragment)) r |= WGPUShaderStage_Fragment;
    if (any(s & ShaderStage::Compute)) r |= WGPUShaderStage_Compute;
    return r;
}

WGPUBufferUsage toBufferUsage(BufferUsage u) {
    // Copy usages are always on: they cost nothing and avoid validation errors for readback.
    WGPUBufferUsage r = WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst;
    if (any(u & BufferUsage::Index)) r |= WGPUBufferUsage_Index;
    if (any(u & BufferUsage::Vertex)) r |= WGPUBufferUsage_Vertex;
    if (any(u & BufferUsage::Uniform)) r |= WGPUBufferUsage_Uniform;
    if (any(u & BufferUsage::Storage)) r |= WGPUBufferUsage_Storage;
    if (any(u & BufferUsage::Indirect)) r |= WGPUBufferUsage_Indirect;
    return r;
}

WGPUTextureViewDimension toViewDimension(TextureDimension d) {
    return d == TextureDimension::D3 ? WGPUTextureViewDimension_3D : WGPUTextureViewDimension_2D;
}

WGPUAddressMode toAddress(AddressMode m) {
    switch (m) {
    case AddressMode::Repeat: return WGPUAddressMode_Repeat;
    case AddressMode::MirrorRepeat: return WGPUAddressMode_MirrorRepeat;
    default: return WGPUAddressMode_ClampToEdge;
    }
}
WGPUFilterMode toFilter(FilterMode m) {
    return m == FilterMode::Nearest ? WGPUFilterMode_Nearest : WGPUFilterMode_Linear;
}

WGPUPrimitiveTopology toTopology(PrimitiveTopology t) {
    switch (t) {
    case PrimitiveTopology::TriangleStrip: return WGPUPrimitiveTopology_TriangleStrip;
    case PrimitiveTopology::LineList: return WGPUPrimitiveTopology_LineList;
    case PrimitiveTopology::PointList: return WGPUPrimitiveTopology_PointList;
    default: return WGPUPrimitiveTopology_TriangleList;
    }
}

// ---- resources ------------------------------------------------------------------------------

struct WebBuffer final : Buffer {
    WGPUBuffer buffer = nullptr;
    BufferDesc d;
    ~WebBuffer() override { if (buffer) wgpuBufferRelease(buffer); }
    uint64_t size() const override { return d.size; }
    BufferUsage usage() const override { return d.usage; }
};

struct WebTexture final : Texture {
    WGPUTexture texture = nullptr;
    WGPUTextureView view = nullptr;
    TextureDesc d;
    ~WebTexture() override {
        if (view) wgpuTextureViewRelease(view);
        if (texture) wgpuTextureRelease(texture);
    }
    const TextureDesc& desc() const override { return d; }
    uint64_t nativeHandle() const override { return reinterpret_cast<uint64_t>(view); }
};

struct WebSampler final : Sampler {
    WGPUSampler sampler = nullptr;
    ~WebSampler() override { if (sampler) wgpuSamplerRelease(sampler); }
};

struct WebShaderModule final : ShaderModule {
    WGPUShaderModule module = nullptr;
    ShaderStage stage_ = ShaderStage::None;
    ~WebShaderModule() override { if (module) wgpuShaderModuleRelease(module); }
    ShaderStage stage() const override { return stage_; }
};

struct WebBindGroupLayout final : BindGroupLayout {
    WGPUBindGroupLayout layout = nullptr;
    ~WebBindGroupLayout() override { if (layout) wgpuBindGroupLayoutRelease(layout); }
};

struct WebBindGroup final : BindGroup {
    WGPUBindGroup group = nullptr;
    ~WebBindGroup() override { if (group) wgpuBindGroupRelease(group); }
};

struct WebRenderPipeline final : RenderPipeline {
    WGPURenderPipeline pipeline = nullptr;
    ~WebRenderPipeline() override { if (pipeline) wgpuRenderPipelineRelease(pipeline); }
};

struct WebComputePipeline final : ComputePipeline {
    WGPUComputePipeline pipeline = nullptr;
    ~WebComputePipeline() override { if (pipeline) wgpuComputePipelineRelease(pipeline); }
};

// ---- passes -----------------------------------------------------------------------------------

struct WebComputePass final : ComputePass {
    WGPUComputePassEncoder pass;
    explicit WebComputePass(WGPUComputePassEncoder p) : pass(p) {}
    ~WebComputePass() override { if (pass) wgpuComputePassEncoderRelease(pass); }
    void setPipeline(ComputePipeline& p) override {
        wgpuComputePassEncoderSetPipeline(pass, static_cast<WebComputePipeline&>(p).pipeline);
    }
    void setBindGroup(uint32_t g, BindGroup& bg, std::span<const uint32_t> off) override {
        wgpuComputePassEncoderSetBindGroup(pass, g, static_cast<WebBindGroup&>(bg).group, off.size(),
                                           off.data());
    }
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override {
        wgpuComputePassEncoderDispatchWorkgroups(pass, x, y, z);
    }
    void dispatchIndirect(Buffer& counts, uint64_t offset) override {
        wgpuComputePassEncoderDispatchWorkgroupsIndirect(pass, static_cast<WebBuffer&>(counts).buffer, offset);
    }
    void end() override {
        wgpuComputePassEncoderEnd(pass);
    }
};

struct WebRenderPass final : RenderPass {
    WGPURenderPassEncoder pass;
    explicit WebRenderPass(WGPURenderPassEncoder p) : pass(p) {}
    ~WebRenderPass() override { if (pass) wgpuRenderPassEncoderRelease(pass); }
    void setPipeline(RenderPipeline& p) override {
        wgpuRenderPassEncoderSetPipeline(pass, static_cast<WebRenderPipeline&>(p).pipeline);
    }
    void setBindGroup(uint32_t g, BindGroup& bg, std::span<const uint32_t> off) override {
        wgpuRenderPassEncoderSetBindGroup(pass, g, static_cast<WebBindGroup&>(bg).group, off.size(),
                                          off.data());
    }
    void setVertexBuffer(uint32_t slot, Buffer& b, uint64_t offset) override {
        wgpuRenderPassEncoderSetVertexBuffer(pass, slot, static_cast<WebBuffer&>(b).buffer, offset,
                                             WGPU_WHOLE_SIZE);
    }
    void setIndexBuffer(Buffer& b, IndexFormat f, uint64_t offset) override {
        wgpuRenderPassEncoderSetIndexBuffer(
            pass, static_cast<WebBuffer&>(b).buffer,
            f == IndexFormat::Uint16 ? WGPUIndexFormat_Uint16 : WGPUIndexFormat_Uint32, offset,
            WGPU_WHOLE_SIZE);
    }
    void draw(uint32_t vc, uint32_t ic, uint32_t fv, uint32_t fi) override {
        wgpuRenderPassEncoderDraw(pass, vc, ic, fv, fi);
    }
    void drawIndexed(uint32_t count, uint32_t ic, uint32_t first) override {
        wgpuRenderPassEncoderDrawIndexed(pass, count, ic, first, 0, 0);
    }
    void end() override { wgpuRenderPassEncoderEnd(pass); }
};

struct WebCommandEncoder final : CommandEncoder {
    WGPUDevice device;
    WGPUCommandEncoder encoder;
    WGPUTextureView surfaceView;
    WebCommandEncoder(WGPUDevice d, WGPUTextureView surface) : device(d), surfaceView(surface) {
        WGPUCommandEncoderDescriptor desc = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
        encoder = wgpuDeviceCreateCommandEncoder(device, &desc);
    }
    ~WebCommandEncoder() override { if (encoder) wgpuCommandEncoderRelease(encoder); }

    std::unique_ptr<ComputePass> beginComputePass() override {
        WGPUComputePassDescriptor desc = WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
        return std::make_unique<WebComputePass>(wgpuCommandEncoderBeginComputePass(encoder, &desc));
    }

    std::unique_ptr<RenderPass> beginRenderPass(const RenderPassDesc& d) override {
        std::vector<WGPURenderPassColorAttachment> colors;
        for (const auto& c : d.colorAttachments) {
            WGPURenderPassColorAttachment a = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            a.view = c.target ? static_cast<WebTexture*>(c.target)->view : surfaceView;
            if (c.target && c.target->desc().dimension == TextureDimension::D3) a.depthSlice = c.depthSlice;
            a.loadOp = c.loadOp == LoadOp::Clear ? WGPULoadOp_Clear : WGPULoadOp_Load;
            a.storeOp = WGPUStoreOp_Store;
            a.clearValue = {c.clearValue[0], c.clearValue[1], c.clearValue[2], c.clearValue[3]};
            colors.push_back(a);
        }
        WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
        WGPURenderPassDescriptor desc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        desc.colorAttachmentCount = colors.size();
        desc.colorAttachments = colors.data();
        if (d.depth) {
            depth.view = static_cast<WebTexture*>(d.depth)->view;
            depth.depthLoadOp = d.depthLoadOp == LoadOp::Clear ? WGPULoadOp_Clear : WGPULoadOp_Load;
            depth.depthStoreOp = WGPUStoreOp_Store;
            depth.depthClearValue = d.clearDepth;
            desc.depthStencilAttachment = &depth;
        }
        return std::make_unique<WebRenderPass>(wgpuCommandEncoderBeginRenderPass(encoder, &desc));
    }

    void copyBufferToBuffer(Buffer& s, uint64_t so, Buffer& d, uint64_t dof, uint64_t n) override {
        wgpuCommandEncoderCopyBufferToBuffer(encoder, static_cast<WebBuffer&>(s).buffer, so,
                                             static_cast<WebBuffer&>(d).buffer, dof, n);
    }
};

void onError(WGPUDevice const*, WGPUErrorType type, WGPUStringView message, void*, void*) {
    std::fprintf(stderr, "[plr:webgpu] error %d: %.*s\n", int(type), int(message.length),
                 message.data);
}

// ---- device -----------------------------------------------------------------------------------

class WebGPUDeviceImpl final : public WebGPUDevice {
public:
    WebGPUDeviceImpl(WGPUInstance instance, WGPUDevice device, WGPUSurface surface,
                     WGPUTextureFormat format)
        : instance_(instance), device_(device), surface_(surface), format_(format) {
        wgpuInstanceAddRef(instance_);
        wgpuDeviceAddRef(device_);
        wgpuSurfaceAddRef(surface_);
        queue_ = wgpuDeviceGetQueue(device_);

        WGPULimits l = WGPU_LIMITS_INIT;
        if (wgpuDeviceGetLimits(device_, &l) == WGPUStatus_Success) {
            limits_.maxStorageBuffersPerShaderStage = l.maxStorageBuffersPerShaderStage;
            limits_.maxStorageBufferBindingSize = l.maxStorageBufferBindingSize;
            limits_.maxComputeInvocationsPerWorkgroup = l.maxComputeInvocationsPerWorkgroup;
            limits_.maxComputeWorkgroupSizeX = l.maxComputeWorkgroupSizeX;
            limits_.maxComputeWorkgroupSizeY = l.maxComputeWorkgroupSizeY;
            limits_.maxComputeWorkgroupSizeZ = l.maxComputeWorkgroupSizeZ;
            limits_.minUniformBufferOffsetAlignment = l.minUniformBufferOffsetAlignment;
            limits_.minStorageBufferOffsetAlignment = l.minStorageBufferOffsetAlignment;
            limits_.maxTextureDimension2D = l.maxTextureDimension2D;
            limits_.maxTextureDimension3D = l.maxTextureDimension3D;
        }
        features_.float32Filterable = wgpuDeviceHasFeature(device_, WGPUFeatureName_Float32Filterable);
    }

    ~WebGPUDeviceImpl() override {
        releaseSurfaceTexture();
        wgpuQueueRelease(queue_);
        wgpuSurfaceRelease(surface_);
        wgpuDeviceRelease(device_);
        wgpuInstanceRelease(instance_);
    }

    WGPUDevice nativeDevice() const override { return device_; }
    WGPUQueue nativeQueue() const override { return queue_; }
    WGPUTextureFormat surfaceFormat() const override { return format_; }
    WGPUTextureView surfaceView() const override { return surfaceView_; }

    void configureSurface(uint32_t width, uint32_t height) override {
        releaseSurfaceTexture();
        WGPUSurfaceConfiguration c = WGPU_SURFACE_CONFIGURATION_INIT;
        c.device = device_;
        c.format = format_;
        c.usage = WGPUTextureUsage_RenderAttachment;
        c.width = width;
        c.height = height;
        c.presentMode = WGPUPresentMode_Fifo;
        c.alphaMode = WGPUCompositeAlphaMode_Opaque;
        wgpuSurfaceConfigure(surface_, &c);
    }

    void beginFrame() override {
        releaseSurfaceTexture();
        WGPUSurfaceTexture st = WGPU_SURFACE_TEXTURE_INIT;
        wgpuSurfaceGetCurrentTexture(surface_, &st);
        if (st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal &&
            st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal)
            return;
        surfaceTexture_ = st.texture;
        surfaceView_ = wgpuTextureCreateView(st.texture, nullptr);
    }

    Backend backend() const override { return Backend::WebGPU; }
    const Limits& limits() const override { return limits_; }
    const Features& features() const override { return features_; }
    std::string gpuName() const override {
        WGPUAdapterInfo info = WGPU_ADAPTER_INFO_INIT;
        if (wgpuDeviceGetAdapterInfo(device_, &info) != WGPUStatus_Success) return "";
        std::string name;
        for (const WGPUStringView part : {info.vendor, info.architecture, info.device, info.description}) {
            if (!part.data || part.length == 0) continue;
            if (!name.empty()) name += ' ';
            name.append(part.data, part.length);
        }
        wgpuAdapterInfoFreeMembers(info);
        return name;
    }

    std::unique_ptr<Buffer> createBuffer(const BufferDesc& d) override {
        auto b = std::make_unique<WebBuffer>();
        b->d = d;
        WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
        desc.label = sv(d.label);
        desc.size = alignUp(d.size, 4);
        desc.usage = toBufferUsage(d.usage);
        b->buffer = wgpuDeviceCreateBuffer(device_, &desc);
        return b;
    }

    std::unique_ptr<Texture> createTexture(const TextureDesc& d) override {
        auto t = std::make_unique<WebTexture>();
        t->d = d;
        WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
        desc.label = sv(d.label);
        desc.dimension = d.dimension == TextureDimension::D3 ? WGPUTextureDimension_3D
                                                              : WGPUTextureDimension_2D;
        desc.size = {d.width, d.height, d.depth};
        desc.format = toWGPU(d.format);
        desc.mipLevelCount = d.mipLevels;
        desc.sampleCount = 1;
        desc.usage = WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc;
        if (any(d.usage & TextureUsage::Sampled)) desc.usage |= WGPUTextureUsage_TextureBinding;
        if (any(d.usage & TextureUsage::Storage)) desc.usage |= WGPUTextureUsage_StorageBinding;
        if (any(d.usage & TextureUsage::RenderTarget)) desc.usage |= WGPUTextureUsage_RenderAttachment;
        t->texture = wgpuDeviceCreateTexture(device_, &desc);
        t->view = wgpuTextureCreateView(t->texture, nullptr);
        return t;
    }

    std::unique_ptr<Sampler> createSampler(const SamplerDesc& d) override {
        auto s = std::make_unique<WebSampler>();
        WGPUSamplerDescriptor desc = WGPU_SAMPLER_DESCRIPTOR_INIT;
        desc.addressModeU = toAddress(d.addressU);
        desc.addressModeV = toAddress(d.addressV);
        desc.addressModeW = toAddress(d.addressW);
        desc.magFilter = toFilter(d.magFilter);
        desc.minFilter = toFilter(d.minFilter);
        desc.mipmapFilter = d.mipFilter == FilterMode::Nearest ? WGPUMipmapFilterMode_Nearest
                                                               : WGPUMipmapFilterMode_Linear;
        s->sampler = wgpuDeviceCreateSampler(device_, &desc);
        return s;
    }

    std::unique_ptr<ShaderModule> createShaderModule(const ShaderModuleDesc& d) override {
        if (d.wgsl.empty())
            throw std::runtime_error("WebGPU shader module '" + d.label + "' has no WGSL");
        auto m = std::make_unique<WebShaderModule>();
        m->stage_ = d.stage;
        WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
        wgsl.code = sv(d.wgsl);
        WGPUShaderModuleDescriptor desc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
        desc.nextInChain = &wgsl.chain;
        desc.label = sv(d.label);
        m->module = wgpuDeviceCreateShaderModule(device_, &desc);
        return m;
    }

    std::unique_ptr<BindGroupLayout> createBindGroupLayout(const BindGroupLayoutDesc& d) override {
        auto l = std::make_unique<WebBindGroupLayout>();
        std::vector<WGPUBindGroupLayoutEntry> entries;
        for (const auto& e : d.entries) {
            WGPUBindGroupLayoutEntry w = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
            w.binding = e.binding;
            w.visibility = toStages(e.visibility);
            switch (e.type) {
            case BindingType::UniformBuffer:
                w.buffer.type = WGPUBufferBindingType_Uniform;
                w.buffer.hasDynamicOffset = e.hasDynamicOffset;
                break;
            case BindingType::StorageBuffer:
                w.buffer.type = WGPUBufferBindingType_Storage;
                w.buffer.hasDynamicOffset = e.hasDynamicOffset;
                break;
            case BindingType::ReadOnlyStorageBuffer:
                w.buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
                w.buffer.hasDynamicOffset = e.hasDynamicOffset;
                break;
            case BindingType::SampledTexture:
                w.texture.sampleType = e.filterable ? WGPUTextureSampleType_Float
                                                    : WGPUTextureSampleType_UnfilterableFloat;
                w.texture.viewDimension = toViewDimension(e.textureDimension);
                break;
            case BindingType::StorageTexture:
                w.storageTexture.access = WGPUStorageTextureAccess_WriteOnly;
                w.storageTexture.format = toWGPU(e.storageFormat);
                w.storageTexture.viewDimension = toViewDimension(e.textureDimension);
                break;
            case BindingType::Sampler:
                w.sampler.type = e.filterable ? WGPUSamplerBindingType_Filtering
                                              : WGPUSamplerBindingType_NonFiltering;
                break;
            }
            entries.push_back(w);
        }
        WGPUBindGroupLayoutDescriptor desc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
        desc.entryCount = entries.size();
        desc.entries = entries.data();
        l->layout = wgpuDeviceCreateBindGroupLayout(device_, &desc);
        return l;
    }

    std::unique_ptr<BindGroup> createBindGroup(const BindGroupDesc& d) override {
        auto g = std::make_unique<WebBindGroup>();
        std::vector<WGPUBindGroupEntry> entries;
        for (const auto& e : d.entries) {
            WGPUBindGroupEntry w = WGPU_BIND_GROUP_ENTRY_INIT;
            w.binding = e.binding;
            if (e.buffer) {
                w.buffer = static_cast<WebBuffer*>(e.buffer)->buffer;
                w.offset = e.offset;
                w.size = e.size ? e.size : WGPU_WHOLE_SIZE;
            }
            if (e.texture) w.textureView = static_cast<WebTexture*>(e.texture)->view;
            if (e.sampler) w.sampler = static_cast<WebSampler*>(e.sampler)->sampler;
            entries.push_back(w);
        }
        WGPUBindGroupDescriptor desc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        desc.layout = static_cast<WebBindGroupLayout*>(d.layout)->layout;
        desc.entryCount = entries.size();
        desc.entries = entries.data();
        g->group = wgpuDeviceCreateBindGroup(device_, &desc);
        return g;
    }

    WGPUPipelineLayout makeLayout(const std::vector<BindGroupLayout*>& layouts) {
        std::vector<WGPUBindGroupLayout> native;
        for (auto* l : layouts) native.push_back(static_cast<WebBindGroupLayout*>(l)->layout);
        WGPUPipelineLayoutDescriptor desc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
        desc.bindGroupLayoutCount = native.size();
        desc.bindGroupLayouts = native.data();
        return wgpuDeviceCreatePipelineLayout(device_, &desc);
    }

    std::unique_ptr<RenderPipeline> createRenderPipeline(const RenderPipelineDesc& d) override {
        auto p = std::make_unique<WebRenderPipeline>();
        WGPUPipelineLayout layout = makeLayout(d.bindGroupLayouts);

        std::vector<std::vector<WGPUVertexAttribute>> attributes(d.vertexBuffers.size());
        std::vector<WGPUVertexBufferLayout> buffers;
        for (size_t i = 0; i < d.vertexBuffers.size(); ++i) {
            const auto& vb = d.vertexBuffers[i];
            for (const auto& a : vb.attributes) {
                WGPUVertexAttribute w = WGPU_VERTEX_ATTRIBUTE_INIT;
                w.format = toVertexFormat(a.format);
                w.offset = a.offset;
                w.shaderLocation = a.location;
                attributes[i].push_back(w);
            }
            WGPUVertexBufferLayout b = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
            b.stepMode = vb.perInstance ? WGPUVertexStepMode_Instance : WGPUVertexStepMode_Vertex;
            b.arrayStride = vb.stride;
            b.attributeCount = attributes[i].size();
            b.attributes = attributes[i].data();
            buffers.push_back(b);
        }

        WGPUBlendState blend = WGPU_BLEND_STATE_INIT;
        blend.color = {WGPUBlendOperation_Add, WGPUBlendFactor_SrcAlpha, WGPUBlendFactor_OneMinusSrcAlpha};
        blend.alpha = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha};
        std::vector<WGPUColorTargetState> targets;
        for (Format f : d.colorFormats) {
            WGPUColorTargetState t = WGPU_COLOR_TARGET_STATE_INIT;
            t.format = toWGPU(f);
            t.blend = d.blendEnabled ? &blend : nullptr;
            targets.push_back(t);
        }

        WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
        fragment.module = static_cast<WebShaderModule*>(d.fragment)->module;
        fragment.entryPoint = sv("main");
        fragment.targetCount = targets.size();
        fragment.targets = targets.data();

        WGPUDepthStencilState depth = WGPU_DEPTH_STENCIL_STATE_INIT;
        WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        desc.label = sv(d.label);
        desc.layout = layout;
        desc.vertex.module = static_cast<WebShaderModule*>(d.vertex)->module;
        desc.vertex.entryPoint = sv("main");
        desc.vertex.bufferCount = buffers.size();
        desc.vertex.buffers = buffers.data();
        desc.primitive.topology = toTopology(d.topology);
        desc.primitive.frontFace = WGPUFrontFace_CCW;
        desc.primitive.cullMode = d.cullBackFaces ? WGPUCullMode_Back : WGPUCullMode_None;
        desc.fragment = &fragment;
        if (d.depthFormat != Format::Undefined) {
            depth.format = toWGPU(d.depthFormat);
            depth.depthWriteEnabled = d.depthWrite ? WGPUOptionalBool_True : WGPUOptionalBool_False;
            depth.depthCompare = WGPUCompareFunction_Less;
            desc.depthStencil = &depth;
        }
        p->pipeline = wgpuDeviceCreateRenderPipeline(device_, &desc);
        wgpuPipelineLayoutRelease(layout);
        return p;
    }

    std::unique_ptr<ComputePipeline> createComputePipeline(const ComputePipelineDesc& d) override {
        auto p = std::make_unique<WebComputePipeline>();
        WGPUPipelineLayout layout = makeLayout(d.bindGroupLayouts);
        WGPUComputePipelineDescriptor desc = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
        desc.label = sv(d.label);
        desc.layout = layout;
        desc.compute.module = static_cast<WebShaderModule*>(d.compute)->module;
        desc.compute.entryPoint = sv("main");
        p->pipeline = wgpuDeviceCreateComputePipeline(device_, &desc);
        wgpuPipelineLayoutRelease(layout);
        return p;
    }

    std::unique_ptr<CommandEncoder> createCommandEncoder() override {
        return std::make_unique<WebCommandEncoder>(device_, surfaceView_);
    }

    void submit(CommandEncoder& e) override {
        auto& enc = static_cast<WebCommandEncoder&>(e);
        WGPUCommandBufferDescriptor desc = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc.encoder, &desc);
        wgpuQueueSubmit(queue_, 1, &cb);
        wgpuCommandBufferRelease(cb);
    }

    void writeBuffer(Buffer& b, uint64_t offset, std::span<const std::byte> data) override {
        // Queue writes must be a multiple of 4 bytes; uniform blocks can be 12 bytes long.
        const size_t padded = (data.size() + 3) & ~size_t(3);
        if (padded == data.size()) {
            wgpuQueueWriteBuffer(queue_, static_cast<WebBuffer&>(b).buffer, offset, data.data(), padded);
        } else {
            std::vector<std::byte> tmp(padded);
            std::memcpy(tmp.data(), data.data(), data.size());
            wgpuQueueWriteBuffer(queue_, static_cast<WebBuffer&>(b).buffer, offset, tmp.data(), padded);
        }
    }

    void writeTexture(Texture& t, std::span<const std::byte> data) override {
        auto& wt = static_cast<WebTexture&>(t);
        WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        dst.texture = wt.texture;
        WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
        layout.bytesPerRow = wt.d.width * bytesPerTexel(wt.d.format);
        layout.rowsPerImage = wt.d.height;
        WGPUExtent3D size = {wt.d.width, wt.d.height, wt.d.depth};
        wgpuQueueWriteTexture(queue_, &dst, data.data(), data.size(), &layout, &size);
    }

    struct BufferReadback {
        WebGPUDeviceImpl* self;
        WGPUBuffer staging;
        uint64_t size;
        ReadbackCallback callback;
        // For texture readbacks: rows are padded to 256 bytes and must be repacked.
        uint32_t rowBytes = 0, paddedRowBytes = 0, rows = 0;
    };

    static void onMapped(WGPUMapAsyncStatus status, WGPUStringView message, void* ud1, void*) {
        std::unique_ptr<BufferReadback> r(static_cast<BufferReadback*>(ud1));
        if (status != WGPUMapAsyncStatus_Success) {
            // The callback is not called; say why instead of dropping the readback silently.
            std::fprintf(stderr, "[plr:webgpu] readback of %llu bytes failed (status %d): %.*s\n",
                         static_cast<unsigned long long>(r->size), int(status), int(message.length),
                         message.data ? message.data : "");
        } else {
            const auto* mapped = static_cast<const std::byte*>(
                wgpuBufferGetConstMappedRange(r->staging, 0, r->size));
            if (r->rows == 0) {
                r->callback({mapped, size_t(r->size)});
            } else {
                std::vector<std::byte> packed(size_t(r->rowBytes) * r->rows);
                for (uint32_t y = 0; y < r->rows; ++y)
                    std::memcpy(packed.data() + size_t(y) * r->rowBytes,
                                mapped + size_t(y) * r->paddedRowBytes, r->rowBytes);
                r->callback(packed);
            }
            wgpuBufferUnmap(r->staging);
        }
        wgpuBufferDestroy(r->staging);
        wgpuBufferRelease(r->staging);
    }

    WGPUBuffer makeStaging(uint64_t size) {
        WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
        desc.size = alignUp(size, 4);
        desc.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
        return wgpuDeviceCreateBuffer(device_, &desc);
    }

    void mapAsync(std::unique_ptr<BufferReadback> r) {
        WGPUBuffer staging = r->staging;
        const uint64_t size = alignUp(r->size, 4);
        WGPUBufferMapCallbackInfo info = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
        info.mode = WGPUCallbackMode_AllowSpontaneous;
        info.callback = &onMapped;
        info.userdata1 = r.release();
        wgpuBufferMapAsync(staging, WGPUMapMode_Read, 0, size, info);
    }

    void readBufferAsync(Buffer& b, uint64_t offset, uint64_t size, ReadbackCallback cb) override {
        WGPUBuffer staging = makeStaging(size);
        WGPUCommandEncoderDescriptor ed = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_, &ed);
        wgpuCommandEncoderCopyBufferToBuffer(enc, static_cast<WebBuffer&>(b).buffer, offset, staging, 0,
                                             alignUp(size, 4));
        WGPUCommandBufferDescriptor cd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
        WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, &cd);
        wgpuQueueSubmit(queue_, 1, &cmd);
        wgpuCommandBufferRelease(cmd);
        wgpuCommandEncoderRelease(enc);
        mapAsync(std::unique_ptr<BufferReadback>(new BufferReadback{this, staging, size, std::move(cb)}));
    }

    void readTextureAsync(Texture& t, ReadbackCallback cb) override {
        auto& wt = static_cast<WebTexture&>(t);
        const uint32_t rowBytes = wt.d.width * bytesPerTexel(wt.d.format);
        const uint32_t padded = uint32_t(alignUp(rowBytes, 256)); // copy rows must be 256-aligned
        WGPUBuffer staging = makeStaging(uint64_t(padded) * wt.d.height);

        WGPUCommandEncoderDescriptor ed = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_, &ed);
        WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        src.texture = wt.texture;
        WGPUTexelCopyBufferInfo dst = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
        dst.buffer = staging;
        dst.layout.bytesPerRow = padded;
        dst.layout.rowsPerImage = wt.d.height;
        WGPUExtent3D extent = {wt.d.width, wt.d.height, 1};
        wgpuCommandEncoderCopyTextureToBuffer(enc, &src, &dst, &extent);
        WGPUCommandBufferDescriptor cd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
        WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, &cd);
        wgpuQueueSubmit(queue_, 1, &cmd);
        wgpuCommandBufferRelease(cmd);
        wgpuCommandEncoderRelease(enc);

        auto r = std::unique_ptr<BufferReadback>(
            new BufferReadback{this, staging, uint64_t(padded) * wt.d.height, std::move(cb)});
        r->rowBytes = rowBytes;
        r->paddedRowBytes = padded;
        r->rows = wt.d.height;
        mapAsync(std::move(r));
    }

    // Map callbacks arrive from the browser event loop on their own.
    void poll() override { wgpuInstanceProcessEvents(instance_); }

private:
    void releaseSurfaceTexture() {
        if (surfaceView_) wgpuTextureViewRelease(surfaceView_);
        if (surfaceTexture_) wgpuTextureRelease(surfaceTexture_);
        surfaceView_ = nullptr;
        surfaceTexture_ = nullptr;
    }

    WGPUInstance instance_;
    WGPUDevice device_;
    WGPUQueue queue_ = nullptr;
    WGPUSurface surface_;
    WGPUTextureFormat format_;
    WGPUTexture surfaceTexture_ = nullptr;
    WGPUTextureView surfaceView_ = nullptr;
    Limits limits_;
    Features features_;
};

} // namespace

std::unique_ptr<WebGPUDevice> WebGPUDevice::create(WGPUInstance instance, WGPUDevice device,
                                                   WGPUSurface surface, WGPUTextureFormat format) {
    return std::make_unique<WebGPUDeviceImpl>(instance, device, surface, format);
}

// Used by the platform layer when it creates the device.
void uncapturedErrorCallback(WGPUDevice const* d, WGPUErrorType t, WGPUStringView m, void* a, void* b) {
    onError(d, t, m, a, b);
}

} // namespace plr::rhi::webgpu
