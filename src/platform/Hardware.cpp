#include "plr/platform/Hardware.h"

#include "plr/rhi/Device.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string_view>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>

// clang-format off
/// The GPU's name from a throwaway WebGL context: "ANGLE (NVIDIA, NVIDIA GeForce RTX 3060 ...)",
/// where WebGPU only tells the maker and the generation. The caller frees it.
EM_JS(char*, plr_js_webgl_gpu_name, (), {
    const gl = document.createElement('canvas').getContext('webgl2');
    let name = "";
    if (gl) {
        // Firefox gives the name as RENDERER; elsewhere that is only "WebKit WebGL".
        const info = gl.getExtension('WEBGL_debug_renderer_info');
        name = gl.getParameter(info ? info.UNMASKED_RENDERER_WEBGL : gl.RENDERER) || "";
        gl.getExtension('WEBGL_lose_context')?.loseContext(); // browsers allow only a few at a time
    }
    return stringToNewUTF8(name);
})
EM_JS(char*, plr_js_wanted_quality, (), {
    return stringToNewUTF8(new URLSearchParams(location.search).get('quality') || "");
})
// clang-format on
#endif

namespace plr::platform {
namespace {
using core::Quality;

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

/// The GPU's name, lower case, and questions about it.
struct Name {
    std::string text;

    bool has(std::string_view part) const { return text.find(part) != std::string::npos; }
    template <typename... Parts> bool hasAny(Parts... parts) const { return (has(parts) || ...); }
    /// The number that comes next behind `key`, or 0: "adreno (tm) 740" gives 740 for "adreno". `x`
    /// counts as 5 inside a number, for WebGPU's "adreno-7xx".
    int numberAfter(std::string_view key) const {
        size_t i = text.find(key);
        if (i == std::string::npos) return 0;
        i = text.find_first_of("0123456789", i + key.size());
        int n = 0;
        for (; i < text.size() && n < 100000; ++i) {
            const char c = text[i];
            if (c == 'x' && n > 0) n = n * 10 + 5;
            else if (std::isdigit(static_cast<unsigned char>(c))) n = n * 10 + (c - '0');
            else break;
        }
        return n;
    }
};

Quality apple(const Name& gpu, const Hardware& hardware) {
    if (gpu.has("apple m") && gpu.hasAny(" pro", " max", " ultra")) return Quality::High;
    // Safari says only "Apple GPU". iPhones and iPads that are too old for WebGPU are the slow ones.
    return hardware.touchOnly && !hardware.compute ? Quality::Low : Quality::Medium;
}

Quality nvidia(const Name& gpu) {
    if (gpu.hasAny("fermi", "kepler", "maxwell", "geforce mx", "geforce gt ")) return Quality::Medium;
    const int gtx = gpu.numberAfter("gtx");
    return gtx > 0 && gtx < 1060 ? Quality::Medium : Quality::High;
}

Quality amd(const Name& gpu) {
    // Processor graphics are "Radeon 780M", "Radeon Vega 8", "RX Vega 10" or only "Radeon Graphics";
    // from WebGPU alone they look like the cards.
    if (gpu.has("vega")) return gpu.numberAfter("vega") >= 56 ? Quality::High : Quality::Medium;
    const int rx = gpu.numberAfter("radeon rx");
    return rx >= 470 && rx != 550 && rx != 560 ? Quality::High : Quality::Medium;
}

Quality intel(const Name& gpu) {
    if (gpu.hasAny("arc(tm) a", "arc(tm) b") && gpu.numberAfter("arc(tm)") >= 500) return Quality::High;
    if (gpu.hasAny("arc", "iris", " xe", "gen-12")) return Quality::Medium;
    return Quality::Low; // HD and UHD Graphics
}

} // namespace

Quality suggestQuality(const Hardware& hardware) {
    const Name gpu{lower(hardware.gpu)};
    if (gpu.hasAny("swiftshader", "llvmpipe", "softpipe", "basic render", "software")) return Quality::Low;
    // Phones, tablets and small boards
    if (gpu.has("adreno")) {
        const int model = gpu.numberAfter("adreno"); // "adreno (tm) x1-85" is a laptop's
        return model >= 730 || gpu.has(" x1") ? Quality::Medium : Quality::Low;
    }
    if (gpu.has("mali")) return gpu.numberAfter("mali-g") >= 710 ? Quality::Medium : Quality::Low;
    if (gpu.hasAny("immortalis", "xclipse")) return Quality::Medium;
    if (gpu.hasAny("powervr", "videocore", "tegra")) return Quality::Low;
    // Computers. Intel's name comes last: a discrete card may be listed together with its processor.
    if (gpu.has("apple")) return apple(gpu, hardware);
    if (gpu.hasAny("nvidia", "geforce", "quadro")) return nvidia(gpu);
    if (gpu.hasAny("amd", "radeon")) return amd(gpu);
    if (gpu.has("intel")) return intel(gpu);
    return hardware.touchOnly ? Quality::Low : Quality::Medium;
}

#ifdef __EMSCRIPTEN__

namespace {
std::string take(char* text) {
    std::string out = text ? text : "";
    std::free(text);
    return out;
}
} // namespace

Hardware detectHardware(const rhi::Device& device) {
    Hardware h{device.gpuName(), false, device.features().compute};
    h.touchOnly = EM_ASM_INT({ return matchMedia('(hover: none) and (pointer: coarse)').matches ? 1 : 0; });
    if (device.backend() == rhi::Backend::WebGPU) {
        // Only if it is the same GPU: a laptop can have two, and WebGPU can run on the other one.
        const std::string webgl = take(plr_js_webgl_gpu_name());
        const std::string maker = h.gpu.substr(0, h.gpu.find(' '));
        if (lower(webgl).find(lower(maker)) != std::string::npos) h.gpu += (h.gpu.empty() ? "" : ", ") + webgl;
    }
    return h;
}

static std::string requestedText() { return take(plr_js_wanted_quality()); }

#else

Hardware detectHardware(const rhi::Device& device) {
    return {device.gpuName(), false, device.features().compute};
}

static std::string requestedText() {
    const char* text = std::getenv("PLR_QUALITY");
    return text ? text : "";
}

#endif

std::optional<Quality> requestedQuality() {
    const std::string text = requestedText();
    if (text.empty()) return {};
    const auto quality = core::parseQuality(text);
    if (!quality) std::fprintf(stderr, "[plr] unknown quality \"%s\": use low, medium or high\n", text.c_str());
    return quality;
}

} // namespace plr::platform
