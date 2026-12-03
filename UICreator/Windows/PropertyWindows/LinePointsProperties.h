#pragma once
#include "../PropertyWindow.h"
#include "../../Utils/EditorControls.h"
#include <Serialization/BasicWidgets.h>
#include <algorithm>
#include <cmath>

#if LVGL_VERSION_MAJOR >= 9
namespace LinePointsProperties {
constexpr size_t PageSize = 12;
struct Page { size_t first = 0; };
struct Binding { PropertyWindow* window; lv_obj_t* object; size_t index; int action; };
inline std::string Coordinate(const json& value)
{
    if (value.is_number() && value.get<double>() == static_cast<int32_t>(value.get<double>()) && LV_COORD_IS_PCT(value.get<int32_t>()))
        return std::to_string(LV_COORD_GET_PCT(value.get<int32_t>())) + "%";
    return value.dump();
}
inline json Parse(const std::string& text)
{
    if (!text.empty() && text.back() == '%') {
        const auto number = json::parse(text.substr(0, text.size() - 1));
        if (!number.is_number_integer() || number.get<int64_t>() < -10000 || number.get<int64_t>() > 10000)
            throw std::invalid_argument("Use a whole percentage between -10000 and 10000");
        return LV_PCT(number.get<int32_t>());
    }
    const auto value = json::parse(text);
    if (!value.is_number() || !std::isfinite(value.get<double>()) || std::abs(value.get<double>()) > 32767)
        throw std::invalid_argument("Point coordinates must be between -32767 and 32767");
#if !LV_USE_FLOAT
    if (std::floor(value.get<double>()) != value.get<double>())
        throw std::invalid_argument("This LVGL build uses whole-pixel point coordinates");
#endif
    return value;
}
inline void Apply(lv_obj_t* object, const json& line)
{
    Serialization::BasicWidgets::Apply(object, line);
    if (auto* data = static_cast<ObjectUserData*>(lv_obj_get_user_data(object)))
        data->objectJson = Serialization::ObjectSerializer::SerializeObject(object);
    lv_obj_send_event(object, LV_EVENT_VALUE_CHANGED, nullptr);
}
inline void Event(lv_event_t* event)
{
    auto* binding = static_cast<Binding*>(lv_event_get_user_data(event));
    if (lv_event_get_code(event) == LV_EVENT_DELETE) { delete binding; return; }
    if (!lv_obj_is_valid(binding->object) || binding->window->GetSelectedObject() != binding->object || binding->window->Drawing()) return;
    auto* field = lv_event_get_target_obj(event);
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_CLICKED) FocusEditorControl(binding->window->GetKBGroup(), field);
    if (binding->action < 2 && code != LV_EVENT_VALUE_CHANGED) return;
    if (binding->action >= 2 && code != LV_EVENT_CLICKED) return;
    auto line = Serialization::BasicWidgets::ToJSON(binding->object).at("line");
    auto& points = line["points"];
    auto& page = Serialization::WidgetData<Page>(binding->object);
    try {
        if (binding->action == 6 || binding->action == 7) {
            page.first = binding->action == 6 ? (page.first >= PageSize ? page.first - PageSize : 0) : page.first + PageSize;
        } else {
            EditorEdit::Scope edit(field, binding->action < 2);
            if (binding->action < 2) {
                if (binding->index >= points.size()) return;
                points[binding->index][binding->action] = Parse(lv_textarea_get_text(field));
            } else if (binding->action == 2) {
                json point = points.empty() ? json::array({0, 0}) : points.back();
                if (point[0].is_number_integer() && !LV_COORD_IS_PCT(point[0].get<int32_t>())) point[0] = (std::min)(32767, point[0].get<int>() + 20);
                points.push_back(std::move(point));
                page.first = (points.size() - 1) / PageSize * PageSize;
            } else {
                if (binding->index >= points.size()) return;
                if (binding->action == 3) {
                    if (points.size() <= 2) return;
                    points.erase(points.begin() + binding->index);
                } else if (binding->action == 4 && binding->index > 0) std::swap(points[binding->index], points[binding->index - 1]);
                else if (binding->action == 5 && binding->index + 1 < points.size()) std::swap(points[binding->index], points[binding->index + 1]);
            }
            Apply(binding->object, line);
            if (binding->action < 2) { lv_obj_set_style_border_color(field, lv_color_hex(EditorStyle::Border), 0); return; }
        }
        binding->window->RefreshSelectedObjectAsync(binding->object);
    } catch (const std::exception&) { lv_obj_set_style_border_color(field, lv_color_hex(EditorStyle::Error), 0); }
}
inline void Bind(lv_obj_t* field, PropertyWindow* window, size_t index, int action)
{
    lv_obj_add_event_cb(field, Event, LV_EVENT_ALL, new Binding{window, window->GetSelectedObject(), index, action});
}
inline lv_obj_t* Button(lv_obj_t* parent, const char* text, int width)
{
    auto* button = lv_button_create(parent); EditorStyle::Button(button);
    lv_obj_set_size(button, width, 32); lv_obj_set_style_pad_all(button, 2, 0);
    auto* label = lv_label_create(button); lv_label_set_text(label, text); lv_obj_center(label);
    return button;
}
inline void Build(PropertyWindow* window, lv_obj_t* parent, const json& points)
{
    auto* title = lv_label_create(parent); lv_label_set_text_fmt(title, "Points (%zu)", points.size());
    EditorStyle::Help(parent, "Edit X/Y in pixels or %. Drag the selected line's handles on the canvas to edit in pixels. At least two points form a line.");
    auto* headings = lv_obj_create(parent); lv_obj_set_size(headings, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(headings, LV_FLEX_FLOW_ROW); lv_obj_set_style_pad_all(headings, 2, 0);
    lv_obj_set_style_pad_column(headings, 4, 0); lv_obj_set_style_bg_opa(headings, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(headings, 0, 0); lv_obj_set_scrollable(headings, false);
    for (const auto& heading : {std::make_pair("#", 22), {"X", 64}, {"Y", 64}, {"Actions", 80}}) {
        auto* label = lv_label_create(headings); lv_label_set_text(label, heading.first); lv_obj_set_width(label, heading.second);
        if (heading.second == 64) lv_obj_set_flex_grow(label, 1);
    }
    auto& page = Serialization::WidgetData<Page>(window->GetSelectedObject());
    if (page.first >= points.size()) page.first = points.empty() ? 0 : (points.size() - 1) / PageSize * PageSize;
    for (size_t index = page.first; index < (std::min)(points.size(), page.first + PageSize); ++index) {
        auto* row = lv_obj_create(parent); lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW); lv_obj_set_style_pad_all(row, 2, 0);
        lv_obj_set_style_pad_column(row, 4, 0); lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(row, 0, 0); lv_obj_set_scrollable(row, false);
        auto* number = lv_label_create(row); lv_label_set_text_fmt(number, "%zu", index + 1); lv_obj_set_width(number, 22);
        for (int axis = 0; axis < 2; ++axis) {
            auto* entry = lv_textarea_create(row); EditorStyle::Control(entry);
            lv_textarea_set_one_line(entry, true); lv_textarea_set_accepted_chars(entry, "-0123456789.%");
            lv_textarea_set_placeholder_text(entry, axis ? "Y" : "X");
            lv_obj_set_size(entry, 64, 34); lv_obj_set_flex_grow(entry, 1);
            lv_textarea_set_text(entry, Coordinate(points[index][axis]).c_str()); Bind(entry, window, index, axis);
        }
        auto* up = Button(row, LV_SYMBOL_UP, 24); Bind(up, window, index, 4); lv_obj_set_state(up, LV_STATE_DISABLED, index == 0);
        auto* down = Button(row, LV_SYMBOL_DOWN, 24); Bind(down, window, index, 5); lv_obj_set_state(down, LV_STATE_DISABLED, index + 1 == points.size());
        auto* remove = Button(row, LV_SYMBOL_CLOSE, 24); Bind(remove, window, index, 3); lv_obj_set_state(remove, LV_STATE_DISABLED, points.size() <= 2);
    }
    auto* add = Button(parent, "Add point", 140); Bind(add, window, 0, 2);
    if (points.size() > PageSize) {
        auto* row = lv_obj_create(parent); lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT); lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        auto* previous = Button(row, "Previous", 100); Bind(previous, window, 0, 6); lv_obj_set_state(previous, LV_STATE_DISABLED, page.first == 0);
        auto* next = Button(row, "Next", 100); Bind(next, window, 0, 7); lv_obj_set_state(next, LV_STATE_DISABLED, page.first + PageSize >= points.size());
    }
}
}
#endif
