#include "ui_events.h"
#include <string>

namespace {
int pressedCalls = 0, deletedCalls = 0, childCalls = 0, bubbledChildCalls = 0, customReadyCalls = 0, customChangedCalls = 0;
}
void on_shared_pressed(lv_event_t* event)
{
    auto* source = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    ++pressedCalls;
    lv_obj_set_style_border_width(source, 3, LV_PART_MAIN);
}
void on_live_delete(lv_event_t*) { ++deletedCalls; }
void on_child_created(lv_event_t* event)
{
    ++childCalls;
    if (lv_event_get_target(event) != lv_event_get_current_target(event)) ++bubbledChildCalls;
}
extern "C" int test_native_pressed_calls(void) { return pressedCalls; }
void on_custom_ready(lv_event_t* event)
{
    auto* entry=static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    if(std::string(lv_textarea_get_text(entry))=="custom")++customReadyCalls;
}
void on_custom_changed(lv_event_t*) { ++customChangedCalls; }
extern "C" int test_native_deleted_calls(void) { return deletedCalls; }
extern "C" int test_native_child_calls(void) { return childCalls; }
extern "C" int test_native_bubbled_child_calls(void) { return bubbledChildCalls; }
extern "C" int test_native_custom_ready_calls(void) { return customReadyCalls; }
extern "C" int test_native_custom_changed_calls(void) { return customChangedCalls; }
