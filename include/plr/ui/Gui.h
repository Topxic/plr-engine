#pragma once

#include "plr/core/PropertySystem.h"
#include "plr/rhi/Resources.h"

#include <glm/glm.hpp>

namespace plr::ui {

/// Full-window dockspace; the central node is transparent so the default framebuffer shows
/// through. Called by the platform every frame before App::onGui.
void dockspace();

/// Builds one widget per property (checkbox/button/color/slider/drag chosen from role and
/// bounds) in its own window. Button properties are set to true on click; the app consumes
/// them and sets them back to false. Returns true if any value changed.
bool propertyPanel(const char* title, core::PropertySystem& properties,
                   glm::vec2 firstUsePos = {10, 10}, glm::vec2 firstUseSize = {310, 180});

/// Positions the next window on first use, relative to the main viewport's work area.
void placeNextWindow(glm::vec2 pos, glm::vec2 size);

/// Shows `texture` in a dockable window. Returns the content size in pixels so the app can
/// resize its render target (0 when the window is collapsed).
glm::uvec2 sceneViewport(const char* title, const rhi::Texture& texture);

/// Split form of sceneViewport for drawing overlays (gizmos) on top of the scene image:
/// call beginSceneViewport, then gizmo() any number of times, then endSceneViewport.
/// endSceneViewport must always be called, even when the returned size is 0.
glm::uvec2 beginSceneViewport(const char* title, const rhi::Texture& texture);
void endSceneViewport();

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
