#include "ContainerResize.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include <Serialization/ObjectSerializer.h>
#include <Serialization/Protobuf.h>
#include <Serialization/Xml.h>
#include <Serialization/LVCanvas.h>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
namespace Input = EditorInputTest;
enum Edge { Left = 1, Right = 2, Top = 4, Bottom = 8 };
struct Geometry { int x, y, width, height; };
struct Point { float x, y; };

json Record(int oid, int parent, int x, int y, int width, int height)
{
    return {{"oid", oid}, {"par", parent}, {"base", {{"name", "Resize " + std::to_string(oid)}, {"drag", true},
        {"coords", {{"x", x}, {"y", y}, {"width", width}, {"height", height}}}}}};
}
json Fixture(const char* type = "container", bool nested = false)
{
    auto root = Record(0, -1, 70, 65, 200, 140);
    if (std::string(type) == "window") root["window"] = {{"title", "Resize test window"}, {"headerHeight", 32}};
    else if (std::string(type) == "messagebox") root["messagebox"] = {{"title", "Resize test message"}};
    else if (std::string(type) == "tabview") root["tabview"] = {{"barSize", 28}, {"tabs", {{{"name", "First"}}}}};
    else if (std::string(type) == "tileview") root["tileview"] = {{"tiles", {{{"column", 0}, {"row", 0}, {"directions", LV_DIR_ALL}}}}};
    else if (std::string(type) == "page") root["page"] = json::object();
    json document = {{"formatVersion", 2}, {"lvglVersion", "9.6.0"},
        {"canvas", {{"width", 480}, {"height", 320}}}, {"variables", json::array()}, {"obj", json::array({root})}};
    if (nested)
    {
        document["obj"][0]["base"]["coords"] = {{"x", 20}, {"y", 20}, {"width", 360}, {"height", 260}};
        document["obj"].push_back(Record(1, 0, 45, 40, 120, 80));
    }
    return document;
}
json WidgetFixture(const std::string& type)
{
    auto* source = Serialization::ObjectSerializer::Create(type);
    Input::Require(source, "Cannot create resize widget fixture: " + type);
    if (type == "label") lv_label_set_text(source, "Resizable text");
    if (type == "image") lv_image_set_src(source, LV_SYMBOL_IMAGE);
    if (type == "canvas") Serialization::LVCanvas::Apply(source,
        {{"width", 200}, {"height", 140}, {"format", LV_COLOR_FORMAT_ARGB8888}, {"fillColor", 0x335577u}});
    if (type == "line") {
        // Keep vertices away from the edge midpoint: selecting a point must
        // continue to edit that point, while the side handle resizes the box.
        static const lv_point_precise_t points[] = {{15, 15}, {85, 65}, {150, 110}};
        lv_line_set_points(source, points, 3);
    }
    lv_obj_set_size(source, type == "barcode" ? 320 : 200, 140);
    // Some native widgets (notably Keyboard) default to bottom/center
    // alignment. Keep every fixture fully visible in the design viewport.
    lv_obj_set_align(source, LV_ALIGN_TOP_LEFT);
    lv_obj_set_pos(source, 70, 65);
    lv_obj_set_clickable(source, true);
    auto record = Serialization::ObjectSerializer::SerializeObject(source);
    lv_obj_delete(source);
    record["oid"] = 0; record["par"] = -1;
    record["base"]["name"] = "Resize 0"; record["base"]["drag"] = true;
    auto document = Fixture(); document["obj"] = json::array({record});
    return document;
}
lv_obj_t* Canvas()
{
    auto* frame = Input::WindowFromTitle("Simulator [Size:480x320]");
    Input::Require(frame, "Resize test canvas is missing");
    return lv_obj_get_child(EditorWindow::Content(frame), 0);
}
lv_obj_t* Object(int id = 0)
{
    auto* root = lv_obj_get_child(Canvas(), 0);
    auto* data = static_cast<ObjectUserData*>(lv_obj_get_user_data(root));
    Input::Require(data && data->toolTray, "Resize test object is not authored");
    for (auto* object : data->toolTray->GetPropertyWindow()->GetObjectTree()->GetObjects())
    {
        auto* metadata = static_cast<ObjectUserData*>(lv_obj_get_user_data(object));
        if (metadata && metadata->objectName == "Resize " + std::to_string(id)) return object;
    }
    throw std::runtime_error("Resize test object name is missing");
}
Geometry Read(lv_obj_t* object)
{
    lv_obj_update_layout(object);
    return {lv_obj_get_x(object), lv_obj_get_y(object), lv_obj_get_width(object), lv_obj_get_height(object)};
}
lv_area_t Bounds(lv_obj_t* object)
{
    lv_obj_update_layout(lv_screen_active());
    lv_area_t bounds{}; lv_obj_get_coords(object, &bounds);
    lv_obj_get_transformed_area(object, &bounds, LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE);
    return bounds;
}
Point Handle(lv_obj_t* object, int edges)
{
    const auto bounds = Bounds(object);
    return {float(edges & Left ? bounds.x1 + 1 : edges & Right ? bounds.x2 - 1 : (bounds.x1 + bounds.x2) / 2),
        float(edges & Top ? bounds.y1 + 1 : edges & Bottom ? bounds.y2 - 1 : (bounds.y1 + bounds.y2) / 2)};
}
Point Scale(lv_obj_t* object)
{
    Point result{1, 1};
    for (; object; object = lv_obj_get_parent(object))
    {
        result.x *= lv_obj_get_style_transform_scale_x(object, LV_PART_MAIN) / 256.0f;
        result.y *= lv_obj_get_style_transform_scale_y(object, LV_PART_MAIN) / 256.0f;
    }
    return result;
}
void Pointer(SdlSimulator& simulator, Uint32 type, Point point)
{
    SDL_Event event{}; event.type = type;
    const auto window = SDL_GetWindowID(lv_sdl_window_get_window(lv_display_get_default()));
    if (type == SDL_EVENT_MOUSE_MOTION)
    {
        event.motion.windowID = window; event.motion.x = point.x; event.motion.y = point.y;
    }
    else
    {
        event.button.windowID = window; event.button.button = SDL_BUTTON_LEFT;
        event.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN; event.button.x = point.x; event.button.y = point.y;
    }
    Input::Require(SDL_PushEvent(&event), "Cannot queue container resize pointer input");
    Input::Drain(simulator); lv_obj_update_layout(lv_screen_active());
}
void Drag(SdlSimulator& simulator, lv_obj_t* object, int edges, int dx, int dy, bool release = true)
{
    const auto start = Handle(object, edges), scale = Scale(object);
    const Point finish{start.x + dx * scale.x, start.y + dy * scale.y};
    Pointer(simulator, SDL_EVENT_MOUSE_MOTION, start);
    Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_DOWN, start);
    Pointer(simulator, SDL_EVENT_MOUSE_MOTION, finish);
    if (release) Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_UP, finish);
}
void Expect(lv_obj_t* object, Geometry expected, const std::string& context, int tolerance = 1)
{
    const auto actual = Read(object);
    Input::Require(std::abs(actual.x - expected.x) <= tolerance && std::abs(actual.y - expected.y) <= tolerance &&
        std::abs(actual.width - expected.width) <= tolerance && std::abs(actual.height - expected.height) <= tolerance,
        context + ": expected " + std::to_string(expected.x) + "," + std::to_string(expected.y) + "," +
        std::to_string(expected.width) + "x" + std::to_string(expected.height) + "; got " +
        std::to_string(actual.x) + "," + std::to_string(actual.y) + "," + std::to_string(actual.width) + "x" + std::to_string(actual.height));
}
void Install(UI& editor, SdlSimulator& simulator, json document)
{
    editor.ApplyDocument(std::move(document));
    editor.MenuAction("fit-canvas"); editor.MenuAction("zoom-reset");
    if (EditorGrid::active) EditorGrid::active->snapping = false;
    Input::Drain(simulator);
}
void Roundtrip(const json& project, Geometry expected, const std::string& type = "container")
{
    const auto binary = Serialization::Protobuf::Encode(Serialization::EntityKind::Project, "project", project);
    Input::Require(Serialization::Protobuf::Decode(binary).data == project, "Resized geometry failed Protobuf roundtrip");
#if LVSERIAL_USE_XML
    Input::Require(Serialization::Xml::Decode(Serialization::Xml::Encode(Serialization::EntityKind::Project, "project", project)).data == project,
        "Resized geometry failed XML roundtrip");
#endif
    auto* restored = Serialization::ObjectSerializer::DeserializeObject(project["obj"][0]);
    Input::Require(restored, "Resized widget could not be loaded: " + type);
    Expect(restored, expected, "Loading resized widget changed geometry: " + type);
    lv_obj_delete(restored);
}
}

void CheckContainerResize(UI& editor, SdlSimulator& simulator)
{
    const std::array<int, 8> handles{{Left, Right, Top, Bottom, Left | Top, Right | Top, Left | Bottom, Right | Bottom}};
    for (int edges : handles)
    {
        Install(editor, simulator, Fixture());
        auto* object = Object(); const auto initial = Read(object);
        const auto before = editor.ProjectDocument();
        Drag(simulator, object, edges, 24, 16);
        Geometry expected = initial;
        if (edges & Left) { expected.x += 24; expected.width -= 24; }
        if (edges & Right) expected.width += 24;
        if (edges & Top) { expected.y += 16; expected.height -= 16; }
        if (edges & Bottom) expected.height += 16;
        Expect(Object(), expected, "Container edge/corner " + std::to_string(edges));
        Input::Require(editor.SelectedObjectIds() == std::vector<int>{0}, "Resizing did not select the container");
        const auto after = editor.ProjectDocument();
        Input::Require(after != before, "Resizing did not change the saved project");
        Input::Require(editor.Undo() && editor.ProjectDocument() == before, "One undo did not restore the complete pre-resize project");
        Input::Require(editor.Redo() && editor.ProjectDocument() == after, "Resize redo did not restore geometry");
        Roundtrip(after, expected);
        auto* data = static_cast<ObjectUserData*>(lv_obj_get_user_data(Object()));
        auto* inspector = data->toolTray->GetPropertyWindow()->GetWindow();
        auto* width = Input::FindField(inspector, "Width"), *height = Input::FindField(inspector, "Height");
        Input::Require(width && height && std::stoi(lv_textarea_get_text(width)) == Read(Object()).width &&
            std::stoi(lv_textarea_get_text(height)) == Read(Object()).height, "Inspector size was not refreshed after resizing");
    }

    for (const char* type : {"page", "window", "messagebox", "tabview", "tileview"})
    {
        Install(editor, simulator, Fixture(type));
        auto initial = Read(Object()); auto expected = initial; expected.width += 24;
        Drag(simulator, Object(), Right, 24, 0);
        Expect(Object(), expected, std::string("Compound container border: ") + type);
        Input::Require(editor.Undo(), "Compound container resize was not undoable");
        Expect(Object(), initial, "Compound container resize undo");
    }

    // Every authored widget family uses the same resize affordance. Create
    // real native objects so the fixtures also cover intrinsic sizing and
    // maintained children of compound controls, images, canvases and codes.
    size_t widgetFamilies = 0;
    for (const auto& type : Serialization::ObjectSerializer::SupportedTypes())
    {
        if (type == "advancedKeyboard") continue; // Project-level setting, not a palette widget.
        Install(editor, simulator, WidgetFixture(type));
        editor.SelectObjectIds({0}); Input::Drain(simulator);
        auto initial = Read(Object());
        auto beforeWidget = editor.ProjectDocument();
        auto expectedWidget = initial;
        expectedWidget.width += 24; expectedWidget.height += 16;
        Drag(simulator, Object(), Right | Bottom, 24, 16);
        Expect(Object(), expectedWidget, "Authored widget resize: " + type);
        Input::Require(editor.SelectedObjectIds() == std::vector<int>{0}, "Resize selected an internal child of " + type);
        const auto afterWidget = editor.ProjectDocument();
        Input::Require(afterWidget != beforeWidget, "Resize was not saved for " + type);
        Input::Require(editor.Undo() && editor.ProjectDocument() == beforeWidget, "One undo did not restore widget resize: " + type);
        Input::Require(editor.Redo() && editor.ProjectDocument() == afterWidget, "Redo did not restore widget resize: " + type);
        Roundtrip(afterWidget, expectedWidget, type);
        ++widgetFamilies;
    }

    // A leaf in a compound parent's content must resize itself, including at
    // zoom, rather than moving or resizing the containing Window.
    auto nestedLabel = Fixture("window", true);
    auto labelRecord = WidgetFixture("label")["obj"][0];
    labelRecord["oid"] = 1; labelRecord["par"] = 0;
    labelRecord["base"]["name"] = "Resize 1";
    labelRecord["base"]["coords"] = {{"x", 35}, {"y", 25}, {"width", 140}, {"height", 55}};
    if (labelRecord["base"].contains("nativeStyles"))
        for (auto& style : labelRecord["base"]["nativeStyles"])
            if (style.contains("values"))
                for (const auto* key : {"x", "y", "width", "height"})
                    if (style["values"].contains(key)) style["values"][key] = labelRecord["base"]["coords"][key];
    nestedLabel["obj"][1] = labelRecord;
    Install(editor, simulator, nestedLabel); editor.SelectObjectIds({1});
    editor.MenuAction("zoom-in"); Input::Drain(simulator);
    const auto labelParent = Read(Object()); auto expectedLabel = Read(Object(1)); expectedLabel.width += 20;
    Drag(simulator, Object(1), Right, 20, 0);
    Expect(Object(1), expectedLabel, "Nested zoomed Label resize");
    Expect(Object(), labelParent, "Resizing a Label changed its parent Window");

    for (const char* type : {"button", "image", "slider", "label", "line", "textBox", "qrcode"})
    {
        auto lockedWidget = WidgetFixture(type); lockedWidget["obj"][0]["base"]["drag"] = false;
        Install(editor, simulator, lockedWidget); editor.SelectObjectIds({0}); Input::Drain(simulator);
        const auto lockedBefore = editor.ProjectDocument();
        const auto lockedGeometry = Read(Object());
        auto authoredGeometry = [](lv_obj_t* object) {
            return std::array<int32_t, 5>{{lv_obj_get_style_x(object, LV_PART_MAIN), lv_obj_get_style_y(object, LV_PART_MAIN),
                lv_obj_get_style_width(object, LV_PART_MAIN), lv_obj_get_style_height(object, LV_PART_MAIN),
                static_cast<int32_t>(lv_obj_get_style_align(object, LV_PART_MAIN))}};
        };
        const auto lockedAuthoredGeometry = authoredGeometry(Object());
        Drag(simulator, Object(), Right | Bottom, 24, 16);
        // The position lock prevents geometry edits; a native control can
        // still handle its usual pointer input (e.g. changing Slider value).
        Expect(Object(), lockedGeometry, std::string("Locked widget geometry changed: ") + type, 0);
        Input::Require(authoredGeometry(Object()) == lockedAuthoredGeometry,
            std::string("Locked widget's authored dimensions, position or alignment changed: ") + type);
        const auto lockedAfter = editor.ProjectDocument();
        Input::Require(lockedAfter["obj"][0]["base"]["coords"] == lockedBefore["obj"][0]["base"]["coords"] &&
            lockedAfter["obj"][0]["base"]["drag"] == false,
            std::string("Locked widget's saved geometry or lock changed: ") + type);
        if (std::string(type) == "line")
            Input::Require(lockedAfter["obj"][0]["line"]["points"] == lockedBefore["obj"][0]["line"]["points"],
                "Locked Line's vertices changed during a resize attempt");
    }

    // Thin widgets retain their untouched dimension. Resizing a Line's frame
    // scales pixel vertices, while percentages remain relative coordinates.
    auto thinLine = WidgetFixture("line");
    thinLine["obj"][0]["base"]["coords"]["height"] = 4;
    thinLine["obj"][0]["line"]["points"] = json::array({
        json::array({15, 1}), json::array({LV_PCT(50), 2}), json::array({150, LV_PCT(50)})});
    // Native style snapshots hold the actual geometry as well as coords.
    if (thinLine["obj"][0]["base"].contains("nativeStyles"))
        for (auto& style : thinLine["obj"][0]["base"]["nativeStyles"])
            if (style.contains("values") && style["values"].contains("height")) style["values"]["height"] = 4;
    Install(editor, simulator, thinLine); editor.SelectObjectIds({0}); Input::Drain(simulator);
    const auto thinBefore = editor.ProjectDocument(); const auto thinGeometry = Read(Object());
    Input::Require(thinGeometry.height == 4, "Thin line fixture lost its requested height");
    auto widerLine = thinGeometry; widerLine.width += 24;
    Drag(simulator, Object(), Right, 24, 0);
    Expect(Object(), widerLine, "Width-only resize changed a thin Line's height");
    const auto thinAfter = editor.ProjectDocument();
    const auto& scaledPoints = thinAfter["obj"][0]["line"]["points"];
    const auto& originalPoints = thinBefore["obj"][0]["line"]["points"];
    Input::Require(scaledPoints.size() == originalPoints.size(), "Resizing a Line changed its vertex count");
    for (size_t index = 0; index < originalPoints.size(); ++index) {
        const auto originalX = originalPoints[index][0].get<int32_t>();
        const auto expectedX = LV_COORD_IS_PCT(originalX) ? originalX :
            static_cast<int32_t>(std::lround(double(originalX) * widerLine.width / thinGeometry.width));
        Input::Require(scaledPoints[index][0] == expectedX && scaledPoints[index][1] == originalPoints[index][1],
            "Width-only Line resize did not scale pixels and preserve percentages/Y values");
    }
    Input::Require(editor.Undo() && editor.ProjectDocument() == thinBefore, "Line resize undo did not restore points and geometry");
    Input::Require(editor.Redo() && editor.ProjectDocument() == thinAfter, "Line resize redo did not restore points and geometry");
    const auto lineCancelStart = Handle(Object(), Right), lineCancelScale = Scale(Object());
    Drag(simulator, Object(), Right, 18, 0, false);
    Input::Key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, simulator);
    Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_UP, {lineCancelStart.x + 18 * lineCancelScale.x, lineCancelStart.y});
    Input::Require(editor.ProjectDocument() == thinAfter, "Cancelling Line resize did not restore points and geometry");

    Install(editor, simulator, Fixture("window", true));
    auto parent = Read(Object()), child = Read(Object(1));
    editor.MenuAction("zoom-in"); editor.MenuAction("zoom-in"); Input::Drain(simulator);
    Drag(simulator, Object(1), Right | Bottom, 20, 12);
    auto expectedChild = child; expectedChild.width += 20; expectedChild.height += 12;
    Expect(Object(1), expectedChild, "Zoomed nested container resize");
    Expect(Object(), parent, "Resizing a nested container changed its Window parent");
    Input::Require(editor.Undo(), "Nested resize has no undo step");
    Expect(Object(1), child, "Nested resize undo");
    editor.SelectObjectIds({1});
    auto expectedParent = parent; expectedParent.width += 20;
    Drag(simulator, Object(), Right, 20, 0);
    Expect(Object(), expectedParent, "Window content border did not resize its authored owner");
    Input::Require(editor.SelectedObjectIds() == std::vector<int>{0}, "Internal Window content captured resize selection");

    auto locked = Fixture(); locked["obj"][0]["base"]["drag"] = false;
    Install(editor, simulator, locked); auto before = editor.ProjectDocument();
    Drag(simulator, Object(), Right | Bottom, 30, 20);
    Input::Require(editor.ProjectDocument() == before, "A locked container was resized");

    Install(editor, simulator, Fixture()); before = editor.ProjectDocument();
    const auto edge = Handle(Object(), Right);
    Pointer(simulator, SDL_EVENT_MOUSE_MOTION, edge); Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_DOWN, edge);
    Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_UP, edge);
    Input::Require(editor.ProjectDocument() == before, "Clicking a resize edge without dragging changed the project");
    const auto cancelPoint = Handle(Object(), Left | Top), cancelScale = Scale(Object());
    Drag(simulator, Object(), Left | Top, 25, 15, false);
    Input::Require(editor.ProjectDocument() != before, "Resize did not change geometry before cancellation");
    Input::Key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, simulator);
    Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_UP, {cancelPoint.x + 25 * cancelScale.x, cancelPoint.y + 15 * cancelScale.y});
    Input::Require(editor.ProjectDocument() == before, "Escape did not restore the complete pre-resize geometry");

    Install(editor, simulator, Fixture());
    lv_obj_align(Object(), LV_ALIGN_CENTER, -20, -25); Input::Drain(simulator);
    before = editor.ProjectDocument();
    Drag(simulator, Object(), Right, 0, 24);
    Input::Require(editor.ProjectDocument() == before, "Dragging along a vertical edge changed geometry or its alignment styles");
    Drag(simulator, Object(), Bottom, 24, 0);
    Input::Require(editor.ProjectDocument() == before, "Dragging along a horizontal edge changed geometry or its alignment styles");

    auto clipped = Fixture("container", true);
    clipped["obj"][0]["base"]["coords"] = {{"x", 40}, {"y", 35}, {"width", 240}, {"height", 180}};
    clipped["obj"][1]["base"]["coords"] = {{"x", 160}, {"y", 25}, {"width", 120}, {"height", 80}};
    Install(editor, simulator, clipped); editor.SelectObjectIds({1});
    const auto clipParent = Bounds(Object()), clipChild = Bounds(Object(1));
    Input::Require(clipChild.x1 < clipParent.x2 && clipChild.x2 > clipParent.x2,
        "Selected clipped-child fixture is not partially visible");
    before = editor.ProjectDocument();
    Drag(simulator, Object(1), Right, 24, 0);
    Input::Require(editor.ProjectDocument() == before, "A selected child's clipped border was resized through its parent");

    Install(editor, simulator, Fixture());
    const auto replaceStart = Handle(Object(), Right), replaceScale = Scale(Object());
    Drag(simulator, Object(), Right, 24, 0, false);
    auto replacement = Fixture("page");
    replacement["obj"][0]["base"]["coords"] = {{"x", 35}, {"y", 45}, {"width", 160}, {"height", 110}};
    editor.ApplyDocument(replacement); Input::Drain(simulator);
    Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_UP, {replaceStart.x + 24 * replaceScale.x, replaceStart.y});
    before = editor.ProjectDocument();
    auto replacementSize = Read(Object()); replacementSize.height += 18;
    Drag(simulator, Object(), Bottom, 0, 18);
    Expect(Object(), replacementSize, "Resizing after direct document replacement");
    const auto replacementAfter = editor.ProjectDocument();
    Input::Require(editor.Undo() && editor.ProjectDocument() == before,
        "Replacing a document during resize left history open and merged the next geometry edit");
    Input::Require(editor.Redo() && editor.ProjectDocument() == replacementAfter,
        "Resizing after document replacement lost its separate redo step");

    Install(editor, simulator, Fixture());
    const auto initial = Read(Object());
    Drag(simulator, Object(), Left | Top, 500, 500);
    const auto minimum = Read(Object());
    Input::Require(minimum.width > 0 && minimum.height > 0 && minimum.x + minimum.width == initial.x + initial.width &&
        minimum.y + minimum.height == initial.y + initial.height, "Dragging past the opposite corner inverted the container or moved its fixed edges");

    Install(editor, simulator, Fixture("container", true));
    auto* layoutParent = Object(); lv_obj_set_flex_flow(layoutParent, LV_FLEX_FLOW_ROW); Input::Drain(simulator);
    Input::Require(lv_obj_is_layout_positioned(Object(1)), "Resize layout fixture is not managed by its parent");
    auto layoutChild = Read(Object(1)); auto layoutExpected = layoutChild; layoutExpected.width += 20;
    Drag(simulator, Object(1), Right, 20, 0);
    Expect(Object(1), layoutExpected, "Layout-managed container size cannot be changed independently of position");

    Install(editor, simulator, Fixture());
    Pointer(simulator, SDL_EVENT_MOUSE_MOTION, {10, 10}); auto* defaultCursor = SDL_GetCursor();
    auto* cursorSupport = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_EW_RESIZE);
    const bool systemCursors = cursorSupport != nullptr;
    if (cursorSupport) SDL_DestroyCursor(cursorSupport);
    if (systemCursors)
    {
        std::array<SDL_Cursor*, 8> cursors{};
        for (size_t i = 0; i < handles.size(); ++i)
        {
            Pointer(simulator, SDL_EVENT_MOUSE_MOTION, Handle(Object(), handles[i])); cursors[i] = SDL_GetCursor();
            Input::Require(cursors[i] && cursors[i] != defaultCursor, "A resize edge did not select a system resize cursor");
        }
        Input::Require(cursors[0] == cursors[1] && cursors[2] == cursors[3] && cursors[4] == cursors[7] && cursors[5] == cursors[6] &&
            cursors[0] != cursors[2] && cursors[4] != cursors[5] && cursors[0] != cursors[4] && cursors[2] != cursors[5],
            "Resize cursors did not distinguish horizontal, vertical and both diagonal directions");
        Pointer(simulator, SDL_EVENT_MOUSE_MOTION, {10, 10});
        Input::Require(SDL_GetCursor() == defaultCursor, "Resize cursor remained active outside the canvas");
    }

    before = editor.ProjectDocument(); editor.MenuAction("about"); Input::Drain(simulator);
    Drag(simulator, Object(), Right, 24, 0);
    Input::Require(editor.ProjectDocument() == before, "A modal dialog allowed resizing the underlying design");
    auto* about = Input::WindowFromTitle("About PanelForge Studio"); Input::Require(about, "Resize modal fixture did not open");
    auto* close = EditorWindow::CloseButton(about); Input::Require(close, "Resize modal fixture has no close button");
    lv_obj_send_event(close, LV_EVENT_CLICKED, nullptr); Input::Drain(simulator);
    editor.MenuAction("run-toggle"); Input::Drain(simulator); Input::Require(editor.Running(), "Resize test could not enter F6 preview");
    auto image = Bounds(editor.RunImage());
    Point runtimeEdge{float(image.x1 + 269), float(image.y1 + 135)};
    Pointer(simulator, SDL_EVENT_MOUSE_MOTION, runtimeEdge); Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_DOWN, runtimeEdge);
    Pointer(simulator, SDL_EVENT_MOUSE_MOTION, {runtimeEdge.x + 24, runtimeEdge.y});
    Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_UP, {runtimeEdge.x + 24, runtimeEdge.y});
    Input::Require(editor.ProjectDocument() == before, "F6 runtime input resized the authored design");
    editor.MenuAction("run-stop"); Input::Drain(simulator);
    std::cout << widgetFamilies << " authored widget families resized; edges/corners, compound ownership, zoom, locks, layout sizing, cancellation, inspector, persistence, undo and preview isolation passed\n";
}
