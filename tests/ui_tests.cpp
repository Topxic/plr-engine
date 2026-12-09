// Headless tests for plr::ui layout helpers (no window, no renderer).
#include "plr/ui/FileDialog.h"
#include "plr/ui/Gui.h"

#include <imgui.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

static int failures = 0;
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);                               \
            ++failures;                                                                            \
        }                                                                                          \
    } while (0)

struct Item {
    ImVec2 min, max;
};

/// Runs one frame with a window `width` wide and lays out `labels` as buttons in a Flow.
static std::vector<Item> layout(float width, const std::vector<const char*>& labels, float& contentRight) {
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize({width, 400});
    ImGui::Begin("flow", nullptr, ImGuiWindowFlags_NoSavedSettings);
    contentRight = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    std::vector<Item> out;
    plr::ui::Flow row;
    for (const char* l : labels) {
        row.button(l);
        out.push_back({ImGui::GetItemRectMin(), ImGui::GetItemRectMax()});
    }
    ImGui::End();
    ImGui::Render();
    return out;
}

int main() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = {1280, 720};
    io.DeltaTime = 1.0f / 60.0f;
    io.IniFilename = nullptr;
    io.Fonts->AddFontDefault();
    io.Fonts->Build();

    const std::vector<const char*> labels = {"Play", "Pause", "Step", "Restart", "Reset layout", "Export JSON"};
    float right = 0;
    layout(900, labels, right); // first frame: window gets its size
    auto wide = layout(900, labels, right);
    // Wide window: everything on one line.
    for (const auto& it : wide) CHECK(it.min.y == wide[0].min.y);

    layout(160, labels, right);
    auto narrow = layout(160, labels, right);
    // Narrow window: wraps, nothing crosses the right edge, order is kept.
    int lines = 1;
    for (size_t i = 0; i < narrow.size(); ++i) {
        CHECK(narrow[i].max.x <= right + 0.5f);
        if (i > 0 && narrow[i].min.y > narrow[i - 1].min.y) ++lines;
        if (i > 0) CHECK(narrow[i].min.y >= narrow[i - 1].min.y);
    }
    CHECK(lines > 1);
    // Items that fit share a line ("Play" and "Pause" are short).
    CHECK(narrow[0].min.y == narrow[1].min.y);
    // Width helpers agree with what ImGui draws.
    CHECK(std::abs((wide[0].max.x - wide[0].min.x) - plr::ui::Flow::buttonWidth("Play")) < 0.5f);

    // File dialog helpers on a scratch folder.
    namespace fs = std::filesystem;
    const fs::path tmp = fs::temp_directory_path() / "plr_ui_tests_dialog";
    fs::remove_all(tmp);
    fs::create_directories(tmp / "sub");
    fs::create_directories(tmp / ".hidden");
    for (const char* f : {"b.json", "A.JSON", "notes.txt", ".secret.json"}) std::ofstream(tmp / f) << "{}";
    std::string err;
    auto list = plr::ui::listDirectory(tmp, {".json"}, false, &err);
    CHECK(err.empty());
    CHECK(list.size() == 3); // sub/, A.JSON, b.json
    if (list.size() == 3) {
        CHECK(list[0].directory && list[0].name == "sub"); // folders first
        CHECK(list[1].name == "A.JSON" && list[2].name == "b.json"); // case-insensitive order and filter
    }
    CHECK(plr::ui::listDirectory(tmp, {}, true).size() == 6);
    plr::ui::listDirectory(tmp / "missing", {}, false, &err);
    CHECK(!err.empty());
    CHECK(plr::ui::withExtension("scene", {".json"}) == "scene.json");
    CHECK(plr::ui::withExtension("scene.JSON", {".json"}) == "scene.JSON");
    CHECK(plr::ui::withExtension("scene", {}) == "scene");

    // The dialog opens in the nearest existing folder and draws headless.
    plr::ui::FileDialog dlg;
    dlg.setFilter({".json"});
    dlg.setPlaces({{"tmp", tmp}});
    dlg.open(plr::ui::FileDialog::Mode::Save, tmp / "does" / "not" / "exist", "new");
    CHECK(dlg.directory() == fs::absolute(tmp).lexically_normal() && dlg.isOpen());
    for (int frame = 0; frame < 2; ++frame) {
        ImGui::NewFrame();
        CHECK(!dlg.draw("Save scene")); // nothing confirmed without input
        ImGui::Render();
    }
    CHECK(dlg.isOpen());
    fs::remove_all(tmp);

    ImGui::DestroyContext();
    std::printf(failures ? "%d FAILED\n" : "all ui tests passed\n", failures);
    return failures ? 1 : 0;
}
