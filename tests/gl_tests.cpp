// Headless-ish OpenGL backend tests: hidden window, offscreen rendering, readback.
// main() creates the GL context and the device; without a GL 4.3 context the binary exits with 77,
// which ctest reports as skipped (unless PLR_REQUIRE_GL is set).
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "GLDevice.h"
#include "plr/platform/Hardware.h"
#include "plr/shader/ReloadableShader.h"
#include "plr/testing/GoldenImage.h"

#include "blend.frag.spv.h"
#include "fill.comp.spv.h"
#include "test.frag.spv.h"
#include "test.vert.spv.h"

#include <GL/glew.h>
#include <GLFW/glfw3.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace plr;
using namespace plr::rhi;

/// The device every test case uses; created in main() once a context exists.
static Device* g_device = nullptr;

template <size_t N> static std::vector<uint32_t> spirv(const uint32_t (&a)[N]) {
    return {a, a + N};
}

TEST_CASE("the device names its GPU") {
    const auto hardware = plr::platform::detectHardware(*g_device);
    CHECK_FALSE(hardware.gpu.empty());
    if (hardware.gpu.find("llvmpipe") != std::string::npos)
        CHECK((plr::platform::suggestQuality(hardware) == plr::core::Quality::Low));
}

TEST_CASE("offscreen triangle renders and reads back") {
    Device& dev = *g_device;
    const float vertices[] = {-1, -1, 1, 0, 0, 3, -1, 1, 0, 0, -1, 3, 1, 0, 0}; // covers the target
    auto vb = dev.createBuffer({sizeof vertices, BufferUsage::Vertex | BufferUsage::CopyDst});
    dev.writeBuffer(*vb, 0, std::as_bytes(std::span(vertices)));
    auto vs = dev.createShaderModule({ShaderStage::Vertex, "main", spirv(k_test_vert)});
    auto fs = dev.createShaderModule({ShaderStage::Fragment, "main", spirv(k_test_frag)});
    RenderPipelineDesc pd;
    pd.vertex = vs.get();
    pd.fragment = fs.get();
    pd.vertexBuffers = {{5 * sizeof(float),
                         false,
                         {{0, Format::RG32Float, 0}, {1, Format::RGB32Float, 8}}}};
    pd.colorFormats = {Format::RGBA8Unorm};
    auto pipeline = dev.createRenderPipeline(pd);

    TextureDesc td;
    td.width = td.height = 8;
    td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
    auto target = dev.createTexture(td);

    auto enc = dev.createCommandEncoder();
    RenderPassDesc rp;
    rp.colorAttachments = {{target.get(), LoadOp::Clear, {0, 0, 1, 1}}};
    auto pass = enc->beginRenderPass(rp);
    pass->setPipeline(*pipeline);
    pass->setVertexBuffer(0, *vb);
    pass->draw(3);
    pass->end();
    dev.submit(*enc);

    bool called = false;
    dev.readTextureAsync(*target, [&](std::span<const std::byte> px) {
        called = true;
        CHECK(px.size() == 8 * 8 * 4);
        // red triangle covers everything: first and last pixel are (255,0,0,255)
        CHECK((px.size() == 256 && uint8_t(px[0]) == 255 && uint8_t(px[1]) == 0 &&
              uint8_t(px[3]) == 255));
        CHECK((px.size() == 256 && uint8_t(px[252]) == 255 && uint8_t(px[253]) == 0));
    });
    CHECK(!called); // readback must be asynchronous
    dev.poll();
    CHECK(called);
}

// Blending something transparent must not make the target transparent: ImGui blends the target into
// its window, so the scene would come out too dark. The web tests check the same.
TEST_CASE("an opaque target stays opaque when blending") {
    Device& dev = *g_device;
    const float vertices[] = {-1, -1, 1, 0, 0, 3, -1, 1, 0, 0, -1, 3, 1, 0, 0}; // covers the target
    auto vb = dev.createBuffer({sizeof vertices, BufferUsage::Vertex | BufferUsage::CopyDst});
    dev.writeBuffer(*vb, 0, std::as_bytes(std::span(vertices)));
    auto vs = dev.createShaderModule({ShaderStage::Vertex, "main", spirv(k_test_vert)});
    auto fs = dev.createShaderModule({ShaderStage::Fragment, "main", spirv(k_blend_frag)});
    RenderPipelineDesc pd;
    pd.vertex = vs.get();
    pd.fragment = fs.get();
    pd.vertexBuffers = {{5 * sizeof(float),
                         false,
                         {{0, Format::RG32Float, 0}, {1, Format::RGB32Float, 8}}}};
    pd.colorFormats = {Format::RGBA8Unorm};
    pd.blendEnabled = true;
    auto pipeline = dev.createRenderPipeline(pd);

    TextureDesc td;
    td.width = td.height = 8;
    td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
    auto target = dev.createTexture(td);
    auto enc = dev.createCommandEncoder();
    RenderPassDesc rp;
    rp.colorAttachments = {{target.get(), LoadOp::Clear, {0, 0, 1, 1}}};
    auto pass = enc->beginRenderPass(rp);
    pass->setPipeline(*pipeline);
    pass->setVertexBuffer(0, *vb);
    pass->draw(3);
    pass->end();
    dev.submit(*enc);

    std::vector<int> pixel;
    dev.readTextureAsync(*target, [&](std::span<const std::byte> px) {
        for (int k = 0; k < 4; ++k) pixel.push_back(int(px[size_t(k)]));
    });
    dev.poll();
    REQUIRE(pixel.size() == 4);
    CHECK(std::abs(pixel[0] - 128) <= 1);
    CHECK(std::abs(pixel[2] - 128) <= 1);
    CHECK(pixel[3] == 255);
}

// Golden image: a vertex-coloured triangle that leaves the clear colour visible, so rasterisation,
// colour interpolation and orientation are all covered (the triangle above fills the target).
TEST_CASE("vertex-coloured triangle matches its golden image") {
    Device& dev = *g_device;
    const float vertices[] = {-0.8f, -0.8f, 1, 0, 0,   // bottom left, red
                              0.8f,  -0.8f, 0, 1, 0,   // bottom right, green
                              -0.2f, 0.8f,  0, 0, 1};  // top, left of centre, blue
    auto vb = dev.createBuffer({sizeof vertices, BufferUsage::Vertex | BufferUsage::CopyDst});
    dev.writeBuffer(*vb, 0, std::as_bytes(std::span(vertices)));
    auto vs = dev.createShaderModule({ShaderStage::Vertex, "main", spirv(k_test_vert)});
    auto fs = dev.createShaderModule({ShaderStage::Fragment, "main", spirv(k_test_frag)});
    RenderPipelineDesc pd;
    pd.vertex = vs.get();
    pd.fragment = fs.get();
    pd.vertexBuffers = {{5 * sizeof(float),
                         false,
                         {{0, Format::RG32Float, 0}, {1, Format::RGB32Float, 8}}}};
    pd.colorFormats = {Format::RGBA8Unorm};
    auto pipeline = dev.createRenderPipeline(pd);

    constexpr uint32_t size = 64;
    TextureDesc td;
    td.width = td.height = size;
    td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
    auto target = dev.createTexture(td);

    auto enc = dev.createCommandEncoder();
    RenderPassDesc rp;
    rp.colorAttachments = {{target.get(), LoadOp::Clear, {0.1f, 0.1f, 0.12f, 1}}};
    auto pass = enc->beginRenderPass(rp);
    pass->setPipeline(*pipeline);
    pass->setVertexBuffer(0, *vb);
    pass->draw(3);
    pass->end();
    dev.submit(*enc);

    std::vector<std::byte> pixels;
    dev.readTextureAsync(*target, [&](std::span<const std::byte> px) { pixels.assign(px.begin(), px.end()); });
    dev.poll();
    // GL reads back bottom row first; store references top row first, as they are viewed.
    plr::testing::flipRows(pixels, size, size);
    const auto r = plr::testing::compareGolden(PLR_GOLDEN_DIR, PLR_GOLDEN_OUT, "gl_triangle", pixels,
                                               size, size, {.channelTolerance = 2, .maxMismatchFraction = 0.002});
    INFO(r.message);
    CHECK(r.ok);
}

// A pipeline with depthWrite = false must not stop the next pass from clearing depth
// (glClear honours glDepthMask; WebGPU clears regardless of pipeline state).
TEST_CASE("depth clears after a pass without depth writes") {
    Device& dev = *g_device;
    const float vertices[] = {-1, -1, 1, 0, 0, 3, -1, 1, 0, 0, -1, 3, 1, 0, 0}; // covers the target
    auto vb = dev.createBuffer({sizeof vertices, BufferUsage::Vertex | BufferUsage::CopyDst});
    dev.writeBuffer(*vb, 0, std::as_bytes(std::span(vertices)));
    auto vs = dev.createShaderModule({ShaderStage::Vertex, "main", spirv(k_test_vert)});
    auto fs = dev.createShaderModule({ShaderStage::Fragment, "main", spirv(k_test_frag)});
    RenderPipelineDesc pd;
    pd.vertex = vs.get();
    pd.fragment = fs.get();
    pd.vertexBuffers = {{5 * sizeof(float),
                         false,
                         {{0, Format::RG32Float, 0}, {1, Format::RGB32Float, 8}}}};
    pd.colorFormats = {Format::RGBA8Unorm};
    pd.depthFormat = Format::Depth32Float;
    auto depthTested = dev.createRenderPipeline(pd);
    pd.depthWrite = false;
    auto noDepthWrite = dev.createRenderPipeline(pd);

    TextureDesc td;
    td.width = td.height = 8;
    td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
    auto target = dev.createTexture(td);
    td.format = Format::Depth32Float;
    td.usage = TextureUsage::RenderTarget;
    auto depth = dev.createTexture(td);

    auto enc = dev.createCommandEncoder();
    // Pass A: depth cleared to 0 (everything fails LESS), then a no-depth-write pipeline is bound.
    RenderPassDesc a;
    a.colorAttachments = {{target.get(), LoadOp::Clear, {0, 0, 1, 1}}};
    a.depth = depth.get();
    a.clearDepth = 0.0f;
    auto passA = enc->beginRenderPass(a);
    passA->setPipeline(*noDepthWrite);
    passA->end();
    // Pass B: depth cleared to 1, so the triangle (depth 0.5) must pass and turn the target red.
    RenderPassDesc b = a;
    b.clearDepth = 1.0f;
    auto passB = enc->beginRenderPass(b);
    passB->setPipeline(*depthTested);
    passB->setVertexBuffer(0, *vb);
    passB->draw(3);
    passB->end();
    dev.submit(*enc);

    bool called = false;
    dev.readTextureAsync(*target, [&](std::span<const std::byte> px) {
        called = true;
        CHECK((px.size() == 256 && uint8_t(px[0]) == 255 && uint8_t(px[2]) == 0));
    });
    dev.poll();
    CHECK(called);
}

// The workgroup counts come from a buffer, past its start; what lies behind them stays untouched.
TEST_CASE("compute with workgroup counts from a buffer") {
    Device& dev = *g_device;
    const std::vector<uint32_t> zeros(192, 0);
    auto out = dev.createBuffer({192 * 4, BufferUsage::Storage | BufferUsage::CopySrc | BufferUsage::CopyDst});
    dev.writeBuffer(*out, 0, std::as_bytes(std::span(zeros)));
    const uint32_t value[4] = {1000, 0, 0, 0}, words[4] = {9, 2, 1, 1};
    auto params = dev.createBuffer({16, BufferUsage::Uniform | BufferUsage::CopyDst});
    dev.writeBuffer(*params, 0, std::as_bytes(std::span(value)));
    auto counts = dev.createBuffer({16, BufferUsage::Indirect | BufferUsage::Storage | BufferUsage::CopyDst});
    dev.writeBuffer(*counts, 0, std::as_bytes(std::span(words)));

    auto layout = dev.createBindGroupLayout({{{0, BindingType::StorageBuffer, ShaderStage::Compute, false},
                                              {1, BindingType::UniformBuffer, ShaderStage::Compute, false}}});
    BindGroupDesc group;
    group.layout = layout.get();
    group.entries = {{0, out.get(), 0, 0}, {1, params.get(), 0, 16}};
    auto bindGroup = dev.createBindGroup(group);
    auto cs = dev.createShaderModule({ShaderStage::Compute, "main", spirv(k_fill_comp)});
    auto pipeline = dev.createComputePipeline({cs.get(), {layout.get()}});
    auto enc = dev.createCommandEncoder();
    auto pass = enc->beginComputePass();
    pass->setPipeline(*pipeline);
    pass->setBindGroup(0, *bindGroup);
    pass->dispatchIndirect(*counts, 4);
    pass->end();
    dev.submit(*enc);

    std::vector<uint32_t> values;
    dev.readBufferAsync(*out, 0, 192 * 4, [&](std::span<const std::byte> b) {
        values.resize(b.size() / 4);
        std::memcpy(values.data(), b.data(), b.size());
    });
    dev.poll();
    REQUIRE(values.size() == 192);
    CHECK(values[0] == 1000);
    CHECK(values[127] == 1127);
    CHECK(values[128] == 0);
}

// Two dispatches in one pass with different dynamic offsets into one uniform buffer.
TEST_CASE("compute with dynamic uniform offsets") {
    Device& dev = *g_device;
    const uint64_t slot = alignUp(sizeof(uint32_t), dev.limits().minUniformBufferOffsetAlignment);
    auto out = dev.createBuffer({2 * 64 * 4, BufferUsage::Storage | BufferUsage::CopySrc});
    auto params = dev.createBuffer({2 * slot, BufferUsage::Uniform | BufferUsage::CopyDst});
    std::vector<std::byte> init(2 * slot);
    const uint32_t v0 = 1000, v1 = 5000;
    std::memcpy(init.data(), &v0, 4);
    std::memcpy(init.data() + slot, &v1, 4);
    dev.writeBuffer(*params, 0, init);

    auto layout = dev.createBindGroupLayout(
        {{{0, BindingType::StorageBuffer, ShaderStage::Compute, false},
          {1, BindingType::UniformBuffer, ShaderStage::Compute, true}}});
    BindGroupDesc bgd;
    bgd.layout = layout.get();
    bgd.entries = {{0, out.get(), 0, 0}, {1, params.get(), 0, 4}};
    auto bg = dev.createBindGroup(bgd);
    auto cs = dev.createShaderModule({ShaderStage::Compute, "main", spirv(k_fill_comp)});
    auto pipeline = dev.createComputePipeline({cs.get(), {layout.get()}});

    auto enc = dev.createCommandEncoder();
    auto pass = enc->beginComputePass();
    pass->setPipeline(*pipeline);
    const uint32_t off0 = 0, off1 = static_cast<uint32_t>(slot);
    pass->setBindGroup(0, *bg, std::span(&off0, 1));
    pass->dispatch(1);
    pass->setBindGroup(0, *bg, std::span(&off1, 1));
    pass->dispatch(1);
    pass->end();
    dev.submit(*enc);

    bool called = false;
    dev.readBufferAsync(*out, 0, 128 * 4, [&](std::span<const std::byte> b) {
        called = true;
        const auto* u = reinterpret_cast<const uint32_t*>(b.data());
        // both dispatches write the same 64 elements; the second one wins
        CHECK((u[0] == 5000 && u[63] == 5063));
    });
    dev.poll();
    CHECK(called);
}

static void writeFile(const std::filesystem::path& p, const std::string& t) {
    std::ofstream(p) << t;
}

// A broken edit keeps the previous module; fixing the file brings the new one in.
TEST_CASE("ReloadableShader keeps the old module on a broken edit") {
    Device& dev = *g_device;
    const auto dir = std::filesystem::temp_directory_path() / "plr_reload_test";
    std::filesystem::create_directories(dir);
    const auto path = dir / "r.frag";
    const std::string good = R"(#version 450
layout(location = 0) out vec4 o;
void main() { o = vec4(COLOR); }
)";
    auto withColor = [&](const char* c) {
        std::string t = good;
        t.replace(t.find("COLOR"), 5, c);
        return t;
    };
    writeFile(path, withColor("1.0"));
    shader::ReloadableShader rs(dev, path);
    CHECK(rs.version() == 1);
    CHECK(!rs.needsReload());

    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    writeFile(path, withColor("undefinedSymbol"));
    CHECK(rs.needsReload());
    auto* before = &rs.module();
    CHECK(!rs.reload());
    CHECK((rs.version() == 1 && &rs.module() == before));
    CHECK(rs.lastError().find("r.frag") != std::string::npos); // error mapped to the file

    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    writeFile(path, withColor("0.5"));
    CHECK(rs.needsReload());
    CHECK((rs.reload() && rs.version() == 2 && rs.lastError().empty()));
    std::filesystem::remove_all(dir);
}

int main(int argc, char** argv) {
    // CI sets PLR_REQUIRE_GL=1 (and runs under Xvfb with Mesa llvmpipe), so a missing context
    // fails the run instead of silently skipping every GL test.
    const char* require = std::getenv("PLR_REQUIRE_GL");
    const int noContext = require && *require && std::string(require) != "0" ? 1 : 77;
    if (!glfwInit()) {
        std::printf("glfwInit failed (no display?)%s\n", noContext == 77 ? ", skipping" : "");
        return noContext;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* w = glfwCreateWindow(64, 64, "plr gl tests", nullptr, nullptr);
    if (!w) {
        std::printf("no OpenGL 4.3 context available%s\n", noContext == 77 ? ", skipping" : "");
        glfwTerminate();
        return noContext;
    }
    glfwMakeContextCurrent(w);
    glewExperimental = GL_TRUE;
    glewInit();
    glGetError(); // glewInit leaves a spurious GL_INVALID_ENUM on core profiles
    std::printf("GL %s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));

    int result = 0;
    {
        auto dev = rhi::gl::createDevice();
        g_device = dev.get();
        doctest::Context context(argc, argv);
        result = context.run();
        g_device = nullptr;
    }
    // Checked outside the test cases: errors can be raised while the device is destroyed.
    const uint32_t glErrors = rhi::gl::errorCount();
    if (glErrors != 0) std::printf("FAIL: %u OpenGL error(s) reported during the tests\n", glErrors);

    glfwDestroyWindow(w);
    glfwTerminate();
    return result != 0 ? result : (glErrors != 0 ? 1 : 0);
}
