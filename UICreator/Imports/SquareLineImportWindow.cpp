#include "SquareLineImportWindow.h"
#include "../Windows/UI.h"
#include "../Utils/EditorWindow.h"
#include "../Utils/EditorControls.h"
#include "../Utils/NativeFileDialogUI.h"
#include <SquareLineImporter.h>
#include <Serialization/ProjectScreens.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#include <shobjidl.h>
#endif

namespace SquareLineImportWindow {
#if LVGL_VERSION_MAJOR >= 9
namespace {
struct Job {
    std::atomic<bool> done{false}, cancel{false};
    std::string path, error;
    uint64_t revision = 0;
    uint32_t destination = 0;
    size_t screens = 0, objects = 0, images = 0, fonts = 0;
    SquareLineImport::Result result;
};
struct Window {
    UI* editor = nullptr;
    lv_group_t* group = nullptr;
    lv_obj_t *root = nullptr, *file = nullptr, *destination = nullptr;
    lv_obj_t *browseFile = nullptr, *browseFolder = nullptr, *review = nullptr;
    lv_obj_t *apply = nullptr, *cancel = nullptr, *status = nullptr;
    lv_timer_t* timer = nullptr;
    std::shared_ptr<Job> job, prepared;
    ~Window() {
        if(job) job->cancel = true;
        if(timer) lv_timer_delete(timer);
    }
};
lv_obj_t* active = nullptr;

lv_obj_t* Caption(lv_obj_t* parent, const std::string& text, int width = LV_PCT(100)) {
    auto* label = lv_label_create(parent);
    lv_obj_set_width(label, width);
    lv_label_set_text(label, text.c_str());
    return label;
}
lv_obj_t* Row(lv_obj_t* parent) {
    auto* row = lv_obj_create(parent);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_column(row, 10, 0);
    lv_obj_set_style_pad_row(row, 8, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row, false);
    return row;
}
lv_obj_t* Button(lv_obj_t* parent, const char* text, std::function<void()> action, int width) {
    auto* button = lv_button_create(parent);
    lv_obj_set_size(button, width, 38);
    auto* label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    lv_obj_add_event_cb(button, [](lv_event_t* event) {
        auto* callback = static_cast<std::function<void()>*>(lv_event_get_user_data(event));
        if(lv_event_get_code(event) == LV_EVENT_DELETE) delete callback;
        else if(lv_event_get_code(event) == LV_EVENT_CLICKED) { auto invoke = *callback; invoke(); }
    }, LV_EVENT_ALL, new std::function<void()>(std::move(action)));
    return button;
}
void Status(Window* window, const std::string& text) { lv_label_set_text(window->status, text.c_str()); }
void Controls(Window* window) {
    const bool busy = bool(window->job);
    for(auto* control : {window->file, window->destination, window->browseFile, window->browseFolder, window->review})
        lv_obj_set_disabled(control, busy);
    lv_obj_set_disabled(window->apply, busy || !window->prepared);
    lv_obj_set_disabled(window->cancel, !busy || window->job->cancel.load());
}
void Invalidate(Window* window, const char* message) {
    window->prepared.reset();
    if(window->job) window->job->cancel = true;
    Controls(window);
    Status(window, message);
}
bool Matches(Window* window, const Job& job) {
    return window->editor->DocumentRevision() == job.revision &&
        lv_dropdown_get_selected(window->destination) == job.destination &&
        job.path == lv_textarea_get_text(window->file);
}
void Review(Window* window) {
    if(window->job) return;
    window->prepared.reset();
    try {
        auto job = std::make_shared<Job>();
        job->path = lv_textarea_get_text(window->file);
        if(job->path.empty()) throw std::invalid_argument("Choose a SquareLine project file or its project folder.");
        const auto path = std::filesystem::u8path(job->path);
        job->destination = lv_dropdown_get_selected(window->destination);
        auto current = job->destination == 0 ? window->editor->ProjectDocument() : nlohmann::json{};
        job->revision = window->editor->DocumentRevision();
        window->job = job;
        Controls(window);
        Status(window, "Reading the SquareLine project and converting screens, assets and events for review...");
        // A worker owns data only. Closing the dialog cancels/discards its result;
        // it never accesses LVGL objects or the editor after this point.
        std::thread([job, path, current = std::move(current)] {
            try {
                auto imported = SquareLineImport::Load(path, {}, &job->cancel);
                if(!job->cancel) {
                    job->screens = Serialization::ProjectScreens::Count(imported.project);
                    job->objects = imported.objects;
                    job->images = imported.project.value("images", nlohmann::json::array()).size();
                    job->fonts = imported.project.value("fonts", nlohmann::json::array()).size();
                    job->result = job->destination == 0 ? SquareLineImport::Append(current, imported) : std::move(imported);
                }
            } catch(const std::exception& error) { job->error = error.what(); }
            catch(...) { job->error = "The SquareLine project could not be converted."; }
            job->done = true;
        }).detach();
    } catch(const std::exception& error) {
        window->job.reset();
        Controls(window);
        Status(window, std::string("Cannot review: ") + error.what() + " Your project has not changed.");
    }
}
void Apply(Window* window) {
    if(window->job || !window->prepared) return;
    if(!Matches(window, *window->prepared)) {
        Invalidate(window, "The source or destination project changed. Load and review again before importing.");
        return;
    }
    try {
        const auto review = window->prepared;
        // ApplyDocument constructs/validates the imported document first and
        // records its installation as one editor history transaction.
        window->editor->ApplyDocument(review->result.project);
        window->prepared.reset();
        Controls(window);
        Status(window, "Imported " + std::to_string(review->screens) + " screen(s) and " +
            std::to_string(review->objects) + " editable object(s). Use Undo to restore the previous project.");
    } catch(const std::exception& error) {
        window->prepared.reset();
        Controls(window);
        Status(window, std::string("Import failed: ") + error.what() + " Your project has not changed.");
    }
}
void Poll(lv_timer_t* timer) {
    auto* window = static_cast<Window*>(lv_timer_get_user_data(timer));
    if(window->prepared && !Matches(window, *window->prepared))
        Invalidate(window, "The destination project changed. Load and review again before importing.");
    if(!window->job) return;
    if(!Matches(window, *window->job) && !window->job->cancel)
        Invalidate(window, "The source or destination project changed. Cancelling this conversion...");
    if(!window->job->done.load()) return;
    auto job = std::move(window->job);
    if(job->cancel || !Matches(window, *job)) {
        Controls(window);
        Status(window, "Conversion cancelled. Your project has not changed. Load and review to try again.");
        return;
    }
    if(!job->error.empty()) {
        Controls(window);
        Status(window, std::string("Cannot review: ") + job->error + " Your project has not changed.");
        return;
    }
    window->prepared = job;
    Controls(window);
    std::string summary = job->destination == 0 ? "Ready to add " : "Ready to replace the project with ";
    summary += std::to_string(job->screens) + " screen(s), " + std::to_string(job->objects) +
        " editable object(s), " + std::to_string(job->images) + " image(s), " + std::to_string(job->fonts) + " font(s).\n";
    if(job->destination) summary += "Import project will replace all current screens and project settings. Undo restores them.\n";
    if(job->result.warnings.empty()) summary += "No conversion warnings. Choose Import project to apply this review.";
    else {
        summary += "Conversion warnings (" + std::to_string(job->result.warnings.size()) + "):\n";
        for(const auto& warning : job->result.warnings) summary += "- " + warning + "\n";
        summary += "Review these limits before choosing Import project.";
    }
    Status(window, summary);
}
std::filesystem::path ChoosePath(bool folder, const std::filesystem::path& initial) {
#ifdef _WIN32
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    struct Apartment { bool owned; ~Apartment() { if(owned) CoUninitialize(); } } apartment{SUCCEEDED(initialized)};
    if(FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
        throw std::runtime_error("The native file chooser could not start. Enter the project path above.");
    IFileOpenDialog* raw = nullptr;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&raw))))
        throw std::runtime_error("The native file chooser is unavailable. Enter the project path above.");
    const auto release = [](IFileOpenDialog* dialog) { dialog->Release(); };
    std::unique_ptr<IFileOpenDialog, decltype(release)> dialog(raw, release);
    DWORD flags = 0;
    if(FAILED(dialog->GetOptions(&flags)) || FAILED(dialog->SetOptions(flags | FOS_FORCEFILESYSTEM |
        FOS_PATHMUSTEXIST | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST))))
        throw std::runtime_error("The native file chooser could not be configured. Enter the project path above.");
    dialog->SetTitle(folder ? L"Select SquareLine project folder" : L"Import SquareLine project");
    if(!folder) {
        const COMDLG_FILTERSPEC filters[] = {{L"SquareLine project", L"*.spj;*.sll;*.json"}, {L"All files", L"*.*"}};
        dialog->SetFileTypes(2, filters);
    }
    if(!initial.empty()) {
        std::error_code error;
        const auto directory = std::filesystem::is_directory(initial, error) ? initial : initial.parent_path();
        IShellItem* item = nullptr;
        if(!directory.empty() && SUCCEEDED(SHCreateItemFromParsingName(directory.c_str(), nullptr, IID_PPV_ARGS(&item)))) {
            dialog->SetFolder(item);
            item->Release();
        }
    }
    const auto shown = dialog->Show(GetActiveWindow());
    if(shown == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return {};
    if(FAILED(shown)) throw std::runtime_error("The native file chooser failed. Enter the project path above.");
    IShellItem* item = nullptr;
    if(FAILED(dialog->GetResult(&item))) throw std::runtime_error("The native file chooser returned no path.");
    PWSTR path = nullptr;
    const auto displayed = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
    item->Release();
    if(FAILED(displayed)) throw std::runtime_error("The selected item has no local filesystem path.");
    const auto freePath = [](wchar_t* text) { CoTaskMemFree(text); };
    std::unique_ptr<wchar_t, decltype(freePath)> ownedPath(path, freePath);
    return std::filesystem::path(path);
#else
    return NativeFileDialogUI::PickOne(false, folder,
            folder ? L"Select SquareLine project folder" : L"Import SquareLine project",
            folder ? nullptr : L"SquareLine project\0*.spj;*.sll;*.json\0All files\0*.*\0\0",
            initial);
#endif
}
void Browse(Window* window, bool folder) {
    try {
        const auto selected = ChoosePath(folder, std::filesystem::u8path(lv_textarea_get_text(window->file)));
        if(!selected.empty()) {
            lv_textarea_set_text(window->file, selected.u8string().c_str());
            Invalidate(window, "Choose Load and review to inspect the selected SquareLine project.");
        }
    } catch(const std::exception& error) { Status(window, error.what()); }
}
}
void Close() { if(active) lv_obj_delete(active); }
void Open(UI* editor, lv_group_t* keyboardGroup) {
    if(active) { lv_obj_move_to_index(active, -1); return; }
    auto* window = new Window{};
    window->editor = editor;
    window->group = keyboardGroup;
    window->root = EditorWindow::Create(lv_layer_top());
    active = window->root;
    lv_obj_set_size(window->root, (std::max)(280, (std::min)(880, lv_display_get_horizontal_resolution(nullptr) - 40)),
        (std::max)(300, (std::min)(680, lv_display_get_vertical_resolution(nullptr) - 60)));
    lv_obj_center(window->root);
    EditorWindow::SetTitle(window->root, "Import SquareLine project");
    EditorWindow::SetCloseHandler(window->root, [] { Close(); });
    auto* body = EditorWindow::Content(window->root);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(body, 16, 0);
    lv_obj_set_style_pad_row(body, 12, 0);
    Caption(body, "Import a SquareLine Studio .spj, .sll, JSON project or project folder. Keep companion metadata, themes and assets beside the project. Review converted screens and warnings before applying changes.");
    Caption(body, "SquareLine project file or folder");
    window->file = lv_textarea_create(body);
    lv_textarea_set_one_line(window->file, true);
    lv_textarea_set_text(window->file, "");
    lv_textarea_set_placeholder_text(window->file, ".spj, .sll, .json or project folder");
    lv_obj_set_size(window->file, LV_PCT(100), 40);
    auto* browse = Row(body);
    window->browseFile = Button(browse, "Browse file...", [window] { Browse(window, false); }, 140);
    window->browseFolder = Button(browse, "Browse folder...", [window] { Browse(window, true); }, 150);
    auto* destination = Row(body);
    Caption(destination, "Destination", 120);
    window->destination = lv_dropdown_create(destination);
    lv_dropdown_set_options(window->destination, "Add screens to current project\nReplace project");
    lv_obj_set_flex_grow(window->destination, 1);
    auto* actions = Row(body);
    window->review = Button(actions, "Load and review", [window] { Review(window); }, 160);
    window->apply = Button(actions, "Import project", [window] { Apply(window); }, 150);
    window->cancel = Button(actions, "Cancel conversion", [window] {
        if(window->job) Invalidate(window, "Cancelling conversion. Your current project will stay intact.");
    }, 170);
    window->status = Caption(body, "Choose a project, then Load and review. Import project applies the reviewed conversion as one undoable edit.");
    for(auto* field : {window->file, window->destination}) BindEditorControl(keyboardGroup, field);
    for(auto* field : {window->file, window->destination}) lv_obj_add_event_cb(field, [](lv_event_t* event) {
        Invalidate(static_cast<Window*>(lv_event_get_user_data(event)), "The source or destination changed. Choose Load and review before importing.");
    }, LV_EVENT_VALUE_CHANGED, window);
    Controls(window);
    window->timer = lv_timer_create(Poll, 50, window);
    lv_obj_add_event_cb(window->root, [](lv_event_t* event) {
        active = nullptr;
        delete static_cast<Window*>(lv_event_get_user_data(event));
    }, LV_EVENT_DELETE, window);
    FocusEditorControl(keyboardGroup, window->file);
}
#else
void Open(UI*, lv_group_t*) {}
void Close() {}
#endif
}
