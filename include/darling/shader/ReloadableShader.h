#pragma once

#include "darling/rhi/Device.h"
#include "darling/shader/ShaderCompiler.h"

#include <memory>

namespace darling::shader {

/// A shader module that can be recompiled while the app runs (desktop debug builds).
/// A failed reload logs the error and keeps the previous module, so a typo never kills the app.
class ReloadableShader {
public:
    /// Throws std::runtime_error if the initial compile fails.
    ReloadableShader(rhi::Device& device, std::filesystem::path path,
                     std::vector<std::filesystem::path> includeDirs = {});

    rhi::ShaderModule& module() { return *module_; }
    /// Incremented on every successful (re)compile; pipelines are rebuilt when it changes.
    uint32_t version() const { return version_; }
    const std::vector<BlockInfo>& blocks() const { return blocks_; }
    const std::string& lastError() const { return lastError_; }

    /// True if a dependency changed on disk since the last check.
    bool needsReload() { return watcher_.pollChanged(); }
    /// Recompiles now. Returns true if the module was replaced.
    bool reload();

private:
    bool compile(bool first);

    rhi::Device& device_;
    std::filesystem::path path_;
    std::vector<std::filesystem::path> includeDirs_;
    std::unique_ptr<rhi::ShaderModule> module_;
    std::vector<BlockInfo> blocks_;
    FileWatcher watcher_;
    uint32_t version_ = 0;
    std::string lastError_;
};

} // namespace darling::shader
