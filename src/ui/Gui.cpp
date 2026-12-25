#include "plr/ui/Gui.h"

#include "SettingsWindow.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>
#include <imgui_internal.h> // scrolling the window under a finger
// ImGuizmo.h does not include imgui.h itself.
#include <ImGuizmo.h>

#include <algorithm>
#include <cmath>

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

#ifdef __EMSCRIPTEN__
constexpr bool kPinnedScene = true; // a web page has no use for moving the scene around
#else
constexpr bool kPinnedScene = false;
#endif
bool bottomUpTextures = true; // OpenGL
constexpr float kCompactBelow = 500.f; // shorter side of the window
constexpr float kMaxPhoneScale = 1.5f; // render target pixels per screen pixel
constexpr double kHintTime = 10.0, kHintFade = 1.0;

struct Hint {
    std::string mouse, touch;
    double shownAt = -1;
} hint;
bool touchInput = false;
bool touchDevice = false;
OnScreenKeyboard keyboard;
bool pageResized = false; // since the last frame, only where the scene is pinned

/// The one window that holds all panels when compact().
struct Settings {
    bool open = false;
    bool visible = false; // drawn and not collapsed in this frame
    int sections = 0, lastSections = 0;
    std::string current;       // section between beginPanel and endPanel, or the last one
    bool currentOpen = false;  // that section is unfolded
    bool inCompact = false;    // how the current panel was begun
    float typingAt = -1;       // see keepInSettings; in the contents of the window, or -1
    float scrolledFor = 0;     // the height of the window when it was scrolled there, or 0
} settings;

/// Larger text and controls for fingers. The app's own style comes back when the window grows.
void applyCompactStyle(bool on) {
    static ImGuiContext* context = nullptr;
    static ImGuiStyle normal;
    static bool applied = false;
    // A new context can have the address of the last one.
    if (context != ImGui::GetCurrentContext() || ImGui::GetFrameCount() <= 1) {
        context = ImGui::GetCurrentContext();
        applied = false;
        settings = {};
    }
    if (on == applied) return;
    applied = on;
    ImGuiStyle& style = ImGui::GetStyle();
    if (!on) {
        style = normal;
        return;
    }
    normal = style;
    style.FontScaleMain *= 1.2f;
    style.FramePadding = {10, 9};
    style.ItemSpacing = {10, 9};
    style.ItemInnerSpacing = {8, 6};
    style.GrabMinSize = 26;
    style.ScrollbarSize = 10;
    style.FrameRounding = 4;
    style.TouchExtraPadding = {4, 4};
}

/// How the scene and the open Settings window share the screen: one above the other in portrait,
/// side by side in landscape. Whole pixels, so that there is no gap between them.
struct CompactLayout {
    ImVec2 scene;                 // size; at the top left
    ImVec2 settingsAt, settings;  // position and size
};
CompactLayout compactLayout() {
    const ImVec2 work = ImGui::GetMainViewport()->WorkSize;
    float top = 0, bottom = work.y;
    if (keyboard.open && std::min(keyboard.bottom, work.y) - std::max(keyboard.top, 0.f) > 80) {
        top = std::floor(std::max(keyboard.top, 0.f));
        bottom = std::floor(std::min(keyboard.bottom, work.y));
    }
    if (work.y > work.x) {
        // Beside a keyboard the settings need more than half of what is left.
        const float height = std::floor(std::min(work.y * 0.5f, (bottom - top) * (bottom - top < work.y ? 0.7f : 0.5f)));
        return {{work.x, bottom - height}, {0, bottom - height}, {work.x, height}};
    }
    const float width = std::floor(std::min(work.x * 0.5f, 380.f));
    return {{work.x - width, work.y}, {work.x - width, top}, {width, bottom - top}};
}

/// Opens (or continues) the Settings window. Returns false if nothing in it is visible.
bool beginSettings() {
    const ImGuiViewport* view = ImGui::GetMainViewport();
    const auto [scene, at, size] = compactLayout();
    ImGui::SetNextWindowPos({view->WorkPos.x + at.x, view->WorkPos.y + at.y});
    ImGui::SetNextWindowSize(size);
    if (const ImGuiWindow* window = ImGui::FindWindowByName("Settings");
        window && keyboard.open && settings.typingAt >= 0) {
        // Room to scroll even if little follows the text field. It stays while the field is left for a
        // suggestion, which would otherwise move away under the finger.
        ImGui::SetNextWindowContentSize({0, std::max(window->ContentSizeIdeal.y, settings.typingAt + size.y)});
        // Once, and again when the keyboard has moved. In between the user may scroll.
        if (settings.scrolledFor != size.y) ImGui::SetNextWindowScroll({-1, settings.typingAt});
        settings.scrolledFor = size.y;
    } else if (!keyboard.open) {
        settings.scrolledFor = 0;
        settings.typingAt = -1;
    }
    ImGui::SetNextWindowBgAlpha(1); // the scene is beside it, not behind it
    const bool visible = ImGui::Begin("Settings", &settings.open,
                                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                                          ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking |
                                          ImGuiWindowFlags_NoSavedSettings);
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.55f); // room for the labels
    return visible;
}

void settingsButton() {
    const ImGuiViewport* view = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({view->WorkPos.x + view->WorkSize.x - 12, view->WorkPos.y + view->WorkSize.y - 12},
                            ImGuiCond_Always, {1, 1});
    ImGui::SetNextWindowBgAlpha(0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(16, 14));
    ImGui::Begin("##settings-button", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(20, 38, 66, 225)); // readable over any scene
    if (ImGui::Button("Settings")) settings.open = true;
    ImGui::PopStyleColor();
    ImGui::End();
    ImGui::PopStyleVar(3);
}

void drawHint() {
    const std::string& text = touchInput || compact() ? hint.touch : hint.mouse;
    if (text.empty() || !scene.active) return;
    const double now = ImGui::GetTime();
    if (hint.shownAt < 0) hint.shownAt = now;
    const double left = hint.shownAt + kHintTime - now;
    if (left <= 0) return;
    const float alpha = float(std::min(left / kHintFade, 1.0));
    const float wrap = std::max(scene.imageSize.x - 130.f, 50.f); // room for a close button in a corner
    const ImVec2 size = ImGui::CalcTextSize(text.c_str(), nullptr, false, wrap);
    const ImVec2 at(scene.imageMin.x + (scene.imageSize.x - size.x) / 2, scene.imageMin.y + 20);
    scene.drawList->AddRectFilled({at.x - 12, at.y - 8}, {at.x + size.x + 12, at.y + size.y + 8},
                                  ImGui::GetColorU32(ImVec4(0, 0, 0, 0.65f * alpha)), 6);
    scene.drawList->AddText(ImGui::GetFont(), ImGui::GetFontSize(), at,
                            ImGui::GetColorU32(ImVec4(1, 1, 1, alpha)), text.c_str(), nullptr, wrap);
}
} // namespace

const rhi::Texture* lastSceneTexture() { return lastScene; }

void dockspace() {
    lastScene = nullptr; // new frame: set again by this frame's scene viewport
    ImGuizmo::BeginFrame();
    applyCompactStyle(compact());
    if (kPinnedScene) {
        static ImVec2 last(0, 0);
        const ImVec2 size = ImGui::GetIO().DisplaySize;
        pageResized = size.x != last.x || size.y != last.y;
        last = size;
    }
    settings.lastSections = settings.sections;
    settings.sections = 0;
    settings.current.clear();
    if (compact()) {
        if (!settings.open && settings.lastSections > 0) settingsButton();
    } else if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_DockingEnable) {
        ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);
    }
}

bool compact() {
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    return touchDevice || std::min(size.x, size.y) < kCompactBelow;
}

bool beginPanel(const char* title, glm::vec2 firstUsePos, glm::vec2 firstUseSize) {
    settings.inCompact = compact();
    if (!settings.inCompact) {
        placeNextWindow(firstUsePos, firstUseSize);
        return ImGui::Begin(title);
    }
    const bool append = settings.current == title;
    if (!append) {
        settings.current = title;
        settings.currentOpen = false;
        ++settings.sections;
    }
    settings.visible = settings.open;
    if (!settings.visible) return false;
    const bool drawn = beginSettings();
    if (!append) {
        if (settings.sections == 1) ImGui::SetNextItemOpen(true, ImGuiCond_FirstUseEver);
        settings.currentOpen = ImGui::CollapsingHeader(title);
    }
    ImGui::PushID(title); // panels may use the same labels
    return drawn && settings.currentOpen;
}

void endPanel() {
    if (settings.inCompact) {
        if (!settings.visible) return;
        ImGui::PopID();
        ImGui::PopItemWidth();
    }
    ImGui::End();
}

void setTexturesBottomUp(bool bottomUp) { bottomUpTextures = bottomUp; }

void image(const rhi::Texture& texture, glm::vec2 size) {
    const float top = bottomUpTextures ? 1.f : 0.f;
    ImGui::Image(ImTextureRef(static_cast<ImTextureID>(texture.nativeHandle())), {size.x, size.y},
                 {0, top}, {1, 1 - top});
}

void setSceneHint(std::string mouse, std::string touch) {
    hint = {std::move(mouse), std::move(touch), -1};
}

bool sceneHovered() { return scene.hovered; }

void setTouchInput(bool active) { touchInput = active; }
void setTouchDevice(bool only) { touchDevice = only; }

void setOnScreenKeyboard(const OnScreenKeyboard& state) { keyboard = state; }
const OnScreenKeyboard& onScreenKeyboard() { return keyboard; }

void keepInSettings(float y) {
    if (!settings.inCompact) return;
    const ImGuiWindow* window = ImGui::GetCurrentWindow();
    settings.typingAt = std::max(y - window->InnerRect.Min.y + window->Scroll.y - ImGui::GetStyle().ItemSpacing.y, 0.f);
}

void touchScroll(float pixels) {
    ImGuiWindow* window = ImGui::GetCurrentContext()->HoveredWindow;
    while (window && window->ScrollMax.y <= 0 && (window->Flags & ImGuiWindowFlags_ChildWindow))
        window = window->ParentWindow;
    if (window && pixels != 0) ImGui::SetScrollY(window, window->Scroll.y - pixels);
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
    // The part behind "##" is not shown but keeps the widget's id when labels change or repeat.
    const std::string label = p.label.empty() ? p.name : p.label + "##" + p.name;
    const char* name = label.c_str();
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
    // In a page the panels go back to their places when the demo changes size (fullscreen): a small
    // canvas had pushed them on top of each other.
    const ImGuiCond when = pageResized ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowPos(ImVec2(origin.x + pos.x, origin.y + pos.y), when);
    ImGui::SetNextWindowSize(ImVec2(size.x, size.y), when);
}

bool propertyPanel(const char* title, core::PropertySystem& properties, glm::vec2 firstUsePos,
                   glm::vec2 firstUseSize, const std::function<void()>& extra) {
    bool changed = false;
    if (beginPanel(title, firstUsePos, firstUseSize)) {
        // Copy: widget() assigns through the system while we iterate.
        const std::vector<Property> props = properties.all();
        // Sliders leave as much room as the longest label needs, up to half of the panel.
        float labels = 0;
        for (const auto& p : props)
            if (!(p.role == PropertyRole::Button || std::holds_alternative<bool>(p.value)))
                labels = std::max(labels, labelWidth((p.label.empty() ? p.name : p.label).c_str()));
        labels = std::min(labels + ImGui::GetStyle().ItemInnerSpacing.x,
                          ImGui::GetContentRegionAvail().x * 0.5f);
        ImGui::PushItemWidth(-labels);
        bool advanced = false;
        for (const auto& p : props) {
            if (p.advanced) advanced = true;
            else changed |= widget(properties, p);
        }
        if (advanced && ImGui::TreeNode("Advanced")) {
            for (const auto& p : props)
                if (p.advanced) changed |= widget(properties, p);
            ImGui::TreePop();
        }
        ImGui::PopItemWidth();
        ImGui::Separator();
        if (ImGui::Button("Reset to defaults")) {
            properties.reset();
            changed = true;
        }
        if (extra) extra();
    }
    endPanel();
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
    // Dragging a gizmo handle must not drag a floating scene window along with it.
    ImGuiWindowFlags flags = scene.gizmoHot ? ImGuiWindowFlags_NoMove : 0;
    const bool full = compact();
    if (full) {
        lastWork = work;
        ImGui::SetNextWindowPos(origin, ImGuiCond_Always);
        // An app without panels has no Settings window, even if it was left open.
        const bool shared = settings.open && std::max(settings.sections, settings.lastSections) > 0;
        ImGui::SetNextWindowSize(shared ? compactLayout().scene : work, ImGuiCond_Always);
        ImGui::SetNextWindowDockID(0, ImGuiCond_Always);
        flags |= ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
    } else if (!firstFrame && !wasDocked && (work.x != lastWork.x || work.y != lastWork.y)) {
        lastWork = work;
        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(fill, ImGuiCond_Always);
    } else {
        lastWork = work;
        placeNextWindow({330, 10}, {fill.x, fill.y});
    }
    if (kPinnedScene)
        flags |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, full ? 0.f : ImGui::GetStyle().WindowBorderSize);
    const bool open = ImGui::Begin(title, nullptr, flags);
    wasDocked = ImGui::IsWindowDocked();
    scene.active = false;
    scene.hovered = false;
    scene.focused = false;
    scene.gizmoHot = false;
    if (open) {
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float scale =
            full && std::min(work.x, work.y) < kCompactBelow // a tablet has too many pixels for more
                ? std::clamp(ImGui::GetIO().DisplayFramebufferScale.x, 1.f, kMaxPhoneScale)
                : 1.f;
        size = {uint32_t(std::max(avail.x, 0.f) * scale), uint32_t(std::max(avail.y, 0.f) * scale)};
        scene.hovered = ImGui::IsWindowHovered();
        scene.focused = ImGui::IsWindowFocused();
        image(texture, {avail.x, avail.y});
        scene.active = true;
        scene.imageMin = ImGui::GetItemRectMin();
        scene.imageSize = ImGui::GetItemRectSize();
        scene.drawList = ImGui::GetWindowDrawList();
    }
    return size;
}

void endSceneViewport() {
    drawHint();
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
    ImGui::PopStyleVar(2);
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
