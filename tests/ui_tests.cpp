// Headless tests for plr::ui layout helpers (no window, no renderer).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "plr/ui/FileDialog.h"
#include "plr/ui/Gui.h"
#include "plr/ui/TextField.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <vector>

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

/// An ImGui context with a display size and a font, but no window or renderer.
struct HeadlessImGui {
    HeadlessImGui() {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = {1280, 720};
        io.DeltaTime = 1.0f / 60.0f;
        io.IniFilename = nullptr;
        io.Fonts->AddFontDefault();
        io.Fonts->Build();
    }
    ~HeadlessImGui() { ImGui::DestroyContext(); }
};

TEST_CASE_FIXTURE(HeadlessImGui, "Flow wraps buttons to the window width") {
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
}

TEST_CASE_FIXTURE(HeadlessImGui, "file dialog lists, filters and draws headless") {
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
        CHECK((list[0].directory && list[0].name == "sub")); // folders first
        CHECK((list[1].name == "A.JSON" && list[2].name == "b.json")); // case-insensitive order and filter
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
    CHECK((dlg.directory() == fs::absolute(tmp).lexically_normal() && dlg.isOpen()));
    for (int frame = 0; frame < 2; ++frame) {
        ImGui::NewFrame();
        CHECK(!dlg.draw("Save scene")); // nothing confirmed without input
        ImGui::Render();
    }
    CHECK(dlg.isOpen());
    fs::remove_all(tmp);
}

/// One frame with two property panels, as an app draws them.
static void panels(plr::core::PropertySystem& a, plr::core::PropertySystem& b, int* extras = nullptr) {
    ImGui::NewFrame();
    plr::ui::dockspace();
    plr::ui::propertyPanel("First", a, {10, 10}, {310, 180}, [&] { if (extras) ++*extras; });
    plr::ui::propertyPanel("Second", b, {10, 200}, {310, 180});
    ImGui::Render();
}
static bool shown(const char* window) {
    const ImGuiWindow* w = ImGui::FindWindowByName(window);
    return w && w->Active;
}
static void click(ImVec2 at, const std::function<void()>& frame) {
    ImGui::GetIO().AddMousePosEvent(at.x, at.y);
    frame();
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    frame();
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    frame();
}

TEST_CASE_FIXTURE(HeadlessImGui, "panels are windows on a large screen and one Settings window on a phone") {
    plr::core::PropertySystem a, b;
    a.add({"speed", 1.f, 1.f, 0.0, 2.0});
    b.add({"speed", 1.f, 1.f, 0.0, 2.0}); // the same name in two panels must not clash
    int extras = 0;
    auto frame = [&] { panels(a, b, &extras); };
    frame();
    frame();
    CHECK(!plr::ui::compact());
    CHECK((shown("First") && shown("Second") && !shown("Settings")));
    CHECK(extras > 0);
    const float font = ImGui::GetStyle().FontScaleMain;

    ImGui::GetIO().DisplaySize = {390, 800};
    for (int i = 0; i < 3; ++i) frame();
    CHECK(plr::ui::compact());
    CHECK((!shown("First") && !shown("Second") && !shown("Settings"))); // closed at first
    CHECK(ImGui::GetStyle().FontScaleMain > font);

    click({350, 770}, frame); // the Settings button in the corner
    frame();
    REQUIRE(shown("Settings"));
    const ImGuiWindow* w = ImGui::FindWindowByName("Settings");
    CHECK((w->Pos.x == 0 && w->Size.x == 390 && w->Pos.y + w->Size.y == 800)); // from below
    CHECK((!shown("First") && !shown("Second")));
    extras = 0;
    frame();
    CHECK(extras == 1); // the first section is unfolded

    // A tablet: large, but used with fingers only.
    ImGui::GetIO().DisplaySize = {820, 1180};
    frame();
    CHECK(!plr::ui::compact());
    plr::ui::setTouchDevice(true);
    for (int i = 0; i < 2; ++i) frame();
    CHECK(plr::ui::compact());
    w = ImGui::FindWindowByName("Settings");
    CHECK((w->Pos.x == 0 && w->Size.x == 820 && w->Pos.y + w->Size.y == 1180)); // nothing empty beside it
    plr::ui::setTouchDevice(false);

    ImGui::GetIO().DisplaySize = {800, 390};
    frame();
    frame();
    CHECK((w->Pos.y == 0 && w->Size.y == 390 && w->Pos.x + w->Size.x == 800 && w->Size.x <= 400));

    ImGui::GetIO().DisplaySize = {1280, 720};
    frame();
    frame();
    CHECK((shown("First") && shown("Second") && !shown("Settings")));
    CHECK(ImGui::GetStyle().FontScaleMain == font);
}

namespace {
struct FakeTexture : plr::rhi::Texture {
    plr::rhi::TextureDesc description;
    const plr::rhi::TextureDesc& desc() const override { return description; }
    uint64_t nativeHandle() const override { return 1; }
};
} // namespace

TEST_CASE_FIXTURE(HeadlessImGui, "the scene covers the whole frame on a phone, at up to 1.5 times the pixels") {
    FakeTexture texture;
    auto frame = [&] {
        ImGui::NewFrame();
        plr::ui::dockspace();
        const glm::uvec2 size = plr::ui::sceneViewport("Scene", texture);
        ImGui::Render();
        return size;
    };
    ImGui::GetIO().DisplaySize = {390, 800};
    ImGui::GetIO().DisplayFramebufferScale = {3, 3};
    frame();
    CHECK(frame() == glm::uvec2(585, 1200));
    const ImGuiWindow* w = ImGui::FindWindowByName("Scene");
    CHECK((w->Pos.x == 0 && w->Pos.y == 0 && w->Size.x == 390 && w->Size.y == 800));
}

TEST_CASE_FIXTURE(HeadlessImGui, "a text field takes typed text, from a keyboard of the platform too") {
    std::string text = "cake";
    plr::ui::TextFieldResult result;
    ImVec2 middle, right;
    auto frame = [&](std::optional<size_t> cursor = {}) {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({400, 200});
        ImGui::Begin("field", nullptr, ImGuiWindowFlags_NoSavedSettings);
        result = plr::ui::textField("##text", "hint", text, cursor, /*completes=*/true);
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        middle = {(a.x + b.x) / 2, (a.y + b.y) / 2};
        right = {b.x, middle.y};
        ImGui::End();
        ImGui::Render();
    };
    ImGuiIO& io = ImGui::GetIO();
    frame();
    frame();
    CHECK(plr::ui::textFieldAt({middle.x, middle.y}));
    CHECK_FALSE(plr::ui::textFieldAt({middle.x, middle.y + 100}));
    CHECK_FALSE(plr::ui::activeTextField().active);

    // Focused by the app: typing goes on behind the text instead of replacing it.
    frame(text.size());
    for (int i = 0; i < 3; ++i) frame();
    REQUIRE(result.active);
    io.AddInputCharacter('s');
    frame();
    CHECK(result.changed);
    CHECK(text == "cakes");
    CHECK(plr::ui::activeTextField().text == "cakes");

    // An on-screen keyboard edits a text of its own, longer than the string has room for.
    const std::string longer(200, 'x');
    plr::ui::typeText(longer);
    frame();
    CHECK(text == longer);
    plr::ui::typeText("tea");
    frame();
    io.AddInputCharacter('m');
    frame();
    CHECK(text == "team");

    io.AddKeyEvent(ImGuiKey_Enter, true);
    frame();
    CHECK(result.entered);
    CHECK_FALSE(result.changed);
    io.AddKeyEvent(ImGuiKey_Enter, false);
    frame();

    // The cursor goes where the app or the on-screen keyboard wants it.
    frame(1);
    for (int i = 0; i < 3; ++i) frame();
    REQUIRE(result.active);
    CHECK(result.cursor == 1);
    io.AddInputCharacter('r');
    frame();
    CHECK(text == "tream");
    CHECK(plr::ui::activeTextField().cursor == 2);
    plr::ui::typeText("stream", 3);
    frame();
    CHECK(result.cursor == 3);
    plr::ui::typeText("a stream", 8, 2); // the last word is selected
    frame();
    CHECK(plr::ui::activeTextField().anchor == 2);
    io.AddInputCharacter('b');
    frame();
    CHECK(text == "a b");
    // Tab leaves it to the app how the text goes on.
    io.AddKeyEvent(ImGuiKey_Tab, true);
    frame();
    CHECK(result.completed);
    CHECK(result.cursor == 3);
    io.AddKeyEvent(ImGuiKey_Tab, false);
    plr::ui::typeText("stream", 3);
    frame();
    CHECK_FALSE(result.completed);
    plr::ui::leaveTextField();
    frame();
    CHECK_FALSE(result.active);
    CHECK(text == "stream");

    // The button at the end empties it, to write something else.
    io.AddMousePosEvent(right.x - 5, middle.y);
    frame();
    io.AddMouseButtonEvent(0, true);
    frame();
    io.AddMouseButtonEvent(0, false);
    frame();
    CHECK(result.changed);
    CHECK(text.empty());
    for (int i = 0; i < 3; ++i) frame();
    CHECK(result.active);
}

TEST_CASE_FIXTURE(HeadlessImGui, "an on-screen keyboard leaves the text field and what follows it visible") {
    std::string text;
    bool focus = false;
    ImVec2 field, below;
    auto frame = [&] {
        ImGui::NewFrame();
        plr::ui::dockspace();
        if (plr::ui::beginPanel("First", {0, 0}, {100, 100})) {
            ImGui::Dummy({10, 500});
            plr::ui::textField("##text", "hint", text, focus ? std::optional<size_t>(0) : std::nullopt);
            focus = false;
            field = ImGui::GetItemRectMin();
            ImGui::Button("suggestion");
            below = ImGui::GetItemRectMax();
        }
        plr::ui::endPanel();
        ImGui::Render();
    };
    ImGui::GetIO().DisplaySize = {390, 700};
    for (int i = 0; i < 3; ++i) frame();
    ImGui::GetIO().AddMousePosEvent(390 - 30, 700 - 30); // "Settings"
    frame();
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    frame();
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    for (int i = 0; i < 3; ++i) frame();
    REQUIRE(shown("Settings"));
    focus = true;
    // The browser may have scrolled the page to the field.
    for (const float top : {0.f, 120.f}) {
        plr::ui::setOnScreenKeyboard({true, top, top + 380});
        for (int i = 0; i < 5; ++i) frame();
        const ImGuiWindow* settings = ImGui::FindWindowByName("Settings");
        CHECK(settings->Pos.y >= top);
        CHECK(settings->Pos.y + settings->Size.y == top + 380);
        CHECK(field.y >= settings->InnerRect.Min.y);
        CHECK(field.y < settings->InnerRect.Min.y + 30);
        CHECK(below.y < top + 380);
    }
    // Nothing moves while a finger is on the suggestion.
    const ImVec2 before = below;
    ImGui::GetIO().AddMousePosEvent(before.x - 5, before.y - 5);
    frame();
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    for (int i = 0; i < 3; ++i) frame();
    CHECK_FALSE(plr::ui::activeTextField().active);
    CHECK((below.x == before.x && below.y == before.y));
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    frame();
    CHECK_FALSE(plr::ui::activeTextField().active);
    // Beside the suggestions it only missed them.
    focus = true;
    for (int i = 0; i < 4; ++i) frame();
    REQUIRE(plr::ui::activeTextField().active);
    ImGui::GetIO().AddMousePosEvent(before.x + 40, before.y - 5);
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    frame();
    frame();
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    for (int i = 0; i < 4; ++i) frame();
    CHECK(plr::ui::activeTextField().active);
    plr::ui::setOnScreenKeyboard({});
    frame();
    CHECK(ImGui::FindWindowByName("Settings")->Size.y == 350);
}

TEST_CASE_FIXTURE(HeadlessImGui, "the scene makes room for the open Settings window on a phone") {
    FakeTexture texture;
    plr::core::PropertySystem a;
    a.add({"speed", 1.f, 1.f, 0.0, 2.0});
    glm::uvec2 size(0);
    const std::function<void()> frame = [&] {
        ImGui::NewFrame();
        plr::ui::dockspace();
        plr::ui::propertyPanel("First", a);
        size = plr::ui::sceneViewport("Scene", texture);
        ImGui::Render();
    };
    // The two windows share the screen: no overlap, and nothing left over.
    auto shareScreen = [&](bool portrait) {
        const ImVec2 screen = ImGui::GetIO().DisplaySize;
        const ImGuiWindow* scene = ImGui::FindWindowByName("Scene");
        const ImGuiWindow* settings = ImGui::FindWindowByName("Settings");
        REQUIRE((shown("Scene") && shown("Settings")));
        CHECK((scene->Pos.x == 0 && scene->Pos.y == 0));
        CHECK(settings->Pos.x == (portrait ? 0 : scene->Size.x));
        CHECK(settings->Pos.y == (portrait ? scene->Size.y : 0));
        CHECK(settings->Pos.x + settings->Size.x == screen.x);
        CHECK(settings->Pos.y + settings->Size.y == screen.y);
        CHECK((portrait ? scene->Size.x == screen.x : scene->Size.y == screen.y));
        CHECK(size == glm::uvec2(scene->Size.x, scene->Size.y)); // what the app renders
    };

    ImGui::GetIO().DisplaySize = {390, 801}; // odd, so that half of it is no whole pixel
    for (int i = 0; i < 3; ++i) frame();
    CHECK(size == glm::uvec2(390, 801));
    click({350, 770}, frame);
    frame();
    shareScreen(true);

    ImGui::GetIO().DisplaySize = {801, 390}; // turned, with the settings still open
    for (int i = 0; i < 2; ++i) frame();
    shareScreen(false);

    plr::ui::setTouchDevice(true); // a tablet
    ImGui::GetIO().DisplaySize = {820, 1180};
    for (int i = 0; i < 2; ++i) frame();
    shareScreen(true);
    plr::ui::setTouchDevice(false);

    ImGui::GetIO().DisplaySize = {390, 801};
    for (int i = 0; i < 2; ++i) frame();
    const ImGuiWindow* w = ImGui::FindWindowByName("Settings");
    const ImRect close = w->TitleBarRect();
    click({close.Max.x - close.GetHeight() / 2, close.GetCenter().y}, frame);
    for (int i = 0; i < 2; ++i) frame();
    CHECK(!shown("Settings"));
    CHECK(size == glm::uvec2(390, 801)); // everything again
}
