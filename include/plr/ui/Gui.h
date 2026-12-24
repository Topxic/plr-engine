#pragma once

#include "plr/core/PropertySystem.h"
#include "plr/rhi/Resources.h"

#include <glm/glm.hpp>

#include <functional>
#include <string>

namespace plr::ui {

/// Full-window dockspace; the central node is transparent so the default framebuffer shows
/// through. Called by the platform every frame before App::onGui.
void dockspace();

/// True on a phone-sized window or canvas (shorter side below 500 pixels), and at any size on a
/// device that has only a touch screen (setTouchDevice). The scene then fills
/// everything, and all panels become foldable sections of one "Settings" window, which is closed
/// at first and opens from a button: from below in portrait, at the side in landscape. While it is
/// open, the scene takes the rest of the screen.
bool compact();

/// A panel: its own window normally, a section of the "Settings" window when compact(). Draw the
/// content only if this returns true, and always call endPanel(). Calling it again with the title
/// of the panel that was just ended appends to that panel.
bool beginPanel(const char* title, glm::vec2 firstUsePos, glm::vec2 firstUseSize);
void endPanel();

/// Builds one widget per property (checkbox/button/color/slider/drag chosen from role and
/// bounds) in its own window. Button properties are set to true on click; the app consumes
/// them and sets them back to false. Advanced properties are folded away. `extra` draws more
/// widgets behind the reset button. Returns true if any value changed.
bool propertyPanel(const char* title, core::PropertySystem& properties,
                   glm::vec2 firstUsePos = {10, 10}, glm::vec2 firstUseSize = {310, 180},
                   const std::function<void()>& extra = {});

/// Positions the next window on first use, relative to the main viewport's work area. In web builds
/// again whenever the canvas has changed size.
void placeNextWindow(glm::vec2 pos, glm::vec2 size);

/// Shows `texture` in a dockable window (fixed in web builds, all that the "Settings" window leaves
/// free when compact()). Returns the size in pixels the app should give its render target (0 when
/// the window is collapsed). On phones with a sharp screen that is up to 1.5 times the size on
/// screen in each direction. The size changes when the settings open or close.
glm::uvec2 sceneViewport(const char* title, const rhi::Texture& texture);

/// Split form of sceneViewport for drawing overlays (gizmos) on top of the scene image:
/// call beginSceneViewport, then gizmo() any number of times, then endSceneViewport.
/// endSceneViewport must always be called, even when the returned size is 0.
glm::uvec2 beginSceneViewport(const char* title, const rhi::Texture& texture);
void endSceneViewport();

/// Shows a rendered texture as an ImGui image, the right way up on every backend.
void image(const rhi::Texture& texture, glm::vec2 size);
/// For platforms: whether the first row of a rendered texture is its bottom (OpenGL, WebGL) or its
/// top (WebGPU).
void setTexturesBottomUp(bool bottomUp);

/// How to move the camera, shown over the scene for the first seconds. `touch` is shown when the
/// app is used with fingers or compact().
void setSceneHint(std::string mouse, std::string touch);

/// True if the scene image was under the pointer in the last frame.
bool sceneHovered();

/// For platforms with a touch screen: scrolls the panel under the pointer by `pixels`, and says
/// that fingers are used. Call between ImGui::NewFrame and App::onGui.
void touchScroll(float pixels);
void setTouchInput(bool active);
/// For platforms: the device has no mouse, only a touch screen (a phone or tablet).
void setTouchDevice(bool only);
/// For platforms: the on-screen keyboard is open and leaves the part of the screen from `top` to
/// `bottom` visible. The panels of compact() screens then stay in there. Call before dockspace.
struct OnScreenKeyboard {
    bool open = false;
    float top = 0, bottom = 0;
};
void setOnScreenKeyboard(const OnScreenKeyboard& keyboard);
const OnScreenKeyboard& onScreenKeyboard();

enum class GizmoOp { Translate, Rotate, Scale, Universal };
enum class GizmoSpace { Local, World };

/// Transform gizmo over the current scene image (between begin/endSceneViewport). Works on any
/// object with a model matrix: meshes, or SDF primitives evaluated at inverse(model) * p.
/// `id` distinguishes several gizmos in one frame. `snap` points to 1 value (rotate, degrees)
/// or 3 values (translate/scale) or is null. Returns true if `model` changed this frame.
bool gizmo(const glm::mat4& view, const glm::mat4& projection, glm::mat4& model,
           GizmoOp op = GizmoOp::Translate, GizmoSpace space = GizmoSpace::World,
           const float* snap = nullptr, int id = 0);

/// True while the mouse is over or dragging a gizmo. The scene viewport already withholds
/// mouse input from the app in that case, so camera controls do not react.
bool gizmoCapturingMouse();

/// Row layout that wraps: items go left to right and continue on the next line when the next
/// one would cross the right edge of the window (or table column), instead of being placed
/// outside the visible area. Use one Flow per group of items that may share lines:
///
///     ui::Flow row;
///     if (row.button("Play")) ...
///     row.checkbox("labels", &showLabels);
///     row.next(ui::Flow::labeledWidth(120, "speed"));   // any other widget: announce its width
///     ImGui::SetNextItemWidth(120);
///     ImGui::SliderFloat("speed", &speed, 0, 8);
///
/// The first item starts at the current cursor. An item wider than the line gets a line of its own.
class Flow {
public:
    Flow();
    /// Positions the cursor for an item `width` pixels wide: same line if it fits, else a new one.
    void next(float width);

    bool button(const char* label);
    bool smallButton(const char* label);
    bool checkbox(const char* label, bool* value);
    bool radioButton(const char* label, bool active);
    void text(const char* text);
    void textDisabled(const char* text);

    /// Widths of common widgets with the current style; labels may contain "##id".
    static float buttonWidth(const char* label);
    static float smallButtonWidth(const char* label);
    static float checkboxWidth(const char* label); // also radio buttons
    static float textWidth(const char* text);
    /// A framed widget of `itemWidth` (slider, combo, input) followed by its label.
    static float labeledWidth(float itemWidth, const char* label);

private:
    float right_ = 0;
    bool first_ = true;
};

/// Size the scene window would like next frame, without drawing; use before creating the
/// first render target.
glm::uvec2 initialViewportSize();

/// The texture shown by the last begin/sceneViewport call this frame, or null. Used by the
/// platform's frame capture (PLR_CAPTURE_FRAME, see platform/Capture.h); apps need not call it.
const rhi::Texture* lastSceneTexture();

} // namespace plr::ui
