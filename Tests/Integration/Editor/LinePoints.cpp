#include "LinePoints.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include <Serialization/BasicWidgets.h>
#include <Serialization/Protobuf.h>
#include <Serialization/Xml.h>
#include <iostream>
#include <cmath>

namespace {
namespace Input = EditorInputTest;
json Fixture(bool inverted = false)
{
    return {{"canvas", {{"width", 480}, {"height", 320}}}, {"variables", json::array()}, {"obj", json::array({
        {{"oid", 0}, {"par", -1}, {"base", {{"name", "Editable line"}, {"drag", true},
            {"coords", {{"x", 55}, {"y", 50}, {"width", 180}, {"height", 100}}}}},
         {"line", {{"points", json::array({{10, 10}, {80, 50}, {150, 20}})}, {"invertY", inverted}}}}})}};
}
lv_obj_t* Object()
{
    auto* window = Input::WindowFromTitle("Simulator [Size:480x320]"); Input::Require(window, "Line test preview missing");
    return lv_obj_get_child(lv_obj_get_child(EditorWindow::Content(window), 0), 0);
}
PropertyWindow* Properties() { return static_cast<ObjectUserData*>(lv_obj_get_user_data(Object()))->toolTray->GetPropertyWindow(); }
void Install(UI& editor, SdlSimulator& simulator, bool inverted = false)
{
    editor.ApplyDocument(Fixture(inverted)); editor.MenuAction("fit-canvas"); editor.MenuAction("zoom-reset");
    editor.SelectObjectIds({0}); Input::Drain(simulator);
}
lv_point_t Point(size_t index)
{
    auto* object = Object(); lv_obj_update_layout(object); lv_area_t area{}; lv_obj_get_coords(object, &area);
    const auto vertex = lv_line_get_points(object)[index];
    const int vx = LV_COORD_IS_PCT(static_cast<int>(vertex.x)) ? lv_obj_get_width(object) * LV_COORD_GET_PCT(static_cast<int>(vertex.x)) / 100 : static_cast<int>(vertex.x);
    const int vy = LV_COORD_IS_PCT(static_cast<int>(vertex.y)) ? lv_obj_get_height(object) * LV_COORD_GET_PCT(static_cast<int>(vertex.y)) / 100 : static_cast<int>(vertex.y);
    lv_point_t result{area.x1 + vx, area.y1 + (lv_line_get_y_invert(object) ? lv_obj_get_height(object) - vy : vy)};
    lv_obj_transform_point(object, &result, LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE); return result;
}
void Pointer(SdlSimulator& simulator, Uint32 type, float x, float y)
{
    SDL_Event event{}; event.type = type;
    const auto id = SDL_GetWindowID(lv_sdl_window_get_window(lv_display_get_default()));
    if (type == SDL_EVENT_MOUSE_MOTION) { event.motion.windowID = id; event.motion.x = x; event.motion.y = y; }
    else { event.button.windowID = id; event.button.button = SDL_BUTTON_LEFT; event.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN; event.button.x = x; event.button.y = y; }
    Input::Require(SDL_PushEvent(&event), "Cannot queue line point input"); Input::Drain(simulator);
}
lv_point_t Drag(SdlSimulator& simulator, size_t index, int dx, int dy, bool release = true)
{
    auto start = Point(index); double sx = 1, sy = 1;
    for (auto* parent = Object(); parent; parent = lv_obj_get_parent(parent)) { sx *= lv_obj_get_style_transform_scale_x(parent, LV_PART_MAIN) / 256.0; sy *= lv_obj_get_style_transform_scale_y(parent, LV_PART_MAIN) / 256.0; }
    lv_point_t finish{start.x + static_cast<int>(std::lround(dx * sx)), start.y + static_cast<int>(std::lround(dy * sy))};
    Pointer(simulator, SDL_EVENT_MOUSE_MOTION, float(start.x), float(start.y));
    Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_DOWN, float(start.x), float(start.y));
    Pointer(simulator, SDL_EVENT_MOUSE_MOTION, float(finish.x), float(finish.y));
    if (release) Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_UP, float(finish.x), float(finish.y));
    return finish;
}
void ClickText(lv_obj_t* root, const char* caption, SdlSimulator& simulator)
{
    auto* label = Input::FindLabel(root, caption); Input::Require(label, std::string("Missing line action: ") + caption);
    Input::Click(Input::ParentButton(label), simulator); Input::Drain(simulator);
}
}

void CheckLinePoints(UI& editor, SdlSimulator& simulator)
{
    Install(editor, simulator);
    auto* body = Properties()->ObjectPropWin()->GetWindow();
    auto* x = Input::FindPlaceholder(body, "X"); auto* y = Input::FindPlaceholder(body, "Y");
    Input::Require(x && y, "Line has no point coordinate fields");
    Input::Replace(x, "25", simulator); Input::Replace(y, "35", simulator);
    Input::Require(editor.ProjectDocument()["obj"][0]["line"]["points"][0] == json::array({25, 35}), "Point coordinate typing was not applied");
    const auto beforeInvalid = editor.ProjectDocument(); lv_textarea_set_text(x, "-"); Input::Drain(simulator);
    Input::Require(editor.ProjectDocument() == beforeInvalid, "Incomplete line coordinate changed the project");
#if !LV_USE_FLOAT
    lv_textarea_set_text(x, "1.5"); Input::Drain(simulator);
    Input::Require(editor.ProjectDocument() == beforeInvalid, "Fractional input was silently truncated in an integer-coordinate build");
#endif
    Input::Replace(x, "50%", simulator);
    Input::Require(LV_COORD_GET_PCT(editor.ProjectDocument()["obj"][0]["line"]["points"][0][0].get<int>()) == 50, "Percent point coordinate did not persist");
    ClickText(body, "Add point", simulator);
    Input::Require(lv_line_get_point_count(Object()) == 4, "Add point did not extend the line");
    body = Properties()->ObjectPropWin()->GetWindow();
    auto* firstX = Input::FindPlaceholder(body, "X");
    auto* firstRow = lv_obj_get_parent(firstX);
    ClickText(firstRow, LV_SYMBOL_DOWN, simulator);
    Input::Require(editor.ProjectDocument()["obj"][0]["line"]["points"][0] == json::array({80, 50}), "Reordering points did not move the complete point");
    body = Properties()->ObjectPropWin()->GetWindow(); firstRow = lv_obj_get_parent(Input::FindPlaceholder(body, "X"));
    ClickText(firstRow, LV_SYMBOL_CLOSE, simulator);
    Input::Require(lv_line_get_point_count(Object()) == 3, "Remove point failed");

    Install(editor, simulator); auto before = editor.ProjectDocument();
    Drag(simulator, 1, 20, 10);
    auto after = editor.ProjectDocument();
    Input::Require(after["obj"][0]["line"]["points"][1] == json::array({100, 60}), "Canvas handle did not move the selected point");
    Input::Require(after["obj"][0]["line"]["points"][0] == before["obj"][0]["line"]["points"][0], "Dragging a point changed another point");
    Input::Require(editor.Undo() && editor.ProjectDocument() == before, "Line point drag was not a single undo step");
    Input::Require(editor.Redo() && editor.ProjectDocument() == after, "Line point redo lost the edited geometry");
    const auto encoded = Serialization::Protobuf::Encode(Serialization::EntityKind::Project, "project", after);
    Input::Require(Serialization::Protobuf::Decode(encoded).data == after, "Line points failed Protobuf roundtrip");
#if LVSERIAL_USE_XML
    Input::Require(Serialization::Xml::Decode(Serialization::Xml::Encode(Serialization::EntityKind::Project, "project", after)).data == after, "Line points failed XML roundtrip");
#endif
    editor.ApplyDocument(after); editor.SelectObjectIds({0}); Input::Drain(simulator);
    Input::Require(lv_line_get_points(Object())[1].x == 100 && lv_line_get_points(Object())[1].y == 60, "Reloaded line point differs");
    before = editor.ProjectDocument(); auto release = Drag(simulator, 2, 15, 10, false);
    Input::Key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, simulator);
    Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_UP, float(release.x), float(release.y));
    Input::Require(editor.ProjectDocument() == before, "Escape did not restore points and geometry");

    Install(editor, simulator, true); editor.MenuAction("zoom-in"); Input::Drain(simulator);
    const auto fixed = Point(0); Drag(simulator, 1, 120, -100);
    Input::Require(editor.ProjectDocument()["obj"][0]["line"]["points"][1] == json::array({200, 150}), "Zoomed inverted line point did not follow the pointer");
    const auto stillFixed = Point(0);
    Input::Require(std::abs(fixed.x - stillFixed.x) <= 1 && std::abs(fixed.y - stillFixed.y) <= 1, "Growing an inverted line moved its other vertices");
    auto percent = Fixture(); percent["obj"][0]["base"]["coords"]["width"] = 150;
    percent["obj"][0]["line"]["points"][1] = json::array({LV_PCT(33), LV_PCT(50)});
    editor.ApplyDocument(percent); editor.SelectObjectIds({0}); Input::Drain(simulator);
    Drag(simulator, 1, 20, 10);
    Input::Require(editor.ProjectDocument()["obj"][0]["line"]["points"][1] == json::array({69, 60}), "Dragging percentage points did not follow LVGL's rendered integer position");
    auto negative = Fixture(); negative["obj"][0]["line"]["points"][0] = json::array({-10, 20});
    editor.ApplyDocument(negative); editor.SelectObjectIds({0}); Input::Drain(simulator); Drag(simulator, 0, 5, 5);
    Input::Require(editor.ProjectDocument()["obj"][0]["line"]["points"][0] == json::array({-5, 25}), "Dragging an existing negative vertex jumped to zero");
    Install(editor, simulator); auto locked = editor.ProjectDocument(); locked["obj"][0]["base"]["drag"] = false;
    editor.ApplyDocument(locked); editor.SelectObjectIds({0}); Input::Drain(simulator); before = editor.ProjectDocument(); Drag(simulator, 1, 20, 20);
    Input::Require(editor.ProjectDocument() == before, "Locked line allowed point dragging");
    std::cout << "Line point list typing/add/reorder/remove, percent coordinates, canvas handles, zoom/inversion, persistence, undo and cancellation passed\n";
}
