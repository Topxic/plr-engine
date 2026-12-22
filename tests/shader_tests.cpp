#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "plr/shader/Reflection.h"
#include "plr/shader/ShaderCompiler.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>

using namespace plr;
namespace fs = std::filesystem;

static void write(const fs::path& p, const std::string& text) {
    std::ofstream(p) << text;
}

// One case: later steps reuse the files and SPIR-V of earlier ones.
TEST_CASE("GLSL compile, include, cross-compile, reflection and file watching") {
    const fs::path dir = fs::temp_directory_path() / "plr_shader_tests";
    fs::create_directories(dir / "common");

    write(dir / "common" / "params.glsl", R"(
layout(std140, set = 1, binding = 1) uniform Params {
    float a;
    vec3 b;
    int c;
} params;
)");
    write(dir / "ok.frag", R"(#version 450
#extension GL_GOOGLE_include_directive : require
#include "common/params.glsl"
layout(location = 0) out vec4 outColor;
void main() { outColor = vec4(params.a, params.b.x, float(params.c), 1.0); }
)");

    auto ok = shader::compileGlslFile(dir / "ok.frag", {dir});
    INFO(ok.log);
    CHECK((ok.ok && !ok.spirv.empty()));
    CHECK(ok.dependencies.size() >= 2); // main file + include

    // diamond include: params.glsl reached through two headers must only be pasted once
    write(dir / "common" / "a.glsl", "#extension GL_GOOGLE_include_directive : require\n#include \"common/params.glsl\"\n");
    write(dir / "common" / "b.glsl", "#extension GL_GOOGLE_include_directive : require\n#include \"common/params.glsl\"\n");
    write(dir / "diamond.frag", R"(#version 450
#extension GL_GOOGLE_include_directive : require
#include "common/a.glsl"
#include "common/b.glsl"
#include "common/params.glsl"
layout(location = 0) out vec4 outColor;
void main() { outColor = vec4(params.a, params.b.x, float(params.c), 1.0); }
)");
    auto diamond = shader::compileGlslFile(dir / "diamond.frag", {dir});
    INFO(diamond.log);
    CHECK(diamond.ok);

    // GLSL 430 output with set 1 / binding 1 flattened to 17
    std::string glsl, err;
    CHECK(shader::spirvToGlsl430(ok.spirv, glsl, err));
    CHECK(glsl.find("#version 430") != std::string::npos);
    CHECK(glsl.find("binding = 17") != std::string::npos);

    // reflection offsets follow std140
    std::vector<shader::BlockInfo> blocks;
    CHECK((shader::reflectBlocks(ok.spirv, blocks, err) && blocks.size() == 1));
    if (blocks.size() == 1) {
        const auto& b = blocks[0];
        CHECK((b.set == 1 && b.binding == 1 && b.isUniform));
        CHECK(b.members.size() == 3);
        CHECK((b.members[0].offset == 0 && b.members[1].offset == 16 && b.members[2].offset == 28));
        CHECK(b.size == 32);
    }

    // reflection survives the build -> web runtime trip through JSON, and bad data is rejected
    {
        std::vector<shader::BlockInfo> back;
        std::string jerr;
        CHECK((shader::blocksFromJson(shader::blocksToJson(blocks), back, jerr) && back.size() == 1));
        if (back.size() == 1 && blocks.size() == 1) {
            CHECK((back[0].set == 1 && back[0].binding == 1 && back[0].size == blocks[0].size));
            CHECK((back[0].members.size() == 3 && back[0].members[1].offset == 16));
            CHECK(back[0].alignedSize() == 32);
        }
        std::vector<shader::BlockInfo> none;
        CHECK(!shader::blocksFromJson("{\"not\": \"an array\"}", none, jerr));
    }

    // an error inside an include is reported against the include's file name
    write(dir / "common" / "broken.glsl", "float broken() { return undefinedSymbol; }\n");
    write(dir / "bad.frag", R"(#version 450
#extension GL_GOOGLE_include_directive : require
#include "common/broken.glsl"
layout(location = 0) out vec4 o;
void main() { o = vec4(broken()); }
)");
    auto bad = shader::compileGlslFile(dir / "bad.frag", {dir});
    CHECK(!bad.ok);
    CHECK(bad.log.find("broken.glsl") != std::string::npos);

    // loose uniforms are rejected under Vulkan rules
    write(dir / "loose.frag", R"(#version 450
uniform float loose;
layout(location = 0) out vec4 o;
void main() { o = vec4(loose); }
)");
    CHECK(!shader::compileGlslFile(dir / "loose.frag", {dir}).ok);

    // hot reload: changing an include is detected through the dependency list
    shader::FileWatcher watcher;
    watcher.track(ok.dependencies);
    CHECK(!watcher.pollChanged());
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    write(dir / "common" / "params.glsl", "// edited\n");
    CHECK(watcher.pollChanged());
    CHECK(!watcher.pollChanged());

    fs::remove_all(dir);
}

TEST_CASE("GLSL ES 3.00 for WebGL 2 carries bindings in its names") {
    const char* vert = R"(#version 450
layout(location = 0) in vec2 pos;
layout(location = 0) out vec2 tc;
void main() { tc = pos; gl_Position = vec4(pos, 0.5, 1.0); }
)";
    const char* frag = R"(#version 450
#extension GL_EXT_samplerless_texture_functions : require
layout(std140, set = 0, binding = 2) uniform Params { vec4 color; int n; };
layout(set = 1, binding = 1) uniform texture3D volume;
layout(set = 1, binding = 3) uniform sampler smp;
layout(set = 0, binding = 4) uniform texture2D data;
layout(location = 0) in vec2 tc;
layout(location = 0) out vec4 outColor;
void main() {
    outColor = color * float(n) + textureLod(sampler3D(volume, smp), vec3(tc, 0.5), 0.0) +
               texelFetch(data, ivec2(gl_FragCoord.xy), 0);
}
)";
    std::string glsl, err;
    auto v = shader::compileGlsl(rhi::ShaderStage::Vertex, vert, "a.vert");
    INFO(v.log);
    REQUIRE(v.ok);
    REQUIRE(shader::spirvToGlslEs300(v.spirv, glsl, err));
    INFO(glsl);
    CHECK(glsl.find("#version 300 es") != std::string::npos);
    CHECK(glsl.find("vec2 plr_v0") != std::string::npos);
    CHECK(glsl.find("2.0 * gl_Position.z - gl_Position.w") != std::string::npos); // depth 0..1

    auto f = shader::compileGlsl(rhi::ShaderStage::Fragment, frag, "a.frag");
    INFO(f.log);
    REQUIRE(f.ok);
    REQUIRE_MESSAGE(shader::spirvToGlslEs300(f.spirv, glsl, err), err);
    CHECK(glsl.find("uniform plr_ub_2") != std::string::npos);
    CHECK(glsl.find("sampler3D plr_tex_17_19") != std::string::npos);
    CHECK(glsl.find("sampler2D plr_tex_4_none") != std::string::npos);
    CHECK(glsl.find("in vec2 plr_v0") != std::string::npos);

    // The desktop backend gets the same shader, with a pair that has no sampler.
    std::vector<shader::SamplerPair> pairs;
    REQUIRE(shader::spirvToGlsl430(f.spirv, glsl, err, &pairs));
    REQUIRE(pairs.size() == 2);
    CHECK((pairs[0].samplerBinding == shader::kNoSampler || pairs[1].samplerBinding == shader::kNoSampler));

    // Blocks that are declared but not used would have to be bound all the same.
    auto u = shader::compileGlsl(rhi::ShaderStage::Fragment, R"(#version 450
layout(std140, set = 0, binding = 0) uniform Unused { vec4 a; };
layout(std140, set = 0, binding = 1) uniform Used { vec4 b; };
layout(location = 0) out vec4 color;
void main() { color = b; }
)", "u.frag");
    REQUIRE(u.ok);
    REQUIRE(shader::spirvToGlslEs300(u.spirv, glsl, err));
    CHECK(glsl.find("plr_ub_0") == std::string::npos);
    CHECK(glsl.find("plr_ub_1") != std::string::npos);

    auto c = shader::compileGlsl(rhi::ShaderStage::Compute, R"(#version 450
layout(local_size_x = 1) in;
layout(std430, set = 0, binding = 0) buffer B { float x[]; };
void main() { x[0] = 1.0; }
)", "a.comp");
    REQUIRE(c.ok);
    CHECK(!shader::spirvToGlslEs300(c.spirv, glsl, err));
    CHECK(err.find("compute") != std::string::npos);
}
