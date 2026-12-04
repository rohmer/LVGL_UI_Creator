#include "ui.h"
#include <type_traits>

static_assert(std::is_same<decltype(&ui_clock_set_format), bool (*)(lv_obj_t *, bool, bool)>::value, "Clock format API must be C compatible");
static_assert(std::is_same<ui_clock_time_source_t, bool (*)(void *, struct tm *)>::value, "Clock provider API must be C compatible");
extern "C" bool clock_cpp_api(lv_obj_t *clock)
{
    return clock && ui_advanced_part(clock,"Label") && ui_clock_get_text(clock);
}
