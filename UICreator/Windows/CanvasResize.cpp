#include "UI.h"

#if LVGL_VERSION_MAJOR >= 9
#include <Serialization/BasicWidgets.h>
#include <Serialization/LVObject.h>
#include <Serialization/NativeStyles.h>
#include <Serialization/ObjectSerializer.h>
#include <algorithm>
#include <cmath>
#include <type_traits>

namespace {
enum Edge : unsigned { Left = 1, Right = 2, Top = 4, Bottom = 8 };
constexpr int EdgeTolerance = 6;

bool Ancestor(lv_obj_t* ancestor, lv_obj_t* object)
{
    for (; object; object = lv_obj_get_parent(object)) if (object == ancestor) return true;
    return false;
}

bool Resizable(lv_obj_t* object)
{
    if (!object || !lv_obj_is_valid(object) || !lv_obj_is_visible(object)) return false;
    const auto* data = static_cast<const ObjectUserData*>(lv_obj_get_user_data(object));
    if (!data || !data->toolTray || !data->objectJson.value("base", json::object()).value("drag", true)) return false;
    // An axis-aligned edge must stay under its matching directional cursor.
    // Rotation/skew remains editable through the inspector.
    for (auto* parent = object; parent; parent = lv_obj_get_parent(parent)) {
        if (lv_obj_get_style_transform_rotation(parent, LV_PART_MAIN) % 3600 ||
            lv_obj_get_style_transform_skew_x(parent, LV_PART_MAIN) ||
            lv_obj_get_style_transform_skew_y(parent, LV_PART_MAIN) ||
            lv_obj_get_style_transform_scale_x(parent, LV_PART_MAIN) <= 0 ||
            lv_obj_get_style_transform_scale_y(parent, LV_PART_MAIN) <= 0) return false;
    }
    return true;
}

lv_area_t Bounds(lv_obj_t* object)
{
    lv_area_t area{};
    lv_obj_get_coords(object, &area);
    lv_obj_get_transformed_area(object, &area, LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE);
    return area;
}

unsigned HitEdges(lv_obj_t* object, float x, float y)
{
    const auto area = Bounds(object);
    if (x < area.x1 - EdgeTolerance || x > area.x2 + EdgeTolerance ||
        y < area.y1 - EdgeTolerance || y > area.y2 + EdgeTolerance) return 0;
    const float visibleX = std::clamp(x, static_cast<float>(area.x1), static_cast<float>(area.x2));
    const float visibleY = std::clamp(y, static_cast<float>(area.y1), static_cast<float>(area.y2));
    for (auto* parent = lv_obj_get_parent(object); parent; parent = lv_obj_get_parent(parent)) {
        if (lv_obj_is_overflow_visible(parent)) continue;
        const auto clip = Bounds(parent);
        if (visibleX < clip.x1 || visibleX > clip.x2 || visibleY < clip.y1 || visibleY > clip.y2) return 0;
    }
    unsigned edges = 0;
    if ((std::min)(std::abs(x - area.x1), std::abs(x - area.x2)) <= EdgeTolerance)
        edges |= std::abs(x - area.x1) <= std::abs(x - area.x2) ? Left : Right;
    if ((std::min)(std::abs(y - area.y1), std::abs(y - area.y2)) <= EdgeTolerance)
        edges |= std::abs(y - area.y1) <= std::abs(y - area.y2) ? Top : Bottom;
    // Flex/grid owns this child's position, but its trailing edges can still
    // change the explicitly requested width and height.
    if (lv_obj_is_layout_positioned(object)) edges &= ~(Left | Top);
    return edges;
}

int CursorKind(unsigned edges)
{
    if ((edges & (Left | Right)) && (edges & (Top | Bottom)))
        return ((edges & Left) != 0) == ((edges & Top) != 0) ? 2 : 3;
    return edges & (Left | Right) ? 0 : 1;
}

void ResizeLine(lv_obj_t* object, const json& original, int width, int height, bool horizontal, bool vertical)
{
    auto record = original;
    using Coordinate = decltype(lv_point_precise_t{}.x);
    for (auto& point : record.at("points")) {
        for (size_t axis = 0; axis < 2; ++axis) {
            if (!(axis == 0 ? horizontal : vertical)) continue;
            const double value = point.at(axis).get<double>();
            if (LV_COORD_IS_PCT(static_cast<int32_t>(value))) continue;
            double scaled = value * (axis == 0 ? lv_obj_get_width(object) / double((std::max)(1, width)) :
                lv_obj_get_height(object) / double((std::max)(1, height)));
            if constexpr (std::is_integral_v<Coordinate>) scaled = std::round(scaled);
            point[axis] = static_cast<Coordinate>(std::clamp(scaled, -32767.0, 32767.0));
        }
    }
    Serialization::BasicWidgets::Apply(object, record);
}
} // namespace

void UI::SetResizeCursor(int kind)
{
    if (resizeCursorKind == kind) return;
    if (kind < 0) {
        if (resizeCursorKind >= 0) SDL_SetCursor(previousResizeCursor ? previousResizeCursor : SDL_GetDefaultCursor());
        previousResizeCursor = nullptr;
    } else {
        if (resizeCursorKind < 0) previousResizeCursor = SDL_GetCursor();
        if (!resizeCursorAttempted[kind]) {
            constexpr SDL_SystemCursor types[] = {SDL_SYSTEM_CURSOR_EW_RESIZE, SDL_SYSTEM_CURSOR_NS_RESIZE,
                SDL_SYSTEM_CURSOR_NWSE_RESIZE, SDL_SYSTEM_CURSOR_NESW_RESIZE, SDL_SYSTEM_CURSOR_CROSSHAIR};
            resizeCursors[kind] = SDL_CreateSystemCursor(types[kind]);
            resizeCursorAttempted[kind] = true;
        }
        if (resizeCursors[kind]) SDL_SetCursor(resizeCursors[kind]);
    }
    resizeCursorKind = kind;
}

void UI::DestroyResizeCursors()
{
    SetResizeCursor(-1);
    for (auto*& cursor : resizeCursors) { if (cursor) SDL_DestroyCursor(cursor); cursor = nullptr; }
}

void UI::FinishResizeGesture(bool cancel)
{
    FinishLinePointGesture(cancel);
    auto gesture = std::move(resizeGesture);
    resizeGesture = {};
    if (gesture.object) {
        SDL_CaptureMouse(false);
        if (gesture.moved) {
            if (lv_obj_is_valid(gesture.object)) {
                if (cancel) {
                    if (gesture.line.is_object()) Serialization::BasicWidgets::Apply(gesture.object, gesture.line);
                    if (gesture.base.contains("nativeStyles"))
                        Serialization::NativeStyles::RemoveMissingLocalProperties(gesture.object, gesture.base["nativeStyles"]);
                    Serialization::LVObject::FromJSON(gesture.base, gesture.object);
                }
                const auto selected = propertyWindow->SelectedObjects();
                propertyWindow->SetSelection(selected);
            }
            EndEdit();
        }
        if (canvasViewport) lv_obj_invalidate(canvasViewport);
    }
    SetResizeCursor(-1);
}

bool UI::ResizeEvent(const SDL_Event& event)
{
    const bool blocked = Running() || fileDialog || menuPopup || lv_obj_get_child_count(lv_layer_top());
    if (blocked || event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_QUIT ||
        event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        FinishResizeGesture();
        return false;
    }
    if (resizeGesture.object) {
        if (!lv_obj_is_valid(resizeGesture.object)) { FinishResizeGesture(); return false; }
        if (event.type == SDL_EVENT_KEY_DOWN) {
            const bool cancel = event.key.key == SDLK_ESCAPE;
            FinishResizeGesture(cancel);
            return cancel;
        }
        if (event.type == SDL_EVENT_MOUSE_WHEEL) return true;
        if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT) {
            FinishResizeGesture();
            return true;
        }
        if (event.type != SDL_EVENT_MOUSE_MOTION) return false;
        auto& gesture = resizeGesture;
        const double dx = (event.motion.x - gesture.pointerX) / gesture.scaleX;
        const double dy = (event.motion.y - gesture.pointerY) / gesture.scaleY;
        const bool horizontal = (gesture.edges & (Left | Right)) != 0;
        const bool vertical = (gesture.edges & (Top | Bottom)) != 0;
        if (!gesture.moved && (!horizontal || std::abs(event.motion.x - gesture.pointerX) < 3) &&
            (!vertical || std::abs(event.motion.y - gesture.pointerY) < 3)) return true;
        const int width = std::clamp(gesture.width + static_cast<int>(std::lround(
            gesture.edges & Left ? -dx : gesture.edges & Right ? dx : 0)), 1, 32767);
        const int height = std::clamp(gesture.height + static_cast<int>(std::lround(
            gesture.edges & Top ? -dy : gesture.edges & Bottom ? dy : 0)), 1, 32767);
        if (!gesture.moved && width == gesture.width && height == gesture.height) return true;
        if (!gesture.moved) {
            BeginEdit(this, false);
            gesture.moved = true;
            if (!lv_obj_is_layout_positioned(gesture.object)) {
                lv_obj_set_align(gesture.object, LV_ALIGN_TOP_LEFT);
                lv_obj_set_pos(gesture.object, gesture.x, gesture.y);
            }
        }
        if (gesture.edges & (Left | Right)) lv_obj_set_width(gesture.object, width);
        if (gesture.edges & (Top | Bottom)) lv_obj_set_height(gesture.object, height);
        lv_obj_update_layout(gesture.object);
        if (gesture.line.is_object()) {
            // Pixel vertices follow the frame; percentage vertices already
            // track its dimensions. Always scale from the original snapshot.
            ResizeLine(gesture.object, gesture.line, gesture.width, gesture.height, horizontal, vertical);
            lv_obj_update_layout(gesture.object);
        }
        if (!lv_obj_is_layout_positioned(gesture.object)) {
            const auto area = Bounds(gesture.object);
            // Measure the rendered anchor so local scale/pivot, LVGL min/max
            // sizes and canvas zoom cannot make the opposite edge drift.
            const int anchorX = (gesture.edges & Left) ? gesture.bounds.x2 - area.x2 : gesture.bounds.x1 - area.x1;
            const int anchorY = (gesture.edges & Top) ? gesture.bounds.y2 - area.y2 : gesture.bounds.y1 - area.y1;
            lv_obj_set_pos(gesture.object, lv_obj_get_x(gesture.object) + static_cast<int>(std::lround(anchorX / gesture.parentScaleX)),
                lv_obj_get_y(gesture.object) + static_cast<int>(std::lround(anchorY / gesture.parentScaleY)));
        }
        lv_obj_invalidate(canvasViewport);
        return true;
    }
    if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) { SetResizeCursor(-1); return false; }
    const bool down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT;
    if (event.type != SDL_EVENT_MOUSE_MOTION && !down) {
        if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_MOUSE_WHEEL) SetResizeCursor(-1);
        return false;
    }
    if (canvasPanning || groupActive || marqueeActive || selectionClick || (SDL_GetModState() & SDL_KMOD_SHIFT) ||
        (event.type == SDL_EVENT_MOUSE_MOTION && (event.motion.state & SDL_BUTTON_LMASK))) {
        SetResizeCursor(-1);
        return false;
    }
    const float x = down ? event.button.x : event.motion.x, y = down ? event.button.y : event.motion.y;
    lv_point_t point{static_cast<int>(x), static_cast<int>(y)};
    auto* hit = lv_indev_search_obj(lv_layer_sys(), &point);
    if (!hit) hit = lv_indev_search_obj(lv_layer_top(), &point);
    if (!hit) hit = lv_indev_search_obj(lv_screen_active(), &point);
    if (!hit || !Ancestor(canvasViewport, hit)) { SetResizeCursor(-1); return false; }
    const auto objects = propertyWindow->GetObjectTree()->GetObjects();
    lv_obj_t* target = nullptr;
    unsigned edges = 0;
    for (auto* object = hit; object && object != simWindow->GetDrawSurface(); object = lv_obj_get_parent(object)) {
        if (std::find(objects.begin(), objects.end(), object) != objects.end() && Resizable(object) &&
            (edges = HitEdges(object, x, y))) { target = object; break; }
    }
    if (!target) {
        // Selected handles extend a few pixels beyond the authored border.
        // Never reach through a floating panel or unrelated authored sibling.
        for (auto* object : propertyWindow->SelectedObjects()) {
            if (Resizable(object) && (Ancestor(object, hit) || Ancestor(hit, object)) &&
                (edges = HitEdges(object, x, y))) { target = object; break; }
        }
    }
    SetResizeCursor(target ? CursorKind(edges) : -1);
    if (!target || !down) return false;
    SelectWidget(target, false);
    lv_obj_update_layout(target);
    auto& gesture = resizeGesture;
    gesture.object = target; gesture.edges = edges;
    gesture.pointerX = x; gesture.pointerY = y;
    gesture.x = lv_obj_get_x(target); gesture.y = lv_obj_get_y(target);
    gesture.width = lv_obj_get_width(target); gesture.height = lv_obj_get_height(target);
    gesture.bounds = Bounds(target);
    const auto record = Serialization::ObjectSerializer::SerializeObject(target);
    gesture.base = record.at("base");
    if (record.contains("line")) gesture.line = record.at("line");
    for (auto* parent = lv_obj_get_parent(target); parent; parent = lv_obj_get_parent(parent)) {
        gesture.parentScaleX *= lv_obj_get_style_transform_scale_x(parent, LV_PART_MAIN) / 256.0;
        gesture.parentScaleY *= lv_obj_get_style_transform_scale_y(parent, LV_PART_MAIN) / 256.0;
    }
    gesture.scaleX = gesture.parentScaleX * lv_obj_get_style_transform_scale_x(target, LV_PART_MAIN) / 256.0;
    gesture.scaleY = gesture.parentScaleY * lv_obj_get_style_transform_scale_y(target, LV_PART_MAIN) / 256.0;
    SDL_CaptureMouse(true);
    return true;
}

void UI::DrawResizeHandles(lv_event_t* event)
{
    if (Running()) return;
    lv_draw_rect_dsc_t handle;
    lv_draw_rect_dsc_init(&handle);
    handle.bg_color = lv_color_hex(0x36c9f1);
    handle.bg_opa = LV_OPA_COVER;
    handle.border_color = lv_color_hex(0x102431);
    handle.border_opa = LV_OPA_COVER;
    handle.border_width = 1;
    for (auto* object : propertyWindow->SelectedObjects()) {
        if (!Resizable(object)) continue;
        const auto area = Bounds(object);
        const int xs[] = {area.x1, (area.x1 + area.x2) / 2, area.x2};
        const int ys[] = {area.y1, (area.y1 + area.y2) / 2, area.y2};
        for (int row = 0; row < 3; ++row) for (int column = 0; column < 3; ++column) {
            if (row == 1 && column == 1) continue;
            if (!HitEdges(object, static_cast<float>(xs[column]), static_cast<float>(ys[row]))) continue;
            lv_area_t box{xs[column] - 3, ys[row] - 3, xs[column] + 3, ys[row] + 3};
            lv_draw_rect(lv_event_get_layer(event), &handle, &box);
        }
    }
}
#endif
