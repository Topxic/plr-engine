#include "plr/ui/TextField.h"

#include <imgui.h>
#include <imgui_internal.h> // leaving the active field

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

namespace plr::ui {
namespace {

struct Fields {
    int frame = -1; // of `drawn`
    std::vector<ImRect> drawn;
    ActiveTextField active;
    int activeFrame = -1;
    std::optional<std::string> typed;
} fields;

struct Edit {
    std::string* text;
    bool toEnd;
};

int edit(ImGuiInputTextCallbackData* data) {
    auto& e = *static_cast<Edit*>(data->UserData);
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        e.text->resize(size_t(data->BufTextLen));
        data->Buf = e.text->data();
        return 0;
    }
    if (fields.typed) {
        const std::string typed = *std::exchange(fields.typed, std::nullopt);
        data->DeleteChars(0, data->BufTextLen);
        data->InsertChars(0, typed.c_str());
        e.toEnd = true;
    }
    if (e.toEnd) {
        data->CursorPos = data->SelectionStart = data->SelectionEnd = data->BufTextLen;
        e.toEnd = false;
    }
    return 0;
}

void beginFrame() {
    if (fields.frame == ImGui::GetFrameCount()) return;
    fields.drawn.clear();
    fields.frame = ImGui::GetFrameCount();
}

} // namespace

TextFieldResult textField(const char* label, const char* hint, std::string& text, bool focus) {
    beginFrame();
    // Focusing a field takes effect in the next frame, and selects everything.
    static ImGuiID toEnd = 0;
    const ImGuiID id = ImGui::GetID(label);
    if (focus) {
        ImGui::SetKeyboardFocusHere();
        toEnd = id;
    }
    const std::string before = text;
    Edit e{&text, toEnd == id};
    TextFieldResult result;
    result.entered = ImGui::InputTextWithHint(label, hint, text.data(), text.capacity() + 1,
                                              ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_CallbackAlways |
                                                  ImGuiInputTextFlags_EnterReturnsTrue,
                                              edit, &e);
    result.active = ImGui::IsItemActive();
    if (result.active && !e.toEnd && toEnd == id) toEnd = 0;
    result.changed = text != before;

    ImRect box(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    box.ClipWith(ImGui::GetCurrentWindow()->ClipRect);
    if (!box.IsInverted()) fields.drawn.push_back(box);
    if (result.active) {
        fields.active = {true, text, {box.Min.x, box.Min.y}, {box.Max.x, box.Max.y}};
        fields.activeFrame = ImGui::GetFrameCount();
    }
    return result;
}

bool textFieldAt(glm::vec2 point) {
    if (fields.frame != ImGui::GetFrameCount()) return false; // the last frame had none
    return std::any_of(fields.drawn.begin(), fields.drawn.end(),
                       [&](const ImRect& r) { return r.Contains(ImVec2(point.x, point.y)); });
}

const ActiveTextField& activeTextField() {
    if (fields.activeFrame != ImGui::GetFrameCount()) fields.active = {};
    return fields.active;
}

void typeText(std::string text) { fields.typed = std::move(text); }

void leaveTextField() {
    if (activeTextField().active) ImGui::ClearActiveID();
    fields.typed.reset();
}

} // namespace plr::ui
