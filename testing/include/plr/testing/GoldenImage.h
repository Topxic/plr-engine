#pragma once
// Golden-image comparison for render tests: compare an RGBA8 readback against a reference PNG.
//
// On a mismatch, <name>.actual.png and <name>.diff.png are written to the output directory so the
// failure can be inspected (CI uploads them). With PLR_UPDATE_GOLDEN=1 in the environment the
// reference is (re)written from the actual image and the comparison passes.

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

namespace plr::testing {

struct GoldenOptions {
    /// Largest per-channel difference (0-255) that still counts as a matching pixel.
    int channelTolerance = 2;
    /// Fraction of pixels (0-1) allowed to exceed channelTolerance, for rasterisation-edge noise.
    double maxMismatchFraction = 0.0;
};

struct GoldenResult {
    bool ok = false;
    /// Human-readable outcome: what differed and where the debug images went.
    std::string message;
    double mismatchFraction = 0.0;
    int maxChannelDifference = 0;
};

/// Compares `rgba` (width x height, 4 bytes per pixel, rows top to bottom) with
/// `<goldenDir>/<name>.png`. Debug images go to `outDir`.
GoldenResult compareGolden(const std::filesystem::path& goldenDir, const std::filesystem::path& outDir,
                           const std::string& name, std::span<const std::byte> rgba, uint32_t width,
                           uint32_t height, const GoldenOptions& options = {});

/// Writes an RGBA8 image as PNG. Returns false on failure.
bool writePng(const std::filesystem::path& path, std::span<const std::byte> rgba, uint32_t width,
              uint32_t height);

/// Flips rows in place, for readbacks that come bottom-up (OpenGL).
void flipRows(std::span<std::byte> rgba, uint32_t width, uint32_t height);

} // namespace plr::testing
