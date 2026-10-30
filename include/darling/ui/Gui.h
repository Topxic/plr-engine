#pragma once

#include "darling/core/PropertySystem.h"
#include "darling/rhi/Resources.h"

#include <glm/glm.hpp>

namespace darling::ui {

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

/// Size the scene window would like next frame, without drawing; use before creating the
/// first render target.
glm::uvec2 initialViewportSize();

} // namespace darling::ui
