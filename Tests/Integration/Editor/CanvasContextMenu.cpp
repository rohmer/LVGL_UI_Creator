#include "CanvasContextMenu.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>

namespace {
namespace Input = EditorInputTest;
struct Point { float x, y; };
json Widget(int oid, const char* name, int x, int y, int width, int height, int parent = -1)
{
    return {{"oid", oid}, {"par", parent}, {"base", {{"name", name}, {"drag", true}, {"click", true},
        {"flags", {{"press_lock", true}}}, {"coords", {{"x", x}, {"y", y}, {"width", width}, {"height", height}}}}}};
}
json Fixture()
{
    auto first = Widget(0, "First", 20, 30, 60, 36); first["button"] = {{"text", "First"}};
    auto second = Widget(1, "Second", 160, 100, 60, 36); second["button"] = {{"text", "Second"}};
    auto third = Widget(2, "Third", 350, 180, 60, 36); third["button"] = {{"text", "Third"}};
    auto container = Widget(3, "Container", 250, 240, 195, 70);
    auto child = Widget(4, "Nested label", 15, 8, 90, 34, 3); child["text"] = "Nested label";
    return {{"formatVersion", 2}, {"canvas", {{"width", 480}, {"height", 320}}},
        {"variables", json::array()}, {"obj", json::array({first, second, third, container, child})}};
}
lv_obj_t* Frame()
{
    auto* frame = Input::WindowFromTitle("Simulator [Size:480x320]");
    Input::Require(frame, "Canvas context-menu frame is missing"); return frame;
}
lv_obj_t* Surface() { return lv_obj_get_child(EditorWindow::Content(Frame()), 0); }
lv_obj_t* Object(size_t index)
{
    auto* first = lv_obj_get_child(Surface(), 0);
    auto* data = first ? static_cast<ObjectUserData*>(lv_obj_get_user_data(first)) : nullptr;
    Input::Require(data && data->toolTray, "Canvas context-menu fixture has no authored objects");
    return data->toolTray->GetPropertyWindow()->GetObjectTree()->GetObjects().at(index);
}
lv_area_t Bounds(lv_obj_t* object)
{
    lv_obj_update_layout(lv_screen_active()); lv_obj_update_layout(lv_layer_top());
    lv_area_t area{}; lv_obj_get_coords(object, &area);
    lv_obj_get_transformed_area(object, &area, LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE); return area;
}
Point Center(lv_obj_t* object)
{
    const auto area = Bounds(object); return {float((area.x1 + area.x2) / 2), float((area.y1 + area.y2) / 2)};
}
Point ScreenPoint(int x, int y)
{
    lv_area_t area{}; lv_obj_get_coords(Surface(), &area);
    lv_point_t point{area.x1 + x, area.y1 + y};
    lv_obj_transform_point(Surface(), &point, LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE);
    return {float(point.x), float(point.y)};
}
void Pointer(SdlSimulator& simulator, Uint32 type, Point point, Uint8 button)
{
    SDL_Event event{}; event.type = type;
    const auto window = SDL_GetWindowID(lv_sdl_window_get_window(lv_display_get_default()));
    if (type == SDL_EVENT_MOUSE_MOTION) {
        event.motion.windowID = window; event.motion.x = point.x; event.motion.y = point.y;
    } else {
        event.button.windowID = window; event.button.button = button; event.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        event.button.x = point.x; event.button.y = point.y;
    }
    Input::Require(SDL_PushEvent(&event), "Cannot queue canvas context-menu pointer input"); Input::Drain(simulator);
}
void Click(SdlSimulator& simulator, Point point, Uint8 button = SDL_BUTTON_RIGHT)
{
    Pointer(simulator, SDL_EVENT_MOUSE_MOTION, point, button);
    Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_DOWN, point, button);
    Pointer(simulator, SDL_EVENT_MOUSE_BUTTON_UP, point, button);
}
lv_obj_t* Command(const char* caption)
{
    auto* label = Input::FindLabel(lv_layer_top(), caption);
    return label ? Input::ParentButton(label) : nullptr;
}
bool Open() { return Command("Align") && Command("Distribute"); }
void Closed() { Input::Require(!Open() && lv_obj_get_child_count(lv_layer_top()) == 0, "Canvas context menu did not close"); }
void Disabled(const char* caption, bool disabled)
{
    auto* command = Command(caption);
    Input::Require(command && lv_obj_is_disabled(command) == disabled, std::string("Incorrect context action availability: ") + caption);
}
void Choose(SdlSimulator& simulator, const char* caption)
{
    auto* command = Command(caption);
    Input::Require(command && !lv_obj_is_disabled(command), std::string("Missing enabled canvas context action: ") + caption);
    Input::Click(command, simulator); Input::Drain(simulator);
}
void PopupBounds(unsigned minimumPanels = 1)
{
    Input::Require(Open(), "Canvas context menu did not open");
    auto* popup = lv_obj_get_child(lv_layer_top(), -1); unsigned panels = 0;
    const int width = lv_display_get_horizontal_resolution(nullptr), height = lv_display_get_vertical_resolution(nullptr);
    for (uint32_t i = 0; i < lv_obj_get_child_count(popup); ++i) {
        auto* panel = lv_obj_get_child(popup, i); if (lv_obj_is_hidden(panel)) continue;
        const auto area = Bounds(panel);
        Input::Require(area.x1 >= 0 && area.x2 < width && area.y1 >= 4 && area.y2 < height,
            "Canvas context popup or flyout is outside the display"); ++panels;
    }
    Input::Require(panels >= minimumPanels, "Canvas context menu did not show the expected flyout");
}
void StableOpen(UI& editor, SdlSimulator& simulator, Point point, const std::vector<int>& selection)
{
    const auto before = editor.ProjectDocument(); const bool dirty = editor.Dirty();
    Click(simulator, point); Input::Require(Open(), "Physical canvas right-click did not open Align/Distribute");
    Input::Require(editor.SelectedObjectIds() == selection, "Canvas right-click did not preserve/select the expected widgets");
    Input::Require(bool(Command("Undock to screen")) == editor.CanUndockSelection(),
        "Context Undock must appear only for eligible docked selections");
    Input::Require(editor.ProjectDocument() == before && editor.Dirty() == dirty,
        "Opening the canvas context menu moved widgets or dirtied the project"); PopupBounds();
}
void Escape(SdlSimulator& simulator) { Input::Key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, simulator); }
void Install(UI& editor, SdlSimulator& simulator, const json& document)
{
    editor.MenuAction("dismiss");
    const auto path = std::filesystem::absolute(std::filesystem::current_path() / "canvas-context-menu-tests" / "fixture.json");
    std::filesystem::create_directories(path.parent_path());
    { std::ofstream file(path); file << document.dump(2); Input::Require(bool(file), "Cannot save clean canvas context-menu fixture"); }
    editor.MenuAction("recent:" + path.u8string()); editor.MenuAction("fit-canvas"); editor.MenuAction("zoom-reset");
    editor.SelectObjectIds({}); Input::Drain(simulator);
    Input::Require(!editor.Dirty(), "Canvas context-menu fixture was not loaded cleanly");
}
void History(UI& editor, const json& before, const json& after)
{
    Input::Require(after != before, "Canvas layout action did not change the authored geometry");
    Input::Require(editor.Undo() && editor.ProjectDocument() == before, "Canvas layout action did not Undo exactly");
    Input::Require(editor.Redo() && editor.ProjectDocument() == after, "Canvas layout action did not Redo exactly");
}
}

void CheckCanvasContextMenu(UI& editor, SdlSimulator& simulator, const std::filesystem::path& capture)
{
    std::cout << "Canvas context menu: selection, eligibility, alignment and distribution" << std::endl;
    Install(editor, simulator, Fixture());
    StableOpen(editor, simulator, ScreenPoint(470, 300), {}); Disabled("Align", true); Disabled("Distribute", true);
    Escape(simulator); Closed();
    editor.SelectObjectIds({0, 1});
    StableOpen(editor, simulator, Center(Object(2)), {2}); Disabled("Align", true); Disabled("Distribute", true);
    Escape(simulator); Closed();

    editor.SelectObjectIds({0, 1});
    const auto beforeAlign = editor.ProjectDocument();
    StableOpen(editor, simulator, Center(Object(0)), {0, 1}); Disabled("Align", false); Disabled("Distribute", true);
    Choose(simulator, "Align"); PopupBounds(2); Choose(simulator, "Left"); Closed();
    Input::Require(lv_obj_get_x(Object(0)) == lv_obj_get_x(Object(1)), "Canvas Align > Left did not align the selected widgets");
    History(editor, beforeAlign, editor.ProjectDocument());
    editor.SelectObjectIds({0, 1, 2});
    const auto beforeDistribute = editor.ProjectDocument();
    StableOpen(editor, simulator, ScreenPoint(120, 75), {0, 1, 2}); Disabled("Distribute", false);
    Choose(simulator, "Distribute"); PopupBounds(2); Choose(simulator, "Horizontally"); Closed();
    const int firstGap = lv_obj_get_x(Object(1)) - lv_obj_get_x(Object(0)) - lv_obj_get_width(Object(0));
    const int secondGap = lv_obj_get_x(Object(2)) - lv_obj_get_x(Object(1)) - lv_obj_get_width(Object(1));
    Input::Require(std::abs(firstGap - secondGap) <= 1, "Canvas Distribute > Horizontally did not produce equal gaps");
    History(editor, beforeDistribute, editor.ProjectDocument());

    editor.SelectObjectIds({0, 1, 2}); StableOpen(editor, simulator, ScreenPoint(470, 300), {0, 1, 2});
    Choose(simulator, "Align"); Escape(simulator); Input::Require(Open() && !Command("Left"), "Escape did not return from Align to the context root");
    Escape(simulator); Closed();
    editor.SelectObjectIds({0, 3}); StableOpen(editor, simulator, Center(Object(4)), {0, 3});
    Escape(simulator); Closed();

    std::cout << "Canvas context menu: conditional Undock, selected groups and descendants" << std::endl;
    auto docked = Fixture();
    docked["obj"].push_back(Widget(5, "Nested group", 112, 4, 48, 40, 3));
    auto grandchild = Widget(6, "Group child", 2, 2, 25, 18, 5); grandchild["text"] = "Child";
    docked["obj"].push_back(grandchild);
    Install(editor, simulator, docked);
    const std::vector<int> dockedSelection{0, 4, 5, 6};
    editor.SelectObjectIds(dockedSelection);
    const auto beforeUndock = editor.ProjectDocument();
    const auto firstBounds = Bounds(Object(4)), groupBounds = Bounds(Object(5)), childBounds = Bounds(Object(6));
    StableOpen(editor, simulator, Center(Object(4)), dockedSelection);
    Disabled("Undock to screen", false); Disabled("Distribute", true);
    Choose(simulator, "Undock to screen"); Closed();
    Input::Require(lv_obj_get_parent(Object(0)) == Surface() && lv_obj_get_parent(Object(4)) == Surface() &&
        lv_obj_get_parent(Object(5)) == Surface() && lv_obj_get_parent(Object(6)) == Object(5),
        "Context Undock changed a selected screen root or detached a group's descendant");
    const auto sameBounds = [](const lv_area_t& before, const lv_area_t& after) {
        return std::abs(before.x1 - after.x1) <= 1 && std::abs(before.y1 - after.y1) <= 1 &&
            std::abs(before.x2 - after.x2) <= 1 && std::abs(before.y2 - after.y2) <= 1;
    };
    Input::Require(sameBounds(firstBounds, Bounds(Object(4))) && sameBounds(groupBounds, Bounds(Object(5))) &&
        sameBounds(childBounds, Bounds(Object(6))), "Context Undock moved a selected widget or its descendant");
    const auto afterUndock = editor.ProjectDocument();
    Input::Require(afterUndock != beforeUndock && editor.SelectedObjectIds() == dockedSelection,
        "Context Undock did not preserve the selected group");
    StableOpen(editor, simulator, Center(Object(4)), dockedSelection);
    Input::Require(!Command("Undock to screen"), "Context Undock remains visible after detaching all selection roots");
    Escape(simulator); Closed();
    Input::Require(editor.Undo() && editor.ProjectDocument() == beforeUndock && editor.SelectedObjectIds() == dockedSelection,
        "Context group Undock did not Undo the hierarchy and selection exactly");
    Input::Require(editor.Redo() && editor.ProjectDocument() == afterUndock && editor.SelectedObjectIds() == dockedSelection,
        "Context group Undock did not Redo the hierarchy and selection exactly");

    auto constrained = Fixture(); constrained["obj"][2]["base"]["dragDir"] = 1;
    Install(editor, simulator, constrained); editor.SelectObjectIds({0, 1, 2});
    StableOpen(editor, simulator, Center(Object(0)), {0, 1, 2}); Choose(simulator, "Distribute");
    Disabled("Horizontally", false); Disabled("Vertically", true); Escape(simulator); Escape(simulator); Closed();
    for (auto& object : constrained["obj"]) object["base"]["drag"] = false;
    Install(editor, simulator, constrained); editor.SelectObjectIds({0, 1, 2});
    StableOpen(editor, simulator, Center(Object(1)), {0, 1, 2}); Disabled("Align", true); Disabled("Distribute", true);
    Escape(simulator); Closed();

    std::cout << "Canvas context menu: dismissal, bounds, inspector and Run isolation" << std::endl;
    Install(editor, simulator, Fixture()); editor.SelectObjectIds({0});
    {
        EditorEdit::Scope edit;
        const auto before = editor.ProjectDocument();
        Click(simulator, Center(Object(2))); Closed();
        Input::Require(editor.SelectedObjectIds() == std::vector<int>{0} && editor.ProjectDocument() == before,
            "Right-click during an active widget edit changed selection or geometry");
    }
    editor.SelectObjectIds({0, 1, 2});
    StableOpen(editor, simulator, Center(Object(0)), {0, 1, 2});
    Click(simulator, {5, 60}, SDL_BUTTON_LEFT); Closed();
    StableOpen(editor, simulator, Center(Object(0)), {0, 1, 2});
    Click(simulator, Center(Object(1))); Closed();

    auto* viewport = lv_obj_get_parent(Frame());
    const int x = lv_obj_get_x(viewport), y = lv_obj_get_y(viewport), width = lv_obj_get_width(viewport), height = lv_obj_get_height(viewport);
    const int index = lv_obj_get_index(viewport);
    const int displayWidth = lv_display_get_horizontal_resolution(nullptr), displayHeight = lv_display_get_vertical_resolution(nullptr);
    lv_obj_set_pos(viewport, 4, 40); lv_obj_set_size(viewport, displayWidth - 8, displayHeight - 44); lv_obj_move_foreground(viewport);
    Input::Drain(simulator);
    StableOpen(editor, simulator, {float(displayWidth - 6), float(displayHeight - 6)}, {0, 1, 2});
    Choose(simulator, "Align"); PopupBounds(2); Escape(simulator); Escape(simulator); Closed();
    lv_obj_set_pos(viewport, x, y); lv_obj_set_size(viewport, width, height); lv_obj_move_to_index(viewport, index); Input::Drain(simulator);

    const auto authored = editor.ProjectDocument();
    auto* inspector = Input::WindowFromTitle("Properties"); Input::Require(inspector, "Canvas context test inspector is missing");
    Click(simulator, Center(EditorWindow::Header(inspector))); Closed();
    Click(simulator, Center(EditorWindow::Header(Frame()))); Closed();
    Input::Require(editor.ProjectDocument() == authored && !editor.Dirty(), "Outside-canvas right-click changed the authored project");
    editor.MenuAction("preferences"); Input::Drain(simulator);
    Input::Require(Input::WindowFromTitle("Workspace preferences"), "Canvas context modal-isolation fixture did not open");
    Click(simulator, ScreenPoint(470, 300)); Input::Require(!Open(), "Canvas context opened behind a modal dialog");
    editor.MenuAction("cancel-file"); Input::Drain(simulator); Closed();
    editor.MenuAction("run-toggle"); Input::Require(editor.Running() && editor.RunImage(), "Canvas context Run-isolation fixture did not start");
    Click(simulator, Center(editor.RunImage())); Input::Require(!Open(), "Canvas context menu opened in Run mode");
    editor.MenuAction("run-stop"); Input::Drain(simulator); Closed();
    Input::Require(editor.ProjectDocument() == authored && !editor.Dirty(), "Context menus or Run isolation dirtied the project");
    if (!capture.empty()) {
        editor.SelectObjectIds({0, 1, 2}); StableOpen(editor, simulator, Center(Object(0)), {0, 1, 2}); Choose(simulator, "Align");
        const auto path = std::filesystem::absolute(capture); std::filesystem::create_directories(path.parent_path());
        auto* renderer = static_cast<SDL_Renderer*>(lv_sdl_window_get_renderer(lv_display_get_default()));
        auto* image = SDL_RenderReadPixels(renderer, nullptr); Input::Require(image, "Cannot capture canvas context-menu preview");
        const bool saved = SDL_SaveBMP(image, path.u8string().c_str()); SDL_DestroySurface(image);
        Input::Require(saved, "Cannot save canvas context-menu preview");
    }
    std::cout << "Canvas context menu: physical right-click selection/group preservation, eligibility, layout/undock history, bounds and Design-only isolation passed\n";
}
