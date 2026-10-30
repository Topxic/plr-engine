#include "darling/platform/App.h"
#include "darling/rhi/Device.h"

#include "triangle.frag.spv.h"
#include "triangle.vert.spv.h"

#include <cstring>

using namespace darling;

namespace {

class TriangleApp final : public platform::App {
public:
    void onInit(rhi::Device& device) override {
        device_ = &device;
        const float vertices[] = {
            // x, y, r, g, b
            -0.6f, -0.5f, 1.f, 0.f, 0.f, //
            0.6f,  -0.5f, 0.f, 1.f, 0.f, //
            0.0f,  0.6f,  0.f, 0.f, 1.f,
        };
        vertexBuffer_ = device.createBuffer(
            {sizeof vertices, rhi::BufferUsage::Vertex | rhi::BufferUsage::CopyDst, "triangle"});
        device.writeBuffer(*vertexBuffer_, 0, std::as_bytes(std::span(vertices)));

        auto toVec = [](const auto& arr) {
            return std::vector<uint32_t>(std::begin(arr), std::end(arr));
        };
        vs_ = device.createShaderModule({rhi::ShaderStage::Vertex, "main", toVec(k_triangle_vert)});
        fs_ = device.createShaderModule(
            {rhi::ShaderStage::Fragment, "main", toVec(k_triangle_frag)});

        rhi::RenderPipelineDesc desc;
        desc.vertex = vs_.get();
        desc.fragment = fs_.get();
        desc.vertexBuffers = {{5 * sizeof(float),
                               false,
                               {{0, rhi::Format::RG32Float, 0},
                                {1, rhi::Format::RGB32Float, 2 * sizeof(float)}}}};
        desc.colorFormats = {rhi::Format::RGBA8Unorm};
        pipeline_ = device.createRenderPipeline(desc);
    }

    void onUpdate(float, const platform::InputState&) override {}

    void onRender() override {
        auto encoder = device_->createCommandEncoder();
        rhi::RenderPassDesc pass;
        pass.colorAttachments = {{nullptr, rhi::LoadOp::Clear, {0.05f, 0.05f, 0.08f, 1.f}}};
        auto rp = encoder->beginRenderPass(pass);
        rp->setPipeline(*pipeline_);
        rp->setVertexBuffer(0, *vertexBuffer_);
        rp->draw(3);
        rp->end();
        device_->submit(*encoder);
    }

private:
    rhi::Device* device_ = nullptr;
    std::unique_ptr<rhi::Buffer> vertexBuffer_;
    std::unique_ptr<rhi::ShaderModule> vs_, fs_;
    std::unique_ptr<rhi::RenderPipeline> pipeline_;
};

} // namespace

int main() {
    platform::AppConfig config;
    config.title = "darling: triangle";
    return platform::run(config, std::make_unique<TriangleApp>());
}
