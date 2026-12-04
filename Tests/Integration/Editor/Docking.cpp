#include "Docking.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include "../../../UICreator/Utils/EditorDocking.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include "../../../CodeGeneration/CCodeGenerator.h"
#include <Serialization/CustomWidgets.h>
#include <Serialization/ExtendedWidgets.h>
#include <Serialization/Protobuf.h>
#include <Serialization/Xml.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
namespace Input = EditorInputTest;
struct Point { float x, y; };

json Record(int id, const char* name, int x, int y, int width, int height, int parent = -1)
{
    return {{"oid", id}, {"par", parent}, {"base", {{"name", name}, {"drag", true}, {"click", true}, {"flags", {{"press_lock", true}}},
        {"coords", {{"x", x}, {"y", y}, {"width", width}, {"height", height}}}}}};
}
json Fixture(const char* type = "container")
{
    auto label = Record(0, "Dock label", 20, 65, 85, 36); label["text"] = "Primary";
    auto container = Record(1, "Dock container", 160, 40, 290, 245);
    if (std::string(type) == "window") container["window"] = {{"title", "Dock window"}, {"headerHeight", 32}};
    if (std::string(type) == "layerView") container["layerView"] = {{"title", "Dock layer"}};
    auto peer = Record(2, "Peer readout", 20, 125, 85, 36); peer["text"] = "Peer";
    auto button = Record(3, "Dock action", 20, 215, 100, 40); button["button"] = {{"text", "Hide label"}};
    button["base"]["events"] = json::array({{{"event", "clicked"}, {"action", "hide"}, {"targetOid", 0}}});
    return {{"formatVersion", 2}, {"lvglVersion", "9.6.0"}, {"canvas", {{"width", 480}, {"height", 320}}},
        {"obj", json::array({label, container, peer, button})},
        {"variables", json::array({{{"var", {{"name", "shared_text"}, {"dataType", 0}, {"default", "Ready"}, {"history", 1},
            {"bindings", json::array({{{"screen", 0}, {"oid", 0}, {"property", "/text"}, {"direction", "to-widget"}},
                                      {{"screen", 0}, {"oid", 2}, {"property", "/text"}, {"direction", "to-widget"}}})}}}}})}};
}
lv_obj_t* DrawSurface()
{
    auto* frame = Input::WindowFromTitle("Simulator [Size:480x320]");
    Input::Require(frame, "Docking canvas is missing");
    return lv_obj_get_child(EditorWindow::Content(frame), 0);
}
TreeView* Tree()
{
    auto* first = lv_obj_get_child(DrawSurface(), 0);
    auto* data = first ? static_cast<ObjectUserData*>(lv_obj_get_user_data(first)) : nullptr;
    Input::Require(data && data->toolTray, "Docking fixture has no authored widgets");
    return data->toolTray->GetPropertyWindow()->GetObjectTree();
}
lv_obj_t* Object(const std::string& name)
{
    for (auto* object : Tree()->GetObjects()) {
        const auto* data = static_cast<const ObjectUserData*>(lv_obj_get_user_data(object));
        if (data && data->objectName == name) return object;
    }
    throw std::runtime_error("Docking widget is missing: " + name);
}
const json& Saved(const json& document, const std::string& name)
{
    for (const auto& record : document.at("obj"))
        if (record.at("base").value("name", std::string{}) == name) return record;
    throw std::runtime_error("Saved docking widget is missing: " + name);
}
std::string SavedName(const json& document, int oid)
{
    for (const auto& record : document.at("obj"))
        if (record.at("oid") == oid) return record.at("base").value("name", std::string{});
    return {};
}
void References(const json& document)
{
    const auto& bindings = document.at("variables")[0].at("var").at("bindings");
    Input::Require(bindings.size() == 2 && SavedName(document, bindings[0].at("oid")) == "Dock label" &&
        SavedName(document, bindings[1].at("oid")) == "Peer readout", "Docking redirected or lost a shared variable connection");
    const auto& event = Saved(document, "Dock action").at("base").at("events")[0];
    Input::Require(event.at("action") == "hide" && SavedName(document, event.at("targetOid")) == "Dock label",
        "Docking redirected an interaction to a different widget");
}
lv_obj_t* Content(lv_obj_t* object)
{
    return Serialization::ExtendedWidgets::ContentParent(Serialization::CustomWidgets::ContentParent(object));
}
lv_area_t Bounds(lv_obj_t* object)
{
    lv_obj_update_layout(lv_screen_active());
    lv_area_t area{}; lv_obj_get_coords(object, &area);
    lv_obj_get_transformed_area(object, &area, LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE);
    return area;
}
Point Center(lv_obj_t* object)
{
    const auto area = Bounds(object);
    return {float((area.x1 + area.x2) / 2), float((area.y1 + area.y2) / 2)};
}
void SameBounds(const lv_area_t& expected, const lv_area_t& actual, const std::string& context, int tolerance = 1)
{
    Input::Require(std::abs(expected.x1 - actual.x1) <= tolerance && std::abs(expected.y1 - actual.y1) <= tolerance &&
        std::abs((expected.x2 - expected.x1) - (actual.x2 - actual.x1)) <= tolerance &&
        std::abs((expected.y2 - expected.y1) - (actual.y2 - actual.y1)) <= tolerance,
        context + ": expected " + std::to_string(expected.x1) + "," + std::to_string(expected.y1) +
        "; got " + std::to_string(actual.x1) + "," + std::to_string(actual.y1));
}
void SamePosition(const lv_area_t& expected, lv_obj_t* object, const std::string& context, int tolerance = 1)
{
    SameBounds(expected, Bounds(object), context, tolerance);
}
lv_area_t DeviceBounds(lv_obj_t* object)
{
    lv_obj_update_layout(lv_screen_active());
    lv_area_t area{}, screen{}; lv_obj_get_coords(object, &area); lv_obj_get_coords(DrawSurface(), &screen);
    area.x1 -= screen.x1; area.x2 -= screen.x1; area.y1 -= screen.y1; area.y2 -= screen.y1;
    return area;
}
void Pointer(SdlSimulator& simulator, Uint32 type, Point point)
{
    SDL_Event event{}; event.type = type;
    const auto window = SDL_GetWindowID(lv_sdl_window_get_window(lv_display_get_default()));
    if (type == SDL_EVENT_MOUSE_MOTION) {
        event.motion.windowID = window; event.motion.x = point.x; event.motion.y = point.y;
    } else {
        event.button.windowID = window; event.button.button = SDL_BUTTON_LEFT;
        event.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN; event.button.x = point.x; event.button.y = point.y;
    }
    Input::Require(SDL_PushEvent(&event), "Cannot queue docking pointer input");
    Input::Drain(simulator); lv_obj_update_layout(lv_screen_active());
}
lv_area_t Drag(SdlSimulator& simulator, lv_obj_t* object, Point finish, Point start)
{
    Pointer(simulator, SDL_EVENT_MOUSE_MOTION, start);
    Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_DOWN, start);
    Pointer(simulator, SDL_EVENT_MOUSE_MOTION, {(start.x + finish.x) / 2, (start.y + finish.y) / 2});
    Pointer(simulator, SDL_EVENT_MOUSE_MOTION, finish);
    const auto dropped = Bounds(object);
    Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_UP, finish);
    return dropped;
}
lv_area_t Drag(SdlSimulator& simulator, lv_obj_t* object, Point finish)
{
    return Drag(simulator, object, finish, Center(object));
}
void Install(UI& editor, SdlSimulator& simulator, json document)
{
    editor.ApplyDocument(std::move(document));
    editor.MenuAction("fit-canvas"); editor.MenuAction("zoom-reset"); editor.SelectObjectIds({});
    if (EditorGrid::active) EditorGrid::active->snapping = false;
    Input::Drain(simulator);
}
void Docked(UI& editor, const std::string& child, const std::string& parent)
{
    auto* object = Object(child); auto* container = Object(parent);
    Input::Require(lv_obj_get_parent(object) == Content(container), "Drop did not dock " + child + " in " + parent + " content");
    const auto* data = static_cast<const ObjectUserData*>(lv_obj_get_user_data(object));
    auto* node = Tree()->GetNodeByObject(object); auto* parentNode = Tree()->GetNodeByObject(container);
    Input::Require(node && parentNode && data && data->parentID == parentNode->GetID() &&
        node->GetLevel() == parentNode->GetLevel() + 1, "Drop did not update the hierarchy and its parent metadata");
    const auto document = editor.ProjectDocument();
    Input::Require(Saved(document, child).at("par") == Saved(document, parent).at("oid"), "Saved docking parent is incorrect");
    References(document);
}
void Select(UI& editor, const std::vector<std::string>& names)
{
    const auto objects = Tree()->GetObjects(); std::vector<int> ids;
    for (const auto& name : names) {
        auto* object = Object(name);
        ids.push_back(static_cast<int>(std::find(objects.begin(), objects.end(), object) - objects.begin()));
    }
    editor.SelectObjectIds(ids);
}
void Roundtrip(UI& editor, SdlSimulator& simulator, const json& expected, const std::string& parent)
{
    const auto protobuf = Serialization::Protobuf::Encode(Serialization::EntityKind::Project, "project", expected);
    auto binary = Serialization::Protobuf::Decode(protobuf).data;
    Input::Require(binary == expected, "Docked hierarchy failed Protobuf roundtrip");
    std::vector<json> documents{json::parse(expected.dump()), std::move(binary)};
#if LVSERIAL_USE_XML
    auto xml = Serialization::Xml::Decode(Serialization::Xml::Encode(Serialization::EntityKind::Project, "project", expected)).data;
    Input::Require(xml == expected, "Docked hierarchy failed XML roundtrip"); documents.push_back(std::move(xml));
#endif
    for (auto& document : documents) {
        editor.ApplyDocument(std::move(document)); Input::Drain(simulator);
        const auto actual = editor.ProjectDocument();
        if (actual != expected) {
            const auto diagnostics = std::filesystem::current_path() / "docking-diagnostics";
            std::filesystem::create_directories(diagnostics);
            { std::ofstream stream(diagnostics / "expected.json"); stream << expected.dump(2); }
            { std::ofstream stream(diagnostics / "actual.json"); stream << actual.dump(2); }
            std::cerr << "Docked reload difference: " << json::diff(expected, actual).dump(2) << std::endl;
        }
        Input::Require(actual == expected, "Loading the docked project changed authored data");
        Docked(editor, "Dock label", parent);
    }
}
void CParent(const json& document, const char* caseName)
{
    CCodeGenerator generator;
    Input::Require(generator.LoadProject(document), "Cannot load docked project for C export: " + generator.GetLastError());
    generator.SetTargetVersion("9.6");
    const auto directory = std::filesystem::current_path() / "docking-exports" / caseName;
    Input::Require(generator.ExportProject(directory.u8string()), "Docking C export failed: " + generator.GetLastError());
    json manifest; { std::ifstream stream(directory / "manifest.json"); stream >> manifest; }
    const auto symbol = [&](int id) {
        for (const auto& object : manifest.at("objects"))
            if (object.at("screen") == 0 && object.at("id") == id) return object.at("symbol").get<std::string>();
        throw std::runtime_error("Docking C manifest lost a widget symbol");
    };
    const auto& child = Saved(document, "Dock label"); const auto parent = child.at("par").get<int>();
    std::string host = parent < 0 ? "ui_screens[0]" : symbol(parent);
    for (const auto& index : child.value("hostPath", json::array()))
        host = "lv_obj_get_child(" + host + ", " + std::to_string(index.get<int>()) + ")";
    std::ifstream stream(directory / "ui.c"); std::ostringstream contents; contents << stream.rdbuf();
    Input::Require(contents.str().find(symbol(child.at("oid")) + " = lv_label_create(" + host + ");") != std::string::npos,
        "Generated C did not create the docked widget in its authored parent/content host");
}
void StyledPositions(UI& editor, SdlSimulator& simulator)
{
    // Exercise reparenting itself separately from the pointer movement path:
    // translated/floating widgets must keep their frame even when their new
    // parent has different scrolling and text direction rules.
    for (int variant = 0; variant != 5; ++variant) {
        const bool percentage = variant == 1 || variant == 4;
        const bool floating = variant == 2 || variant == 4;
        const bool rtl = variant >= 3;
        auto fixture = Fixture();
        fixture["obj"].push_back(Record(4, "Overflow", 450, 400, 30, 30, 1));
        Install(editor, simulator, fixture);
        auto* label = Object("Dock label"); auto* container = Object("Dock container");
        lv_obj_set_pos(label, 255, 125);
        if (percentage) lv_obj_set_width(label, LV_PCT(18));
        const int tx = percentage ? LV_PCT(30) : 13, ty = percentage ? LV_PCT(-20) : -9;
        lv_obj_set_style_translate_x(label, tx, LV_PART_MAIN);
        lv_obj_set_style_translate_y(label, ty, LV_PART_MAIN);
        lv_obj_set_floating(label, floating);
        lv_obj_set_style_pad_all(container, 23, LV_PART_MAIN);
        lv_obj_set_style_border_width(container, 3, LV_PART_MAIN);
        lv_obj_set_style_base_dir(container, rtl ? LV_BASE_DIR_RTL : LV_BASE_DIR_LTR, LV_PART_MAIN);
        const int scrollX = rtl ? -17 : 17;
        lv_obj_update_layout(container); lv_obj_scroll_to(container, scrollX, 29, LV_ANIM_OFF);
        Input::Require(lv_obj_get_scroll_x(container) == scrollX && lv_obj_get_scroll_y(container) == 29,
            "Styled docking fixture did not scroll");
        editor.MenuAction("zoom-in"); Select(editor, {"Dock label"}); Input::Drain(simulator);
        const auto placed = Bounds(label);
        {
            EditorEdit::Scope edit;
            editor.GetToolBar()->CommitVariableTargets();
            Input::Require(EditorDocking::Reparent(Tree(), DrawSurface(), label, container),
                "Styled widget could not be docked: " + std::to_string(variant));
        }
        SamePosition(placed, label, "Docking changed translated/floating/RTL frame " + std::to_string(variant), 2);
        Docked(editor, "Dock label", "Dock container");
        Input::Require(lv_obj_get_style_translate_x(label, LV_PART_MAIN) == tx &&
            lv_obj_get_style_translate_y(label, LV_PART_MAIN) == ty && lv_obj_is_floating(label) == floating,
            "Docking discarded the widget's translation or floating flag");
        const auto docked = editor.ProjectDocument();
        const auto beforeUndock = Bounds(label);
        const auto deviceFrame = DeviceBounds(label);
        editor.MenuAction("undock"); Input::Drain(simulator);
        Input::Require(lv_obj_get_parent(label) == DrawSurface(), "Styled widget did not Undock to the screen");
        SamePosition(beforeUndock, label, "Undock changed translated/floating/RTL frame " + std::to_string(variant), 2);
        Input::Require(lv_obj_get_style_translate_x(label, LV_PART_MAIN) == tx &&
            lv_obj_get_style_translate_y(label, LV_PART_MAIN) == ty && lv_obj_is_floating(label) == floating,
            "Undock discarded the widget's translation or floating flag");
        const auto undocked = editor.ProjectDocument(); References(undocked);
        const bool undone = editor.Undo();
        const auto afterUndo = editor.ProjectDocument();
        if (afterUndo != docked) std::cerr << "Styled Undock variant " << variant << " Undo difference: " << json::diff(docked, afterUndo).dump(2) << std::endl;
        Input::Require(undone && afterUndo == docked,
            "Styled Undock did not restore its exact docked frame and properties: " + std::to_string(variant));
        SameBounds(deviceFrame, DeviceBounds(Object("Dock label")), "Styled Undock Undo moved the widget on its screen");
        Input::Require(editor.Redo() && editor.ProjectDocument() == undocked,
            "Styled Undock Redo changed its frame or properties");
        SameBounds(deviceFrame, DeviceBounds(Object("Dock label")), "Styled Undock Redo moved the widget on its screen");
    }
}
}

void CheckDocking(UI& editor, SdlSimulator& simulator)
{
    std::cout << "Docking: pointer drop, shared references, hierarchy, Undo/Redo and undock" << std::endl;
    Install(editor, simulator, Fixture());
    const auto before = editor.ProjectDocument();
    auto* label = Object("Dock label"); auto* container = Object("Dock container");
    const auto labelNode = Tree()->GetNodeByObject(label)->GetID();
    const auto dropped = Drag(simulator, label, Center(container));
    SamePosition(dropped, label, "Docking moved the released widget");
    Docked(editor, "Dock label", "Dock container");
    Input::Require(Tree()->GetNodeByObject(label)->GetID() == labelNode, "Docking replaced the existing hierarchy node");
    const auto docked = editor.ProjectDocument();
    CParent(docked, "container");
    Input::Require(docked != before && editor.Undo() && editor.ProjectDocument() == before, "A single Undo did not restore the exact pre-drag project");
    Input::Require(editor.Redo() && editor.ProjectDocument() == docked, "Redo did not restore docking and references");
    Roundtrip(editor, simulator, docked, "Dock container");

    label = Object("Dock label"); container = Object("Dock container");
    const auto childBefore = Bounds(label), parentBefore = Bounds(container);
    const Point blank{float(parentBefore.x1 + 24), float(parentBefore.y1 + 24)};
    Drag(simulator, container, {blank.x + 15, blank.y + 10}, blank);
    auto expected = childBefore; expected.x1 += 15; expected.x2 += 15; expected.y1 += 10; expected.y2 += 10;
    SamePosition(expected, label, "A docked child did not move with its container");
    Docked(editor, "Dock label", "Dock container");

    Select(editor, {"Dock label"}); Input::Drain(simulator);
    const auto beforeUndock = editor.ProjectDocument();
    const auto onScreen = Bounds(label);
    Input::Require(editor.CanUndockSelection(), "A docked widget has no Undock action");
    auto* properties = static_cast<ObjectUserData*>(lv_obj_get_user_data(label))->toolTray->GetPropertyWindow();
    Input::Require(Input::FindLabel(properties->GetWindow(), "Container: Dock container"), "Docking inspector does not name the selected container");
    auto* undockCaption = Input::FindLabel(properties->GetWindow(), "Undock to screen");
    auto* undockButton = undockCaption ? Input::ParentButton(undockCaption) : nullptr;
    Input::Require(undockButton && !lv_obj_is_disabled(undockButton), "Docking inspector has no enabled Undock button");
    Input::Click(undockButton, simulator); Input::Drain(simulator);
    Input::Require(lv_obj_get_parent(Object("Dock label")) == DrawSurface() && !editor.CanUndockSelection(), "Undock did not return the widget to the screen");
    SamePosition(onScreen, Object("Dock label"), "Undock changed the visible widget position"); References(editor.ProjectDocument());
    const auto undocked = editor.ProjectDocument();
    CParent(undocked, "undocked");
    Input::Require(Saved(undocked, "Dock label").at("par") == -1, "Undock retained a saved container parent");
    Input::Require(editor.Undo() && editor.ProjectDocument() == beforeUndock, "Undock did not Undo exactly");
    Input::Require(editor.Redo() && editor.ProjectDocument() == undocked, "Undock did not Redo exactly");
    editor.MenuAction("undock"); Input::Require(editor.ProjectDocument() == undocked, "Undocking a screen-level widget changed the project");

    Install(editor, simulator, Fixture());
    const auto buttonDrop = Drag(simulator, Object("Dock action"), Center(Object("Dock container")));
    Docked(editor, "Dock action", "Dock container");
    SamePosition(buttonDrop, Object("Dock action"), "Docking an interactive widget changed its position");

    std::cout << "Docking: deepest target, self/cycle protection, hidden and locked targets" << std::endl;
    auto nested = Fixture(); nested["obj"].push_back(Record(4, "Inner container", 35, 45, 190, 140, 1));
    Install(editor, simulator, nested);
    auto* outer = Object("Dock container"); auto* inner = Object("Inner container");
    Input::Require(!Tree()->ReparentObject(outer, outer) && !Tree()->ReparentObject(outer, inner), "Hierarchy accepted a self-parent or descendant cycle");
    Drag(simulator, Object("Dock label"), Center(inner)); Docked(editor, "Dock label", "Inner container");
    auto* child = Object("Dock label");
    const auto stillDocked = Drag(simulator, child, Center(Object("Peer readout")));
    Input::Require(lv_obj_get_parent(child) == inner, "Dragging out silently undocked a widget");
    SamePosition(stillDocked, child, "A docked drag changed position on release");
    Docked(editor, "Dock label", "Inner container");

    for (bool hidden : {false, true}) {
        auto invalid = Fixture(); if (!hidden) invalid["obj"][1]["base"]["drag"] = false;
        // A hidden target still has layout geometry; only the visible label receives input.
        Install(editor, simulator, invalid); auto* invalidTarget = Object("Dock container");
        const auto targetPoint = Center(invalidTarget);
        if (hidden) lv_obj_set_hidden(invalidTarget, true);
        Drag(simulator, Object("Dock label"), targetPoint);
        Input::Require(lv_obj_get_parent(Object("Dock label")) == DrawSurface(), hidden ? "Drop docked to a hidden container" : "Drop docked to a locked container");
        References(editor.ProjectDocument());
    }

    std::cout << "Docking: padding, scroll, zoom and Window content routing" << std::endl;
    auto scroll = Fixture(); scroll["obj"].push_back(Record(4, "Overflow", 450, 400, 30, 30, 1));
    Install(editor, simulator, scroll); container = Object("Dock container");
    lv_obj_set_style_pad_all(container, 23, LV_PART_MAIN); lv_obj_set_style_border_width(container, 3, LV_PART_MAIN);
    lv_obj_update_layout(container); lv_obj_scroll_to(container, 17, 29, LV_ANIM_OFF);
    Input::Require(lv_obj_get_scroll_x(container) == 17 && lv_obj_get_scroll_y(container) == 29, "Docking scroll fixture did not scroll");
    editor.MenuAction("zoom-in"); Input::Drain(simulator);
    const auto zoomDrop = Drag(simulator, Object("Dock label"), Center(container));
    Docked(editor, "Dock label", "Dock container"); SamePosition(zoomDrop, Object("Dock label"), "Zoomed docking ignored parent padding or scroll", 2);
    Select(editor, {"Dock label"}); const auto zoomUndock = Bounds(Object("Dock label"));
    editor.MenuAction("undock"); SamePosition(zoomUndock, Object("Dock label"), "Zoomed Undock changed visible position", 2);

    Install(editor, simulator, Fixture("window")); container = Object("Dock container");
    auto* content = Content(container); Input::Require(content && content != container, "Window has no separate content host");
    const auto windowDrop = Drag(simulator, Object("Dock label"), Center(content));
    Docked(editor, "Dock label", "Dock container"); SamePosition(windowDrop, Object("Dock label"), "Window drop jumped into its header");
    const auto windowDocument = editor.ProjectDocument();
    CParent(windowDocument, "window-content");
    Input::Require(Saved(windowDocument, "Dock label").value("hostPath", json::array()) == json::array({1}), "Window docking did not save its content host path");
    Roundtrip(editor, simulator, windowDocument, "Dock container");

    std::cout << "Docking: scrolled Window content, Undock and history" << std::endl;
    auto scrolledWindow = Fixture("window");
    scrolledWindow["obj"].push_back(Record(4, "Window overflow", 450, 400, 30, 30, 1));
    Install(editor, simulator, scrolledWindow); container = Object("Dock container"); content = Content(container);
    lv_obj_set_style_pad_all(content, 23, LV_PART_MAIN); lv_obj_set_style_border_width(content, 3, LV_PART_MAIN);
    lv_obj_update_layout(container); lv_obj_scroll_to(content, 17, 29, LV_ANIM_OFF);
    Input::Require(lv_obj_get_scroll_x(content) == 17 && lv_obj_get_scroll_y(content) == 29,
        "Scrolled Window content fixture did not scroll");
    const auto scrolledBefore = editor.ProjectDocument();
    const auto scrolledDrop = Drag(simulator, Object("Dock label"), Center(content));
    Docked(editor, "Dock label", "Dock container");
    SamePosition(scrolledDrop, Object("Dock label"), "Docking into scrolled Window content moved the widget");
    const auto scrolledDocked = editor.ProjectDocument();
    const auto& contentScroll = Saved(scrolledDocked, "Dock container").at("window").at("contentBase").at("scroll");
    Input::Require(contentScroll.at("x") == 17 && contentScroll.at("y") == 29,
        "Docking changed the Window content scroll position");
    const auto scrolledFrame = DeviceBounds(Object("Dock label"));
    editor.MenuAction("undock"); Input::Drain(simulator);
    Input::Require(lv_obj_get_parent(Object("Dock label")) == DrawSurface(), "Scrolled Window child did not Undock");
    SameBounds(scrolledFrame, DeviceBounds(Object("Dock label")), "Undock from scrolled Window content moved the widget");
    const auto scrolledUndocked = editor.ProjectDocument(); References(scrolledUndocked);
    Input::Require(editor.Undo() && editor.ProjectDocument() == scrolledDocked,
        "Undo did not restore the exact scrolled Window hierarchy and content scroll");
    SameBounds(scrolledFrame, DeviceBounds(Object("Dock label")), "Scrolled Window Undock Undo moved the widget");
    Input::Require(editor.Redo() && editor.ProjectDocument() == scrolledUndocked,
        "Redo did not restore the exact scrolled Window Undock");
    SameBounds(scrolledFrame, DeviceBounds(Object("Dock label")), "Scrolled Window Undock Redo moved the widget");
    Input::Require(editor.Undo() && editor.ProjectDocument() == scrolledDocked &&
        editor.Undo() && editor.ProjectDocument() == scrolledBefore,
        "Docking into scrolled Window content was not a single Undo step");
    Input::Require(editor.Redo() && editor.ProjectDocument() == scrolledDocked,
        "Scrolled Window docking Redo changed the saved project");
    Roundtrip(editor, simulator, scrolledDocked, "Dock container");
    SameBounds(scrolledFrame, DeviceBounds(Object("Dock label")), "Reloading scrolled Window content moved the widget");

    std::cout << "Docking: translated, percentage-sized, floating and RTL widgets" << std::endl;
    StyledPositions(editor, simulator);

    std::cout << "Docking: multiple selected widgets" << std::endl;
    Install(editor, simulator, Fixture()); Select(editor, {"Dock label", "Peer readout"}); Input::Drain(simulator);
    const auto groupBefore = editor.ProjectDocument();
    auto area = Bounds(Object("Dock container"));
    Drag(simulator, Object("Dock label"), {float(area.x1 + 135), float(area.y1 + 75)});
    Docked(editor, "Dock label", "Dock container"); Docked(editor, "Peer readout", "Dock container");
    Input::Require(editor.SelectionCount() == 2, "Docking a group discarded its selection");
    const auto groupAfter = editor.ProjectDocument();
    Input::Require(editor.Undo() && editor.ProjectDocument() == groupBefore, "Group docking was not a single Undo step");
    Input::Require(editor.Redo() && editor.ProjectDocument() == groupAfter, "Group docking Redo changed references or hierarchy");
    Select(editor, {"Dock label", "Peer readout"}); editor.MenuAction("undock");
    Input::Require(lv_obj_get_parent(Object("Dock label")) == DrawSurface() && lv_obj_get_parent(Object("Peer readout")) == DrawSurface(), "Undock did not detach all selected roots");
    References(editor.ProjectDocument());
    std::cout << "Docking: real pointer and group drops, content routing, movement, explicit Undock, shared references and JSON/Protobuf/XML roundtrips passed\n";
}
