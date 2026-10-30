// Minimal dependency-free test runner; swap for doctest/GoogleTest once Conan deps are wired.
#include "darling/platform/App.h"
#include "darling/rhi/Device.h"

#include <cstdio>

using namespace darling;

static int failures = 0;
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);                               \
            ++failures;                                                                            \
        }                                                                                          \
    } while (0)

int main() {
    using namespace rhi;
    // (group, binding) -> flat GL index
    CHECK(flatBindingIndex(0, 0) == 0);
    CHECK(flatBindingIndex(1, 3) == 19);
    CHECK(flatBindingIndex(3, 15) == 63);

    // dynamic-offset slot sizing for the red-black solver parameters
    CHECK(alignUp(16, 256) == 256);
    CHECK(alignUp(256, 256) == 256);
    CHECK(alignUp(257, 256) == 512);

    CHECK(bytesPerTexel(Format::RGBA32Float) == 16);
    CHECK(bytesPerTexel(Format::RGBA16Float) == 8);
    CHECK(bytesPerTexel(Format::RGB32Float) == 12);
    CHECK(toString(Format::R16Float) == "R16Float");

    auto usage = BufferUsage::Storage | BufferUsage::CopyDst;
    CHECK(any(usage & BufferUsage::Storage));
    CHECK(!any(usage & BufferUsage::Uniform));

    // WebGPU baseline: 3D smoke's 8x8x16 workgroup must be rejected, 8x8x4 accepted
    Limits limits;
    CHECK(8u * 8 * 16 > limits.maxComputeInvocationsPerWorkgroup);
    CHECK(8u * 8 * 4 <= limits.maxComputeInvocationsPerWorkgroup);

    platform::InputState in;
    in.setKey(platform::Key::W, true);
    CHECK(in.isDown(platform::Key::W) && in.wasPressed(platform::Key::W));
    in.endFrame();
    CHECK(in.isDown(platform::Key::W) && !in.wasPressed(platform::Key::W));
    in.setKey(platform::Key::W, false);
    CHECK(in.wasReleased(platform::Key::W));
    CHECK(platform::toString(platform::Key::Q) == "Q");

    std::printf(failures ? "%d failure(s)\n" : "all tests passed\n", failures);
    return failures ? 1 : 0;
}
