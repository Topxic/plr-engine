#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace plr::ui {

struct DirEntry {
    std::string name;
    bool directory = false;
    std::uintmax_t size = 0;
    std::filesystem::file_time_type modified{};
};

/// Directory listing for file dialogs: folders first, then files whose extension is in
/// `extensions` (case-insensitive; empty = all files), each group sorted by name. Dot entries
/// only with `showHidden`. On failure returns what it could and sets `error`.
std::vector<DirEntry> listDirectory(const std::filesystem::path& dir, const std::vector<std::string>& extensions,
                                    bool showHidden, std::string* error = nullptr);

/// `name` unchanged if it ends in one of `extensions`, otherwise with the first one appended.
std::string withExtension(const std::string& name, const std::vector<std::string>& extensions);

/// Modal file browser for opening and saving files: breadcrumb path, places and recent files,
/// a folder/file list (double-click opens a folder or picks a file), file name field, extension
/// filter, overwrite confirmation and "new folder". Works on desktop and in the browser's
/// in-memory file system.
///
///     if (ImGui::Button("Open...")) dialog.open(FileDialog::Mode::Open, scenesDir);
///     if (dialog.draw("Open scene")) load(dialog.selected());
class FileDialog {
public:
    enum class Mode { Open, Save };
    struct Place {
        std::string label;
        std::filesystem::path path;
    };

    /// Shows the dialog in `dir` (or its nearest existing parent) with `fileName` prefilled.
    void open(Mode mode, const std::filesystem::path& dir, const std::string& fileName = {});
    /// Extensions like ".json"; the first is appended when saving a name without one.
    void setFilter(std::vector<std::string> extensions) { filter_ = std::move(extensions); }
    /// Shortcuts listed on the left.
    void setPlaces(std::vector<Place> places) { places_ = std::move(places); }
    /// Remembers a file in the "Recent" list (most recent first, up to 8).
    void addRecent(const std::filesystem::path& file);

    /// Call every frame (inside an ImGui frame). Returns true once, on the frame the user
    /// confirmed a file; `selected()` then holds its absolute path.
    bool draw(const char* title);
    bool isOpen() const { return visible_; }
    Mode mode() const { return mode_; }
    const std::filesystem::path& selected() const { return selected_; }
    const std::filesystem::path& directory() const { return dir_; }

private:
    void navigate(const std::filesystem::path& dir);
    bool confirm(); // true when a file was chosen

    Mode mode_ = Mode::Open;
    std::filesystem::path dir_, selected_;
    std::vector<DirEntry> entries_;
    std::vector<std::string> filter_;
    std::vector<Place> places_;
    std::vector<std::filesystem::path> recent_;
    char name_[256] = "";
    char newFolder_[128] = "";
    std::string error_;
    bool showHidden_ = false;
    bool visible_ = false, openRequested_ = false, confirmOverwrite_ = false, focusName_ = false;
};

} // namespace plr::ui
