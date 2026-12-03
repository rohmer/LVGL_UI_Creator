#include "UI.h"
#if LVGL_VERSION_MAJOR >= 9
#include <Serialization/BasicWidgets.h>
#include <Serialization/NativeStyles.h>
#include <algorithm>
#include <cmath>

namespace {
double Resolve(double value, int extent)
{
    const auto coordinate = static_cast<int32_t>(value);
    return LV_COORD_IS_PCT(coordinate) ? std::clamp(extent * LV_COORD_GET_PCT(coordinate) / 100, 0, extent) : value;
}
lv_point_t Origin(lv_obj_t* object)
{
    lv_area_t area{}; lv_obj_get_coords(object, &area);
    lv_point_t point{area.x1 - lv_obj_get_scroll_x(object), area.y1 - lv_obj_get_scroll_y(object)};
    if (lv_line_get_y_invert(object)) point.y += lv_obj_get_height(object);
    lv_obj_transform_point(object, &point, LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE);
    return point;
}
lv_point_t Vertex(lv_obj_t* object, const lv_point_precise_t& vertex)
{
    lv_area_t area{}; lv_obj_get_coords(object, &area);
    const auto x = Resolve(vertex.x, lv_obj_get_width(object)), y = Resolve(vertex.y, lv_obj_get_height(object));
    lv_point_t point{area.x1 - lv_obj_get_scroll_x(object) + static_cast<int32_t>(std::lround(x)),
        area.y1 - lv_obj_get_scroll_y(object) + static_cast<int32_t>(std::lround(lv_line_get_y_invert(object) ? lv_obj_get_height(object) - y : y))};
    lv_obj_transform_point(object, &point, LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE);
    return point;
}
bool Editable(lv_obj_t* object)
{
    if (!object || !lv_obj_is_valid(object) || lv_obj_get_class(object) != &lv_line_class || !lv_obj_is_visible(object)) return false;
    const auto* data = static_cast<const ObjectUserData*>(lv_obj_get_user_data(object));
    return data && data->toolTray && data->objectJson.value("base", json::object()).value("drag", true);
}
bool WithinParents(lv_obj_t* object, lv_point_t point)
{
    for (auto* parent = lv_obj_get_parent(object); parent; parent = lv_obj_get_parent(parent)) {
        if (lv_obj_is_overflow_visible(parent)) continue;
        lv_point_t local = point;
        lv_obj_transform_point(parent, &local, static_cast<lv_obj_point_transform_flag_t>(LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE | LV_OBJ_POINT_TRANSFORM_FLAG_INVERSE));
        lv_area_t area{}; lv_obj_get_coords(parent, &area);
        if (local.x < area.x1 || local.x > area.x2 || local.y < area.y1 || local.y > area.y2) return false;
    }
    return true;
}
bool InverseBasis(lv_obj_t* object, double& xx, double& xy, double& yx, double& yy)
{
    lv_area_t area{}; lv_obj_get_coords(object, &area);
    lv_point_t points[] = {{area.x1, area.y1}, {area.x1 + 256, area.y1}, {area.x1, area.y1 + 256}};
    for (auto& point : points) lv_obj_transform_point(object, &point, LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE);
    const double a = (points[1].x - points[0].x) / 256.0, b = (points[2].x - points[0].x) / 256.0;
    const double c = (points[1].y - points[0].y) / 256.0, d = (points[2].y - points[0].y) / 256.0;
    const double determinant = a * d - b * c;
    if (std::abs(determinant) < 0.0001) return false;
    xx = d / determinant; xy = -b / determinant; yx = -c / determinant; yy = a / determinant;
    return true;
}
}

void UI::FinishLinePointGesture(bool cancel)
{
    auto gesture = std::move(linePointGesture); linePointGesture = {};
    if (gesture.object) {
        SDL_CaptureMouse(false);
        if (gesture.moved) {
            if (lv_obj_is_valid(gesture.object)) {
                if (cancel) {
                    Serialization::BasicWidgets::Apply(gesture.object, gesture.record.at("line"));
                    const auto& base = gesture.record.at("base");
                    if (base.contains("nativeStyles")) Serialization::NativeStyles::RemoveMissingLocalProperties(gesture.object, base["nativeStyles"]);
                    Serialization::LVObject::FromJSON(base, gesture.object);
                }
                if (auto* data = static_cast<ObjectUserData*>(lv_obj_get_user_data(gesture.object)))
                    data->objectJson = Serialization::ObjectSerializer::SerializeObject(gesture.object);
                screenContentDirty = true; InvalidateDocument();
                const auto selected = propertyWindow->SelectedObjects(); propertyWindow->SetSelection(selected);
            }
            EndEdit();
        }
        lv_obj_invalidate(canvasViewport);
    }
    if (resizeCursorKind == 4) SetResizeCursor(-1);
}

bool UI::LinePointEvent(const SDL_Event& event)
{
    if (Running() || fileDialog || menuPopup || lv_obj_get_child_count(lv_layer_top()) ||
        event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        FinishLinePointGesture(); return false;
    }
    if (linePointGesture.object) {
        auto& gesture = linePointGesture;
        if (!lv_obj_is_valid(gesture.object)) { FinishLinePointGesture(); return false; }
        if (event.type == SDL_EVENT_KEY_DOWN) {
            const bool cancel = event.key.key == SDLK_ESCAPE; FinishLinePointGesture(cancel); return cancel;
        }
        if (event.type == SDL_EVENT_MOUSE_WHEEL) return true;
        if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT) { FinishLinePointGesture(); return true; }
        if (event.type != SDL_EVENT_MOUSE_MOTION) return false;
        const double dx = event.motion.x - gesture.pointerX, dy = event.motion.y - gesture.pointerY;
        if (!gesture.moved && std::abs(dx) < 3 && std::abs(dy) < 3) return true;
        if (!gesture.moved) {
            BeginEdit(this, false); gesture.moved = true;
            if (!lv_obj_is_layout_positioned(gesture.object)) { lv_obj_set_align(gesture.object, LV_ALIGN_TOP_LEFT); lv_obj_set_pos(gesture.object, gesture.x, gesture.y); }
        }
        auto line = gesture.record.at("line");
        const bool inverted = line.value("invertY", false);
        const int x = std::clamp(static_cast<int>(std::lround(gesture.pointX + gesture.inverseXX * dx + gesture.inverseXY * dy)), -32767, 32767);
        const int y = std::clamp(static_cast<int>(std::lround(gesture.pointY + (inverted ? -1 : 1) * (gesture.inverseYX * dx + gesture.inverseYY * dy))), -32767, 32767);
        line["points"][gesture.index] = json::array({x, y});
        Serialization::BasicWidgets::Apply(gesture.object, line);
        lv_obj_set_size(gesture.object, (std::max)(gesture.width, x), (std::max)(gesture.height, y));
        lv_obj_update_layout(gesture.object);
        if (!lv_obj_is_layout_positioned(gesture.object)) {
            const auto origin = Origin(gesture.object);
            const double offsetX = gesture.origin.x - origin.x, offsetY = gesture.origin.y - origin.y;
            lv_obj_set_pos(gesture.object, lv_obj_get_x(gesture.object) + static_cast<int>(std::lround(gesture.parentXX * offsetX + gesture.parentXY * offsetY)),
                lv_obj_get_y(gesture.object) + static_cast<int>(std::lround(gesture.parentYX * offsetX + gesture.parentYY * offsetY)));
        }
        if (auto* data = static_cast<ObjectUserData*>(lv_obj_get_user_data(gesture.object))) data->objectJson = Serialization::ObjectSerializer::SerializeObject(gesture.object);
        screenContentDirty = true; InvalidateDocument(); lv_obj_invalidate(canvasViewport);
        return true;
    }
    const bool down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT;
    if ((event.type != SDL_EVENT_MOUSE_MOTION && !down) || resizeGesture.object) return false;
    if (canvasPanning || groupActive || marqueeActive || selectionClick || (SDL_GetModState() & SDL_KMOD_SHIFT)) {
        if (resizeCursorKind == 4) SetResizeCursor(-1);
        return false;
    }
    if (event.type == SDL_EVENT_MOUSE_MOTION && (event.motion.state & SDL_BUTTON_LMASK)) return false;
    const auto& selected = propertyWindow->SelectedObjects();
    lv_obj_t* object = selected.size() == 1 ? selected.front() : nullptr;
    if (!Editable(object)) { if (resizeCursorKind == 4) SetResizeCursor(-1); return false; }
    const float x = down ? event.button.x : event.motion.x, y = down ? event.button.y : event.motion.y;
    lv_point_t pointer{static_cast<int32_t>(x), static_cast<int32_t>(y)};
    auto* hit = lv_indev_search_obj(lv_layer_sys(), &pointer);
    if (!hit) hit = lv_indev_search_obj(lv_layer_top(), &pointer);
    if (!hit) hit = lv_indev_search_obj(lv_screen_active(), &pointer);
    bool canvas = false, related = false;
    for (auto* ancestor = hit; ancestor; ancestor = lv_obj_get_parent(ancestor)) { if (ancestor == canvasViewport) canvas = true; if (ancestor == object) related = true; }
    for (auto* ancestor = object; ancestor; ancestor = lv_obj_get_parent(ancestor)) if (ancestor == hit) related = true;
    if (!canvas || !related) { if (resizeCursorKind == 4) SetResizeCursor(-1); return false; }
    const auto* points = lv_line_get_points(object); size_t chosen = lv_line_get_point_count(object); double nearest = 81;
    for (size_t index = 0; index < lv_line_get_point_count(object); ++index) {
        const auto point = Vertex(object, points[index]);
        const double distance = (point.x - x) * (point.x - x) + (point.y - y) * (point.y - y);
        if (distance < nearest && WithinParents(object, point)) { nearest = distance; chosen = index; }
    }
    if (chosen == lv_line_get_point_count(object)) { if (resizeCursorKind == 4) SetResizeCursor(-1); return false; }
    if (!down) { SetResizeCursor(4); return true; }
    LinePointGesture gesture;
    if (!InverseBasis(object, gesture.inverseXX, gesture.inverseXY, gesture.inverseYX, gesture.inverseYY) ||
        !InverseBasis(lv_obj_get_parent(object), gesture.parentXX, gesture.parentXY, gesture.parentYX, gesture.parentYY)) return false;
    gesture.object = object; gesture.index = chosen; gesture.pointerX = x; gesture.pointerY = y;
    gesture.x = lv_obj_get_x(object); gesture.y = lv_obj_get_y(object); gesture.width = lv_obj_get_width(object); gesture.height = lv_obj_get_height(object);
    gesture.pointX = Resolve(points[chosen].x, gesture.width); gesture.pointY = Resolve(points[chosen].y, gesture.height);
    gesture.origin = Origin(object); gesture.record = Serialization::ObjectSerializer::SerializeObject(object);
    linePointGesture = std::move(gesture); SetResizeCursor(4); SDL_CaptureMouse(true); return true;
}

void UI::DrawLinePointHandles(lv_event_t* event)
{
    if (Running() || propertyWindow->SelectedObjects().size() != 1) return;
    auto* object = propertyWindow->SelectedObjects().front(); if (!Editable(object)) return;
    lv_draw_rect_dsc_t handle; lv_draw_rect_dsc_init(&handle);
    handle.bg_color = lv_color_hex(0x36c9f1); handle.bg_opa = LV_OPA_COVER;
    handle.border_color = lv_color_hex(0x102431); handle.border_width = 1; handle.border_opa = LV_OPA_COVER;
    const auto* points = lv_line_get_points(object);
    for (uint32_t index = 0; index < lv_line_get_point_count(object); ++index) {
        const auto point = Vertex(object, points[index]); if (!WithinParents(object, point)) continue;
        lv_area_t box{point.x - 4, point.y - 4, point.x + 4, point.y + 4}; lv_draw_rect(lv_event_get_layer(event), &handle, &box);
    }
}
#endif
