// Viewer: orbit camera, property panel feeding a reflected uniform block, shaders compiled at
// runtime with hot reload (edit examples/viewer/*.vert|frag while it runs), scene in a dock window,
// and a transform gizmo on the cube (W/E/R: translate/rotate/scale).
#include "plr/core/Camera.h"
#include "plr/core/Controls.h"
#include "plr/core/PropertySystem.h"
#include "plr/platform/App.h"
#include "plr/rhi/Device.h"
#include "plr/shader/ReloadableShader.h"
#include "plr/ui/Gui.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <cstring>

using namespace plr;

namespace {

class ViewerApp final : public platform::App {
public:
    void onInit(rhi::Device& device) override {
        device_ = &device;
        properties_ = core::PropertySystem(std::vector<core::Property>{
            {"tint", glm::vec3(1.0f), glm::vec3(1.0f), 0.0, 1.0, core::PropertyRole::Color},
            {"brightness", 1.0f, 1.0f, 0.0, 3.0, core::PropertyRole::Default},
        });

        vs_ = std::make_unique<shader::ReloadableShader>(device, PLR_VIEWER_SHADERS "/viewer.vert");
        fs_ = std::make_unique<shader::ReloadableShader>(device, PLR_VIEWER_SHADERS "/viewer.frag");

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
        gizmoPanel();

        const glm::uvec2 size = ui::beginSceneViewport("Scene", *color_);
        if (size.x > 0 && size.y > 0) {
            pendingSize_ = size;
            const float aspect = float(targetSize_.x) / float(targetSize_.y);
            ui::gizmo(camera_.viewMatrix(), camera_.projectionMatrix(aspect), model_, gizmoOp_,
                      gizmoSpace_, snapEnabled_ ? snapValues() : nullptr);
        }
        ui::endSceneViewport();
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
        const glm::mat4 mvp = camera_.projectionMatrix(aspect) * camera_.viewMatrix() * model_;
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
    void gizmoPanel() {
        if (!ImGui::GetIO().WantTextInput) {
            if (ImGui::IsKeyPressed(ImGuiKey_W, false)) gizmoOp_ = ui::GizmoOp::Translate;
            if (ImGui::IsKeyPressed(ImGuiKey_E, false)) gizmoOp_ = ui::GizmoOp::Rotate;
            if (ImGui::IsKeyPressed(ImGuiKey_R, false)) gizmoOp_ = ui::GizmoOp::Scale;
        }
        ui::placeNextWindow({10, 200}, {310, 170});
        if (ImGui::Begin("Gizmo")) {
            auto opButton = [&](const char* label, ui::GizmoOp op) {
                if (ImGui::RadioButton(label, gizmoOp_ == op)) gizmoOp_ = op;
            };
            opButton("Translate (W)", ui::GizmoOp::Translate);
            ImGui::SameLine();
            opButton("Rotate (E)", ui::GizmoOp::Rotate);
            opButton("Scale (R)", ui::GizmoOp::Scale);
            ImGui::SameLine();
            opButton("Universal", ui::GizmoOp::Universal);
            bool local = gizmoSpace_ == ui::GizmoSpace::Local;
            if (ImGui::Checkbox("Local space", &local))
                gizmoSpace_ = local ? ui::GizmoSpace::Local : ui::GizmoSpace::World;
            ImGui::Checkbox("Snap", &snapEnabled_);
            if (ImGui::Button("Reset transform")) model_ = glm::mat4(1.0f);
        }
        ImGui::End();
    }

    const float* snapValues() {
        switch (gizmoOp_) {
        case ui::GizmoOp::Rotate: snap_ = glm::vec3(15.0f); break;
        case ui::GizmoOp::Scale: snap_ = glm::vec3(0.25f); break;
        default: snap_ = glm::vec3(0.5f); break;
        }
        return glm::value_ptr(snap_);
    }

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
    glm::mat4 model_{1.0f};
    ui::GizmoOp gizmoOp_ = ui::GizmoOp::Translate;
    ui::GizmoSpace gizmoSpace_ = ui::GizmoSpace::World;
    bool snapEnabled_ = false;
    glm::vec3 snap_{0.5f};
};

} // namespace

int main() {
    platform::AppConfig config;
    config.title = "plr: viewer";
    config.width = 1400;
    config.height = 800;
    return platform::run(config, std::make_unique<ViewerApp>());
}
