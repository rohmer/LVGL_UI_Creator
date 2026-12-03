#include "WidgetChoices.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include "../../../CodeGeneration/CCodeGenerator.h"
#include "../../../CodeGeneration/MicroPythonCodeGenerator.h"
#include <Serialization/ChartSettings.h>
#include <Serialization/ImageFitSettings.h>
#include <Serialization/ExtendedWidgets.h>
#include <Serialization/Protobuf.h>
#include <Serialization/Xml.h>
#include <filesystem>
#include <cctype>
#include <fstream>
#include <sstream>
#include <iostream>

namespace {
namespace Input = EditorInputTest;
json Record(int id, const char* type, json settings)
{
    return {{"oid", id}, {"par", -1}, {"base", {{"name", "Choice " + std::to_string(id)},
        {"drag", true}, {"coords", {{"x", 12 + id * 18}, {"y", 20 + id * 42}, {"width", 180}, {"height", 100}}}}},
        {type, std::move(settings)}};
}
json Fixture()
{
    return {{"formatVersion", 2}, {"lvglVersion", "9.6.0"}, {"canvas", {{"width", 480}, {"height", 320}}},
        {"variables", json::array()}, {"obj", json::array({
            Record(0, "chart", {{"type", LV_CHART_TYPE_LINE}, {"pointCount", 3}, {"series", json::array({
                {{"axis", 0}, {"color", 0x6699ccu}, {"y", {10, 20, 30}}}})}}),
            Record(1, "img", {{"srcType", 2}, {"sym", LV_SYMBOL_IMAGE}, {"innerAlign", LV_IMAGE_ALIGN_DEFAULT}}),
            Record(2, "table", {{"columns", {80, 80}}, {"rows", json::array({json::array({
                {{"text", "One"}, {"flags", LV_TABLE_CELL_CTRL_CUSTOM_4}}, {{"text", "Two"}, {"flags", 0}}})})}})
        })}};
}
lv_obj_t* Object(size_t id)
{
    auto* frame = Input::WindowFromTitle("Simulator [Size:480x320]");
    Input::Require(frame, "Widget choice canvas is missing");
    auto* root = lv_obj_get_child(lv_obj_get_child(EditorWindow::Content(frame), 0), 0);
    auto* data = static_cast<ObjectUserData*>(lv_obj_get_user_data(root));
    Input::Require(data && data->toolTray, "Widget choices were not adopted");
    return data->toolTray->GetPropertyWindow()->GetObjectTree()->GetObjects().at(id);
}
PropertyWindow* Properties()
{
    return static_cast<ObjectUserData*>(lv_obj_get_user_data(Object(0)))->toolTray->GetPropertyWindow();
}
lv_obj_t* Dropdown(const char* caption)
{
    auto* field = Input::FindField(Properties()->ObjectPropWin()->GetWindow(), caption, &lv_dropdown_class);
    Input::Require(field, std::string("Missing named widget choice: ") + caption);
    return field;
}
void Choose(lv_obj_t* dropdown, const char* option, SdlSimulator& simulator)
{
    const auto index = lv_dropdown_get_option_index(dropdown, option);
    Input::Require(index >= 0, std::string("Missing named option: ") + option);
    lv_dropdown_set_selected(dropdown, index); lv_obj_send_event(dropdown, LV_EVENT_VALUE_CHANGED, nullptr);
    Input::Drain(simulator);
}
lv_obj_t* Checkbox(lv_obj_t* root, const char* caption)
{
    if (lv_obj_has_class(root, &lv_checkbox_class) && std::string(lv_checkbox_get_text(root)) == caption) return root;
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) if (auto* found = Checkbox(lv_obj_get_child(root, i), caption)) return found;
    return nullptr;
}
void CheckExports(const std::string& name)
{
    auto project = Fixture(); project["obj"] = json::array({project["obj"][0]});
    project["obj"][0]["chart"] = {{"chartType", name}, {"type", Serialization::ChartSettings::Value(name, true)}, {"pointCount", 3}};
    for (const auto* target : {"9.6", "9.5", "9.3", "9.2", "9.1", "8.3"}) {
        CCodeGenerator generator; generator.LoadProject(project); generator.SetTargetVersion(target);
        json summary; const bool supported = (name != "curve" && name != "stacked") || Serialization::ChartSettings::ModernEnums(target);
        Input::Require(generator.Preflight(summary) == supported, "Chart target preflight returned the wrong compatibility result: " + name + " / " + target);
        if (!supported) {
            Input::Require(generator.GetLastError().find("9.5") != std::string::npos, "Unsupported chart type lacks an actionable target message");
            continue;
        }
        const auto output = std::filesystem::current_path() / "widget-choice-exports" / name / target;
        Input::Require(generator.ExportProject(output.u8string()), "Chart C export failed: " + generator.GetLastError());
        std::ifstream stream(output / "ui.c"); std::ostringstream contents; contents << stream.rdbuf();
        std::string symbol = name; for (char& c : symbol) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        Input::Require(contents.str().find("LV_CHART_TYPE_" + symbol) != std::string::npos, "Chart C export used a version-dependent numeric enum");
    }
    MicroPythonCodeGenerator python; python.LoadProject(project); json summary;
    const bool portable = name != "curve" && name != "stacked";
    Input::Require(python.Preflight(summary) == portable, "MicroPython chart compatibility is incorrect: " + name);
}
void CheckImageExports()
{
    for (const auto* name : {"contain", "cover", "contain_downscale", "tile", "stretch"}) {
        for (const auto* target : {"9.6", "9.5", "9.3", "9.2", "9.1", "8.3"}) {
            auto project = Fixture(); project["obj"] = json::array({project["obj"][1]}); project["obj"][0]["oid"] = 0;
            project["obj"][0]["img"]["imageFit"] = name;
            const bool supported = (std::string(target) == "8.3" && std::string(name) != "stretch") ||
                (std::string(target) != "8.3" && (std::string(name) == "tile" || std::string(name) == "stretch" ||
                    Serialization::ImageFitSettings::VersionAtLeast(target, 9, 3) && (std::string(name) != "contain_downscale" || std::string(target) == "9.6")));
            CCodeGenerator generator; generator.LoadProject(project); generator.SetTargetVersion(target); json summary;
            Input::Require(generator.Preflight(summary) == supported, "Image fit compatibility is wrong: " + std::string(name) + " / " + target + ": " + generator.GetLastError());
            if (!supported) continue;
            const auto output = std::filesystem::current_path() / "widget-choice-exports" / ("image-" + std::string(name)) / target;
            Input::Require(generator.ExportProject(output.u8string()), "Image fit C export failed: " + generator.GetLastError());
            if (std::string(target) == "8.3") continue;
            std::string symbol = name; for (char& c : symbol) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            std::ifstream stream(output / "ui.c"); std::ostringstream contents; contents << stream.rdbuf();
            Input::Require(contents.str().find("LV_IMAGE_ALIGN_" + symbol) != std::string::npos, "Image fit C export used a version-dependent numeric enum");
        }
    }
}
void CheckRejectedProtobufExport(UI& editor, SdlSimulator& simulator)
{
    Choose(Dropdown("Type"), "Curve", simulator);
    const auto document = editor.ProjectDocument();
    const auto output = std::filesystem::current_path() / "widget-choice-exports" / "gui-unsupported.pb";
    std::filesystem::create_directories(output.parent_path());
    const std::string sentinel = "Existing artifact must survive a rejected export";
    { std::ofstream file(output, std::ios::binary | std::ios::trunc); file << sentinel; }
    editor.MenuAction("export-protobuf"); Input::Drain(simulator);
    auto* dialog = Input::WindowFromTitle("Export device project");
    Input::Require(dialog, "Device export dialog did not open");
    auto* content = EditorWindow::Content(dialog);
    auto* path = lv_obj_get_child(content, 0);
    auto* status = lv_obj_get_child(content, 1);
    auto* target = Input::FindField(content, "Target LVGL version", &lv_dropdown_class);
    Input::Require(path && lv_obj_has_class(path, &lv_textarea_class) && status &&
        lv_obj_has_class(status, &lv_label_class) && target, "Device export controls are missing");
    lv_textarea_set_text(path, output.u8string().c_str());
    lv_dropdown_set_selected(target, lv_dropdown_get_option_index(target, "9.3"));
    lv_obj_send_event(target, LV_EVENT_VALUE_CHANGED, nullptr); Input::Drain(simulator);
    // The submit path must enforce compatibility independently of the earlier
    // informational preflight text.
    lv_label_set_text(status, "Attempting export");
    editor.MenuAction("confirm-file"); Input::Drain(simulator);
    std::ifstream file(output, std::ios::binary);
    const std::string actual((std::istreambuf_iterator<char>(file)), {});
    Input::Require(actual == sentinel, "Unsupported Protobuf export overwrote an existing artifact");
    Input::Require(Input::WindowFromTitle("Export device project") == dialog,
        "Unsupported Protobuf export closed the correction dialog");
    Input::Require(std::string(lv_label_get_text(status)).find("9.5") != std::string::npos,
        "Unsupported Protobuf export did not explain the minimum chart version");
    Input::Require(editor.ProjectDocument() == document, "Rejected Protobuf export changed the authored document");
    editor.MenuAction("cancel-file"); Input::Drain(simulator);
    Choose(Dropdown("Type"), "Scatter", simulator);
}
}

void CheckWidgetChoices(UI& editor, SdlSimulator& simulator)
{
    editor.ApplyDocument(Fixture()); Input::Drain(simulator); editor.SelectObjectIds({0});
    CheckImageExports();
    for (const auto* name : {"None", "Line", "Curve", "Bar", "Stacked", "Scatter"}) {
        Choose(Dropdown("Type"), name, simulator);
        std::string lower = name; for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        Input::Require(lv_chart_get_type(Object(0)) == Serialization::ChartSettings::Value(lower, true), "Chart type dropdown selects the wrong native enum");
        Input::Require(editor.ProjectDocument()["obj"][0]["chart"]["chartType"] == lower, "Chart type name was not saved");
        CheckExports(lower);
    }
    CheckRejectedProtobufExport(editor, simulator);
    auto* body = Properties()->ObjectPropWin()->GetWindow();
    std::function<lv_obj_t*(lv_obj_t*)> findSeries = [&](lv_obj_t* object) -> lv_obj_t* {
        if (lv_obj_has_class(object, &lv_dropdown_class) && std::string(lv_dropdown_get_options(object)).find("Primary X / Primary Y") != std::string::npos) return object;
        for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i) if (auto* found = findSeries(lv_obj_get_child(object, i))) return found;
        return nullptr;
    };
    auto* axis = findSeries(body); Input::Require(axis, "Chart series axis choices are missing");
    Choose(axis, "Secondary X / Secondary Y", simulator);
    Input::Require(editor.ProjectDocument()["obj"][0]["chart"]["series"][0]["axis"] == (LV_CHART_AXIS_SECONDARY_X | LV_CHART_AXIS_SECONDARY_Y), "Chart series axis choice was not saved");

    editor.SelectObjectIds({1});
    for (const auto& option : std::vector<std::pair<const char*, int>>{{"Contain", LV_IMAGE_ALIGN_CONTAIN}, {"Cover", LV_IMAGE_ALIGN_COVER},
        {"Stretch", LV_IMAGE_ALIGN_STRETCH}, {"Tile", LV_IMAGE_ALIGN_TILE}, {"Contain (downscale only)", LV_IMAGE_ALIGN_CONTAIN_DOWNSCALE}}) {
        Choose(Dropdown("Image fit"), option.first, simulator);
        Input::Require(lv_image_get_inner_align(Object(1)) == option.second, "Image fit dropdown did not apply its named mode");
    }
    Choose(Dropdown("Blend mode"), "Multiply", simulator);
    Input::Require(lv_image_get_blend_mode(Object(1)) == LV_BLEND_MODE_MULTIPLY, "Image blend mode did not apply");

    editor.SelectObjectIds({2});
    for (const auto* caption : {"Merge with next cell", "Crop text"}) {
        auto* field = Checkbox(Properties()->ObjectPropWin()->GetWindow(), caption);
        Input::Require(field, std::string("Missing table cell property: ") + caption);
        lv_obj_set_checked(field, true); lv_obj_send_event(field, LV_EVENT_VALUE_CHANGED, nullptr); Input::Drain(simulator);
    }
    Input::Require(lv_table_has_cell_ctrl(Object(2), 0, 0, LV_TABLE_CELL_CTRL_MERGE_RIGHT) &&
        lv_table_has_cell_ctrl(Object(2), 0, 0, LV_TABLE_CELL_CTRL_TEXT_CROP) &&
        lv_table_has_cell_ctrl(Object(2), 0, 0, LV_TABLE_CELL_CTRL_CUSTOM_4), "Table cell checkboxes lost existing flags");
    const auto saved = editor.ProjectDocument();
    const auto protobuf = Serialization::Protobuf::Encode(Serialization::EntityKind::Project, "project", saved);
    auto restored = Serialization::Protobuf::Decode(protobuf).data;
    Input::Require(restored == saved, "Widget choices failed Protobuf roundtrip");
#if LVSERIAL_USE_XML
    Input::Require(Serialization::Xml::Decode(Serialization::Xml::Encode(Serialization::EntityKind::Project, "project", saved)).data == saved,
        "Widget choices failed XML roundtrip");
#endif
    editor.ApplyDocument(restored); Input::Drain(simulator);
    Input::Require(lv_chart_get_type(Object(0)) == LV_CHART_TYPE_SCATTER && lv_image_get_blend_mode(Object(1)) == LV_BLEND_MODE_MULTIPLY &&
        lv_table_has_cell_ctrl(Object(2), 0, 0, LV_TABLE_CELL_CTRL_MERGE_RIGHT), "Widget choice settings did not reload");
    std::cout << "Named chart/image/table choices, native enums, source/target compatibility, PB/XML and C/MicroPython exports passed\n";
}
