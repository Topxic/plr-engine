#pragma once

#include <glm/glm.hpp>

#include <string>

namespace plr::ui {

/// What happened to a text field in this frame.
struct TextFieldResult {
    bool changed = false; ///< the text is another one
    bool entered = false; ///< Enter, or the confirming key of an on-screen keyboard
    bool active = false;  ///< the field takes the keyboard
};

/// One line of text. In web builds a finger on it also opens the on-screen keyboard, which plain
/// ImGui::InputText cannot do. `focus` puts the cursor behind the text, to go on typing after the
/// app has changed it; an on-screen keyboard that was open stays open.
TextFieldResult textField(const char* label, const char* hint, std::string& text, bool focus = false);

/// For platforms with an on-screen keyboard that edits a text of its own: whether a tap at `point`
/// goes to a text field, going by the last frame.
bool textFieldAt(glm::vec2 point);
/// The text field in use. `active` is false if there is none.
struct ActiveTextField {
    bool active = false;
    std::string text;
    glm::vec2 min{0}, max{0}; ///< on screen
};
const ActiveTextField& activeTextField();
/// Replaces the text of the active field, or of the next one to become active.
void typeText(std::string text);
/// The user has closed the keyboard.
void leaveTextField();

} // namespace plr::ui
