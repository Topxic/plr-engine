#include "plr/platform/Touch.h"

#include <algorithm>
#include <cmath>

namespace plr::platform {
namespace {
constexpr float kSlop = 8.f;       // movement up to this many pixels is still a tap
constexpr float kHoldTime = 0.25f; // a finger resting on a panel this long presses it
} // namespace

void TouchGestures::setTouches(std::span<const glm::vec2> fingers) {
    const int before = fingers_;
    fingers_ = int(fingers.size());
    if (fingers_ > 0) a_ = fingers[0];
    if (fingers_ > 1) b_ = fingers[1];
    if (before == 0 && fingers_ > 0) {
        started_ = true;
        start_ = a_;
    }
}

TouchGestures::Frame TouchGestures::updateDirect() {
    Frame out;
    const bool pressed = fingers_ > 0 || started_; // a tap may be shorter than a frame
    out.hasPointer = pressed || state_ == State::Press; // also in the frame of the release
    out.pressed = pressed;
    out.pointer = a_;
    state_ = pressed ? State::Press : State::Idle;
    started_ = false;
    return out;
}

TouchGestures::Frame TouchGestures::update(float dt,
                                           const std::function<TouchTarget(glm::vec2)>& target) {
    if (direct_) return updateDirect();

    Frame out;
    auto point = [&](glm::vec2 p, bool pressed) {
        out.pointer = p;
        out.hasPointer = true;
        out.pressed = pressed;
    };

    if (state_ == State::Idle && started_) {
        started_ = false;
        state_ = State::Undecided;
        frames_ = 0;
        held_ = 0;
        last_ = start_;
    }

    switch (state_) {
    case State::Idle: break;

    case State::Undecided: {
        point(start_, false);
        held_ += std::min(dt, 0.05f); // a slow frame is not a long touch
        if (frames_++ == 0) break; // hover for one frame first
        const TouchTarget on = target(start_);
        const glm::vec2 moved = a_ - start_;
        if (fingers_ > 1) {
            state_ = on == TouchTarget::Scene ? State::Pinch : State::Ignore;
            lastDistance_ = glm::length(a_ - b_);
        } else if (fingers_ == 0 && glm::length(moved) <= kSlop) {
            point(start_, true);
            state_ = State::TapDown;
        } else if (fingers_ == 0) {
            state_ = State::Idle; // a flick shorter than two frames
        } else if (on == TouchTarget::Handle) {
            point(start_, true);
            state_ = State::Press;
        } else if (glm::length(moved) > kSlop) {
            last_ = a_;
            if (on == TouchTarget::Scene) {
                state_ = State::Look;
            } else if (std::abs(moved.y) > std::abs(moved.x)) {
                state_ = State::Scroll;
            } else {
                point(start_, true); // press where the finger went down, then follow it
                state_ = State::Press;
            }
        } else if (on == TouchTarget::Panel && held_ >= kHoldTime) {
            point(start_, true);
            state_ = State::Press;
        }
        break;
    }

    case State::Press:
        point(a_, fingers_ > 0);
        if (fingers_ == 0) state_ = State::Idle;
        break;

    case State::Look:
        if (fingers_ > 1) {
            state_ = State::Pinch;
            lastDistance_ = glm::length(a_ - b_);
        } else {
            out.drag = a_ - last_;
            last_ = a_;
            if (fingers_ == 0) state_ = State::Idle;
        }
        break;

    case State::Scroll:
        point(start_, false); // tells which panel scrolls
        out.scroll = a_.y - last_.y;
        last_ = a_;
        if (fingers_ == 0) state_ = State::Idle;
        break;

    case State::Pinch:
        if (fingers_ < 2) {
            state_ = State::Ignore; // the finger left over must not turn the camera
        } else {
            const float distance = glm::length(a_ - b_);
            if (lastDistance_ > 1.f && distance > 1.f) out.zoom = distance / lastDistance_;
            lastDistance_ = distance;
        }
        break;

    case State::TapDown:
        point(start_, false);
        state_ = State::TapUp;
        break;

    case State::TapUp: // one frame without a finger, so the interface sees the pointer leave
        state_ = State::Idle;
        break;

    case State::Ignore: break;
    }
    if (state_ == State::Ignore && fingers_ == 0) state_ = State::Idle;
    return out;
}

} // namespace plr::platform
