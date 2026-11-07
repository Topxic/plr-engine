#include "plr/shader/Reflection.h"
#include "plr/shader/ShaderCompiler.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>

using namespace plr;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);                               \
            ++failures;                                                                            \
        }                                                                                          \
    } while (0)

static void write(const fs::path& p, const std::string& text) {
    std::ofstream(p) << text;
}

int main() {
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
    if (!ok.ok) std::printf("%s\n", ok.log.c_str());
    CHECK(ok.ok && !ok.spirv.empty());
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
    if (!diamond.ok) std::printf("%s\n", diamond.log.c_str());
    CHECK(diamond.ok);

    // GLSL 430 output with set 1 / binding 1 flattened to 17
    std::string glsl, err;
    CHECK(shader::spirvToGlsl430(ok.spirv, glsl, err));
    CHECK(glsl.find("#version 430") != std::string::npos);
    CHECK(glsl.find("binding = 17") != std::string::npos);

    // reflection offsets follow std140
    std::vector<shader::BlockInfo> blocks;
    CHECK(shader::reflectBlocks(ok.spirv, blocks, err) && blocks.size() == 1);
    if (blocks.size() == 1) {
        const auto& b = blocks[0];
        CHECK(b.set == 1 && b.binding == 1 && b.isUniform);
        CHECK(b.members.size() == 3);
        CHECK(b.members[0].offset == 0 && b.members[1].offset == 16 && b.members[2].offset == 28);
        CHECK(b.size == 32);
    }

    // reflection survives the build -> web runtime trip through JSON, and bad data is rejected
    {
        std::vector<shader::BlockInfo> back;
        std::string jerr;
        CHECK(shader::blocksFromJson(shader::blocksToJson(blocks), back, jerr) && back.size() == 1);
        if (back.size() == 1 && blocks.size() == 1) {
            CHECK(back[0].set == 1 && back[0].binding == 1 && back[0].size == blocks[0].size);
            CHECK(back[0].members.size() == 3 && back[0].members[1].offset == 16);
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
    std::printf(failures ? "%d failure(s)\n" : "all shader tests passed\n", failures);
    return failures ? 1 : 0;
}
