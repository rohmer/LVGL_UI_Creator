#pragma once
#include "../../3rdParty/JSON/json.hpp"
#include <lvgl/lvgl.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

// One catalog drives authored event validation, the inspector and exporters.
// Display/root lifecycle events are intentionally excluded: widget callbacks
// are installed after construction and a top-level widget is not a screen.
namespace Serialization::InteractionEvents {
enum WidgetGroup : uint32_t { Common = 1, Value = 2, Text = 4, Ready = 8, Checkable = 16 };
struct EventDefinition {
    const char *name, *label, *description, *constant, *category;
    uint32_t widgets;
    unsigned minimumMajor, minimumMinor;
    bool codeOnly = false, childEvent = false;
};
inline const auto& Definitions()
{
    // Constants below are spelled explicitly to retain lowercase authored IDs.
#if (defined(LVSERIAL_EMBEDDED_RUNTIME) && LVSERIAL_EMBEDDED_RUNTIME) || (defined(LVSERIAL_MINIMAL_RUNTIME) && LVSERIAL_MINIMAL_RUNTIME)
#define UI_DEF(id, symbol, label, description, category, widgets, major, minor, codeOnly, childEvent) \
    EventDefinition{id, id, "", #symbol, "", widgets, major, minor, codeOnly, childEvent}
#else
#define UI_DEF(id, symbol, label, description, category, widgets, major, minor, codeOnly, childEvent) \
    EventDefinition{id, label, description, #symbol, category, widgets, major, minor, codeOnly, childEvent}
#endif
    static constexpr auto definitions = std::array{
        UI_DEF("clicked", LV_EVENT_CLICKED, "Clicked", "Released without scrolling; includes a completed long press.", "Pointer", Common, 8, 3, false, false),
        UI_DEF("pressed", LV_EVENT_PRESSED, "Pressed", "A pointer or touch begins pressing this widget.", "Pointer", Common, 8, 3, false, false),
        UI_DEF("released", LV_EVENT_RELEASED, "Released", "A press is released, including after scrolling.", "Pointer", Common, 8, 3, false, false),
        UI_DEF("short_clicked", LV_EVENT_SHORT_CLICKED, "Short clicked", "A short press is released without scrolling.", "Pointer", Common, 8, 3, false, false),
        UI_DEF("long_pressed", LV_EVENT_LONG_PRESSED, "Long pressed", "A press reaches the configured long-press duration.", "Pointer", Common, 8, 3, false, false),
        UI_DEF("long_pressed_repeat", LV_EVENT_LONG_PRESSED_REPEAT, "Long press repeated", "Repeated while a long press remains held.", "Pointer", Common, 8, 3, false, false),
        UI_DEF("pressing", LV_EVENT_PRESSING, "While pressing", "Repeated while a pointer or touch is pressing.", "Pointer", Common, 8, 3, false, false),
        UI_DEF("press_lost", LV_EVENT_PRESS_LOST, "Press lost", "The pointer moves away while still pressed.", "Pointer", Common, 8, 3, false, false),
        UI_DEF("single_clicked", LV_EVENT_SINGLE_CLICKED, "Single clicked", "The first short click in the multi-click interval. Requires LVGL 9.3+.", "Pointer", Common, 9, 3, false, false),
        UI_DEF("double_clicked", LV_EVENT_DOUBLE_CLICKED, "Double clicked", "The second short click in the multi-click interval. Requires LVGL 9.3+.", "Pointer", Common, 9, 3, false, false),
        UI_DEF("triple_clicked", LV_EVENT_TRIPLE_CLICKED, "Triple clicked", "The third short click in the multi-click interval. Requires LVGL 9.3+.", "Pointer", Common, 9, 3, false, false),
        UI_DEF("hover_over", LV_EVENT_HOVER_OVER, "Pointer entered", "A hovering pointer enters this widget. Requires LVGL 9.2+.", "Pointer", Common, 9, 2, false, false),
        UI_DEF("hover_leave", LV_EVENT_HOVER_LEAVE, "Pointer left", "A hovering pointer leaves this widget. Requires LVGL 9.2+.", "Pointer", Common, 9, 2, false, false),
        UI_DEF("value_changed", LV_EVENT_VALUE_CHANGED, "Value changed", "The control's value, selection or checked state changes.", "Value", Value, 8, 3, false, false),
        UI_DEF("checked", LV_EVENT_CHECKED, "Checked", "A checkable widget becomes checked. Requires LVGL 9.6+.", "Value", Checkable, 9, 6, false, false),
        UI_DEF("unchecked", LV_EVENT_UNCHECKED, "Unchecked", "A checkable widget becomes unchecked. Requires LVGL 9.6+.", "Value", Checkable, 9, 6, false, false),
        UI_DEF("state_changed", LV_EVENT_STATE_CHANGED, "State changed", "The widget's state flags change. Requires LVGL 9.5+.", "Value", Common, 9, 5, false, false),
        UI_DEF("ready", LV_EVENT_READY, "Ready / Enter", "The user commits an entry or completes the control's operation.", "Value", Ready, 8, 3, false, false),
        UI_DEF("cancel", LV_EVENT_CANCEL, "Cancelled", "The control's current operation is cancelled.", "Value", Ready, 8, 3, false, false),
        UI_DEF("insert", LV_EVENT_INSERT, "Before text insertion", "Inspect or replace incoming text through the native event parameter.", "Text", Text, 8, 3, true, false),
        UI_DEF("focused", LV_EVENT_FOCUSED, "Focus gained", "The widget receives keypad, encoder or pointer focus.", "Focus and keyboard", Common, 8, 3, false, false),
        UI_DEF("defocused", LV_EVENT_DEFOCUSED, "Focus lost", "The widget loses focus.", "Focus and keyboard", Common, 8, 3, false, false),
        UI_DEF("leave", LV_EVENT_LEAVE, "Editing finished", "The widget leaves editing while remaining selected.", "Focus and keyboard", Common, 8, 3, false, false),
        UI_DEF("key", LV_EVENT_KEY, "Key received", "Read the native key with lv_event_get_key(event).", "Focus and keyboard", Common, 8, 3, false, false),
        UI_DEF("rotary", LV_EVENT_ROTARY, "Encoder rotated", "An encoder or wheel rotates. Requires LVGL 9+.", "Focus and keyboard", Common, 9, 0, false, false),
        UI_DEF("indev_reset", LV_EVENT_INDEV_RESET, "Input reset", "The active input device resets. Requires LVGL 9+.", "Focus and keyboard", Common, 9, 0, false, false),
        UI_DEF("gesture", LV_EVENT_GESTURE, "Gesture", "A pointer gesture is recognized.", "Gesture and scroll", Common, 8, 3, false, false),
        UI_DEF("gesture_up", LV_EVENT_GESTURE_UP, "Gesture up", "An upward gesture is recognized. Requires LVGL 9.6+.", "Gesture and scroll", Common, 9, 6, false, false),
        UI_DEF("gesture_down", LV_EVENT_GESTURE_DOWN, "Gesture down", "A downward gesture is recognized. Requires LVGL 9.6+.", "Gesture and scroll", Common, 9, 6, false, false),
        UI_DEF("gesture_left", LV_EVENT_GESTURE_LEFT, "Gesture left", "A leftward gesture is recognized. Requires LVGL 9.6+.", "Gesture and scroll", Common, 9, 6, false, false),
        UI_DEF("gesture_right", LV_EVENT_GESTURE_RIGHT, "Gesture right", "A rightward gesture is recognized. Requires LVGL 9.6+.", "Gesture and scroll", Common, 9, 6, false, false),
        UI_DEF("scroll_begin", LV_EVENT_SCROLL_BEGIN, "Scroll started", "Scrolling starts; the native parameter contains its animation.", "Gesture and scroll", Common, 8, 3, false, false),
        UI_DEF("scroll", LV_EVENT_SCROLL, "Scrolling", "The widget's scroll position changes.", "Gesture and scroll", Common, 8, 3, false, false),
        UI_DEF("scroll_end", LV_EVENT_SCROLL_END, "Scroll finished", "Scrolling finishes.", "Gesture and scroll", Common, 8, 3, false, false),
        UI_DEF("scroll_throw_begin", LV_EVENT_SCROLL_THROW_BEGIN, "Scroll momentum started", "Momentum scrolling starts. Requires LVGL 9+.", "Gesture and scroll", Common, 9, 0, false, false),
        UI_DEF("refresh", LV_EVENT_REFRESH, "Refresh requested", "Application code requests a refresh with a native event.", "Lifecycle and layout", Common, 8, 3, false, false),
        UI_DEF("size_changed", LV_EVENT_SIZE_CHANGED, "Size or position changed", "The widget's coordinates or size change.", "Lifecycle and layout", Common, 8, 3, false, false),
        UI_DEF("style_changed", LV_EVENT_STYLE_CHANGED, "Style changed", "A style affecting the widget changes.", "Lifecycle and layout", Common, 8, 3, false, false),
        UI_DEF("layout_changed", LV_EVENT_LAYOUT_CHANGED, "Layout changed", "Children are repositioned by layout.", "Lifecycle and layout", Common, 8, 3, false, false),
        UI_DEF("child_changed", LV_EVENT_CHILD_CHANGED, "Child changed", "A child is added, removed or changes geometry; includes child notifications.", "Lifecycle and layout", Common, 8, 3, false, true),
        UI_DEF("child_created", LV_EVENT_CHILD_CREATED, "Child created", "A child is created; this notification bubbles to its parents.", "Lifecycle and layout", Common, 8, 3, false, true),
        UI_DEF("child_deleted", LV_EVENT_CHILD_DELETED, "Child deleted", "A child is deleted; this notification bubbles to its parents.", "Lifecycle and layout", Common, 8, 3, false, true),
        UI_DEF("delete", LV_EVENT_DELETE, "Before delete", "Inspect the widget before explicit deletion; never delete it recursively. Runtime teardown is suppressed.", "Lifecycle and layout", Common, 8, 3, true, false),
        UI_DEF("hit_test", LV_EVENT_HIT_TEST, "Hit test", "Advanced: adjust the native hit-test parameter without changing the widget tree.", "Advanced drawing", Common, 8, 3, true, false),
        UI_DEF("cover_check", LV_EVENT_COVER_CHECK, "Coverage check", "Advanced: report whether the widget covers an area through the native parameter.", "Advanced drawing", Common, 8, 3, true, false),
        UI_DEF("refr_ext_draw_size", LV_EVENT_REFR_EXT_DRAW_SIZE, "Extra draw size", "Advanced: provide the required extra drawing bounds through the native parameter.", "Advanced drawing", Common, 8, 3, true, false),
        UI_DEF("draw_main_begin", LV_EVENT_DRAW_MAIN_BEGIN, "Before main drawing", "Advanced: runs before the main drawing phase; keep it fast and avoid tree mutations.", "Advanced drawing", Common, 8, 3, true, false),
        UI_DEF("draw_main", LV_EVENT_DRAW_MAIN, "Main drawing", "Advanced: draw using the native event layer; do not change the widget tree.", "Advanced drawing", Common, 8, 3, true, false),
        UI_DEF("draw_main_end", LV_EVENT_DRAW_MAIN_END, "After main drawing", "Advanced: runs after the main drawing phase.", "Advanced drawing", Common, 8, 3, true, false),
        UI_DEF("draw_post_begin", LV_EVENT_DRAW_POST_BEGIN, "Before overlay drawing", "Advanced: runs before drawing over children.", "Advanced drawing", Common, 8, 3, true, false),
        UI_DEF("draw_post", LV_EVENT_DRAW_POST, "Overlay drawing", "Advanced: draw over children through the native event layer.", "Advanced drawing", Common, 8, 3, true, false),
        UI_DEF("draw_post_end", LV_EVENT_DRAW_POST_END, "After overlay drawing", "Advanced: runs after the overlay drawing phase.", "Advanced drawing", Common, 8, 3, true, false),
        UI_DEF("draw_task_added", LV_EVENT_DRAW_TASK_ADDED, "Draw task added", "Advanced: a native drawing task is added. Requires LVGL 9+.", "Advanced drawing", Common, 9, 0, true, false),
        UI_DEF("get_self_size", LV_EVENT_GET_SELF_SIZE, "Measure content", "Advanced: provide the control's native content size through the event parameter.", "Advanced drawing", Common, 8, 3, true, false)
    };
#undef UI_DEF
    return definitions;
}
inline const EventDefinition* Find(const std::string& name)
{
    for (const auto& event : Definitions()) if (name == event.name) return &event;
    return nullptr;
}
inline bool Supports(const std::string& name, unsigned major, unsigned minor)
{
    const auto* event = Find(name);
    return event && (major > event->minimumMajor || (major == event->minimumMajor && minor >= event->minimumMinor));
}
inline const char* Constant(const std::string& name) { const auto* event = Find(name); return event ? event->constant : nullptr; }
inline lv_event_code_t Code(const std::string& name)
{
#define UI_CODE(id, symbol) if(name == id) return symbol
    UI_CODE("clicked", LV_EVENT_CLICKED); UI_CODE("pressed", LV_EVENT_PRESSED); UI_CODE("pressing", LV_EVENT_PRESSING);
    UI_CODE("press_lost", LV_EVENT_PRESS_LOST); UI_CODE("short_clicked", LV_EVENT_SHORT_CLICKED);
    UI_CODE("long_pressed", LV_EVENT_LONG_PRESSED); UI_CODE("long_pressed_repeat", LV_EVENT_LONG_PRESSED_REPEAT); UI_CODE("released", LV_EVENT_RELEASED);
    UI_CODE("gesture", LV_EVENT_GESTURE); UI_CODE("key", LV_EVENT_KEY); UI_CODE("focused", LV_EVENT_FOCUSED); UI_CODE("defocused", LV_EVENT_DEFOCUSED); UI_CODE("leave", LV_EVENT_LEAVE);
    UI_CODE("scroll_begin", LV_EVENT_SCROLL_BEGIN); UI_CODE("scroll", LV_EVENT_SCROLL); UI_CODE("scroll_end", LV_EVENT_SCROLL_END);
    UI_CODE("value_changed", LV_EVENT_VALUE_CHANGED); UI_CODE("ready", LV_EVENT_READY); UI_CODE("cancel", LV_EVENT_CANCEL); UI_CODE("insert", LV_EVENT_INSERT);
    UI_CODE("refresh", LV_EVENT_REFRESH); UI_CODE("size_changed", LV_EVENT_SIZE_CHANGED); UI_CODE("style_changed", LV_EVENT_STYLE_CHANGED); UI_CODE("layout_changed", LV_EVENT_LAYOUT_CHANGED);
    UI_CODE("child_changed", LV_EVENT_CHILD_CHANGED); UI_CODE("child_created", LV_EVENT_CHILD_CREATED); UI_CODE("child_deleted", LV_EVENT_CHILD_DELETED); UI_CODE("delete", LV_EVENT_DELETE);
    UI_CODE("hit_test", LV_EVENT_HIT_TEST); UI_CODE("cover_check", LV_EVENT_COVER_CHECK); UI_CODE("refr_ext_draw_size", LV_EVENT_REFR_EXT_DRAW_SIZE);
    UI_CODE("draw_main_begin", LV_EVENT_DRAW_MAIN_BEGIN); UI_CODE("draw_main", LV_EVENT_DRAW_MAIN); UI_CODE("draw_main_end", LV_EVENT_DRAW_MAIN_END);
    UI_CODE("draw_post_begin", LV_EVENT_DRAW_POST_BEGIN); UI_CODE("draw_post", LV_EVENT_DRAW_POST); UI_CODE("draw_post_end", LV_EVENT_DRAW_POST_END); UI_CODE("get_self_size", LV_EVENT_GET_SELF_SIZE);
#if LV_VERSION_CHECK(9, 0, 0)
    UI_CODE("rotary", LV_EVENT_ROTARY); UI_CODE("indev_reset", LV_EVENT_INDEV_RESET); UI_CODE("scroll_throw_begin", LV_EVENT_SCROLL_THROW_BEGIN); UI_CODE("draw_task_added", LV_EVENT_DRAW_TASK_ADDED);
#endif
#if LV_VERSION_CHECK(9, 2, 0)
    UI_CODE("hover_over", LV_EVENT_HOVER_OVER); UI_CODE("hover_leave", LV_EVENT_HOVER_LEAVE);
#endif
#if LV_VERSION_CHECK(9, 3, 0)
    UI_CODE("single_clicked", LV_EVENT_SINGLE_CLICKED); UI_CODE("double_clicked", LV_EVENT_DOUBLE_CLICKED); UI_CODE("triple_clicked", LV_EVENT_TRIPLE_CLICKED);
#endif
#if LV_VERSION_CHECK(9, 5, 0)
    UI_CODE("state_changed", LV_EVENT_STATE_CHANGED);
#endif
#if LV_VERSION_CHECK(9, 6, 0)
    UI_CODE("checked", LV_EVENT_CHECKED); UI_CODE("unchecked", LV_EVENT_UNCHECKED); UI_CODE("gesture_up", LV_EVENT_GESTURE_UP); UI_CODE("gesture_down", LV_EVENT_GESTURE_DOWN); UI_CODE("gesture_left", LV_EVENT_GESTURE_LEFT); UI_CODE("gesture_right", LV_EVENT_GESTURE_RIGHT);
#endif
#undef UI_CODE
    return LV_EVENT_ALL;
}
inline const EventDefinition* FindCode(lv_event_code_t code)
{
    if(code == LV_EVENT_ALL) return nullptr;
    using Table=std::remove_cv_t<std::remove_reference_t<decltype(Definitions())>>;
    static const auto nativeCodes=[] {
        std::array<lv_event_code_t,std::tuple_size<Table>::value> result{};
        for(size_t i=0;i<result.size();++i)result[i]=Code(Definitions()[i].name);
        return result;
    }();
    for(size_t i=0;i<nativeCodes.size();++i)if(nativeCodes[i]==code)return &Definitions()[i];
    return nullptr;
}
// Text box is a composite with an editable native textarea. Value changes are
// already forwarded by its adapter; input/focus events need the real entry.
// Layout, drawing and deletion continue to describe the authored outer widget.
inline bool UsesTextEntry(const nlohmann::json& record,const std::string& event)
{
    if(!record.contains("textBox"))return false;
    for(const auto* name : {"clicked","pressed","pressing","press_lost","short_clicked","long_pressed","long_pressed_repeat","released",
        "single_clicked","double_clicked","triple_clicked","hover_over","hover_leave","focused","defocused","leave","key","rotary","indev_reset","insert","ready","cancel"})
        if(event==name)return true;
    return false;
}
inline std::vector<const EventDefinition*> ForWidget(const nlohmann::json& record)
{
    uint32_t groups = Common;
    for(const auto* type : {"arc", "slider", "bar", "dropdown", "roller", "checkbox", "cb", "switch", "button", "buttonMatrix", "buttonmatrix", "btnm", "calendar", "cal", "table", "chart", "tabview", "tileview", "spinbox", "textarea", "keyboard", "textBox", "colorwheel", "colorPicker", "radioGroup", "checkboxButton", "labeledCheckbox", "datePicker", "menu", "layerView", "imagebutton", "knob"})
        if(record.contains(type)) groups |= Value;
    for(const auto* type : {"textarea", "textBox", "keyboard"}) if(record.contains(type)) groups |= Text | Ready;
    for(const auto* type : {"spinbox", "messagebox", "msgbox", "calendar", "cal"}) if(record.contains(type)) groups |= Ready;
    // Composite checkbox/radio roots emit VALUE_CHANGED themselves; their
    // internal native checkbox children must not imply CHECKED on the root.
    for(const auto* type : {"checkbox", "cb", "switch"}) if(record.contains(type)) groups |= Checkable;
    if(record.contains("button")&&record.at("button").is_object()&&record.at("button").value("toggle",false))groups|=Checkable;
    std::vector<const EventDefinition*> result;
    for(const auto& event : Definitions()) if(event.widgets & groups) result.push_back(&event);
    return result;
}
}
