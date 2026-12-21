#include "plr/platform/Capture.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace plr::platform {

CaptureSettings CaptureSettings::fromEnvironment() {
    CaptureSettings s;
    if (const char* dt = std::getenv("PLR_FIXED_DT"); dt && *dt) s.fixedDt = std::strtof(dt, nullptr);
    if (const char* f = std::getenv("PLR_CAPTURE_FRAME"); f && *f) s.captureFrame = std::strtoull(f, nullptr, 10);
    if (const char* out = std::getenv("PLR_CAPTURE_OUT"); out && *out) s.capturePath = out;
    if (s.captureFrame > 0 && s.capturePath.empty()) s.capturePath = "capture.pam";
    return s;
}

bool writePam(const std::string& path, std::span<const std::byte> rgba, uint32_t width, uint32_t height) {
    if (rgba.size() != size_t(width) * height * 4) return false;
    std::ofstream f(path, std::ios::binary);
    f << "P7\nWIDTH " << width << "\nHEIGHT " << height << "\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
    f.write(reinterpret_cast<const char*>(rgba.data()), static_cast<std::streamsize>(rgba.size()));
    return f.good();
}

} // namespace plr::platform
