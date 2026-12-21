#pragma once
// Deterministic frame capture for render regression tests (desktop platform).
//
// Environment variables, read once at startup by platform::run:
//   PLR_FIXED_DT=<seconds>    every App::onUpdate gets this dt instead of the measured one
//   PLR_CAPTURE_FRAME=<n>     after frame n (1-based) has rendered, read back the scene texture
//                             (the one passed to ui::sceneViewport) or, for apps that render
//                             straight to the window, the window itself; write it and exit
//   PLR_CAPTURE_OUT=<path>    where to write it: binary PAM (P7, RGB_ALPHA, top row first)
//
// Without PLR_CAPTURE_FRAME nothing changes. plr::testing compares the PAM with a golden PNG
// (plr-golden, plr_add_render_test in cmake/PlrRenderTest.cmake).

#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace plr::platform {

struct CaptureSettings {
    std::optional<float> fixedDt;
    uint64_t captureFrame = 0; // 0 = no capture
    std::string capturePath;

    static CaptureSettings fromEnvironment();
};

/// Writes an RGBA8 image (rows top to bottom) as a binary PAM file. Returns false on failure.
bool writePam(const std::string& path, std::span<const std::byte> rgba, uint32_t width, uint32_t height);

} // namespace plr::platform
