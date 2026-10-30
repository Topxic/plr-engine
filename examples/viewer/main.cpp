// Viewer: orbit camera, property panel feeding a reflected uniform block, shaders compiled at
// runtime with hot reload (edit examples/viewer/*.vert|frag while it runs), scene in a dock window.
#include "darling/core/Camera.h"
#include "darling/core/Controls.h"
#include "darling/core/PropertySystem.h"
#include "darling/platform/App.h"
#include "darling/rhi/Device.h"
#include "darling/shader/ReloadableShader.h"
#include "darling/ui/Gui.h"

#include <glm/gtc/type_ptr.hpp>

#include <cstring>

using namespace darling;

namespace {

class ViewerApp final : public platform::App {
public:
    void onInit(rhi::Device& device) override {
        device_ = &device;
        properties_ = core::PropertySystem(std::vector<core::Property>{
            {"tint", glm::vec3(1.0f), glm::vec3(1.0f), 0.0, 1.0, core::PropertyRole::Color},
            {"brightness", 1.0f, 1.0f, 0.0, 3.0, core::PropertyRole::Default},
        });

        vs_ = std::make_unique<shader::ReloadableShader>(device, DARLING_VIEWER_SHADERS "/viewer.vert");
        fs_ = std::make_unique<shader::ReloadableShader>(device, DARLING_VIEWER_SHADERS "/viewer.frag");

        // Unit cube centered at the origin, one color per corner.
        const float vertices[] = {
            -1, -1, -1, 0, 0, 0, //
            1,  -1, -1, 1, 0, 0, //
            1,  1,  -1, 1, 1, 0, //
            -1, 1,  -1, 0, 1, 0, //
            -1, -1, 1,  0, 0, 1, //
            1,  -1, 1,  1, 0, 1, //
            1,  1,  1,  1, 1, 1, //
            -1, 1,  1,  0, 1, 1, //
        };
        const uint16_t indices[] = {0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4,
                                    3, 6, 2, 3, 7, 6, 0, 4, 7, 0, 7, 3, 1, 2, 6, 1, 6, 5};
        vertexBuffer_ = device.createBuffer(
            {sizeof vertices, rhi::BufferUsage::Vertex | rhi::BufferUsage::CopyDst, "cube vertices"});
        indexBuffer_ = device.createBuffer(
            {sizeof indices, rhi::BufferUsage::Index | rhi::BufferUsage::CopyDst, "cube indices"});
        device.writeBuffer(*vertexBuffer_, 0, std::as_bytes(std::span(vertices)));
        device.writeBuffer(*indexBuffer_, 0, std::as_bytes(std::span(indices)));

        cameraBuffer_ = device.createBuffer(
            {64, rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst, "camera"});
        paramsBuffer_ = device.createBuffer(
            {256, rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst, "params"});

        layout_ = device.createBindGroupLayout(
            {{{0, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Vertex, false},
              {1, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Fragment, false}}});
        rhi::BindGroupDesc bg;
        bg.layout = layout_.get();
        bg.entries = {{0, cameraBuffer_.get(), 0, 64}, {1, paramsBuffer_.get(), 0, 256}};
        bindGroup_ = device.createBindGroup(bg);

        rebuildPipeline();
        resizeTargets(ui::initialViewportSize());
    }

    void onGui() override {
        ui::propertyPanel("Parameters", properties_);
        const glm::uvec2 size = ui::sceneViewport("Scene", *color_);
        if (size.x > 0 && size.y > 0) pendingSize_ = size;
    }

    void onUpdate(float dt, const platform::InputState& input) override {
        retired_.clear(); // ImGui has finished drawing the previous frame's textures
        controls_.update(camera_, input, dt);

        // Hot reload: keep the old pipeline if the new shaders fail to compile.
        bool reloaded = false;
        if (vs_->needsReload()) reloaded |= vs_->reload();
        if (fs_->needsReload()) reloaded |= fs_->reload();
        if (reloaded) rebuildPipeline();

        if (pendingSize_ != targetSize_) resizeTargets(pendingSize_);
    }

    void onRender() override {
        const float aspect = float(targetSize_.x) / float(targetSize_.y);
        const glm::mat4 mvp = camera_.projectionMatrix(aspect) * camera_.viewMatrix();
        device_->writeBuffer(*cameraBuffer_, 0, std::as_bytes(std::span(glm::value_ptr(mvp), 16)));

        for (const auto& block : fs_->blocks()) {
            if (block.binding != 1) continue;
            std::vector<std::byte> bytes(block.size);
            for (const auto& problem : properties_.writeToBlock(block, bytes))
                warnOnce(problem);
            device_->writeBuffer(*paramsBuffer_, 0, bytes);
        }

        auto encoder = device_->createCommandEncoder();
        rhi::RenderPassDesc pass;
        pass.colorAttachments = {{color_.get(), rhi::LoadOp::Clear, {0.08f, 0.08f, 0.1f, 1.f}}};
        pass.depth = depth_.get();
        auto rp = encoder->beginRenderPass(pass);
        rp->setPipeline(*pipeline_);
        rp->setBindGroup(0, *bindGroup_);
        rp->setVertexBuffer(0, *vertexBuffer_);
        rp->setIndexBuffer(*indexBuffer_, rhi::IndexFormat::Uint16);
        rp->drawIndexed(36);
        rp->end();
        device_->submit(*encoder);
    }

private:
    void rebuildPipeline() {
        rhi::RenderPipelineDesc desc;
        desc.vertex = &vs_->module();
        desc.fragment = &fs_->module();
        desc.bindGroupLayouts = {layout_.get()};
        desc.vertexBuffers = {{6 * sizeof(float),
                               false,
                               {{0, rhi::Format::RGB32Float, 0},
                                {1, rhi::Format::RGB32Float, 3 * sizeof(float)}}}};
        desc.colorFormats = {rhi::Format::RGBA8Unorm};
        desc.depthFormat = rhi::Format::Depth32Float;
        pipeline_ = device_->createRenderPipeline(desc);
    }

    void resizeTargets(glm::uvec2 size) {
        // The old color texture may still be referenced by this frame's ImGui draw data.
        if (color_) retired_.push_back(std::move(color_));
        rhi::TextureDesc td;
        td.width = size.x;
        td.height = size.y;
        td.format = rhi::Format::RGBA8Unorm;
        td.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
        td.label = "scene color";
        color_ = device_->createTexture(td);
        td.format = rhi::Format::Depth32Float;
        td.label = "scene depth";
        depth_ = device_->createTexture(td);
        targetSize_ = pendingSize_ = size;
    }

    void warnOnce(const std::string& message) {
        if (message == lastWarning_) return;
        lastWarning_ = message;
        std::fprintf(stderr, "[viewer] %s\n", message.c_str());
    }

    rhi::Device* device_ = nullptr;
    core::PropertySystem properties_;
    core::PerspectiveCamera camera_{{3, -4, 2.5f}, {0, 0, 0}};
    core::OrbitalControls controls_{0.01f, 0.4f, {0, 0, 0}};
    std::unique_ptr<shader::ReloadableShader> vs_, fs_;
    std::unique_ptr<rhi::Buffer> vertexBuffer_, indexBuffer_, cameraBuffer_, paramsBuffer_;
    std::unique_ptr<rhi::BindGroupLayout> layout_;
    std::unique_ptr<rhi::BindGroup> bindGroup_;
    std::unique_ptr<rhi::RenderPipeline> pipeline_;
    std::unique_ptr<rhi::Texture> color_, depth_;
    std::vector<std::unique_ptr<rhi::Texture>> retired_;
    glm::uvec2 targetSize_{1, 1}, pendingSize_{1, 1};
    std::string lastWarning_;
};

} // namespace

int main() {
    platform::AppConfig config;
    config.title = "darling: viewer";
    config.width = 1400;
    config.height = 800;
    return platform::run(config, std::make_unique<ViewerApp>());
}
