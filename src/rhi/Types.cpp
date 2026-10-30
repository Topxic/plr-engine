#include "darling/rhi/Types.h"

namespace darling::rhi {

std::string_view toString(Format format) {
    switch (format) {
    case Format::Undefined: return "Undefined";
    case Format::R8Unorm: return "R8Unorm";
    case Format::RG8Unorm: return "RG8Unorm";
    case Format::RGBA8Unorm: return "RGBA8Unorm";
    case Format::RGBA8UnormSrgb: return "RGBA8UnormSrgb";
    case Format::BGRA8Unorm: return "BGRA8Unorm";
    case Format::R16Float: return "R16Float";
    case Format::RGBA16Float: return "RGBA16Float";
    case Format::R32Float: return "R32Float";
    case Format::RG32Float: return "RG32Float";
    case Format::RGB32Float: return "RGB32Float";
    case Format::RGBA32Float: return "RGBA32Float";
    case Format::Depth24Plus: return "Depth24Plus";
    case Format::Depth32Float: return "Depth32Float";
    }
    return "Unknown";
}

uint32_t bytesPerTexel(Format format) {
    switch (format) {
    case Format::Undefined: return 0;
    case Format::R8Unorm: return 1;
    case Format::RG8Unorm:
    case Format::R16Float: return 2;
    case Format::RGBA8Unorm:
    case Format::RGBA8UnormSrgb:
    case Format::BGRA8Unorm:
    case Format::R32Float:
    case Format::Depth24Plus:
    case Format::Depth32Float: return 4;
    case Format::RG32Float:
    case Format::RGBA16Float: return 8;
    case Format::RGB32Float: return 12;
    case Format::RGBA32Float: return 16;
    }
    return 0;
}

} // namespace darling::rhi
