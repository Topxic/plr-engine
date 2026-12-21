// Backend-independent RHI and input helpers.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "plr/platform/App.h"
#include "plr/rhi/Device.h"

using namespace plr;
using namespace plr::rhi;

TEST_CASE("flatBindingIndex maps (group, binding) to a flat GL index") {
    CHECK(flatBindingIndex(0, 0) == 0);
    CHECK(flatBindingIndex(1, 3) == 19);
    CHECK(flatBindingIndex(3, 15) == 63);
}

TEST_CASE("alignUp sizes dynamic-offset slots for the red-black solver parameters") {
    CHECK(alignUp(16, 256) == 256);
    CHECK(alignUp(256, 256) == 256);
    CHECK(alignUp(257, 256) == 512);
}

TEST_CASE("texture formats") {
    CHECK(bytesPerTexel(Format::RGBA32Float) == 16);
    CHECK(bytesPerTexel(Format::RGBA16Float) == 8);
    CHECK(bytesPerTexel(Format::RGB32Float) == 12);
    CHECK(toString(Format::R16Float) == "R16Float");
}

TEST_CASE("buffer usage flags combine and test") {
    auto usage = BufferUsage::Storage | BufferUsage::CopyDst;
    CHECK(any(usage & BufferUsage::Storage));
    CHECK(!any(usage & BufferUsage::Uniform));
}

TEST_CASE("WebGPU baseline limits reject 3D smoke's 8x8x16 workgroup and accept 8x8x4") {
    Limits limits;
    CHECK(8u * 8 * 16 > limits.maxComputeInvocationsPerWorkgroup);
    CHECK(8u * 8 * 4 <= limits.maxComputeInvocationsPerWorkgroup);
}

TEST_CASE("InputState tracks pressed, held and released keys across frames") {
    platform::InputState in;
    in.setKey(platform::Key::W, true);
    CHECK((in.isDown(platform::Key::W) && in.wasPressed(platform::Key::W)));
    in.endFrame();
    CHECK((in.isDown(platform::Key::W) && !in.wasPressed(platform::Key::W)));
    in.setKey(platform::Key::W, false);
    CHECK(in.wasReleased(platform::Key::W));
    CHECK(platform::toString(platform::Key::Q) == "Q");
}
