#pragma once

#include "plr/shader/ShaderCompiler.h"

#include <string>
#include <vector>

namespace plr::shader {

/// Block layouts travel from the build-time compiler to the web runtime as JSON, because no
/// shader compiler (and so no reflection) ships to the browser.
std::string blocksToJson(const std::vector<BlockInfo>& blocks);
bool blocksFromJson(const std::string& json, std::vector<BlockInfo>& blocks, std::string& error);

} // namespace plr::shader
