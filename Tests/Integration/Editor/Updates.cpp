#include "Updates.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Updates/UpdateWindow.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include "../../../UICreator/Windows/UI.h"
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
namespace Input = EditorInputTest;
namespace fs = std::filesystem;
using Progress = std::function<void(uint64_t, uint64_t)>;
using Clock = std::chrono::steady_clock;

bool Hidden(lv_obj_t* object)
{
    if (!object) return true;
    for (auto* parent = object; parent; parent = lv_obj_get_parent(parent))
        if (lv_obj_is_hidden(parent)) return true;
    return false;
}
lv_obj_t* TextContaining(lv_obj_t* root, const std::string& text)
{
    if (!root) return nullptr;
    if (lv_obj_has_class(root, &lv_label_class) && std::string(lv_label_get_text(root)).find(text) != std::string::npos)
        return root;
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i)
        if (auto* found = TextContaining(lv_obj_get_child(root, i), text)) return found;
    return nullptr;
}
lv_obj_t* Action(const char* label)
{
    auto* window = AppUpdateWindow::ActiveWindow();
    return window ? Input::ParentButton(Input::FindLabel(window, label)) : nullptr;
}
bool Enabled(const char* label)
{
    auto* button = Action(label);
    return button && !Hidden(button) && !lv_obj_is_disabled(button);
}
void Wait(SdlSimulator& simulator, const std::function<bool()>& ready, const char* message)
{
    const auto deadline = Clock::now() + std::chrono::seconds(8);
    while (!ready() && Clock::now() < deadline) {
        SDL_Delay(5);
        simulator.ProcessEvents();
    }
    Input::Require(ready(), message);
    lv_obj_update_layout(lv_layer_top());
}
void Click(const char* label, SdlSimulator& simulator)
{
    Input::Require(Enabled(label), std::string("Update action is missing or disabled: ") + label);
    Input::Click(Action(label), simulator);
}
void ActionBounds(const char* label)
{
    auto* button = Action(label);
    auto* content = EditorWindow::Content(AppUpdateWindow::ActiveWindow());
    Input::Require(button && !Hidden(button), std::string("Update action is not visible: ") + label);
    lv_obj_update_layout(lv_layer_top());
    lv_area_t bounds{}, container{};
    lv_obj_get_coords(button, &bounds);
    lv_obj_get_coords(content, &container);
    Input::Require(bounds.x1 >= container.x1 && bounds.x2 <= container.x2 &&
        bounds.y1 >= container.y1 && bounds.y2 <= container.y2,
        std::string("Update action is clipped by the dialog content: ") + label);
}
void Capture(SdlSimulator& simulator, const fs::path& path)
{
    Input::Drain(simulator);
    auto* renderer = static_cast<SDL_Renderer*>(lv_sdl_window_get_renderer(lv_display_get_default()));
    auto* bitmap = SDL_RenderReadPixels(renderer, nullptr);
    Input::Require(bitmap, "Cannot capture the update dialog");
    const bool saved = SDL_SaveBMP(bitmap, path.u8string().c_str());
    SDL_DestroySurface(bitmap);
    Input::Require(saved, "Cannot save the update dialog capture");
}
UpdateService::CheckResult Available()
{
    UpdateService::CheckResult result;
    result.status = UpdateService::CheckStatus::Available;
    result.message = "A newer release is available.";
    result.release.tag = "1.0.1";
    result.release.version = "1.0.1";
    result.release.name = "PanelForge Studio 1.0.1";
    result.release.url = "https://github.com/rohmer/PanelForge-Studio/releases/tag/1.0.1";
    result.release.notes = "Update test release notes: advanced widgets and fixes.";
    result.release.target = UpdateService::CurrentTarget();
    result.release.hasAsset = true;
    result.release.asset = {"PanelForge-Studio-1.0.1-update-test.zip",
        "https://github.com/rohmer/PanelForge-Studio/releases/download/1.0.1/PanelForge-Studio-1.0.1-update-test.zip",
        std::string(64, 'a'), 1000};
    return result;
}
AppUpdateWindow::Services ReadyServices()
{
    AppUpdateWindow::Services services;
    services.check = [](const std::atomic<bool>*) { return Available(); };
    return services;
}
struct CloseWindow { ~CloseWindow() { AppUpdateWindow::Close(); } };
struct CheckGate {
    std::atomic<bool> started{false}, release{false}, cancelled{false};
};
void MenuPlacement(UI& editor)
{
    editor.MenuAction("menu:Help");
    auto* shortcuts = Input::ParentButton(Input::FindLabel(lv_layer_top(), "Keyboard shortcuts"));
    auto* update = Input::ParentButton(Input::FindLabel(lv_layer_top(), "Check for Update"));
    Input::Require(shortcuts && update && lv_obj_get_parent(shortcuts) == lv_obj_get_parent(update),
        "Help menu is missing Check for Update beside Keyboard shortcuts");
    Input::Require(lv_obj_get_index(update) == lv_obj_get_index(shortcuts) + 1,
        "Check for Update is not immediately after Keyboard shortcuts");
    editor.MenuAction("dismiss");
}
void CheckingAndCurrent(lv_group_t* group, SdlSimulator& simulator)
{
    auto gate = std::make_shared<CheckGate>();
    auto services = ReadyServices();
    services.check = [gate](const std::atomic<bool>* cancel) {
        gate->started = true;
        while (!gate->release && !cancel->load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        gate->cancelled = cancel->load();
        auto result = Available();
        result.status = UpdateService::CheckStatus::UpToDate;
        result.message = "You are up to date.";
        return result;
    };
    AppUpdateWindow::Open(group, std::move(services));
    CloseWindow close;
    Wait(simulator, [gate] { return gate->started.load(); }, "Update check did not start in a worker");
    Input::Require(AppUpdateWindow::ActiveWindow() && !Enabled("Download release"),
        "Download is available before the release check finishes");
    Input::Require(lv_indev_get_group(simulator.GetKeyboard()) != group,
        "Update window did not isolate physical keyboard focus from the editor");
    gate->release = true;
    Wait(simulator, [] { return TextContaining(AppUpdateWindow::ActiveWindow(), "up to date") != nullptr; },
        "Current-release check did not show the up-to-date result");
    Input::Require(!Enabled("Download release"), "Current release unexpectedly offers an update download");
    Input::Click(EditorWindow::CloseButton(AppUpdateWindow::ActiveWindow()), simulator);
    Input::Require(!AppUpdateWindow::ActiveWindow(), "Update window close button failed");
    Input::Require(lv_indev_get_group(simulator.GetKeyboard()) == group,
        "Closing the update window did not restore the editor's keyboard group");
}
void ErrorsAndRetry(lv_group_t* group, SdlSimulator& simulator)
{
    auto attempts = std::make_shared<std::atomic<unsigned>>(0);
    auto services = ReadyServices();
    services.check = [attempts](const std::atomic<bool>*) {
        if (attempts->fetch_add(1) == 0) throw std::runtime_error("Fixture network unavailable; try again.");
        return Available();
    };
    AppUpdateWindow::Open(group, std::move(services));
    CloseWindow close;
    Wait(simulator, [] { return TextContaining(AppUpdateWindow::ActiveWindow(), "Fixture network unavailable") != nullptr; },
        "Update request failure was not shown");
    Input::Require(!Enabled("Download release"), "Failed update check left Download release enabled");
    Click("Check again", simulator);
    Wait(simulator, [] { return Enabled("Download release"); }, "Retry did not recover the update dialog");
    Input::Require(attempts->load() == 2 && TextContaining(AppUpdateWindow::ActiveWindow(), "1.0.1"),
        "Retry failed to replace the failed check with the newer version");
    Input::Require(AppUpdateWindow::HandleKey(SDLK_ESCAPE) && !AppUpdateWindow::ActiveWindow(),
        "Escape did not close the update dialog");
}
void MissingAsset(lv_group_t* group, SdlSimulator& simulator)
{
    auto services = ReadyServices();
    services.check = [](const std::atomic<bool>*) {
        auto result = Available();
        result.release.hasAsset = false;
        result.release.asset = {};
        result.message = "A newer release exists, but no package matches this architecture.";
        return result;
    };
    AppUpdateWindow::Open(group, std::move(services));
    CloseWindow close;
    Wait(simulator, [] { return TextContaining(AppUpdateWindow::ActiveWindow(), "no package") != nullptr; },
        "Missing matching package was not explained");
    Input::Require(!Enabled("Download release"), "Missing package still permits downloading the wrong architecture");
}
struct DownloadGate {
    std::atomic<bool> started{false}, release{false}, cancelled{false};
    std::atomic<unsigned> chooseCalls{0}, openCalls{0};
    fs::path destination, opened;
    std::string asset;
};
void SuccessfulDownload(lv_group_t* group, SdlSimulator& simulator, const fs::path& output)
{
    auto gate = std::make_shared<DownloadGate>();
    const auto selected = output / "chosen download folder";
    auto services = ReadyServices();
    services.chooseFolder = [gate, selected](const fs::path& initial) {
        Input::Require(!initial.empty(), "Download folder chooser did not receive a default destination");
        ++gate->chooseCalls;
        return selected;
    };
    services.download = [gate](const UpdateService::Release& release, const fs::path& directory,
        const std::atomic<bool>* cancel, Progress progress) {
        gate->destination = directory;
        gate->asset = release.asset.name;
        progress(500, 1000);
        gate->started = true;
        while (!gate->release && !cancel->load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (cancel->load()) throw std::runtime_error("Fixture download cancelled.");
        fs::create_directories(directory);
        const auto path = directory / fs::u8path(release.asset.name);
        std::ofstream(path, std::ios::binary) << "update";
        progress(1000, 1000);
        return path;
    };
    services.openFolder = [gate](const fs::path& directory) {
        gate->opened = directory;
        ++gate->openCalls;
        return true;
    };
    AppUpdateWindow::Open(group, std::move(services));
    CloseWindow close;
    Wait(simulator, [] { return Enabled("Download release"); }, "Newer release did not enable Download release");
    Input::Require(TextContaining(AppUpdateWindow::ActiveWindow(), Available().release.asset.name),
        "Update dialog does not identify the selected release package");
    for (const auto* label : {"Download release", "Choose folder...", "Close"}) ActionBounds(label);
    Capture(simulator, output / "update-available.bmp");
    Click("Choose folder...", simulator);
    Input::Require(gate->chooseCalls.load() == 1 && TextContaining(AppUpdateWindow::ActiveWindow(), selected.u8string()),
        "Chosen download directory was not displayed");
    Click("Download release", simulator);
    Wait(simulator, [gate] { return gate->started.load(); }, "Download did not start in a worker");
    Input::Require(gate->destination == selected && gate->asset == Available().release.asset.name,
        "Download callback did not receive the selected release package and directory");
    Input::Require(!Enabled("Download release") && !Enabled("Choose folder...") && Enabled("Cancel download"),
        "Download controls allow conflicting operations while the transfer is active");
    Wait(simulator, [] { return TextContaining(AppUpdateWindow::ActiveWindow(), "50%") != nullptr; },
        "Background download progress was not shown");
    gate->release = true;
    Wait(simulator, [] { return Enabled("Open download folder"); }, "Successful download did not offer its destination folder");
    const auto path = selected / fs::u8path(Available().release.asset.name);
    Input::Require(fs::is_regular_file(path) && TextContaining(AppUpdateWindow::ActiveWindow(), path.u8string()),
        "Completed update does not show the saved package path");
    for (const auto* label : {"Open download folder", "Choose folder...", "Close"}) ActionBounds(label);
    Capture(simulator, output / "update-complete.bmp");
    Click("Open download folder", simulator);
    Input::Require(gate->openCalls.load() == 1 && gate->opened == selected,
        "Open download folder opened a different destination");
    std::ifstream input(path, std::ios::binary);
    Input::Require(std::string(std::istreambuf_iterator<char>(input), {}) == "update",
        "The completed package was changed by the dialog");
}
void CancellationAndStaleCompletion(lv_group_t* group, SdlSimulator& simulator)
{
    auto gate = std::make_shared<DownloadGate>();
    auto services = ReadyServices();
    services.download = [gate](const UpdateService::Release&, const fs::path&, const std::atomic<bool>* cancel, Progress progress) -> fs::path {
        progress(250, 1000);
        gate->started = true;
        while (!cancel->load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        gate->cancelled = true;
        throw std::runtime_error("Fixture download cancelled.");
    };
    AppUpdateWindow::Open(group, std::move(services));
    CloseWindow close;
    Wait(simulator, [] { return Enabled("Download release"); }, "Cancel fixture did not finish checking");
    Click("Download release", simulator);
    Wait(simulator, [gate] { return gate->started.load(); }, "Cancel fixture download did not start");
    Click("Cancel download", simulator);
    Wait(simulator, [gate] { return gate->cancelled.load() && Enabled("Download release"); },
        "Cancellation did not stop the worker and restore download controls");
    Input::Require(!Enabled("Open download folder"), "Cancelled download was offered as a completed package");
    AppUpdateWindow::Close();

    auto check = std::make_shared<CheckGate>();
    auto pending = ReadyServices();
    pending.check = [check](const std::atomic<bool>* cancel) -> UpdateService::CheckResult {
        check->started = true;
        while (!cancel->load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        check->cancelled = true;
        throw std::runtime_error("Stale check must not replace a reopened dialog.");
    };
    AppUpdateWindow::Open(group, std::move(pending));
    Wait(simulator, [check] { return check->started.load(); }, "Pending-close fixture did not start");
    const auto before = Clock::now();
    AppUpdateWindow::Close();
    Input::Require(Clock::now() - before < std::chrono::milliseconds(500),
        "Closing an active update check blocks the UI thread");
    AppUpdateWindow::Open(group, ReadyServices());
    Wait(simulator, [check] { return check->cancelled.load() && Enabled("Download release"); },
        "Closing a check failed to cancel its worker or reopen cleanly");
    Input::Drain(simulator);
    Input::Require(!TextContaining(AppUpdateWindow::ActiveWindow(), "Stale check must not replace"),
        "A closed window's asynchronous completion updated the new dialog");
}
void QuietStartupChecks(lv_group_t* group, SdlSimulator& simulator)
{
    for (int scenario = 0; scenario < 3; ++scenario) {
        auto gate = std::make_shared<CheckGate>();
        auto services = ReadyServices();
        services.check = [gate, scenario](const std::atomic<bool>* cancel) {
            gate->started = true;
            while (!gate->release && !cancel->load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (scenario == 2) throw std::runtime_error("Silent startup network failure fixture.");
            auto result = Available();
            result.status = scenario == 0 ? UpdateService::CheckStatus::UpToDate : UpdateService::CheckStatus::NoReleases;
            result.message = scenario == 0 ? "Silent startup up-to-date fixture." : "Silent startup no-releases fixture.";
            return result;
        };
        auto* focused = lv_group_get_focused(group);
        AppUpdateWindow::CheckOnStartup(group, std::move(services));
        CloseWindow close;
        Wait(simulator, [gate] { return gate->started.load(); }, "Automatic startup check did not start in a worker");
        Input::Require(AppUpdateWindow::StartupCheckPending() && !AppUpdateWindow::ActiveWindow(),
            "Automatic startup check showed a dialog before finding a newer release");
        Input::Require(lv_indev_get_group(simulator.GetKeyboard()) == group && lv_group_get_focused(group) == focused,
            "Pending startup check changed the editor's keyboard focus");
        gate->release = true;
        Wait(simulator, [] { return !AppUpdateWindow::StartupCheckPending(); }, "Silent startup check did not finish");
        Input::Drain(simulator);
        Input::Require(!AppUpdateWindow::ActiveWindow(), "A current release, missing release or startup failure opened a dialog");
        Input::Require(lv_indev_get_group(simulator.GetKeyboard()) == group && lv_group_get_focused(group) == focused,
            "Silent startup completion changed the editor's keyboard focus");
    }
}
void AvailableStartupChecks(lv_group_t* group, SdlSimulator& simulator)
{
    auto attempts = std::make_shared<std::atomic<unsigned>>(0);
    auto services = ReadyServices();
    services.check = [attempts](const std::atomic<bool>*) {
        auto result = Available();
        if (attempts->fetch_add(1) != 0) {
            result.status = UpdateService::CheckStatus::UpToDate;
            result.message = "Startup retry is up to date.";
        }
        return result;
    };
    AppUpdateWindow::CheckOnStartup(group, std::move(services));
    CloseWindow close;
    Wait(simulator, [] { return AppUpdateWindow::ActiveWindow() && Enabled("Download release"); },
        "A newer release found on startup did not open the update dialog");
    Input::Require(attempts->load() == 1 && !AppUpdateWindow::StartupCheckPending(),
        "The startup result was fetched again instead of reused by the dialog");
    Click("Check again", simulator);
    Wait(simulator, [] { return TextContaining(AppUpdateWindow::ActiveWindow(), "Startup retry is up to date") != nullptr; },
        "Check again on the startup dialog did not perform a fresh release check");
    Input::Require(attempts->load() == 2 && !Enabled("Download release"),
        "Startup dialog retry did not replace the original release result");
    AppUpdateWindow::Close();

    auto missingAttempts = std::make_shared<std::atomic<unsigned>>(0);
    auto missing = ReadyServices();
    missing.check = [missingAttempts](const std::atomic<bool>*) {
        ++*missingAttempts;
        auto result = Available();
        result.release.hasAsset = false;
        result.release.asset = {};
        result.message = "New startup release has no package for this architecture.";
        return result;
    };
    AppUpdateWindow::CheckOnStartup(group, std::move(missing));
    Wait(simulator, [] { return AppUpdateWindow::ActiveWindow() && TextContaining(AppUpdateWindow::ActiveWindow(), "no package"); },
        "Startup did not report a newer release lacking a matching architecture");
    Input::Require(missingAttempts->load() == 1 && !Enabled("Download release"),
        "Startup rechecked the missing package or offered a different architecture");
}
void StartupCancellation(lv_group_t* group, SdlSimulator& simulator)
{
    auto gate = std::make_shared<CheckGate>();
    auto pending = ReadyServices();
    pending.check = [gate](const std::atomic<bool>* cancel) {
        gate->started = true;
        while (!cancel->load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        gate->cancelled = true;
        auto stale = Available();
        stale.release.version = "9.9.9 stale startup result";
        return stale;
    };
    AppUpdateWindow::CheckOnStartup(group, std::move(pending));
    CloseWindow close;
    Wait(simulator, [gate] { return gate->started.load(); }, "Pending startup cancellation fixture did not start");
    AppUpdateWindow::Open(group, ReadyServices());
    Wait(simulator, [gate] { return gate->cancelled.load() && Enabled("Download release"); },
        "Opening Check for Update manually did not cancel the pending startup check");
    Input::Drain(simulator);
    Input::Require(!AppUpdateWindow::StartupCheckPending() &&
        !TextContaining(AppUpdateWindow::ActiveWindow(), "9.9.9 stale startup result"),
        "A cancelled startup completion replaced the manual update dialog");
    AppUpdateWindow::Close();

    auto shutdown = std::make_shared<CheckGate>();
    auto closing = ReadyServices();
    closing.check = [shutdown](const std::atomic<bool>* cancel) -> UpdateService::CheckResult {
        shutdown->started = true;
        while (!cancel->load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        shutdown->cancelled = true;
        throw std::runtime_error("Cancelled startup shutdown fixture.");
    };
    AppUpdateWindow::CheckOnStartup(group, std::move(closing));
    Wait(simulator, [shutdown] { return shutdown->started.load(); }, "Startup shutdown fixture did not start");
    const auto before = Clock::now();
    AppUpdateWindow::Close();
    Input::Require(Clock::now() - before < std::chrono::milliseconds(500),
        "Closing a pending startup check blocked the UI thread");
    Wait(simulator, [shutdown] { return shutdown->cancelled.load(); }, "Shutdown did not cancel the startup worker");
    Input::Require(!AppUpdateWindow::StartupCheckPending() && !AppUpdateWindow::ActiveWindow() &&
        lv_indev_get_group(simulator.GetKeyboard()) == group,
        "Shutdown left a pending startup timer, dialog or changed keyboard group");
}
}

void CheckUpdatesEditor(UI& editor, SdlSimulator& simulator, const fs::path& output)
{
    const auto original = editor.ProjectDocument();
    const bool wasDirty = editor.Dirty();
    const auto directory = fs::absolute(output);
    fs::create_directories(directory);
    MenuPlacement(editor);
    auto* group = lv_indev_get_group(simulator.GetKeyboard());
    CheckingAndCurrent(group, simulator);
    ErrorsAndRetry(group, simulator);
    MissingAsset(group, simulator);
    SuccessfulDownload(group, simulator, directory);
    CancellationAndStaleCompletion(group, simulator);
    QuietStartupChecks(group, simulator);
    AvailableStartupChecks(group, simulator);
    StartupCancellation(group, simulator);
    AppUpdateWindow::Close();
    Input::Require(lv_indev_get_group(simulator.GetKeyboard()) == group,
        "Update dialog lifetimes changed the editor's keyboard group");
    Input::Require(editor.ProjectDocument() == original && editor.Dirty() == wasDirty,
        "Checking or downloading an application update changed the authored project");
    std::cout << "Update dialog: Help placement, background checks, current/new releases, retry, missing architecture, "
        "folder selection, progress, completion, cancel, close/reopen and silent startup lifetimes passed\n";
}
