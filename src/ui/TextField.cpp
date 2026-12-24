#include "plr/ui/TextField.h"

#include "SettingsWindow.h"
#include "plr/ui/Gui.h"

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
    size_t typedCursor = 0;
    ImGuiID focus = 0; // gets the cursor at `cursor` once it is active
    size_t cursor = 0;
    ImGuiID emptied = 0; // to be focused in the next frame
} fields;

struct Edit {
    std::string* text;
    std::optional<size_t> moveTo;
    size_t cursor = 0;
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
        e.moveTo = fields.typedCursor;
    }
    if (e.moveTo) {
        const int at = int(std::min(*std::exchange(e.moveTo, std::nullopt), size_t(data->BufTextLen)));
        data->CursorPos = data->SelectionStart = data->SelectionEnd = at;
    }
    e.cursor = size_t(data->CursorPos);
    return 0;
}

void beginFrame() {
    if (fields.frame == ImGui::GetFrameCount()) return;
    fields.drawn.clear();
    fields.frame = ImGui::GetFrameCount();
}

} // namespace

TextFieldResult textField(const char* label, const char* hint, std::string& text, std::optional<size_t> cursor) {
    beginFrame();
    const ImGuiID id = ImGui::GetID(label);
    if (fields.emptied == id) {
        fields.emptied = 0;
        if (!cursor) cursor = text.size();
    }
    const float width = ImGui::CalcItemWidth();
    const float button = text.empty() ? 0.f : std::max(ImGui::GetFrameHeight(), compact() ? 44.f : 0.f);
    ImGui::BeginGroup();
    // Focusing a field takes effect in the next frame, and selects everything.
    if (cursor) {
        ImGui::SetKeyboardFocusHere();
        fields.focus = id;
        fields.cursor = *cursor;
    }
    ImGui::SetNextItemWidth(width - button);
    const std::string before = text;
    Edit e{&text, fields.focus == id ? std::optional(fields.cursor) : std::nullopt};
    TextFieldResult result;
    result.entered = ImGui::InputTextWithHint(label, hint, text.data(), text.capacity() + 1,
                                              ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_CallbackAlways |
                                                  ImGuiInputTextFlags_EnterReturnsTrue,
                                              edit, &e);
    result.active = ImGui::IsItemActive();
    if (result.active && !e.moveTo && fields.focus == id) fields.focus = 0;
    result.cursor = e.cursor;

    if (button > 0) {
        ImGui::SameLine(0, 0);
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
        ImGui::PushItemFlag(ImGuiItemFlags_NoTabStop, true);
        ImGui::PushID(label);
        if (ImGui::Button("x", {button, 0})) {
            text.clear();
            fields.emptied = id;
        }
        ImGui::PopID();
        ImGui::PopItemFlag();
        ImGui::PopStyleColor();
    }
    ImGui::EndGroup();
    result.changed = text != before;

    ImRect box(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    box.ClipWith(ImGui::GetCurrentWindow()->ClipRect);
    if (!box.IsInverted()) fields.drawn.push_back(box);
    if (result.active) {
        fields.active = {true, text, result.cursor, {box.Min.x, box.Min.y}, {box.Max.x, box.Max.y}};
        fields.activeFrame = ImGui::GetFrameCount();
        keepInSettings(ImGui::GetItemRectMin().y);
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

void typeText(std::string text, size_t cursor) {
    fields.typed = std::move(text);
    fields.typedCursor = cursor;
}

void leaveTextField() {
    if (activeTextField().active) ImGui::ClearActiveID();
    fields.typed.reset();
}

} // namespace plr::ui
