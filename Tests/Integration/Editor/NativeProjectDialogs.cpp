#include "NativeProjectDialogs.h"
#include "NativeProjectDialogTest.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include <Serialization/Protobuf.h>
#include <Serialization/Xml.h>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>

namespace {
namespace Input = EditorInputTest;
namespace Native = NativeFileDialog;
namespace fs = std::filesystem;
json Fixture(const char* text)
{
    return {{"formatVersion", 2}, {"canvas", {{"width", 480}, {"height", 320}}}, {"variables", json::array()},
        {"obj", json::array({{{"oid", 0}, {"par", -1}, {"text", text}, {"base", {{"name", "Readout"}, {"drag", true},
            {"coords", {{"x", 16}, {"y", 24}, {"width", 220}, {"height", 40}}}}}}})}};
}
std::string Read(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary); Input::Require(bool(file), "Native project dialog did not write its selected path");
    return {std::istreambuf_iterator<char>(file), {}};
}
void Write(const fs::path& path, const std::string& bytes)
{
    std::ofstream file(path, std::ios::binary); file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    Input::Require(bool(file), "Cannot create native project-dialog fixture");
}
bool Pattern(const Native::Options& options, const char* pattern)
{
    for (const auto& filter : options.filters)
        if (std::find(filter.patterns.begin(), filter.patterns.end(), pattern) != filter.patterns.end()) return true;
    return false;
}
void SaveOptions(const Native::Options& options)
{
    Input::Require(options.mode == Native::Mode::Save && options.title == "Save project as" && !options.multiple,
        "Save As did not request a single native save dialog");
    Input::Require(options.defaultExtension == "json" && options.initial.extension() == ".json" && !options.initial.filename().empty(),
        "Native Save As lost its JSON extension or suggested filename");
    Input::Require(Pattern(options, "*.json") && !Pattern(options, "*.pb") && !Pattern(options, "*.xml"),
        "Native Save As offered a device format for editor JSON");
}
void OpenOptions(const Native::Options& options)
{
    Input::Require(options.mode == Native::Mode::Open && options.title == "Open project" && !options.multiple,
        "Open did not request a single native project picker");
    Input::Require(Pattern(options, "*.json") && Pattern(options, "*.pb") && Pattern(options, "*.xml"),
        "Native Open omitted a supported project format");
}
void Error(UI& editor, const char* title, const char* reason)
{
    Input::Require(EditorInputTest::WindowFromTitle(title), std::string("Native dialog error was not shown: ") + title);
    Input::Require(Input::FindLabel(lv_layer_top(), reason), "Native dialog error lost the backend diagnostic");
    editor.MenuAction("dismiss");
}
void Edited(UI& editor, int value) { editor.ApplyMetadata({{"accessibility", {{"minimumContrast", value}}}}); }
}

void CheckNativeProjectDialogs(UI& editor, SdlSimulator& simulator)
{
    NativeProjectDialogTest::Picker picker;
    const auto work = fs::absolute(fs::path("native-project-dialog-tests") / ("run-" + std::to_string(SDL_GetTicksNS())));
    fs::create_directories(work);
    editor.ApplyDocument(Fixture(u8"Saved café 模型"));
    const auto expected = editor.ProjectDocument();
    const auto saved = work / fs::u8path(u8"édition 模型.json");
    std::cout << "Native projects: Save As options, UTF-8 paths, cancellation and direct Save" << std::endl;
    picker.Select(saved); editor.MenuAction("save-as"); picker.Check(); SaveOptions(picker.calls.back());
    Input::Require(json::parse(Read(saved)) == expected && !editor.Dirty(), "Native Save As did not save the complete project cleanly");
    Input::Require(!editor.RecentProjects().empty() && fs::u8path(editor.RecentProjects().front()) == saved,
        "Native Save As did not remember the selected Unicode path");
    const auto originalBytes = Read(saved); const auto originalRecent = editor.RecentProjects();
    picker.Cancel(); editor.MenuAction("save-as"); picker.Check();
    Input::Require(editor.ProjectDocument() == expected && !editor.Dirty() && Read(saved) == originalBytes && editor.RecentProjects() == originalRecent,
        "Cancelling native Save As changed the document, selected path or existing file");
    const auto calls = picker.calls.size(); Edited(editor, 6); const auto changed = editor.ProjectDocument();
    editor.MenuAction("save");
    Input::Require(picker.calls.size() == calls && !editor.Dirty() && json::parse(Read(saved)) == changed,
        "Save reopened the picker or failed to update the known JSON path");

    std::cout << "Native projects: JSON, Protobuf and XML Open plus safe JSON save defaults" << std::endl;
    const auto binaryPath = work / fs::u8path(u8"русский 模型.PB");
    const auto binary = Serialization::Protobuf::Encode(Serialization::EntityKind::Project, "project", expected);
    Write(binaryPath, {reinterpret_cast<const char*>(binary.data()), binary.size()});
    std::vector<fs::path> inputs{saved, binaryPath};
#if LVSERIAL_USE_XML
    const auto xmlPath = work / fs::u8path(u8"العربية 模型.XML");
    Write(xmlPath, Serialization::Xml::Encode(Serialization::EntityKind::Project, "project", expected)); inputs.push_back(xmlPath);
#endif
    // JSON was updated by direct Save; keep the common fixture identical for all formats.
    Write(saved, expected.dump(2));
    for (const auto& path : inputs) {
        editor.ApplyDocument(Fixture("Temporary screen"));
        picker.Select(path); editor.MenuAction("open"); picker.Check(); OpenOptions(picker.calls.back());
        Input::Require(editor.ProjectDocument() == expected && !editor.Dirty() && !editor.CanUndo(),
            "Native Open lost project data or retained the previous project history: " + path.u8string());
        const auto source = Read(path); const auto count = picker.calls.size();
        picker.Cancel(); editor.MenuAction("save-as"); picker.Check(); SaveOptions(picker.calls.back());
        Input::Require(picker.calls.size() == count + 1 && picker.calls.back().initial == fs::path(path).replace_extension(".json"),
            "Save As did not derive a JSON filename beside the opened project");
        if (path.extension() != ".json") {
            picker.Cancel(); editor.MenuAction("save"); picker.Check(); SaveOptions(picker.calls.back());
            Input::Require(Read(path) == source, "Save overwrote a Protobuf/XML source with editor JSON");
        }
    }

    std::cout << "Native projects: picker errors, invalid files, overwrite and selected filename preservation" << std::endl;
    const auto beforeFailure = editor.ProjectDocument(); const auto beforeRecent = editor.RecentProjects();
    picker.Cancel(); editor.MenuAction("open"); picker.Check();
    Input::Require(editor.ProjectDocument() == beforeFailure && !editor.Dirty() && editor.RecentProjects() == beforeRecent,
        "Cancelling native Open changed the active project");
    picker.Fail("Test picker failed"); editor.MenuAction("open"); picker.Check(); Error(editor, "Open project failed", "Test picker failed");
    picker.Select(fs::path{}); editor.MenuAction("open"); picker.Check(); Error(editor, "Open project failed", "No project file was selected.");
    picker.Fail("No desktop picker", Native::Status::Unavailable); editor.MenuAction("save-as"); picker.Check(); Error(editor, "Save project failed", "No desktop picker");
    Input::Require(editor.ProjectDocument() == beforeFailure && !editor.Dirty(), "A picker error mutated the active project");
    const auto invalid = work / "invalid.json"; Write(invalid, "{invalid-json");
    picker.Select(invalid); editor.MenuAction("open"); picker.Check();
    Input::Require(Input::WindowFromTitle("Open project failed") && editor.ProjectDocument() == beforeFailure && !editor.Dirty(),
        "An invalid selected project replaced the current document"); editor.MenuAction("dismiss");
    const auto noDirectory = work / "missing-directory" / "cannot-save.json";
    picker.Select(noDirectory); editor.MenuAction("save-as"); picker.Check();
    Input::Require(Input::WindowFromTitle("Save project failed") && !fs::exists(noDirectory) && editor.ProjectDocument() == beforeFailure,
        "A failed write corrupted the project or accepted the selected path"); editor.MenuAction("dismiss");
    const auto exactPath = work / fs::u8path(u8"user selected 文本.custom"); Write(exactPath, "Existing file sentinel");
    picker.Cancel(); editor.MenuAction("save-as"); picker.Check(); Input::Require(Read(exactPath) == "Existing file sentinel", "Cancelled overwrite changed the existing file");
    picker.Select(exactPath); editor.MenuAction("save-as"); picker.Check();
    Input::Require(json::parse(Read(exactPath)) == beforeFailure && !fs::exists(fs::path(exactPath).concat(".json")),
        "Save As changed the final native-selected filename or failed to replace an existing file");
    for (const auto& entry : fs::directory_iterator(work))
        Input::Require(entry.path().filename().u8string().find(".uicreator-tmp-") == std::string::npos, "Project saving left a temporary output behind");

    std::cout << "Native projects: unsaved prompts and save/cancel continuation" << std::endl;
    // Establish a regular editor JSON path before enabling the unsaved-work guard.
    picker.Select(saved); editor.MenuAction("open"); picker.Check();
    editor.EnableSessionPersistence(work / "session"); Edited(editor, 7);
    const auto unsaved = editor.ProjectDocument(); const auto priorCalls = picker.calls.size();
    editor.MenuAction("new");
    Input::Require(Input::WindowFromTitle("Save your changes?") && picker.calls.size() == priorCalls, "Unsaved work did not prompt before native navigation");
    editor.MenuAction("cancel-file"); Input::Require(editor.ProjectDocument() == unsaved && editor.Dirty(), "Cancelling the unsaved prompt lost changes");
    editor.MenuAction("new"); editor.MenuAction("save-pending");
    Input::Require(picker.calls.size() == priorCalls && editor.ProjectDocument().at("obj").empty() && !editor.Dirty() && json::parse(Read(saved)) == unsaved,
        "Save changes did not save the known JSON path before continuing");
    editor.ApplyDocument(Fixture("Untitled unsaved")); const auto untitled = editor.ProjectDocument();
    editor.MenuAction("new"); picker.Cancel(); editor.MenuAction("save-pending"); picker.Check();
    Input::Require(editor.ProjectDocument() == untitled && editor.Dirty(), "Cancelling native Save As continued the destructive action");
    const auto manual = work / fs::u8path(u8"manual 保存.json");
    picker.Select(manual); editor.MenuAction("save-as"); picker.Check();
    Input::Require(editor.ProjectDocument() == untitled && !editor.Dirty() && json::parse(Read(manual)) == untitled,
        "A later manual Save As resumed a cancelled destructive action");
    editor.MenuAction("new"); editor.ApplyDocument(Fixture("Save before Open")); const auto pending = editor.ProjectDocument();
    const auto pendingPath = work / fs::u8path(u8"pending 保存.json");
    editor.MenuAction("open"); Input::Require(Input::WindowFromTitle("Save your changes?"), "Dirty Open did not protect the current screen");
    picker.Select(pendingPath); picker.Select(saved); editor.MenuAction("save-pending"); picker.Check();
    Input::Require(json::parse(Read(pendingPath)) == pending && editor.ProjectDocument() == unsaved && !editor.Dirty(),
        "Native Save As did not complete before the deferred Open action");
    const auto size = picker.calls.size();
    Input::Require(size >= 2 && picker.calls[size - 2].mode == Native::Mode::Save && picker.calls.back().mode == Native::Mode::Open,
        "Deferred navigation invoked native dialogs in the wrong order");
    Input::Drain(simulator);
    std::cout << "Native projects: captured native options, UTF-8 JSON/PB/XML, cancellation/errors, direct save, overwrite and unsaved continuation passed\n";
}
