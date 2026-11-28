#include "UpdateWindow.h"
#include "../Utils/EditorWindow.h"
#include "../Utils/NativeFileDialog.h"
#include "../Utils/ProductInfo.h"
#include "../ProjectCreator/ProjectCreator.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <iomanip>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <shobjidl.h>
#endif

namespace AppUpdateWindow {
#if LVGL_VERSION_MAJOR >= 9
namespace {
struct Job {
    std::atomic<bool> done{false}, cancel{false};
    std::atomic<uint64_t> received{0}, total{0};
    bool downloading = false;
    UpdateService::CheckResult result;
    std::filesystem::path saved;
    std::string error;
};
struct State {
    lv_obj_t *overlay = nullptr, *root = nullptr, *status = nullptr, *details = nullptr, *notes = nullptr;
    lv_obj_t *folder = nullptr, *download = nullptr, *retry = nullptr, *choose = nullptr, *open = nullptr, *cancel = nullptr;
    lv_group_t* group = nullptr;
    std::vector<std::pair<lv_indev_t*, lv_group_t*>> previousGroups;
    std::vector<lv_obj_t*> buttons;
    lv_timer_t* timer = nullptr;
    Services services;
    UpdateService::Release release;
    std::filesystem::path directory, saved;
    std::shared_ptr<Job> job;
    ~State() {
        if (job) job->cancel = true;
        if (timer) lv_timer_delete(timer);
        for (const auto& previous : previousGroups) lv_indev_set_group(previous.first, previous.second);
        if (group) lv_group_delete(group);
    }
};
State* active = nullptr;
struct StartupCheck {
    lv_group_t* group = nullptr;
    Services services;
    std::shared_ptr<Job> job;
    lv_timer_t* timer = nullptr;
    ~StartupCheck() {
        if (job) job->cancel = true;
        if (timer) lv_timer_delete(timer);
    }
};
std::unique_ptr<StartupCheck> startup;
void OpenWindow(lv_group_t* keyboardGroup, Services services, const UpdateService::CheckResult* ready);

UpdateService::CheckResult CheckLatest(const std::atomic<bool>* cancel) {
    return UpdateService::Check(ProductInfo::Version, UpdateService::CurrentTarget(), cancel);
}

std::string Size(uint64_t bytes) {
    std::ostringstream text;
    text << std::fixed << std::setprecision(1) << double(bytes) / (1024.0 * 1024.0) << " MB";
    return text.str();
}
lv_obj_t* Text(lv_obj_t* parent, const std::string& text) {
    auto* label = lv_label_create(parent);
    lv_obj_set_width(label, LV_PCT(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_label_set_text(label, text.c_str());
    return label;
}
void Status(State* state, const std::string& text, bool error = false) {
    lv_label_set_text(state->status, text.c_str());
    lv_obj_set_style_text_color(state->status, lv_color_hex(error ? EditorStyle::Error : EditorStyle::Text), 0);
}
void FocusButtons(State* state) {
    auto* focused = lv_group_get_focused(state->group);
    lv_group_remove_all_objs(state->group);
    lv_obj_t* restore = nullptr;
    for (auto* button : state->buttons) {
        if (!lv_obj_is_hidden(button) && !lv_obj_is_disabled(button)) {
            lv_group_add_obj(state->group, button);
            if (focused == button) restore = button;
        }
    }
    if (restore) lv_group_focus_obj(restore);
}
lv_obj_t* Button(State* state, lv_obj_t* parent, const char* caption, std::function<void()> action) {
    auto* button = lv_button_create(parent);
    EditorStyle::Button(button);
    lv_obj_set_size(button, LV_SIZE_CONTENT, 36);
    auto* label = lv_label_create(button);
    lv_label_set_text(label, caption);
    lv_obj_center(label);
    lv_obj_add_event_cb(button, [](lv_event_t* event) {
        auto* action = static_cast<std::function<void()>*>(lv_event_get_user_data(event));
        if (lv_event_get_code(event) == LV_EVENT_DELETE) delete action;
        else if (lv_event_get_code(event) == LV_EVENT_CLICKED && !lv_obj_is_disabled(lv_event_get_current_target_obj(event))) {
            auto invoke = *action;
            invoke();
        }
    }, LV_EVENT_ALL, new std::function<void()>(std::move(action)));
    state->buttons.push_back(button);
    return button;
}
std::filesystem::path DefaultDirectory() {
    if (const auto* folder = SDL_GetUserFolder(SDL_FOLDER_DOWNLOADS)) return std::filesystem::u8path(folder);
    if (const auto* folder = SDL_GetUserFolder(SDL_FOLDER_HOME)) return std::filesystem::u8path(folder) / "Downloads";
    throw std::runtime_error("Cannot locate a download folder. Choose a folder to save the release.");
}
std::filesystem::path ChooseFolder(const std::filesystem::path& initial) {
#ifdef _WIN32
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IFileOpenDialog* dialog = nullptr;
    std::filesystem::path selected;
    HRESULT result = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if (SUCCEEDED(result)) {
        DWORD flags = 0;
        dialog->GetOptions(&flags);
        dialog->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        dialog->SetTitle(L"Choose release download folder");
        IShellItem* item = nullptr;
        if (!initial.empty() && SUCCEEDED(SHCreateItemFromParsingName(initial.c_str(), nullptr, IID_PPV_ARGS(&item)))) {
            dialog->SetFolder(item);
            item->Release();
        }
        result = dialog->Show(GetActiveWindow());
        if (SUCCEEDED(result) && SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                selected = path;
                CoTaskMemFree(path);
            }
            item->Release();
        }
        dialog->Release();
    }
    if (SUCCEEDED(initialized)) CoUninitialize();
    if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED))
        throw std::runtime_error("Could not open the download folder chooser.");
    return selected;
#else
    NativeFileDialog::Options options;
    options.mode = NativeFileDialog::Mode::Folder;
    options.title = "Choose release download folder";
    options.initial = initial;
    const auto result = NativeFileDialog::Show(options);
    if (result.status == NativeFileDialog::Status::Selected && !result.paths.empty()) return result.paths.front();
    if (result.status != NativeFileDialog::Status::Cancelled) throw std::runtime_error(result.error);
    return {};
#endif
}
void Controls(State* state) {
    const bool busy = bool(state->job);
    lv_obj_set_hidden(state->download, !state->release.hasAsset || !state->saved.empty());
    lv_obj_set_disabled(state->download, busy);
    lv_obj_set_disabled(state->retry, busy);
    lv_obj_set_disabled(state->choose, busy);
    lv_obj_set_hidden(state->open, state->saved.empty());
    lv_obj_set_hidden(state->cancel, !busy || !state->job->downloading);
    lv_obj_set_disabled(state->cancel, busy && state->job->cancel.load());
    FocusButtons(state);
}
void Check(State* state) {
    if (state->job) return;
    state->release = {};
    state->saved.clear();
    lv_obj_set_hidden(state->details, true);
    lv_obj_set_hidden(state->notes, true);
    auto job = std::make_shared<Job>();
    state->job = job;
    Status(state, "Checking GitHub for a newer release...");
    try {
        auto check = state->services.check;
        std::thread([job, check] {
            try { job->result = check(&job->cancel); }
            catch (const std::exception& error) { job->error = error.what(); }
            catch (...) { job->error = "The update check could not be completed."; }
            job->done = true;
        }).detach();
    } catch (const std::exception& error) { state->job.reset(); Status(state, error.what(), true); }
    Controls(state);
}
void Download(State* state) {
    if (state->job || !state->release.hasAsset) return;
    if (state->directory.empty()) { Status(state, "Choose a folder to save the release.", true); return; }
    auto job = std::make_shared<Job>();
    job->downloading = true;
    job->total = state->release.asset.size;
    state->job = job;
    Status(state, "Downloading " + state->release.asset.name + "...");
    try {
        auto download = state->services.download;
        const auto release = state->release;
        const auto directory = state->directory;
        std::thread([job, download, release, directory] {
            try {
                job->saved = download(release, directory, &job->cancel, [job](uint64_t received, uint64_t total) {
                    job->received = received;
                    job->total = total;
                });
            } catch (const std::exception& error) { job->error = error.what(); }
            catch (...) { job->error = "The release download could not be completed."; }
            job->done = true;
        }).detach();
    } catch (const std::exception& error) { state->job.reset(); Status(state, error.what(), true); }
    Controls(state);
}
void ShowCheckResult(State* state, const UpdateService::CheckResult& result) {
    state->release = result.release;
    if (result.status != UpdateService::CheckStatus::Available) state->release.hasAsset = false;
    if (result.status == UpdateService::CheckStatus::Available) {
        Status(state, "A newer release is available: " + state->release.version);
        std::string details = state->release.name;
        if (state->release.hasAsset) details += "\n" + state->release.asset.name + "  (" + Size(state->release.asset.size) + ")";
        else details += "\nNo download is available for " + UpdateService::TargetLabel(UpdateService::CurrentTarget()) + ".";
        if (!result.message.empty()) details += "\n" + result.message;
        lv_label_set_text(state->details, details.c_str());
        lv_obj_set_hidden(state->details, false);
        lv_label_set_text(lv_obj_get_child(state->notes, 0), state->release.notes.empty() ? "No release notes provided." : state->release.notes.c_str());
        lv_obj_set_hidden(state->notes, false);
    } else Status(state, result.message.empty() ? (result.status == UpdateService::CheckStatus::UpToDate ? "You're up to date." : "No published releases are available yet.") : result.message);
}
void Poll(lv_timer_t* timer) {
    auto* state = static_cast<State*>(lv_timer_get_user_data(timer));
    const auto job = state->job;
    if (!job) return;
    if (!job->done.load()) {
        if (job->downloading && !job->cancel.load()) {
            const auto received = job->received.load(), total = job->total.load();
            const auto percent = total ? (std::min)(uint64_t(100), uint64_t(double(received) * 100.0 / double(total))) : 0;
            Status(state, "Downloading " + std::to_string(percent) + "%  (" + Size(received) + " / " + Size(total) + ")...");
        }
        return;
    }
    state->job.reset();
    if (!job->saved.empty()) {
        state->saved = job->saved;
        Status(state, "Download complete. Size and SHA256 verified.\nSaved to " + state->saved.u8string());
    } else if (job->cancel.load()) Status(state, job->downloading ? "Download cancelled." : "Update check cancelled.");
    else if (!job->error.empty()) Status(state, job->error, true);
    else if (job->downloading) Status(state, "The download did not produce a file. Try again.", true);
    else ShowCheckResult(state, job->result);
    Controls(state);
}
void PollStartup(lv_timer_t*) {
    if (!startup || !startup->job->done.load()) return;
    auto completed = std::move(startup);
    const auto& job = completed->job;
    if (job->cancel.load() || !job->error.empty() || job->result.status != UpdateService::CheckStatus::Available || active) return;
    OpenWindow(completed->group, std::move(completed->services), &job->result);
}
}
void CancelStartupCheck() { startup.reset(); }
bool StartupCheckPending() { return bool(startup); }
void CheckOnStartup(lv_group_t* keyboardGroup, Services services) {
    CancelStartupCheck();
    if (active) return;
    auto pending = std::make_unique<StartupCheck>();
    pending->group = keyboardGroup;
    pending->services = std::move(services);
    if (!pending->services.check) pending->services.check = CheckLatest;
    pending->job = std::make_shared<Job>();
    const auto job = pending->job;
    const auto check = pending->services.check;
    try {
        std::thread([job, check] {
            try { job->result = check(&job->cancel); }
            catch (...) { job->error = "The startup update check could not be completed."; }
            job->done = true;
        }).detach();
        pending->timer = lv_timer_create(PollStartup, 50, nullptr);
        startup = std::move(pending);
    } catch (...) {
        // Startup remains usable when offline or a worker cannot be started.
    }
}
void Close() {
    CancelStartupCheck();
    if (!active) return;
    auto* state = active;
    active = nullptr;
    lv_obj_delete(state->overlay);
}
void Open(lv_group_t* keyboardGroup, Services services) {
    OpenWindow(keyboardGroup, std::move(services), nullptr);
}
namespace {
void OpenWindow(lv_group_t* keyboardGroup, Services services, const UpdateService::CheckResult* ready) {
    Close();
    auto state = std::make_unique<State>();
    state->services = std::move(services);
    if (!state->services.check) state->services.check = CheckLatest;
    if (!state->services.download) state->services.download = UpdateService::Download;
    if (!state->services.chooseFolder) state->services.chooseFolder = ChooseFolder;
    if (!state->services.openFolder) state->services.openFolder = [](const std::filesystem::path& folder) { return ProjectCreation::OpenFolder(folder); };
    state->group = lv_group_create();
    lv_group_set_wrap(state->group, true);
    for (auto* input = lv_indev_get_next(nullptr); input; input = lv_indev_get_next(input))
        if (lv_indev_get_type(input) == LV_INDEV_TYPE_KEYPAD && (lv_indev_get_group(input) == keyboardGroup || lv_indev_get_display(input) == lv_display_get_default())) {
            state->previousGroups.emplace_back(input, lv_indev_get_group(input));
            lv_indev_set_group(input, state->group);
        }
    auto* window = state.get();
    window->overlay = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(window->overlay);
    lv_obj_set_size(window->overlay, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(window->overlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(window->overlay, LV_OPA_50, 0);
    lv_obj_set_scrollable(window->overlay, false);
    window->root = EditorWindow::Create(window->overlay);
    lv_obj_set_size(window->root, (std::min)(680, lv_display_get_horizontal_resolution(nullptr) - 24), (std::min)(620, lv_display_get_vertical_resolution(nullptr) - 24));
    lv_obj_center(window->root);
    EditorWindow::SetTitle(window->root, "Check for Update");
    EditorWindow::SetCloseHandler(window->root, [] { Close(); });
    auto* content = EditorWindow::Content(window->root);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(content, 18, 0);
    lv_obj_set_style_pad_row(content, 10, 0);
    Text(content, std::string(ProductInfo::Name) + " " + ProductInfo::Version + "\n" + UpdateService::TargetLabel(UpdateService::CurrentTarget()));
    window->status = Text(content, "");
    window->details = Text(content, "");
    window->notes = lv_obj_create(content);
    EditorStyle::Control(window->notes);
    lv_obj_set_size(window->notes, LV_PCT(100), 175);
    lv_obj_set_style_min_height(window->notes, 80, 0);
    lv_obj_set_flex_grow(window->notes, 1);
    lv_obj_set_scroll_dir(window->notes, LV_DIR_VER);
    Text(window->notes, "");
    try { window->directory = DefaultDirectory(); } catch (...) {}
    window->folder = Text(content, "Save to: " + window->directory.u8string());
    lv_obj_set_style_text_color(window->folder, lv_color_hex(EditorStyle::Muted), 0);
    auto* actions = lv_obj_create(content);
    lv_obj_remove_style_all(actions);
    lv_obj_set_size(actions, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(actions, 8, 0);
    lv_obj_set_style_pad_row(actions, 8, 0);
    window->download = Button(window, actions, "Download release", [window] { Download(window); });
    window->retry = Button(window, actions, "Check again", [window] { Check(window); });
    window->choose = Button(window, actions, "Choose folder...", [window] {
        try {
            const auto selected = window->services.chooseFolder(window->directory);
            if (!selected.empty()) {
                window->directory = selected;
                lv_label_set_text(window->folder, ("Save to: " + selected.u8string()).c_str());
            }
        } catch (const std::exception& error) { Status(window, error.what(), true); }
    });
    window->open = Button(window, actions, "Open download folder", [window] {
        try {
            if (!window->services.openFolder(window->saved.parent_path())) Status(window, "Could not open the download folder.", true);
        } catch (const std::exception& error) { Status(window, error.what(), true); }
    });
    window->cancel = Button(window, actions, "Cancel download", [window] {
        if (window->job) {
            window->job->cancel = true;
            Status(window, "Cancelling download...");
            Controls(window);
        }
    });
    Button(window, actions, "Close", [] { Close(); });
    window->buttons.push_back(EditorWindow::CloseButton(window->root));
    window->timer = lv_timer_create(Poll, 50, window);
    lv_obj_add_event_cb(window->overlay, [](lv_event_t* event) {
        auto* window = static_cast<State*>(lv_event_get_user_data(event));
        if (active == window) active = nullptr;
        delete window;
    }, LV_EVENT_DELETE, window);
    active = state.release();
    if (ready) {
        ShowCheckResult(window, *ready);
        Controls(window);
    } else Check(window);
}
}
lv_obj_t* ActiveWindow() { return active ? active->root : nullptr; }
bool HandleKey(int key) {
    if (!active || key != SDLK_ESCAPE) return false;
    Close();
    return true;
}
#else
void Open(lv_group_t*, Services) {}
void CheckOnStartup(lv_group_t*, Services) {}
void CancelStartupCheck() {}
bool StartupCheckPending() { return false; }
void Close() {}
lv_obj_t* ActiveWindow() { return nullptr; }
bool HandleKey(int) { return false; }
#endif
}
