// Headless tests for the touch gestures (no browser, no window).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "plr/platform/Touch.h"

#include <vector>

using namespace plr::platform;

/// The scene is on the left (x < 100), a panel on the right, a gizmo handle around (50, 50).
struct Fingers {
    TouchGestures touch;
    TouchGestures::Frame down(std::vector<glm::vec2> f) {
        touch.setTouches(f);
        return frame();
    }
    TouchGestures::Frame frame(float dt = 1 / 60.f) {
        return touch.update(dt, [](glm::vec2 p) {
            if (p.x >= 100) return TouchTarget::Panel;
            return glm::length(p - glm::vec2(50)) < 5 ? TouchTarget::Handle : TouchTarget::Scene;
        });
    }
};

TEST_CASE("one finger on the scene turns the camera and never presses") {
    Fingers f;
    CHECK(!f.down({{10, 10}}).pressed);
    bool pressed = false;
    glm::vec2 drag{0};
    for (int i = 1; i <= 10; ++i) {
        const auto r = f.down({{10 + 5 * i, 10}});
        pressed |= r.pressed;
        drag += r.drag;
    }
    CHECK(!pressed);
    CHECK(drag.x > 35);
    CHECK(drag.y == 0);
    CHECK(f.down({}).drag == glm::vec2(0));
    CHECK(!f.frame().hasPointer);
}

TEST_CASE("a tap is one press and release where the finger was") {
    Fingers f;
    f.down({{10, 10}});
    const auto press = f.down({});
    CHECK((press.pressed && press.pointer == glm::vec2(10, 10)));
    const auto release = f.frame();
    CHECK((!release.pressed && release.hasPointer));
    CHECK(!f.frame().hasPointer);
}

TEST_CASE("a tap that starts and ends between two frames still counts") {
    Fingers f;
    f.touch.setTouches(std::vector<glm::vec2>{{120, 10}});
    f.touch.setTouches({});
    CHECK(!f.frame().pressed); // hover first
    CHECK(f.frame().pressed);
    CHECK(!f.frame().pressed);
}

TEST_CASE("two fingers zoom, and the one left over does nothing") {
    Fingers f;
    f.down({{10, 10}});
    f.down({{10, 10}, {20, 10}});
    CHECK(f.down({{10, 10}, {30, 10}}).zoom == doctest::Approx(2));
    CHECK(f.down({{10, 10}, {20, 10}}).zoom == doctest::Approx(0.5));
    f.down({{10, 10}});
    const auto rest = f.down({{60, 80}});
    CHECK((rest.drag == glm::vec2(0) && rest.zoom == 1 && !rest.pressed));
    f.down({});
    f.down({{10, 10}});
    f.down({{30, 10}});
    CHECK(f.down({{40, 10}}).drag.x == 10); // works again afterwards
}

TEST_CASE("panels: vertical drags scroll, sideways drags move a slider") {
    Fingers f;
    f.down({{120, 100}});
    f.down({{120, 80}});
    const auto scroll = f.down({{120, 70}});
    CHECK((scroll.scroll == -10 && !scroll.pressed));
    f.down({});

    f.down({{120, 100}});
    const auto press = f.down({{140, 100}});
    CHECK((press.pressed && press.pointer == glm::vec2(120, 100)));
    const auto drag = f.down({{150, 100}});
    CHECK((drag.pressed && drag.pointer == glm::vec2(150, 100)));
    const auto release = f.down({});
    CHECK((!release.pressed && release.pointer == glm::vec2(150, 100)));
}

TEST_CASE("holding a panel presses it, touching a handle presses at once") {
    Fingers f;
    f.down({{120, 100}});
    CHECK(!f.frame().pressed);
    CHECK(!f.frame(0.3f).pressed); // one slow frame is not a hold
    bool pressed = false;
    for (int i = 0; i < 15; ++i) pressed |= f.frame().pressed;
    CHECK(pressed);
    f.down({});
    f.frame();

    f.down({{50, 50}});
    CHECK(f.frame().pressed);
    const auto drag = f.down({{70, 50}});
    CHECK((drag.pressed && drag.pointer == glm::vec2(70, 50) && drag.drag == glm::vec2(0)));
}

TEST_CASE("without gestures a finger is the left mouse button") {
    Fingers f;
    f.touch.setDirect(true);
    const auto press = f.down({{10, 10}}); // on the scene, in the first frame
    CHECK((press.pressed && press.hasPointer && press.pointer == glm::vec2(10, 10)));
    const auto drag = f.down({{10, 60}});
    CHECK((drag.pressed && drag.pointer == glm::vec2(10, 60) && drag.drag == glm::vec2(0)));
    const auto release = f.down({});
    CHECK((!release.pressed && release.hasPointer && release.pointer == glm::vec2(10, 60)));
    CHECK(!f.frame().hasPointer);

    // A tap that starts and ends between two frames still presses for one.
    f.touch.setTouches(std::vector<glm::vec2>{{30, 30}});
    CHECK(f.down({}).pressed);
    CHECK(!f.frame().pressed);
}
