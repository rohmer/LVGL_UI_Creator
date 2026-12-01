#include "CompoundProperties.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include <Serialization/ExtendedWidgets.h>
#include <Serialization/Protobuf.h>
#include <Serialization/Xml.h>
#include <iostream>

namespace {
namespace Input = EditorInputTest;
lv_obj_t* OpenGroup(lv_obj_t* root, const char* title)
{
    auto* label = Input::FindLabel(root, title);
    Input::Require(label, std::string("Missing compound property group: ") + title);
    auto* toggle = lv_obj_get_parent(label);
    auto* content = lv_obj_get_child(lv_obj_get_parent(toggle), 1);
    if (lv_obj_is_hidden(content)) lv_obj_send_event(toggle, LV_EVENT_CLICKED, nullptr);
    Input::Require(!lv_obj_is_hidden(content), "Compound group did not open");
    return content;
}
json MainStyle(const json& base)
{
    for (const auto& entry : base.value("nativeStyles", json::array()))
        if (entry.value("selector", 0u) == 0) return entry.at("values");
    return json::object();
}
void Edit(lv_obj_t* root, const char* caption, const char* text)
{
    auto* field = Input::FindField(root, caption);
    Input::Require(field, std::string("Missing nested property: ") + caption);
    lv_textarea_set_text(field, text);
    lv_obj_send_event(field, LV_EVENT_VALUE_CHANGED, nullptr);
}
}

void CheckCompoundProperties(UI& editor, SdlSimulator& simulator)
{
    auto document = editor.ProjectDocument();
    auto* sample = Serialization::ExtendedWidgets::Create("window");
    Input::Require(sample, "Window fixture creation failed");
    auto record = Serialization::ObjectSerializer::SerializeObject(sample);
    lv_obj_delete(sample);
    record["oid"] = 0; record["par"] = -1;
    record["base"]["name"] = "Property test window";
    document["obj"] = json::array({record}); document["variables"] = json::array();
    editor.ApplyDocument(document); editor.SelectObjectIds({0});
    auto* title = Input::FindLabel(lv_screen_active(), "Simulator [Size:320x240]");
    Input::Require(title, "Simulator is missing");
    auto* surface = lv_obj_get_child(EditorWindow::Content(lv_obj_get_parent(lv_obj_get_parent(title))), 0);
    auto* window = lv_obj_get_child(surface, 0);
    auto* data = static_cast<ObjectUserData*>(lv_obj_get_user_data(window));
    Input::Require(data && data->toolTray, "Window editor metadata is missing");
    auto* properties = data->toolTray->GetPropertyWindow();
    auto* content = OpenGroup(properties->ObjectPropWin()->GetWindow(), "Header Base");
    Edit(content, "Height", "57");
    auto saved = editor.ProjectDocument();
    Input::Require(MainStyle(saved["obj"][0]["window"]["headerBase"]).value("height", 0) == 57,
        "Internal header height was not saved");
    Edit(content, "Background color", "#123456");
    saved = editor.ProjectDocument();
    Input::Require((MainStyle(saved["obj"][0]["window"]["headerBase"]).value("bg_color", 0u) & 0xffffffu) == 0x123456u,
        "Internal header color was not saved");
    // A fresh getter must preserve geometry when another property is edited.
    Input::Require(MainStyle(saved["obj"][0]["window"]["headerBase"]).value("height", 0) == 57,
        "A nested style edit overwrote the preceding geometry edit");
    const auto binary = Serialization::Protobuf::Encode(Serialization::EntityKind::Project, "project", saved);
    Input::Require(Serialization::Protobuf::Decode(binary).data == saved, "Nested properties failed Protobuf round trip");
#if LVSERIAL_USE_XML
    Input::Require(Serialization::Xml::Decode(Serialization::Xml::Encode(Serialization::EntityKind::Project, "project", saved)).data == saved,
        "Nested properties failed XML round trip");
#endif
    auto* restored = Serialization::ObjectSerializer::DeserializeObject(saved["obj"][0]);
    const auto restoredRecord = Serialization::ObjectSerializer::SerializeObject(restored);
    Input::Require((MainStyle(restoredRecord["window"]["headerBase"]).value("bg_color", 0u) & 0xffffffu) == 0x123456u,
        "Internal header color was lost by the runtime loader");
    lv_obj_delete(restored);
    Edit(content, "Background color", "");
    Input::Require(!MainStyle(editor.ProjectDocument()["obj"][0]["window"]["headerBase"]).contains("bg_color"),
        "Resetting a nested style left a stale override on the live part");
    Input::Drain(simulator);
    Input::Require(editor.Undo(), "Nested property edit had no undo step");
    Input::Require(editor.Redo(), "Nested property edit had no redo step");
    document = editor.ProjectDocument();
    document["obj"] = json::array({
        {{"oid", 0}, {"par", -1}, {"base", {{"name", "Scale properties"}}}, {"scale", {{"min", 0}, {"max", 100}}}},
        {{"oid", 1}, {"par", -1}, {"base", {{"name", "Calendar properties"}}},
            {"cal", {{"header", "arrow"}, {"shown", {{"year", 2026}, {"month", 6}}}}}}
    });
    editor.ApplyDocument(document); editor.SelectObjectIds({0}); Input::Drain(simulator);
    auto* labels = OpenGroup(properties->ObjectPropWin()->GetWindow(), "Labels");
    auto* add = Input::FindLabel(labels, "Add"); Input::Require(add, "Scale label Add is missing");
    lv_obj_send_event(lv_obj_get_parent(add), LV_EVENT_CLICKED, nullptr); Input::Drain(simulator);
    labels = OpenGroup(properties->ObjectPropWin()->GetWindow(), "Labels");
    Edit(labels, "Text", "Idle");
    Input::Require(editor.ProjectDocument()["obj"][0]["scale"]["labels"][0] == "Idle", "Custom scale label was not editable");
    auto* sections = OpenGroup(properties->ObjectPropWin()->GetWindow(), "Sections");
    add = Input::FindLabel(sections, "Add"); Input::Require(add, "Scale section Add is missing");
    lv_obj_send_event(lv_obj_get_parent(add), LV_EVENT_CLICKED, nullptr); Input::Drain(simulator);
    sections = OpenGroup(properties->ObjectPropWin()->GetWindow(), "Sections");
    auto* item = OpenGroup(sections, "Item 1");
    Edit(item, "Min", "10"); Edit(item, "Max", "70");
    auto* style = OpenGroup(OpenGroup(item, "Styles"), "Main");
    Edit(style, "Background color", "#195544");
    auto section = editor.ProjectDocument()["obj"][0]["scale"]["sections"][0];
    Input::Require(section["min"] == 10 && section["max"] == 70 && (section["styles"]["Main"]["bg_color"].get<uint32_t>() & 0xffffffu) == 0x195544u,
        "Scale section range/style controls did not save their edits");
    editor.SelectObjectIds({1}); Input::Drain(simulator);
    auto* header = Input::FindField(properties->ObjectPropWin()->GetWindow(), "Header", &lv_dropdown_class);
    Input::Require(header, "Calendar header dropdown is missing");
    lv_dropdown_set_selected(header, 1); lv_obj_send_event(header, LV_EVENT_VALUE_CHANGED, nullptr);
    Edit(properties->ObjectPropWin()->GetWindow(), "Years (descending YYYY; blank uses defaults)", "2028\n2027\n2026");
    const auto calendar = editor.ProjectDocument()["obj"][1]["cal"];
    Input::Require(calendar["header"] == "dropdown" && calendar["yearList"] == "2028\n2027\n2026",
        "Calendar header/year controls did not persist");
    std::cout << "Compound properties, inheritance reset, runtime, Protobuf/XML and undo passed\n";
}
