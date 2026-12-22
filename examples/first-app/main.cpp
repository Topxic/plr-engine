// first-app: the example built step by step in docs/first-app.md.
// A compute pass writes an animated pattern into a texture; a render pass draws that texture to the
// screen. Parameters come from a PropertySystem shown as an ImGui panel. On the desktop the shaders
// are compiled at runtime and reload when edited; on the web they are compiled to WGSL at build time.
#include "plr/core/PropertySystem.h"
#include "plr/platform/App.h"
#include "plr/rhi/Device.h"
#include "plr/shader/ReloadablePipeline.h"
#include "plr/ui/Gui.h"

#include <cstdio>
#include <vector>

using namespace plr;

namespace {

constexpr uint32_t kSize = 512; // the pattern texture is kSize x kSize

class FirstApp final : public platform::App {
public:
    // Step 1: called once the device exists (asynchronously on the web).
    void onInit(rhi::Device& device) override {
        device_ = &device;

        // Parameters: name, value, default, min, max, role. The compute shader's `Params`
        // block declares members with the same names; `time` is set by the app every frame.
        params_ = core::PropertySystem(std::vector<core::Property>{
            {"color", glm::vec3(1.0f, 0.8f, 0.6f), glm::vec3(1.0f, 0.8f, 0.6f), 0.0, 1.0,
             core::PropertyRole::Color},
            {"scale", 6.0f, 6.0f, 1.0, 20.0, core::PropertyRole::Default},
            {"speed", 1.0f, 1.0f, 0.0, 5.0, core::PropertyRole::Default},
            {"time", 0.0f, 0.0f, {}, {}, core::PropertyRole::Default},
        });

        // Resources. Usage flags are declared up front, as WebGPU requires.
        rhi::TextureDesc td;
        td.width = td.height = kSize;
        td.format = rhi::Format::RGBA8Unorm;
        td.usage = rhi::TextureUsage::Storage | rhi::TextureUsage::Sampled;
        td.label = "pattern";
        pattern_ = device.createTexture(td);
        paramsBuffer_ = device.createBuffer(
            {256, rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst, "params"});
        sampler_ = device.createSampler({});

        // Step 2: the compute pipeline. A layout lists the bindings of one group (set).
        using S = rhi::ShaderStage;
        computeLayout_ = device.createBindGroupLayout(
            {{{0, rhi::BindingType::UniformBuffer, S::Compute, false},
              {1, rhi::BindingType::StorageTexture, S::Compute, false, rhi::TextureDimension::D2,
               rhi::Format::RGBA8Unorm}}});
        rhi::BindGroupDesc cbg;
        cbg.layout = computeLayout_.get();
        cbg.entries = {{0, paramsBuffer_.get()}, {1, nullptr, 0, 0, pattern_.get()}};
        computeGroup_ = device.createBindGroup(cbg);
        compute_ = std::make_unique<shader::ReloadableComputePipeline>(
            device, FIRST_APP_SHADERS "/pattern.comp", std::vector<std::filesystem::path>{},
            std::vector<rhi::BindGroupLayout*>{computeLayout_.get()});

        // Step 3: the render pipeline that shows the texture.
        renderLayout_ = device.createBindGroupLayout(
            {{{0, rhi::BindingType::SampledTexture, S::Fragment, false},
              {1, rhi::BindingType::Sampler, S::Fragment, false}}});
        rhi::BindGroupDesc rbg;
        rbg.layout = renderLayout_.get();
        rbg.entries = {{0, nullptr, 0, 0, pattern_.get()}, {1, nullptr, 0, 0, nullptr, sampler_.get()}};
        renderGroup_ = device.createBindGroup(rbg);
        rhi::RenderPipelineDesc rp; // everything but the shader modules
        rp.bindGroupLayouts = {renderLayout_.get()};
        rp.colorFormats = {rhi::Format::RGBA8Unorm};
        render_ = std::make_unique<shader::ReloadableRenderPipeline>(
            device, FIRST_APP_SHADERS "/show.vert", FIRST_APP_SHADERS "/show.frag",
            std::vector<std::filesystem::path>{}, rp);
    }

    // Step 4: per-frame logic. `input` is this frame's keyboard and mouse state.
    void onUpdate(float dt, const platform::InputState& input) override {
        if (input.wasPressed(platform::Key::R)) params_.reset();
        params_.set("time", params_.get<float>("time") + dt);
        // Desktop: recompile edited shaders; a failed compile keeps the previous pipeline.
        compute_->update();
        render_->update();
    }

    // Step 5: record and submit GPU work.
    void onRender() override {
        // Copy every property into the block layout reflected from pattern.comp.
        for (const auto& block : compute_->blocks()) {
            if (block.binding != 0) continue;
            std::vector<std::byte> bytes(block.alignedSize());
            for (const auto& problem : params_.writeToBlock(block, bytes))
                std::fprintf(stderr, "[first-app] %s\n", problem.c_str());
            device_->writeBuffer(*paramsBuffer_, 0, bytes);
        }

        auto encoder = device_->createCommandEncoder();
        auto cp = encoder->beginComputePass();
        cp->setPipeline(compute_->pipeline());
        cp->setBindGroup(0, *computeGroup_);
        cp->dispatch((kSize + 7) / 8, (kSize + 7) / 8); // local size 8x8
        cp->end();

        rhi::RenderPassDesc pass; // a null target renders to the window
        pass.colorAttachments = {{nullptr, rhi::LoadOp::Clear, {0, 0, 0, 1}}};
        auto rp = encoder->beginRenderPass(pass);
        rp->setPipeline(render_->pipeline());
        rp->setBindGroup(0, *renderGroup_);
        rp->draw(3); // full-screen triangle, no vertex buffer
        rp->end();
        device_->submit(*encoder);
    }

    // Step 6: UI, between ImGui::NewFrame and ImGui::Render.
    void onGui() override { ui::propertyPanel("Pattern", params_); }

private:
    rhi::Device* device_ = nullptr;
    core::PropertySystem params_;
    std::unique_ptr<rhi::Texture> pattern_;
    std::unique_ptr<rhi::Buffer> paramsBuffer_;
    std::unique_ptr<rhi::Sampler> sampler_;
    std::unique_ptr<rhi::BindGroupLayout> computeLayout_, renderLayout_;
    std::unique_ptr<rhi::BindGroup> computeGroup_, renderGroup_;
    std::unique_ptr<shader::ReloadableComputePipeline> compute_;
    std::unique_ptr<shader::ReloadableRenderPipeline> render_;
};

} // namespace

int main() {
    platform::AppConfig config;
    config.title = "plr: first app";
    config.requiresCompute = true;
    return platform::run(config, std::make_unique<FirstApp>());
}
