// darling-shaderc: build-time shader compiler for the web build.
//   darling-shaderc <shader.{vert,frag,comp}> [-I dir]... -o <outbase>
// Writes <outbase>.spv (input for Naga -> WGSL) and <outbase>.json (uniform/storage block layouts
// for PropertySystem). Exits non-zero with the compiler log on error.
#include "darling/shader/Reflection.h"
#include "darling/shader/ShaderCompiler.h"

#include <cstdio>
#include <cstring>
#include <fstream>

namespace fs = std::filesystem;
using namespace darling;

int main(int argc, char** argv) {
    fs::path input;
    std::string outBase;
    std::vector<fs::path> includes;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "-I") && i + 1 < argc) includes.emplace_back(argv[++i]);
        else if (!std::strcmp(argv[i], "-o") && i + 1 < argc) outBase = argv[++i];
        else input = argv[i];
    }
    if (input.empty() || outBase.empty()) {
        std::fprintf(stderr, "usage: darling-shaderc <shader> [-I dir]... -o <outbase>\n");
        return 2;
    }

    const auto result = shader::compileGlslFile(input, includes);
    if (!result.ok) {
        std::fprintf(stderr, "%s\n", result.log.c_str());
        return 1;
    }
    std::vector<shader::BlockInfo> blocks;
    std::string error;
    if (!shader::reflectBlocks(result.spirv, blocks, error)) {
        std::fprintf(stderr, "reflection failed: %s\n", error.c_str());
        return 1;
    }

    std::ofstream spv(outBase + ".spv", std::ios::binary);
    spv.write(reinterpret_cast<const char*>(result.spirv.data()),
              static_cast<std::streamsize>(result.spirv.size() * 4));
    std::ofstream(outBase + ".json") << shader::blocksToJson(blocks);
    return spv.good() ? 0 : 1;
}
