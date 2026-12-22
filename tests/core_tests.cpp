#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "plr/core/Camera.h"
#include "plr/core/Controls.h"
#include "plr/core/PropertySystem.h"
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
