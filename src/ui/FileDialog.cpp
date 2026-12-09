#include "plr/ui/FileDialog.h"

#include "plr/ui/Gui.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>

namespace fs = std::filesystem;

namespace plr::ui {

namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool hasExtension(const std::string& name, const std::vector<std::string>& extensions) {
    const std::string n = lower(name);
    for (const auto& e : extensions) {
        const std::string le = lower(e);
        if (n.size() > le.size() && n.compare(n.size() - le.size(), le.size(), le) == 0) return true;
    }
    return false;
}

std::string formatSize(std::uintmax_t bytes) {
    char buf[32];
    if (bytes < 1024) std::snprintf(buf, sizeof buf, "%ju B", bytes);
    else if (bytes < 1024 * 1024) std::snprintf(buf, sizeof buf, "%.1f KB", double(bytes) / 1024);
    else std::snprintf(buf, sizeof buf, "%.1f MB", double(bytes) / (1024.0 * 1024));
    return buf;
}

std::string formatTime(fs::file_time_type t) {
    // file_clock -> system_clock without relying on clock_cast support.
    using namespace std::chrono;
    const auto sys = time_point_cast<system_clock::duration>(t - fs::file_time_type::clock::now() + system_clock::now());
    const std::time_t tt = system_clock::to_time_t(sys);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", &tm);
    return buf;
}

fs::path existingParent(fs::path p) {
    std::error_code ec;
    p = fs::absolute(p, ec).lexically_normal();
    while (!p.empty() && !fs::is_directory(p, ec)) {
        if (p == p.parent_path()) break;
        p = p.parent_path();
    }
    return p.empty() ? fs::current_path(ec) : p;
}

} // namespace

std::vector<DirEntry> listDirectory(const fs::path& dir, const std::vector<std::string>& extensions, bool showHidden,
                                    std::string* error) {
    std::vector<DirEntry> dirs, files;
    std::error_code ec;
    fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        if (error) *error = "cannot read " + dir.string() + ": " + ec.message();
        return {};
    }
    for (; it != fs::directory_iterator(); it.increment(ec)) {
        if (ec) break;
        const std::string name = it->path().filename().string();
        if (!showHidden && !name.empty() && name[0] == '.') continue;
        DirEntry e;
        e.name = name;
        std::error_code ec2;
        e.directory = it->is_directory(ec2);
        if (!e.directory) {
            if (!extensions.empty() && !hasExtension(name, extensions)) continue;
            e.size = it->file_size(ec2);
        }
        e.modified = it->last_write_time(ec2);
        (e.directory ? dirs : files).push_back(std::move(e));
    }
    auto byName = [](const DirEntry& a, const DirEntry& b) { return lower(a.name) < lower(b.name); };
    std::sort(dirs.begin(), dirs.end(), byName);
    std::sort(files.begin(), files.end(), byName);
    dirs.insert(dirs.end(), files.begin(), files.end());
    return dirs;
}

std::string withExtension(const std::string& name, const std::vector<std::string>& extensions) {
    if (name.empty() || extensions.empty() || hasExtension(name, extensions)) return name;
    return name + extensions.front();
}

void FileDialog::open(Mode mode, const fs::path& dir, const std::string& fileName) {
    mode_ = mode;
    std::snprintf(name_, sizeof name_, "%s", fileName.c_str());
    error_.clear();
    confirmOverwrite_ = false;
    navigate(dir);
    visible_ = openRequested_ = focusName_ = true;
}

void FileDialog::addRecent(const fs::path& file) {
    std::error_code ec;
    const fs::path abs = fs::absolute(file, ec).lexically_normal();
    std::erase(recent_, abs);
    recent_.insert(recent_.begin(), abs);
    if (recent_.size() > 8) recent_.resize(8);
}

void FileDialog::navigate(const fs::path& dir) {
    dir_ = existingParent(dir);
    error_.clear();
    entries_ = listDirectory(dir_, filter_, showHidden_, &error_);
    confirmOverwrite_ = false;
}

bool FileDialog::confirm() {
    const std::string typed = name_;
    if (typed.empty()) {
        error_ = mode_ == Mode::Save ? "Enter a file name." : "Select a file.";
        return false;
    }
    fs::path target = fs::path(typed).is_absolute() ? fs::path(typed) : dir_ / typed;
    std::error_code ec;
    if (fs::is_directory(target, ec)) {
        navigate(target);
        name_[0] = 0;
        return false;
    }
    if (mode_ == Mode::Open) {
        if (!fs::exists(target, ec)) {
            error_ = "No such file: " + target.filename().string();
            return false;
        }
    } else {
        target = target.parent_path() / withExtension(target.filename().string(), filter_);
        if (!fs::is_directory(target.parent_path(), ec)) {
            error_ = "Folder does not exist: " + target.parent_path().string();
            return false;
        }
        if (fs::exists(target, ec) && !confirmOverwrite_) {
            confirmOverwrite_ = true;
            std::snprintf(name_, sizeof name_, "%s", target.filename().string().c_str());
            return false;
        }
    }
    selected_ = fs::absolute(target, ec).lexically_normal();
    return true;
}

bool FileDialog::draw(const char* title) {
    if (!visible_) return false;
    if (openRequested_) {
        ImGui::OpenPopup(title);
        openRequested_ = false;
    }
    const ImVec2 work = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize({std::min(760.0f, work.x * 0.9f), std::min(480.0f, work.y * 0.85f)}, ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    bool keep = true;
    if (!ImGui::BeginPopupModal(title, &keep)) {
        visible_ = false;
        return false;
    }
    bool done = false;

    // Path bar: up, breadcrumbs, refresh, hidden files. Wraps when narrow.
    {
        Flow bar;
        if (bar.button("Up") && dir_.has_parent_path() && dir_ != dir_.parent_path()) navigate(dir_.parent_path());
        fs::path acc;
        int i = 0;
        for (const auto& part : dir_) {
            acc /= part;
            std::string label = part.string();
            if (label.empty()) continue;
            label += "##crumb" + std::to_string(i++);
            const fs::path target = acc;
            if (bar.smallButton(label.c_str())) navigate(target);
        }
        if (bar.smallButton("Refresh")) navigate(dir_);
        if (bar.checkbox("hidden", &showHidden_)) navigate(dir_);
    }

    const float footer = ImGui::GetFrameHeightWithSpacing() * 3 + ImGui::GetTextLineHeightWithSpacing();
    const float listHeight = std::max(80.0f, ImGui::GetContentRegionAvail().y - footer);
    const float placesWidth = std::min(170.0f, ImGui::GetContentRegionAvail().x * 0.3f);

    // Places and recent files.
    if (ImGui::BeginChild("places", {placesWidth, listHeight}, ImGuiChildFlags_Borders)) {
        ImGui::TextDisabled("Places");
        for (const auto& p : places_)
            if (ImGui::Selectable(p.label.c_str(), dir_ == existingParent(p.path))) navigate(p.path);
        if (!recent_.empty()) {
            ImGui::Spacing();
            ImGui::TextDisabled("Recent");
            for (const auto& r : recent_) {
                ImGui::PushID(r.string().c_str());
                if (ImGui::Selectable(r.filename().string().c_str(), false, ImGuiSelectableFlags_AllowDoubleClick)) {
                    navigate(r.parent_path());
                    std::snprintf(name_, sizeof name_, "%s", r.filename().string().c_str());
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && confirm()) done = true;
                }
                ImGui::SetItemTooltip("%s", r.string().c_str());
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();

    // Folder contents.
    if (ImGui::BeginChild("files", {0, listHeight}, ImGuiChildFlags_Borders)) {
        if (ImGui::BeginTable("entries", 3,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 4.0f);
            ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Modified", ImGuiTableColumnFlags_WidthStretch, 2.0f);
            ImGui::TableHeadersRow();
            fs::path enter;
            for (const auto& e : entries_) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                const std::string label = (e.directory ? "[dir]  " + e.name + "/" : e.name);
                const bool sel = !e.directory && e.name == name_;
                if (ImGui::Selectable(label.c_str(), sel,
                                      ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
                    const bool twice = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
                    if (e.directory) {
                        if (twice) enter = dir_ / e.name;
                    } else {
                        std::snprintf(name_, sizeof name_, "%s", e.name.c_str());
                        confirmOverwrite_ = false;
                        error_.clear();
                        if (twice && confirm()) done = true;
                    }
                }
                ImGui::TableNextColumn();
                if (!e.directory) ImGui::TextDisabled("%s", formatSize(e.size).c_str());
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", formatTime(e.modified).c_str());
            }
            if (entries_.empty()) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextDisabled("(empty)");
            }
            ImGui::EndTable();
            if (!enter.empty()) navigate(enter);
        }
    }
    ImGui::EndChild();

    // File name, filter, buttons.
    std::string filter;
    for (const auto& f : filter_) filter += (filter.empty() ? "*" : ", *") + f;
    if (filter.empty()) filter = "all files";
    if (focusName_) {
        ImGui::SetKeyboardFocusHere();
        focusName_ = false;
    }
    ImGui::SetNextItemWidth(-ImGui::CalcTextSize(filter.c_str()).x - ImGui::GetStyle().ItemSpacing.x * 2);
    if (ImGui::InputTextWithHint("##name", mode_ == Mode::Save ? "file name" : "file to open", name_, sizeof name_,
                                 ImGuiInputTextFlags_EnterReturnsTrue) &&
        confirm())
        done = true;
    if (ImGui::IsItemEdited()) confirmOverwrite_ = false;
    ImGui::SameLine();
    ImGui::TextDisabled("%s", filter.c_str());

    {
        Flow buttons;
        if (mode_ == Mode::Save) {
            buttons.next(Flow::labeledWidth(140, "") + Flow::buttonWidth("New folder"));
            ImGui::SetNextItemWidth(140);
            ImGui::InputTextWithHint("##newfolder", "new folder", newFolder_, sizeof newFolder_);
            ImGui::SameLine();
            if (ImGui::Button("New folder") && newFolder_[0]) {
                std::error_code ec;
                const fs::path made = dir_ / newFolder_;
                if (fs::create_directories(made, ec) || fs::is_directory(made, ec)) {
                    newFolder_[0] = 0;
                    navigate(made);
                } else {
                    error_ = "Cannot create folder: " + ec.message();
                }
            }
        }
        if (buttons.button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) keep = false;
        if (confirmOverwrite_) {
            if (buttons.button("Overwrite")) {
                done = confirm();
            }
            buttons.next(Flow::textWidth("already exists"));
            ImGui::TextColored({1, 0.7f, 0.3f, 1}, "already exists");
        } else if (buttons.button(mode_ == Mode::Save ? "Save" : "Open") && confirm()) {
            done = true;
        }
    }
    if (!error_.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored({1, 0.45f, 0.4f, 1}, "%s", error_.c_str());
        ImGui::PopTextWrapPos();
    }

    if (done) {
        addRecent(selected_);
        keep = false;
    }
    if (!keep) {
        visible_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    return done;
}

} // namespace plr::ui
