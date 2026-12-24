#pragma once

namespace plr::ui {

/// While the on-screen keyboard is open, the Settings window of compact() screens scrolls so that
/// what is at the screen position `y` comes to its top, with room for what follows it. Call in
/// every frame, inside of the window.
void keepInSettings(float y);

} // namespace plr::ui
