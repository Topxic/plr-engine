// WebGPU and WebGL 2 backend tests, run in a browser (see run.mjs), once per backend. The same checks as the OpenGL tests where
// the APIs meet: an offscreen render compared with the golden image the GL backend renders, and
// a compute pass with dynamic uniform offsets read back asynchronously (WebGPU only).
//
// WebGPU device creation and readback are asynchronous, so the tests run as an App: onInit
// records and submits the work, onUpdate waits for the readbacks, then the result is published
// to the page as `globalThis.plrTestResult` for the runner.
#include "plr/platform/App.h"
#include "plr/rhi/Device.h"
#include "plr/shader/ReloadableShader.h"
#include "plr/testing/GoldenImage.h"

#include <emscripten.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

using namespace plr;
using namespace plr::rhi;

namespace {

constexpr uint32_t kSize = 64; // must match the GL golden test

class WebGpuTests final : public platform::App {
public:
    void onInit(Device& dev) override {
        dev_ = &dev;
        startTriangle();
        startBlend();
        if (dev.features().compute) startCompute(), startRounds();
        else if (dev.backend() != Backend::WebGL2) fail("only WebGL 2 may lack compute");
    }

    void onUpdate(float, const platform::InputState&) override {
        if (done_) return;
        ++frames_;
        if (startMs_ == 0) startMs_ = emscripten_get_now();
        const bool compute = dev_->features().compute;
        const bool finished = trianglePixels_ && blendedPixel_ && ((computeValues_ && rounds_) || !compute);
        // Readbacks usually arrive within a few frames; a slow software adapter gets 30 s.
        if (!finished && emscripten_get_now() - startMs_ < 30000.0) return;
        std::printf("readbacks %s after %d frames\n", finished ? "completed" : "timed out", frames_);

        if (!trianglePixels_) fail("triangle readback never completed");
        else {
            const auto r = testing::compareGolden("/golden", "/tmp/golden-out", "gl_triangle",
                                                  *trianglePixels_, kSize, kSize,
                                                  {.channelTolerance = 3, .maxMismatchFraction = 0.01});
            std::printf("%s\n", r.message.c_str());
            if (!r.ok) fail("triangle differs from the OpenGL golden image: " + r.message);
        }
        if (!blendedPixel_) fail("blend readback never completed");
        else if (const auto& p = *blendedPixel_;
                 std::abs(p[0] - 128) > 1 || std::abs(p[2] - 128) > 1 || p[3] != 255)
            fail("blending: expected 128 0 128 255, got " + std::to_string(p[0]) + " " + std::to_string(p[1]) +
                 " " + std::to_string(p[2]) + " " + std::to_string(p[3]));
        if (!compute) {}
        else if (!computeValues_) fail("compute readback never completed");
        else {
            const auto& u = *computeValues_;
            // both dispatches write the same 64 elements; the second one wins
            if (!(u.size() >= 64 && u[0] == 5000 && u[63] == 5063))
                fail("compute with dynamic offsets: expected 5000..5063, got " +
                     (u.empty() ? std::string("nothing") : std::to_string(u[0]) + ".." + std::to_string(u[63])));
        }
        if (compute && !(rounds_ && (*rounds_)[0] == 4 && (*rounds_)[1] == 32))
            fail("barriers in a loop: expected 4 and 32, got " +
                 (rounds_ ? std::to_string((*rounds_)[0]) + " and " + std::to_string((*rounds_)[1]) : std::string("nothing")));
        publish();
        done_ = true;
    }

    void onRender() override {}

private:
    void startTriangle() {
        const float vertices[] = {-0.8f, -0.8f, 1, 0, 0,  // same triangle as gl_tests.cpp
                                  0.8f,  -0.8f, 0, 1, 0,
                                  -0.2f, 0.8f,  0, 0, 1};
        vb_ = dev_->createBuffer({sizeof vertices, BufferUsage::Vertex | BufferUsage::CopyDst});
        dev_->writeBuffer(*vb_, 0, std::as_bytes(std::span(vertices)));
        vs_ = std::make_unique<shader::ReloadableShader>(*dev_, "/shaders/test.vert");
        fs_ = std::make_unique<shader::ReloadableShader>(*dev_, "/shaders/test.frag");
        RenderPipelineDesc pd;
        pd.vertex = &vs_->module();
        pd.fragment = &fs_->module();
        pd.vertexBuffers = {{5 * sizeof(float), false,
                             {{0, Format::RG32Float, 0}, {1, Format::RGB32Float, 8}}}};
        pd.colorFormats = {Format::RGBA8Unorm};
        trianglePipeline_ = dev_->createRenderPipeline(pd);

        TextureDesc td;
        td.width = td.height = kSize;
        td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
        target_ = dev_->createTexture(td);

        auto enc = dev_->createCommandEncoder();
        RenderPassDesc rp;
        rp.colorAttachments = {{target_.get(), LoadOp::Clear, {0.1f, 0.1f, 0.12f, 1}}};
        auto pass = enc->beginRenderPass(rp);
        pass->setPipeline(*trianglePipeline_);
        pass->setVertexBuffer(0, *vb_);
        pass->draw(3);
        pass->end();
        dev_->submit(*enc);
        // WebGPU reads back top row first, as the golden image is stored, WebGL bottom row first.
        dev_->readTextureAsync(*target_, [this](std::span<const std::byte> px) {
            trianglePixels_.emplace(px.begin(), px.end());
            if (dev_->backend() != Backend::WebGL2) return;
            const size_t row = kSize * 4;
            for (size_t y = 0; y < kSize; ++y)
                std::memcpy(trianglePixels_->data() + y * row, px.data() + (kSize - 1 - y) * row, row);
        });
    }

    /// Half-transparent red over opaque blue; the target must stay opaque (as in gl_tests.cpp).
    void startBlend() {
        const float vertices[] = {-1, -1, 1, 0, 0, 3, -1, 1, 0, 0, -1, 3, 1, 0, 0}; // covers the target
        blendVb_ = dev_->createBuffer({sizeof vertices, BufferUsage::Vertex | BufferUsage::CopyDst});
        dev_->writeBuffer(*blendVb_, 0, std::as_bytes(std::span(vertices)));
        blendFs_ = std::make_unique<shader::ReloadableShader>(*dev_, "/shaders/blend.frag");
        RenderPipelineDesc pd;
        pd.vertex = &vs_->module();
        pd.fragment = &blendFs_->module();
        pd.vertexBuffers = {{5 * sizeof(float), false,
                             {{0, Format::RG32Float, 0}, {1, Format::RGB32Float, 8}}}};
        pd.colorFormats = {Format::RGBA8Unorm};
        pd.blendEnabled = true;
        blendPipeline_ = dev_->createRenderPipeline(pd);

        TextureDesc td;
        td.width = td.height = 8;
        td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
        blendTarget_ = dev_->createTexture(td);
        auto enc = dev_->createCommandEncoder();
        RenderPassDesc rp;
        rp.colorAttachments = {{blendTarget_.get(), LoadOp::Clear, {0, 0, 1, 1}}};
        auto pass = enc->beginRenderPass(rp);
        pass->setPipeline(*blendPipeline_);
        pass->setVertexBuffer(0, *blendVb_);
        pass->draw(3);
        pass->end();
        dev_->submit(*enc);
        dev_->readTextureAsync(*blendTarget_, [this](std::span<const std::byte> px) {
            blendedPixel_.emplace();
            for (size_t k = 0; k < 4; ++k) (*blendedPixel_)[k] = int(px[k]);
        });
    }

    void startCompute() {
        const uint64_t slot = alignUp(16, dev_->limits().minUniformBufferOffsetAlignment);
        out_ = dev_->createBuffer({2 * 64 * 4, BufferUsage::Storage | BufferUsage::CopySrc});
        params_ = dev_->createBuffer({2 * slot, BufferUsage::Uniform | BufferUsage::CopyDst});
        std::vector<std::byte> init(2 * slot);
        const uint32_t v0 = 1000, v1 = 5000;
        std::memcpy(init.data(), &v0, 4);
        std::memcpy(init.data() + slot, &v1, 4);
        dev_->writeBuffer(*params_, 0, init);

        const uint32_t words[4] = {9, 1, 1, 1}; // the counts start at the second one
        counts_ = dev_->createBuffer({sizeof words, BufferUsage::Indirect | BufferUsage::CopyDst});
        dev_->writeBuffer(*counts_, 0, std::as_bytes(std::span(words)));

        layout_ = dev_->createBindGroupLayout(
            {{{0, BindingType::StorageBuffer, ShaderStage::Compute, false},
              {1, BindingType::UniformBuffer, ShaderStage::Compute, true}}});
        BindGroupDesc bgd;
        bgd.layout = layout_.get();
        bgd.entries = {{0, out_.get(), 0, 0}, {1, params_.get(), 0, 16}}; // WGSL: 16-byte minimum
        bindGroup_ = dev_->createBindGroup(bgd);
        cs_ = std::make_unique<shader::ReloadableShader>(*dev_, "/shaders/fill.comp");
        computePipeline_ = dev_->createComputePipeline({&cs_->module(), {layout_.get()}});

        auto enc = dev_->createCommandEncoder();
        auto pass = enc->beginComputePass();
        pass->setPipeline(*computePipeline_);
        const uint32_t off0 = 0, off1 = static_cast<uint32_t>(slot);
        pass->setBindGroup(0, *bindGroup_, std::span(&off0, 1));
        pass->dispatch(1);
        pass->setBindGroup(0, *bindGroup_, std::span(&off1, 1));
        pass->dispatchIndirect(*counts_, 4);
        pass->end();
        dev_->submit(*enc);
        dev_->readBufferAsync(*out_, 0, 64 * 4, [this](std::span<const std::byte> b) {
            std::vector<uint32_t> u(b.size() / 4);
            std::memcpy(u.data(), b.data(), u.size() * 4);
            computeValues_ = std::move(u);
        });
    }

    void startRounds() {
        const uint32_t rounds[2] = {2, 5};
        roundsOut_ = dev_->createBuffer({128 * 4, BufferUsage::Storage | BufferUsage::CopySrc});
        roundsIn_ = dev_->createBuffer({sizeof rounds, BufferUsage::Storage | BufferUsage::CopyDst});
        dev_->writeBuffer(*roundsIn_, 0, std::as_bytes(std::span(rounds)));
        roundsLayout_ = dev_->createBindGroupLayout({{{0, BindingType::StorageBuffer, ShaderStage::Compute},
                                                      {1, BindingType::ReadOnlyStorageBuffer, ShaderStage::Compute}}});
        BindGroupDesc group;
        group.layout = roundsLayout_.get();
        group.entries = {{0, roundsOut_.get()}, {1, roundsIn_.get()}};
        roundsGroup_ = dev_->createBindGroup(group);
        roundsShader_ = std::make_unique<shader::ReloadableShader>(*dev_, "/shaders/rounds.comp");
        roundsPipeline_ = dev_->createComputePipeline({&roundsShader_->module(), {roundsLayout_.get()}});
        auto enc = dev_->createCommandEncoder();
        auto pass = enc->beginComputePass();
        pass->setPipeline(*roundsPipeline_);
        pass->setBindGroup(0, *roundsGroup_);
        pass->dispatch(2);
        pass->end();
        dev_->submit(*enc);
        dev_->readBufferAsync(*roundsOut_, 0, 128 * 4, [this](std::span<const std::byte> b) {
            rounds_.emplace();
            std::memcpy(&(*rounds_)[0], b.data(), 4);
            std::memcpy(&(*rounds_)[1], b.data() + 64 * 4, 4);
        });
    }

    void fail(const std::string& message) {
        std::printf("FAIL %s\n", message.c_str());
        failures_.push_back(message);
    }

    void publish() {
        std::string json = "[";
        for (size_t i = 0; i < failures_.size(); ++i) {
            if (i) json += ",";
            json += "\"";
            for (char c : failures_[i]) json += (c == '"' || c == '\\') ? std::string("\\") + c : std::string(1, c);
            json += "\"";
        }
        json += "]";
        std::printf(failures_.empty() ? "all WebGPU tests passed\n" : "%zu WebGPU test failure(s)\n",
                    failures_.size());
        EM_ASM({ globalThis.plrTestResult = {failures : JSON.parse(UTF8ToString($0))}; }, json.c_str());
    }

    Device* dev_ = nullptr;
    int frames_ = 0;
    double startMs_ = 0;
    bool done_ = false;
    std::vector<std::string> failures_;
    std::unique_ptr<shader::ReloadableShader> vs_, fs_, blendFs_, cs_;
    std::unique_ptr<Buffer> vb_, blendVb_, out_, params_, counts_;
    std::unique_ptr<Texture> target_, blendTarget_;
    std::unique_ptr<RenderPipeline> trianglePipeline_, blendPipeline_;
    std::unique_ptr<BindGroupLayout> layout_;
    std::unique_ptr<BindGroup> bindGroup_;
    std::unique_ptr<ComputePipeline> computePipeline_, roundsPipeline_;
    std::unique_ptr<shader::ReloadableShader> roundsShader_;
    std::unique_ptr<Buffer> roundsOut_, roundsIn_;
    std::unique_ptr<BindGroupLayout> roundsLayout_;
    std::unique_ptr<BindGroup> roundsGroup_;
    std::optional<std::array<uint32_t, 2>> rounds_;
    std::optional<std::vector<std::byte>> trianglePixels_;
    std::optional<std::array<int, 4>> blendedPixel_;
    std::optional<std::vector<uint32_t>> computeValues_;
};

} // namespace

int main() {
    platform::AppConfig config;
    config.title = "plr: WebGPU tests";
    config.width = config.height = 256;
    return platform::run(config, std::make_unique<WebGpuTests>());
}
