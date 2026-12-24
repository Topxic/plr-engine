#pragma once

#include <glm/glm.hpp>

#include <optional>
#include <string>

namespace plr::ui {

/// What happened to a text field in this frame.
struct TextFieldResult {
    bool changed = false; ///< the text is another one
    bool entered = false; ///< Enter, or the confirming key of an on-screen keyboard
    bool active = false;  ///< the field takes the keyboard
    bool completed = false; ///< Tab, if the app can complete the text
    size_t cursor = 0;      ///< while it is active: how many bytes of the text are before the cursor
};

/// One line of text, with a button at its end that empties it. In web builds a finger on it also
/// opens the on-screen keyboard, which plain ImGui::InputText cannot do. `cursor` makes the field
/// active with the cursor behind so many bytes, to go on typing after the app has changed the text
/// or found a mistake in it; an on-screen keyboard that was open stays open. `completes` gives Tab
/// to the app, which then changes the text with typeText.
TextFieldResult textField(const char* label, const char* hint, std::string& text,
                          std::optional<size_t> cursor = {}, bool completes = false);

/// For platforms with an on-screen keyboard that edits a text of its own: whether a tap at `point`
/// goes to a text field, going by the last frame.
bool textFieldAt(glm::vec2 point);
/// The text field in use. `active` is false if there is none.
struct ActiveTextField {
    bool active = false;
    std::string text;
    size_t cursor = 0, anchor = 0; ///< what is between them is selected
    glm::vec2 min{0}, max{0}; ///< on screen
};
const ActiveTextField& activeTextField();
/// Replaces the text of the active field, or of the next one to become active, and puts the cursor
/// behind the first `cursor` bytes of it. Selects from there to `anchor`, if given.
void typeText(std::string text, size_t cursor = std::string::npos, std::optional<size_t> anchor = {});
/// The user has closed the keyboard.
void leaveTextField();

} // namespace plr::ui
