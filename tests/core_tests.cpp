#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "plr/core/Camera.h"
#include "plr/core/Controls.h"
#include "plr/core/PropertySystem.h"
#include "plr/core/Quality.h"
#include "plr/platform/Hardware.h"
#include "plr/shader/ShaderCompiler.h"

#include <cstring>

using namespace plr;
using namespace plr::core;

static bool near(float a, float b) { return std::abs(a - b) < 1e-4f; }

TEST_CASE("PropertySystem loads presets, clamps, round-trips through JSON") {
    // The presets of the old projects load unchanged.
    auto smoke = PropertySystem::fromJsonFile(PLR_TEST_DATA "/smokeProperties3d.json");
    CHECK((smoke.has("gridResolution") && smoke.has("gravity") && smoke.has("reset")));
    CHECK(smoke.get<glm::ivec3>("gridResolution") == glm::ivec3(32, 32, 128));
    CHECK(smoke.all().size() == 13);
    auto cloud = PropertySystem::fromJsonFile(PLR_TEST_DATA "/cloudProperties.json");
    CHECK(cloud.has("lightColor"));
    bool sawColor = false, sawButton = false;
    for (const auto& p : cloud.all()) {
        sawColor |= p.role == PropertyRole::Color;
        sawButton |= p.role == PropertyRole::Button;
    }
    CHECK((sawColor && sawButton));

    // set() clamps to the declared bounds and checks types
    smoke.set<glm::ivec3>("gridResolution", {1000, 0, 64});
    CHECK(smoke.get<glm::ivec3>("gridResolution") == glm::ivec3(256, 1, 64));
    bool threw = false;
    try { smoke.set<float>("gridResolution", 1.f); } catch (const std::runtime_error&) { threw = true; }
    CHECK(threw);
    smoke.reset();
    CHECK(smoke.get<glm::ivec3>("gridResolution") == glm::ivec3(32, 32, 128));

    // JSON round trip keeps values and bounds
    smoke.set<int>("totalIterations", 7);
    auto copy = PropertySystem::fromJsonString(smoke.toJsonString());
    CHECK(copy.get<int>("totalIterations") == 7);
    CHECK(copy.all().size() == smoke.all().size());
    auto fresh = PropertySystem::fromJsonFile(PLR_TEST_DATA "/smokeProperties3d.json");
    CHECK(fresh.applyPreset(copy).empty());
    CHECK(fresh.get<int>("totalIterations") == 7);
}

TEST_CASE("PropertySystem keeps labels and the advanced flag") {
    auto props = PropertySystem::fromJsonString(R"([
        {"name": "dt", "type": "float", "default": 0.1, "label": "Speed", "advanced": true},
        {"name": "plain", "type": "bool", "default": false}])");
    CHECK((props.all()[0].label == "Speed" && props.all()[0].advanced));
    CHECK((props.all()[1].label.empty() && !props.all()[1].advanced));
    auto copy = PropertySystem::fromJsonString(props.toJsonString());
    CHECK((copy.all()[0].label == "Speed" && copy.all()[0].advanced));
}

TEST_CASE("PropertySystem writes std140 blocks checked against reflection") {
    // std140 packing against a reflected block: float a @0, vec3 b @16, int c @28, uint d @32
    shader::BlockInfo block;
    block.members = {{"a", 0, 4}, {"b", 16, 12}, {"c", 28, 4}, {"d", 32, 4}, {"extra", 48, 4}};
    PropertySystem ps({{"a", 1.5f, 1.5f, {}, {}},
                       {"b", glm::vec3(1, 2, 3), glm::vec3(0), {}, {}},
                       {"c", -5, 0, {}, {}},
                       {"d", true, false, {}, {}, PropertyRole::Checkbox}});
    std::byte buf[64]{};
    auto problems = ps.writeToBlock(block, buf);
    CHECK(problems.size() == 1); // "extra" has no property
    float f; std::memcpy(&f, buf, 4); CHECK(f == 1.5f);
    float v[3]; std::memcpy(v, buf + 16, 12); CHECK((v[0] == 1 && v[1] == 2 && v[2] == 3));
    int c; std::memcpy(&c, buf + 28, 4); CHECK(c == -5);
    uint32_t d; std::memcpy(&d, buf + 32, 4); CHECK(d == 1);
    // a type/size mismatch with the shader is reported, not written
    block.members = {{"a", 0, 12}};
    CHECK(ps.writeToBlock(block, buf).size() == 1);
}

TEST_CASE("camera rotation never flips over the up vector") {
    // camera: rotating never flips over the up vector
    PerspectiveCamera cam({0, -5, 0}, {0, 0, 0});
    cam.rotate(0, 3.0f, 0); // would flip
    const glm::vec3 dir = glm::normalize(cam.center() - cam.eye());
    CHECK(std::abs(dir.z) < 0.99f);
    CHECK(near(glm::length(dir), 1.f));
    CHECK(near(cam.projectionMatrix(2.f)[0][0] * 2.f, cam.projectionMatrix(2.f)[1][1]));
}

TEST_CASE("free controls") {
    // free controls: W moves along the view direction, diagonals are not faster
    platform::InputState in;
    FreeControls free(0.01f, 2.0f);
    PerspectiveCamera fly({0, 0, 0}, {0, 1, 0});
    in.setKey(platform::Key::W, true);
    free.update(fly, in, 0.5f);
    CHECK(near(fly.eye().y, 1.f));
    in.setKey(platform::Key::D, true);
    PerspectiveCamera fly2({0, 0, 0}, {0, 1, 0});
    free.update(fly2, in, 0.5f);
    CHECK(near(glm::length(fly2.eye()), 1.f));
}

TEST_CASE("orbital controls, Z-up") {
    // orbital controls keep the distance to the center and stay off the poles
    OrbitalControls orbit(0.01f, 0.5f, {0, 0, 0});
    PerspectiveCamera oc({0, -4, 0}, {0, 0, 0});
    platform::InputState in2;
    in2.setMouseButton(platform::MouseButton::Right, true);
    in2.setMousePosition(0, 1000); // huge vertical drag
    orbit.update(oc, in2, 0.016f);
    CHECK(near(glm::length(oc.eye()), 4.f));
    CHECK(std::abs(glm::normalize(oc.eye()).z) < 0.996f);
}

TEST_CASE("orbital controls, Y-up with radius limits") {
    // orbital controls with a Y-up world: stays at its radius, never reaches the pole (y axis)
    OrbitalControls orbitY(0.01f, 0.5f, {0, 0, 0}, {0, 1, 0});
    orbitY.setRadiusLimits(1.f, 10.f);
    PerspectiveCamera cy({3, 1, 3}, {0, 0, 0}, {0, 1, 0});
    platform::InputState in3;
    in3.setMouseButton(platform::MouseButton::Right, true);
    in3.setMousePosition(0, -1000); // huge drag towards the pole
    orbitY.update(cy, in3, 0.016f);
    CHECK(near(glm::length(cy.eye()), glm::length(glm::vec3(3, 1, 3))));
    CHECK(std::abs(glm::normalize(cy.eye()).y) < 0.996f);
    CHECK((near(glm::length(cy.up()), 1.f) && cy.up().y > 0.f));
    platform::InputState in4;
    in4.addScroll(-100.f); // zoom out far
    orbitY.update(cy, in4, 0.016f);
    CHECK(near(glm::length(cy.eye()), 10.f)); // clamped to the radius limit
}

TEST_CASE("touch turns and zooms both controls") {
    OrbitalControls orbit(0.01f, 0.5f, {0, 0, 0});
    PerspectiveCamera oc({0, -4, 0}, {0, 0, 0});
    platform::InputState in;
    in.addTouchDrag(50, 0);
    orbit.update(oc, in, 0.016f);
    CHECK(std::abs(oc.eye().x) > 0.5f);
    CHECK(near(glm::length(oc.eye()), 4.f));
    in.endFrame();
    in.addTouchZoom(2.f); // fingers twice as far apart: half the distance
    orbit.update(oc, in, 0.016f);
    CHECK(near(glm::length(oc.eye()), 2.f));

    FreeControls free(0.01f, 2.0f);
    PerspectiveCamera fly({0, 0, 0}, {0, 1, 0});
    free.update(fly, in, 0.016f);
    CHECK(near(fly.eye().y, 2.f)); // the pinch moves forward
    in.endFrame();
    CHECK((in.touchZoom() == 1.f && in.touchDragX() == 0.f));
}

TEST_CASE("quality presets set values and defaults across property systems") {
    PropertySystem render(std::vector<Property>{{"steps", 100, 100, 1.0, 300.0}, {"fog", true, true, {}, {}}});
    PropertySystem grid(std::vector<Property>{{"cells", glm::ivec3(8), glm::ivec3(8), {}, {}}, {"gravity", 9.8f, 9.8f, {}, {}}});
    PropertySystem* const systems[] = {&render, &grid};
    const auto presets = QualityPresets::fromJsonString(R"({
        "low":    {"steps": 50,  "fog": false, "cells": [2, 2, 4], "renderScale": 0.5},
        "medium": {"steps": 100, "fog": true,  "cells": [4, 4, 8]},
        "high":   {"steps": 999, "fog": true,  "cells": [8, 8, 16]}})");

    presets.apply(Quality::Low, systems);
    CHECK(render.get<int>("steps") == 50);
    CHECK_FALSE(render.get<bool>("fog"));
    CHECK(grid.get<glm::ivec3>("cells") == glm::ivec3(2, 2, 4));
    CHECK(grid.get<float>("gravity") == 9.8f); // not part of the presets
    CHECK(presets.matches(Quality::Low, systems));
    CHECK_FALSE(presets.matches(Quality::Medium, systems));

    // Changing one of the settings leaves the preset, and a reset returns to it.
    render.set<int>("steps", 60);
    CHECK_FALSE(presets.matches(Quality::Low, systems));
    render.reset();
    CHECK(presets.matches(Quality::Low, systems));

    // Clamped to the property's bounds, and still a match.
    presets.apply(Quality::High, systems);
    CHECK(render.get<int>("steps") == 300);
    CHECK(presets.matches(Quality::High, systems));

    CHECK(presets.renderScale(Quality::Low) == 0.5f);
    CHECK(presets.renderScale(Quality::High) == 1.f);
}

TEST_CASE("quality presets report mistakes") {
    PropertySystem p(std::vector<Property>{{"steps", 1, 1, {}, {}}});
    PropertySystem* const systems[] = {&p};
    auto parse = [](const std::string& level) {
        return QualityPresets::fromJsonString("{\"low\":" + level + ",\"medium\":" + level + ",\"high\":" + level + "}");
    };
    CHECK_THROWS(QualityPresets::fromJsonString("[]"));
    CHECK_THROWS(QualityPresets::fromJsonString("{\"low\": {}, \"medium\": {}}"));
    CHECK_THROWS(QualityPresets::fromJsonString(R"({"low": {"a": 1}, "medium": {"b": 1}, "high": {"a": 1}})"));
    CHECK_THROWS(parse(R"({"steps": "many"})"));
    CHECK_THROWS(parse(R"({"renderScale": 0})"));
    CHECK_THROWS(parse(R"({"stepz": 1})").apply(Quality::Low, systems));
    CHECK_THROWS(parse(R"({"steps": [1, 2]})").apply(Quality::Low, systems));
    CHECK(parseQuality("medium") == Quality::Medium);
    CHECK(parseQuality("HIGH") == Quality::High);
    CHECK_FALSE(parseQuality("ultra"));
    CHECK_FALSE(parseQuality(""));
}

TEST_CASE("the suggested quality follows the GPU's name") {
    using plr::platform::suggestQuality;
    struct Case {
        const char* gpu;
        Quality expected;
        bool touchOnly = false, compute = true;
    };
    const Case cases[] = {
        // Software rendering
        {"llvmpipe (LLVM 20.1.2, 256 bits)", Quality::Low},
        {"google swiftshader, ANGLE (Google, Vulkan 1.3.0 (SwiftShader Device (Subzero)), SwiftShader driver)", Quality::Low},
        {"ANGLE (Microsoft, Microsoft Basic Render Driver Direct3D11 vs_5_0 ps_5_0, D3D11)", Quality::Low},
        // NVIDIA
        {"NVIDIA GeForce RTX 3060/PCIe/SSE2", Quality::High},
        {"nvidia lovelace, ANGLE (NVIDIA, NVIDIA GeForce RTX 4070 (0x2786) Direct3D11 vs_5_0 ps_5_0, D3D11)", Quality::High},
        {"nvidia turing", Quality::High},
        {"NVIDIA GeForce GTX 1660 Ti", Quality::High},
        {"NVIDIA GeForce GTX 1050", Quality::Medium},
        {"NVIDIA GeForce GTX 980, or similar", Quality::Medium},
        {"NVIDIA GeForce MX450", Quality::Medium},
        {"nvidia maxwell", Quality::Medium},
        // AMD
        {"AMD Radeon RX 6800 XT (radeonsi, navi21, LLVM 17.0.6, DRM 3.57)", Quality::High},
        {"ANGLE (AMD, Radeon RX 580 Series Direct3D11 vs_5_0 ps_5_0, D3D11)", Quality::High},
        {"Radeon RX 560 Series", Quality::Medium},
        {"Radeon RX Vega 64", Quality::High},
        {"AMD Radeon RX Vega 10 Graphics", Quality::Medium},
        {"amd rdna-3, ANGLE (AMD, AMD Radeon 780M Graphics (0x15BF) Direct3D11 vs_5_0 ps_5_0, D3D11)", Quality::Medium},
        {"amd rdna-2", Quality::Medium},
        // Intel
        {"Mesa Intel(R) UHD Graphics 620 (KBL GT2)", Quality::Low},
        {"intel gen-9", Quality::Low},
        {"intel gen-12lp", Quality::Medium},
        {"ANGLE (Intel, Intel(R) Iris(R) Xe Graphics (0x9A49) Direct3D11 vs_5_0 ps_5_0, D3D11)", Quality::Medium},
        {"Intel(R) Arc(TM) Graphics", Quality::Medium},
        {"Intel(R) Arc(TM) 140V GPU (16GB)", Quality::Medium},
        {"Intel(R) Arc(TM) A380 Graphics", Quality::Medium},
        {"Intel(R) Arc(TM) A770 Graphics", Quality::High},
        // Apple
        {"apple metal-3, ANGLE (Apple, ANGLE Metal Renderer: Apple M3 Max, Unspecified Version)", Quality::High},
        {"apple common-3, ANGLE (Apple, ANGLE Metal Renderer: Apple M1, Unspecified Version)", Quality::Medium},
        {"Apple GPU", Quality::Medium},
        {"Apple GPU", Quality::Medium, true},
        {"Apple GPU", Quality::Low, true, false},
        // Phones
        {"Adreno (TM) 740", Quality::Medium, true},
        {"qualcomm adreno-7xx", Quality::Medium, true},
        {"Adreno (TM) 650", Quality::Low, true},
        {"ANGLE (Qualcomm, Adreno (TM) X1-85 GPU Direct3D11 vs_5_0 ps_5_0, D3D11)", Quality::Medium},
        {"Mali-G715", Quality::Medium, true},
        {"Mali-G78 MP14", Quality::Low, true},
        {"Mali-G610 MC6", Quality::Low, true},
        {"Samsung Xclipse 940", Quality::Medium, true},
        {"PowerVR Rogue GE8320", Quality::Low, true},
        // Not known
        {"", Quality::Medium},
        {"", Quality::Low, true},
    };
    for (const Case& c : cases) {
        CAPTURE(c.gpu);
        CAPTURE(c.touchOnly);
        CHECK(std::string(toString(suggestQuality({c.gpu, c.touchOnly, c.compute}))) == toString(c.expected));
    }
}
