#include "darling/shader/ShaderCompiler.h"

#include <system_error>

namespace darling::shader {
namespace fs = std::filesystem;

void FileWatcher::track(const std::vector<fs::path>& files) {
    files_.clear();
    for (const auto& f : files) {
        std::error_code ec;
        auto t = fs::last_write_time(f, ec);
        files_.push_back({f, ec ? fs::file_time_type::min() : t});
    }
}

bool FileWatcher::pollChanged() {
    bool changed = false;
    for (auto& e : files_) {
        std::error_code ec;
        auto t = fs::last_write_time(e.path, ec);
        if (ec) t = fs::file_time_type::min();
        if (t != e.time) {
            e.time = t;
            changed = true;
        }
    }
    return changed;
}

} // namespace darling::shader
