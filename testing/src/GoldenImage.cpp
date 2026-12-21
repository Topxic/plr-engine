#include "plr/testing/GoldenImage.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

// Private copies of stb: a test binary may also link its own stb implementation.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STB_ONLY_PNG
#include <stb_image.h>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace plr::testing {

namespace fs = std::filesystem;

bool writePng(const fs::path& path, std::span<const std::byte> rgba, uint32_t width, uint32_t height) {
    if (rgba.size() != size_t(width) * height * 4) return false;
    std::error_code ec;
    if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
    return stbi_write_png(path.string().c_str(), int(width), int(height), 4, rgba.data(),
                          int(width * 4)) != 0;
}

void flipRows(std::span<std::byte> rgba, uint32_t width, uint32_t height) {
    const size_t row = size_t(width) * 4;
    std::vector<std::byte> tmp(row);
    for (uint32_t y = 0; y < height / 2; ++y) {
        std::byte* a = rgba.data() + y * row;
        std::byte* b = rgba.data() + (height - 1 - y) * row;
        std::memcpy(tmp.data(), a, row);
        std::memcpy(a, b, row);
        std::memcpy(b, tmp.data(), row);
    }
}

bool readPam(const fs::path& path, Image& image, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = "cannot open " + path.string();
        return false;
    }
    std::string line, magic;
    std::getline(f, magic);
    if (magic != "P7") {
        error = path.string() + " is not a PAM (P7) file";
        return false;
    }
    uint32_t w = 0, h = 0, depth = 0, maxval = 0;
    while (std::getline(f, line) && line != "ENDHDR") {
        std::istringstream in(line);
        std::string key;
        in >> key;
        if (key == "WIDTH") in >> w;
        else if (key == "HEIGHT") in >> h;
        else if (key == "DEPTH") in >> depth;
        else if (key == "MAXVAL") in >> maxval;
    }
    if (depth != 4 || maxval != 255 || w == 0 || h == 0) {
        error = path.string() + ": expected a 4-channel, 8-bit PAM";
        return false;
    }
    image.width = w;
    image.height = h;
    image.rgba.resize(size_t(w) * h * 4);
    f.read(reinterpret_cast<char*>(image.rgba.data()), static_cast<std::streamsize>(image.rgba.size()));
    if (!f) {
        error = path.string() + ": truncated pixel data";
        return false;
    }
    return true;
}

static bool updateRequested() {
    const char* v = std::getenv("PLR_UPDATE_GOLDEN");
    return v && *v && std::strcmp(v, "0") != 0;
}

GoldenResult compareGolden(const fs::path& goldenDir, const fs::path& outDir, const std::string& name,
                           std::span<const std::byte> rgba, uint32_t width, uint32_t height,
                           const GoldenOptions& options) {
    GoldenResult r;
    const fs::path golden = goldenDir / (name + ".png");
    const fs::path actualPath = outDir / (name + ".actual.png");
    if (rgba.size() != size_t(width) * height * 4) {
        r.message = name + ": readback has " + std::to_string(rgba.size()) + " bytes, expected " +
                    std::to_string(size_t(width) * height * 4);
        return r;
    }
    if (updateRequested()) {
        r.ok = writePng(golden, rgba, width, height);
        r.message = r.ok ? name + ": reference written to " + golden.string()
                         : name + ": could not write " + golden.string();
        return r;
    }

    int w = 0, h = 0, n = 0;
    stbi_uc* ref = stbi_load(golden.string().c_str(), &w, &h, &n, 4);
    if (!ref) {
        writePng(actualPath, rgba, width, height);
        r.message = name + ": no reference at " + golden.string() + " (actual image: " +
                    actualPath.string() + "). Run with PLR_UPDATE_GOLDEN=1 to create it.";
        return r;
    }
    if (uint32_t(w) != width || uint32_t(h) != height) {
        stbi_image_free(ref);
        writePng(actualPath, rgba, width, height);
        r.message = name + ": reference is " + std::to_string(w) + "x" + std::to_string(h) +
                    ", actual is " + std::to_string(width) + "x" + std::to_string(height);
        return r;
    }

    const auto* act = reinterpret_cast<const uint8_t*>(rgba.data());
    std::vector<uint8_t> diff(rgba.size());
    size_t bad = 0;
    for (size_t p = 0; p < size_t(width) * height; ++p) {
        int worst = 0;
        for (int c = 0; c < 4; ++c) worst = std::max(worst, std::abs(int(act[p * 4 + c]) - int(ref[p * 4 + c])));
        r.maxChannelDifference = std::max(r.maxChannelDifference, worst);
        const bool mismatch = worst > options.channelTolerance;
        bad += mismatch;
        // diff image: mismatches in red (brighter = larger), matches as a dim grey copy
        const uint8_t grey = uint8_t((act[p * 4] + act[p * 4 + 1] + act[p * 4 + 2]) / 12);
        diff[p * 4 + 0] = mismatch ? uint8_t(std::min(255, 64 + worst * 4)) : grey;
        diff[p * 4 + 1] = mismatch ? 0 : grey;
        diff[p * 4 + 2] = mismatch ? 0 : grey;
        diff[p * 4 + 3] = 255;
    }
    stbi_image_free(ref);

    r.mismatchFraction = double(bad) / double(size_t(width) * height);
    r.ok = r.mismatchFraction <= options.maxMismatchFraction;
    r.message = name + ": " + std::to_string(bad) + " of " + std::to_string(size_t(width) * height) +
                " pixels differ by more than " + std::to_string(options.channelTolerance) +
                " (largest difference " + std::to_string(r.maxChannelDifference) + ")";
    if (!r.ok) {
        const fs::path diffPath = outDir / (name + ".diff.png");
        writePng(actualPath, rgba, width, height);
        writePng(diffPath, std::as_bytes(std::span(diff)), width, height);
        r.message += "; see " + actualPath.string() + " and " + diffPath.string() +
                     ", or rerun with PLR_UPDATE_GOLDEN=1 if the change is intended";
    }
    return r;
}

} // namespace plr::testing
