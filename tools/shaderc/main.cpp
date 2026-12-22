// plr-shaderc: build-time shader compiler for the web build.
//   plr-shaderc <shader.{vert,frag,comp}> [-I dir]... [--check-glsl430] -o <outbase>
// Writes <outbase>.spv (input for Naga -> WGSL), <outbase>.json (uniform/storage block layouts
// for PropertySystem) and, for vertex and fragment shaders, <outbase>.essl (GLSL ES 3.00 for
// WebGL 2). That file is empty if the shader uses something WebGL 2 lacks, such as a storage buffer:
// an app that runs there brings another shader for the purpose, and gets an error if it does not.
// Exits non-zero with the compiler log on error.
// --check-glsl430 also cross-compiles to GLSL 430, as the desktop OpenGL backend does at runtime,
// so one call checks a shader for both backends (Naga then checks the WGSL side).
#include "plr/shader/Reflection.h"
#include "plr/shader/ShaderCompiler.h"

#include <cstdio>
#include <cstring>
#include <fstream>

namespace fs = std::filesystem;
using namespace plr;

int main(int argc, char** argv) {
    fs::path input;
    std::string outBase;
    std::vector<fs::path> includes;
    bool checkGlsl430 = false;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "-I") && i + 1 < argc) includes.emplace_back(argv[++i]);
        else if (!std::strcmp(argv[i], "-o") && i + 1 < argc) outBase = argv[++i];
        else if (!std::strcmp(argv[i], "--check-glsl430")) checkGlsl430 = true;
        else input = argv[i];
    }
    if (input.empty() || outBase.empty()) {
        std::fprintf(stderr, "usage: plr-shaderc <shader> [-I dir]... [--check-glsl430] -o <outbase>\n");
        return 2;
    }

    const auto result = shader::compileGlslFile(input, includes);
    if (!result.ok) {
        std::fprintf(stderr, "%s\n", result.log.c_str());
        return 1;
    }
    std::string error;
    if (checkGlsl430) {
        std::string glsl;
        if (!shader::spirvToGlsl430(result.spirv, glsl, error)) {
            std::fprintf(stderr, "%s: SPIR-V to GLSL 430 failed: %s\n", input.string().c_str(), error.c_str());
            return 1;
        }
    }
    std::vector<shader::BlockInfo> blocks;
    if (!shader::reflectBlocks(result.spirv, blocks, error)) {
        std::fprintf(stderr, "reflection failed: %s\n", error.c_str());
        return 1;
    }

    std::ofstream spv(outBase + ".spv", std::ios::binary);
    spv.write(reinterpret_cast<const char*>(result.spirv.data()),
              static_cast<std::streamsize>(result.spirv.size() * 4));
    std::ofstream(outBase + ".json") << shader::blocksToJson(blocks);
    if (input.extension() != ".comp") {
        std::string essl;
        if (!shader::spirvToGlslEs300(result.spirv, essl, error)) essl.clear();
        std::ofstream(outBase + ".essl", std::ios::binary) << essl;
    }
    return spv.good() ? 0 : 1;
}
