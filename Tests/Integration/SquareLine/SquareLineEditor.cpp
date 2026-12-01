#include "SquareLineEditor.h"
#include "../Editor/EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include <SquareLineImporter.h>
#include <Serialization/Base64.h>
#include <Serialization/ImageAsset.h>
#include <Serialization/ProjectScreens.h>
#include <fstream>
#include <functional>
#include <iostream>
#include <set>
#include <string>

namespace {
namespace Input = EditorInputTest;
namespace fs = std::filesystem;
void PumpUntil(SdlSimulator& simulator, const std::function<bool()>& ready, const char* error) {
    const auto deadline = SDL_GetTicks() + 20000;
    while (!ready() && SDL_GetTicks() < deadline) {
        SDL_Delay(10); Input::Require(simulator.ProcessEvents(), "SDL stopped during SquareLine import");
    }
    Input::Require(ready(), error);
}
lv_obj_t* FindSquareLineButton(lv_obj_t* window, const char* caption) {
    auto* text = Input::FindLabel(window, caption);
    Input::Require(text, std::string("SquareLine button is missing: ") + caption);
    auto* button = Input::ParentButton(text);
    Input::Require(button, std::string("SquareLine button has no action: ") + caption);
    return button;
}
const json& Named(const json& objects, const char* name) {
    for (const auto& object : objects) if (object.at("base").value("name", std::string{}) == name) return object;
    throw std::runtime_error(std::string("SquareLine editable object is missing: ") + name);
}
std::string ObjectImageId(const json& object) {
    const auto& asset = object.at("img").at("asset");
    if (object.at("base").contains("imageId")) {
        const auto id = object.at("base").at("imageId").get<std::string>();
        if (asset.contains("projectImage"))
            Input::Require(asset.at("projectImage") == id, "SquareLine image alias differs from its catalog reference");
        return id;
    }
    return asset.at("projectImage").get<std::string>();
}
std::string Bytes(const fs::path& path) {
    std::ifstream file(path, std::ios::binary); Input::Require(bool(file), "Cannot read SquareLine fixture");
    return {std::istreambuf_iterator<char>(file), {}};
}
void Write(const fs::path& path, const std::string& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary); file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    Input::Require(bool(file), "Cannot stage SquareLine fixture");
}
void Pair(const json& document, size_t home) {
    const auto& screens = document.at("screens");
    const auto& button = Named(screens.at(home).at("obj"), "OpenDetails");
    const auto& status = Named(screens.at(home + 1).at("obj"), "Status");
    const auto& actions = button.at("base").at("events");
    Input::Require(actions.size() == 2 && actions[0].at("targetScreen") == home + 1 &&
        actions[0].at("targetOid") == status.at("oid") && actions[1].at("screen") == home + 1,
        "SquareLine append targeted an existing screen instead of the imported screen");
    std::set<std::string> ids;
    for (const auto& screen : screens)
        Input::Require(ids.insert(screen.at("id").get<std::string>()).second, "SquareLine append duplicated a screen ID");
}
}

void CheckSquareLineEditor(UI& editor, SdlSimulator& simulator, const fs::path& source) {
    auto initial = editor.ProjectDocument();
    initial["obj"].push_back({{"oid", 0}, {"par", -1}, {"text", "Keep this label"},
        {"base", {{"name", "Existing label"}, {"coords", {{"x", 8}, {"y", 8}, {"width", 160}, {"height", 30}}}}}});
    Serialization::ProjectScreens::SyncAlias(initial); editor.ApplyDocument(initial);
    const auto baseline = editor.ProjectDocument();
    editor.MenuAction("menu:File");
    Input::Require(Input::FindLabel(lv_layer_top(), "Import SquareLine project..."), "File menu does not offer SquareLine import");
    editor.MenuAction("import-squareline"); Input::Drain(simulator);
    auto* window = Input::WindowFromTitle("Import SquareLine project");
    Input::Require(window, "SquareLine import window did not open");
    auto* file = Input::FindPlaceholder(window, ".spj, .sll, .json or project folder");
    auto* destination = Input::FindField(window, "Destination", &lv_dropdown_class);
    Input::Require(file && destination && lv_dropdown_get_option_count(destination) == 2,
        "SquareLine source and append/replace controls are missing");
    auto* load = FindSquareLineButton(window, "Load and review"); auto* import = FindSquareLineButton(window, "Import project");
    auto* cancel = FindSquareLineButton(window, "Cancel conversion");
    Input::Require(lv_dropdown_get_selected(destination) == 0 && lv_obj_is_disabled(import),
        "SquareLine import did not default to an unapplied append review");
    Input::Replace(file, source.u8string(), simulator); Input::AssertFocused(file, simulator);
    Input::Click(load, simulator);
    PumpUntil(simulator, [&] { return !lv_obj_is_disabled(import); }, "SquareLine review did not finish");
    Input::Require(editor.ProjectDocument() == baseline, "Reviewing SquareLine modified the current project");
    Input::Click(import, simulator); Input::Drain(simulator);
    const auto appended = editor.ProjectDocument();
    Input::Require(Serialization::ProjectScreens::Count(appended) == 3, "SquareLine did not append both imported screens");
    Named(appended.at("screens")[0].at("obj"), "Existing label"); Pair(appended, 1);
    Input::Require(editor.Undo() && editor.ProjectDocument() == baseline, "SquareLine append was not a single undo transaction");
    Input::Require(editor.Redo() && editor.ProjectDocument() == appended, "SquareLine redo lost imported widgets or references");

    // The next review collides with both prior imported screen GUIDs. All
    // navigation and target references must follow their newly added pair.
    Input::Click(load, simulator);
    PumpUntil(simulator, [&] { return !lv_obj_is_disabled(import); }, "Repeated SquareLine review did not finish");
    Input::Click(import, simulator); Input::Drain(simulator);
    const auto repeated = editor.ProjectDocument();
    Input::Require(Serialization::ProjectScreens::Count(repeated) == 5, "Repeated SquareLine import lost screens");
    Pair(repeated, 1); Pair(repeated, 3);
    Input::Require(editor.Undo() && editor.ProjectDocument() == appended, "Repeated SquareLine append was not one undo transaction");

    Input::Click(load, simulator);
    PumpUntil(simulator, [&] { return !lv_obj_is_disabled(import); }, "SquareLine re-review did not finish");
    lv_dropdown_set_selected(destination, 1); lv_obj_send_event(destination, LV_EVENT_VALUE_CHANGED, nullptr); Input::Drain(simulator);
    Input::Require(lv_obj_is_disabled(import), "Changing SquareLine destination retained a stale review");
    Input::Click(load, simulator);
    PumpUntil(simulator, [&] { return !lv_obj_is_disabled(import); }, "SquareLine replacement review did not finish");
    Input::Require(editor.ProjectDocument() == appended, "SquareLine replacement review modified the document");
    Input::Click(import, simulator); Input::Drain(simulator);
    const auto replaced = editor.ProjectDocument();
    Input::Require(Serialization::ProjectScreens::Count(replaced) == 2, "SquareLine replacement kept old screens"); Pair(replaced, 0);
    Input::Require(editor.Undo() && editor.ProjectDocument() == appended, "SquareLine replacement undo lost the old project");
    Input::Require(editor.Redo() && editor.ProjectDocument() == replaced, "SquareLine replacement redo lost the imported project");

    Input::Click(load, simulator);
    PumpUntil(simulator, [&] { return !lv_obj_is_disabled(import); }, "SquareLine source invalidation review did not finish");
    Input::Replace(file, (source.parent_path() / "missing.spj").u8string(), simulator); Input::AssertFocused(file, simulator);
    Input::Require(lv_obj_is_disabled(import), "Editing the SquareLine source retained a stale review");
    Input::Click(load, simulator);
    PumpUntil(simulator, [&] { return !lv_obj_is_disabled(load); }, "Failed SquareLine load did not restore its controls");
    Input::Require(lv_obj_is_disabled(import) && editor.ProjectDocument() == replaced,
        "A failed SquareLine load applied stale data or changed the project");

    Input::Replace(file, source.u8string(), simulator);
    // Sending the two normal button events before pumping ensures cancellation
    // is tested even on a machine that can convert this tiny fixture instantly.
    lv_obj_send_event(load, LV_EVENT_CLICKED, nullptr);
    Input::Require(!lv_obj_is_disabled(cancel), "SquareLine conversion did not expose cancellation");
    lv_obj_send_event(cancel, LV_EVENT_CLICKED, nullptr);
    PumpUntil(simulator, [&] { return !lv_obj_is_disabled(load); }, "Cancelled SquareLine conversion did not settle");
    Input::Require(lv_obj_is_disabled(import) && editor.ProjectDocument() == replaced,
        "Cancelling SquareLine conversion applied a result");

    Input::Click(load, simulator);
    PumpUntil(simulator, [&] { return !lv_obj_is_disabled(import); }, "SquareLine revision review did not finish");
    auto changed = editor.ProjectDocument(); changed["obj"][0]["base"]["name"] = "Changed after review";
    Serialization::ProjectScreens::SyncAlias(changed); editor.ApplyDocument(changed);
    const auto changedBaseline = editor.ProjectDocument();
    PumpUntil(simulator, [&] { return lv_obj_is_disabled(import); }, "A changed destination project left stale SquareLine import enabled");
    Input::Require(changedBaseline != replaced, "The destination revision test did not make a real edit");

    // Import an actual local image, retaining a distinct existing resource with
    // the same importer ID. Exercise the editor apply path, then undo catalogs.
    struct Temporary {
        fs::path directory;
        ~Temporary() { std::error_code error; fs::remove_all(directory, error); }
    } temporary{fs::temp_directory_path() / ("uicreator-squareline-editor-" + std::to_string(SDL_GetTicksNS()))};
    const auto fixtures = source.parent_path().parent_path();
    const auto images = fixtures.parent_path().parent_path().parent_path() / "Fixtures/Images";
    Write(temporary.directory / "Controls.spj", Bytes(fixtures / "v16/Controls.spj"));
    Write(temporary.directory / "Controls.sll", Bytes(fixtures / "v16/Controls.sll"));
    Write(temporary.directory / "Themes.slt", Bytes(fixtures / "v16/Themes.slt"));
    Write(temporary.directory / "assets/mark.png", Bytes(images / "sample.png"));
    const auto planned = SquareLineImport::Load(temporary.directory);
    auto resourceProject = editor.ProjectDocument();
    auto existingImage = planned.project.at("images")[0];
    const auto jpeg = Bytes(images / "sample.jpg");
    existingImage["image"]["sourceData"] = base64_encode(reinterpret_cast<const unsigned char*>(jpeg.data()), static_cast<unsigned int>(jpeg.size()));
    const auto decoded = Serialization::ImageAsset::Decode(existingImage["image"]);
    existingImage["image"]["width"] = decoded.width; existingImage["image"]["height"] = decoded.height;
    existingImage["image"]["frames"] = decoded.delays.size(); resourceProject["images"] = json::array({existingImage});
    editor.ApplyDocument(resourceProject); const auto resourceBaseline = editor.ProjectDocument();
    Input::Replace(file, temporary.directory.u8string(), simulator);
    lv_dropdown_set_selected(destination, 0); lv_obj_send_event(destination, LV_EVENT_VALUE_CHANGED, nullptr);
    Input::Click(load, simulator);
    PumpUntil(simulator, [&] { return !lv_obj_is_disabled(import); }, "SquareLine image review did not finish");
    Input::Require(editor.ProjectDocument() == resourceBaseline, "SquareLine image review changed the resource catalog");
    Input::Click(import, simulator); Input::Drain(simulator);
    const auto merged = editor.ProjectDocument();
    Input::Require(merged.at("images").size() == 2, "SquareLine image append lost a colliding resource");
    const auto& logo = Named(merged.at("screens").back().at("obj"), "Logo");
    const auto logoId = ObjectImageId(logo);
    Input::Require(logoId != existingImage.at("id"), "SquareLine image append reused a different existing payload");
    bool correctPayload = false;
    for (const auto& image : merged.at("images"))
        if (image.at("id") == logoId) correctPayload = image.at("image").at("sourceData") == planned.project.at("images")[0].at("image").at("sourceData");
    Input::Require(correctPayload, "SquareLine imported image resolved to the wrong resource");
    Input::Require(editor.Undo() && editor.ProjectDocument() == resourceBaseline, "SquareLine image append undo did not restore the catalog");
    Input::Require(editor.Redo() && editor.ProjectDocument() == merged, "SquareLine image append redo lost its resource reference");

    lv_obj_send_event(load, LV_EVENT_CLICKED, nullptr);
    Input::Click(EditorWindow::CloseButton(window), simulator); Input::Drain(simulator);
    Input::Require(!Input::WindowFromTitle("Import SquareLine project"), "Closing SquareLine import left its window active");
    Input::Require(editor.ProjectDocument() == merged, "Closing SquareLine conversion applied a late worker result");
    std::cout << "SquareLine menu, physical path input, review, append/replace, cross-screen ID collisions, images, undo/redo, failed load, revision invalidation and cancellation checks passed\n";
}
