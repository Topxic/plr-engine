#include "plr/ui/Gui.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>
// ImGuizmo.h does not include imgui.h itself.
#include <ImGuizmo.h>

#include <algorithm>

namespace plr::ui {
using core::Property;
using core::PropertyRole;

namespace {
// Scene image placement, recorded by beginSceneViewport for gizmo().
struct SceneState {
    bool active = false;  // inside begin/endSceneViewport with a visible image
    bool hovered = false; // scene window hovered this frame
    bool focused = false; // scene window focused this frame (keyboard goes to the app)
    ImVec2 imageMin{0, 0}, imageSize{0, 0};
    ImDrawList* drawList = nullptr;
    bool gizmoHot = false; // a gizmo was hovered or used during the previous frame
};
SceneState scene;
const rhi::Texture* lastScene = nullptr; // for frame capture
} // namespace

const rhi::Texture* lastSceneTexture() { return lastScene; }

void dockspace() {
    lastScene = nullptr; // new frame: set again by this frame's scene viewport
    ImGuizmo::BeginFrame();
    ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);
}

glm::uvec2 initialViewportSize() { return {1024, 576}; }

// ---- Flow -------------------------------------------------------------------------------------

Flow::Flow() { right_ = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x; }

void Flow::next(float width) {
    if (first_) {
        first_ = false;
        return;
    }
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    if (ImGui::GetItemRectMax().x + spacing + width <= right_) ImGui::SameLine();
}

static float labelWidth(const char* label) { return ImGui::CalcTextSize(label, nullptr, true).x; }

float Flow::buttonWidth(const char* label) {
    return labelWidth(label) + ImGui::GetStyle().FramePadding.x * 2;
}

float Flow::smallButtonWidth(const char* label) { return buttonWidth(label); }

float Flow::checkboxWidth(const char* label) {
    const float text = labelWidth(label);
    return ImGui::GetFrameHeight() + (text > 0 ? ImGui::GetStyle().ItemInnerSpacing.x + text : 0);
}

float Flow::textWidth(const char* text) { return ImGui::CalcTextSize(text).x; }

float Flow::labeledWidth(float itemWidth, const char* label) {
    const float text = labelWidth(label);
    return itemWidth + (text > 0 ? ImGui::GetStyle().ItemInnerSpacing.x + text : 0);
}

bool Flow::button(const char* label) {
    next(buttonWidth(label));
    return ImGui::Button(label);
}

bool Flow::smallButton(const char* label) {
    next(smallButtonWidth(label));
    return ImGui::SmallButton(label);
}

bool Flow::checkbox(const char* label, bool* value) {
    next(checkboxWidth(label));
    return ImGui::Checkbox(label, value);
}

bool Flow::radioButton(const char* label, bool active) {
    next(checkboxWidth(label));
    return ImGui::RadioButton(label, active);
}

void Flow::text(const char* text) {
    next(textWidth(text));
    ImGui::TextUnformatted(text);
}

void Flow::textDisabled(const char* text) {
    next(textWidth(text));
    ImGui::TextDisabled("%s", text);
}

namespace {

template <typename T, typename Fn> bool edit(core::PropertySystem& ps, const Property& p, Fn&& fn) {
    T v = std::get<T>(p.value);
    if (!fn(v)) return false;
    ps.set<T>(p.name, v);
    return true;
}

bool widget(core::PropertySystem& ps, const Property& p) {
    const char* name = p.name.c_str();
    const bool bounded = p.min && p.max;
    const float fmin = p.min ? float(*p.min) : 0.f, fmax = p.max ? float(*p.max) : 0.f;
    const int imin = p.min ? int(*p.min) : 0, imax = p.max ? int(*p.max) : 0;

    switch (p.value.index()) {
    case 0: // bool
        if (p.role == PropertyRole::Button) {
            if (!ImGui::Button(name)) return false;
            ps.set<bool>(p.name, true);
            return true;
        }
        return edit<bool>(ps, p, [&](bool& v) { return ImGui::Checkbox(name, &v); });
    case 1:
        return edit<int>(ps, p, [&](int& v) {
            return bounded ? ImGui::SliderInt(name, &v, imin, imax) : ImGui::DragInt(name, &v);
        });
    case 2:
        return edit<float>(ps, p, [&](float& v) {
            return bounded ? ImGui::SliderFloat(name, &v, fmin, fmax) : ImGui::DragFloat(name, &v, 0.01f);
        });
    case 3:
        return edit<glm::vec2>(ps, p, [&](glm::vec2& v) {
            return bounded ? ImGui::SliderFloat2(name, &v.x, fmin, fmax)
                           : ImGui::DragFloat2(name, &v.x, 0.01f);
        });
    case 4:
        return edit<glm::vec3>(ps, p, [&](glm::vec3& v) {
            if (p.role == PropertyRole::Color) return ImGui::ColorEdit3(name, &v.x);
            return bounded ? ImGui::SliderFloat3(name, &v.x, fmin, fmax)
                           : ImGui::DragFloat3(name, &v.x, 0.01f);
        });
    case 5:
        return edit<glm::ivec2>(ps, p, [&](glm::ivec2& v) {
            return bounded ? ImGui::SliderInt2(name, &v.x, imin, imax) : ImGui::DragInt2(name, &v.x);
        });
    default:
        return edit<glm::ivec3>(ps, p, [&](glm::ivec3& v) {
            return bounded ? ImGui::SliderInt3(name, &v.x, imin, imax) : ImGui::DragInt3(name, &v.x);
        });
    }
}

} // namespace

void placeNextWindow(glm::vec2 pos, glm::vec2 size) {
    const ImVec2 origin = ImGui::GetMainViewport()->WorkPos;
    ImGui::SetNextWindowPos(ImVec2(origin.x + pos.x, origin.y + pos.y), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(size.x, size.y), ImGuiCond_FirstUseEver);
}

bool propertyPanel(const char* title, core::PropertySystem& properties, glm::vec2 firstUsePos,
                   glm::vec2 firstUseSize) {
    bool changed = false;
    placeNextWindow(firstUsePos, firstUseSize);
    if (ImGui::Begin(title)) {
        // Copy: widget() assigns through the system while we iterate.
        const std::vector<Property> props = properties.all();
        for (const auto& p : props) changed |= widget(properties, p);
        ImGui::Separator();
        if (ImGui::Button("Reset to defaults")) {
            properties.reset();
            changed = true;
        }
    }
    ImGui::End();
    return changed;
}

glm::uvec2 beginSceneViewport(const char* title, const rhi::Texture& texture) {
    glm::uvec2 size(0);
    lastScene = &texture;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    // The content is sized from the available region, so without an initial size the window
    // would collapse to nothing and never grow.
    const ImVec2 work = ImGui::GetMainViewport()->WorkSize;
    const ImVec2 origin = ImGui::GetMainViewport()->WorkPos;
    const ImVec2 pos(origin.x + 330, origin.y + 10);
    const ImVec2 fill(std::max(work.x - 340, 200.f), std::max(work.y - 20, 200.f));
    // Follow the host window: when the work area changes (browser resize, fullscreen), refit the
    // scene to it. Between changes the user can still move or resize the window freely.
    // The first frame is skipped (lastWork unset) so a layout restored from imgui.ini wins.
    static ImVec2 lastWork(0, 0);
    const bool firstFrame = lastWork.x == 0 && lastWork.y == 0;
    // A docked window is resized by its dock node; forcing a position on it would undock it.
    static bool wasDocked = false;
    if (!firstFrame && !wasDocked && (work.x != lastWork.x || work.y != lastWork.y)) {
        lastWork = work;
        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(fill, ImGuiCond_Always);
    } else {
        lastWork = work;
        placeNextWindow({330, 10}, {fill.x, fill.y});
    }
    // Dragging a gizmo handle must not drag a floating scene window along with it.
    const ImGuiWindowFlags flags = scene.gizmoHot ? ImGuiWindowFlags_NoMove : 0;
    const bool open = ImGui::Begin(title, nullptr, flags);
    wasDocked = ImGui::IsWindowDocked();
    scene.active = false;
    scene.hovered = false;
    scene.focused = false;
    scene.gizmoHot = false;
    if (open) {
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        size = {uint32_t(std::max(avail.x, 0.f)), uint32_t(std::max(avail.y, 0.f))};
        scene.hovered = ImGui::IsWindowHovered();
        scene.focused = ImGui::IsWindowFocused();
#ifdef __EMSCRIPTEN__
        const ImVec2 uv0(0, 0), uv1(1, 1); // WebGPU textures are top-down
#else
        const ImVec2 uv0(0, 1), uv1(1, 0); // OpenGL textures are bottom-up, so flip v
#endif
        ImGui::Image(ImTextureRef(static_cast<ImTextureID>(texture.nativeHandle())), avail, uv0, uv1);
        scene.active = true;
        scene.imageMin = ImGui::GetItemRectMin();
        scene.imageSize = ImGui::GetItemRectSize();
        scene.drawList = ImGui::GetWindowDrawList();
    }
    return size;
}

void endSceneViewport() {
    // The scene is interactive: let the app see mouse input while the cursor is over it, unless
    // a gizmo owns the mouse (otherwise the camera would orbit while dragging a handle).
    if (scene.active && scene.hovered && !scene.gizmoHot) ImGui::SetNextFrameWantCaptureMouse(false);
    // Same for the keyboard while the scene has focus: ImGui claims the keyboard whenever any of
    // its windows is focused, which would otherwise swallow app keys (F2, WASD) in the scene.
    if (scene.active && scene.focused && !ImGui::GetIO().WantTextInput)
        ImGui::SetNextFrameWantCaptureKeyboard(false);
    scene.active = false;
    scene.drawList = nullptr;
    ImGui::End();
    ImGui::PopStyleVar();
}

glm::uvec2 sceneViewport(const char* title, const rhi::Texture& texture) {
    const glm::uvec2 size = beginSceneViewport(title, texture);
    endSceneViewport();
    return size;
}

bool gizmo(const glm::mat4& view, const glm::mat4& projection, glm::mat4& model, GizmoOp op,
           GizmoSpace space, const float* snap, int id) {
    if (!scene.active || scene.imageSize.x <= 0 || scene.imageSize.y <= 0) return false;
    static constexpr ImGuizmo::OPERATION ops[] = {ImGuizmo::TRANSLATE, ImGuizmo::ROTATE,
                                                  ImGuizmo::SCALE, ImGuizmo::UNIVERSAL};
    ImGuizmo::PushID(id);
    ImGuizmo::SetOrthographic(false);
    ImGuizmo::SetDrawlist(scene.drawList);
    ImGuizmo::SetRect(scene.imageMin.x, scene.imageMin.y, scene.imageSize.x, scene.imageSize.y);
    const bool changed = ImGuizmo::Manipulate(
        glm::value_ptr(view), glm::value_ptr(projection), ops[int(op)],
        space == GizmoSpace::Local ? ImGuizmo::LOCAL : ImGuizmo::WORLD, glm::value_ptr(model),
        nullptr, snap);
    scene.gizmoHot |= ImGuizmo::IsOver() || ImGuizmo::IsUsing();
    ImGuizmo::PopID();
    return changed;
}

bool gizmoCapturingMouse() { return scene.gizmoHot || ImGuizmo::IsUsingAny(); }

} // namespace plr::ui
