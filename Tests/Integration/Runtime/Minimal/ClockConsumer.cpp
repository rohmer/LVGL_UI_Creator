#include <lvgl_pb_esp32.h>
#include <Serialization/AdvancedControls.h>
#include <Serialization/ObjectSerializer.h>
#include <Serialization/Protobuf.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

#if !LVSERIAL_USE_CLOCK || !LV_USE_LABEL
#error Clock implementation and its label must be present in the Clock-only profile
#endif
#if LVSERIAL_USE_CLOCK_COMPACT_FONT
#error The current-font Clock profile must exclude the unused optional compact font
#endif
#if LV_USE_BUTTON || LV_USE_FLEX || LV_USE_CALENDAR || LV_USE_KEYBOARD || LV_USE_TEXTAREA || LV_USE_CHART || LV_USE_CANVAS || LVSERIAL_USE_ADVANCED_KEYBOARD
#error Clock-only profile must not link unrelated widgets or layout engines
#endif

namespace {
void Check(bool condition,const char* message) {if(!condition)throw std::runtime_error(message);}
void Flush(lv_display_t* display,const lv_area_t*,uint8_t*) {lv_display_flush_ready(display);}
struct Source {
    struct tm value{};
    unsigned calls=0;
};
bool Now(void* context,struct tm* output) {
    auto& source=*static_cast<Source*>(context);++source.calls;*output=source.value;return true;
}
size_t TimerCount() {
    size_t result=0;for(auto* timer=lv_timer_get_next(nullptr);timer;timer=lv_timer_get_next(timer))++result;return result;
}
}

int main() {
    try {
        using namespace Serialization;
        lv_init();
        auto* display=lv_display_create(320,240);Check(display,"Display allocation failed");
        lv_display_set_color_format(display,LV_COLOR_FORMAT_RGB565);
        const size_t bytes=320u*16u*2u;auto* pixels=std::malloc(bytes);Check(pixels,"Display buffer allocation failed");
        lv_display_set_buffers(display,pixels,nullptr,bytes,LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(display,Flush);
        const auto types=ObjectSerializer::SupportedTypes();
        Check(std::find(types.begin(),types.end(),"clock")!=types.end(),"Clock is missing from the minimal registry");
        Check(std::find(types.begin(),types.end(),"menu")==types.end(),"Unused advanced controls entered the registry");
        Check(lvgl_pb_embedded_project_count==1,"One Clock fixture must be embedded");
        const auto& project=lvgl_pb_embedded_projects[0];
        const auto document=Protobuf::Decode(project.data,project.size).data;
        int clockId=-1;size_t clocks=0;
        for(const auto& record:document.at("obj"))if(record.contains("clock")){clockId=record.at("oid").get<int>();++clocks;}
        Check(clocks==1,"Clock-only fixture must contain one root Clock widget");
        lv_timer_handler();const auto baselineTimers=TimerCount();
        for(unsigned cycle=0;cycle<3;++cycle) {
            lvgl_runtime_t* runtime=nullptr;char error[512]{};
            Check(lvgl_runtime_load_memory(project.data,project.size,nullptr,&runtime,error,sizeof error),error);
            auto* clock=lvgl_runtime_object(runtime,0,clockId);Check(clock,"Clock fixture did not produce an authored widget");
            Check(AdvancedControls::Type(clock)&&std::strcmp(AdvancedControls::Type(clock),"clock")==0,"Clock lost its composite type");
            Check(AdvancedControls::Part(clock,"Label"),"Clock label was not created");
            Source source;source.value.tm_year=128;source.value.tm_mon=1;source.value.tm_mday=29;
            source.value.tm_hour=23;source.value.tm_min=59;
            Check(ui_adv_clock_set_format(clock,true,true),"24-hour date format was rejected");
            Check(ui_adv_clock_set_time_source(clock,Now,&source),"Clock source registration failed");
            Check(std::strcmp(ui_adv_clock_get_text(clock),"23:59\n2028-02-29")==0,"Clock did not immediately render its source");
            const auto calls=source.calls;
            source.value.tm_mon=2;source.value.tm_mday=1;source.value.tm_hour=0;source.value.tm_min=0;
            lv_tick_inc(29999);lv_timer_handler();
            Check(source.calls==calls,"Clock refreshed before 30 seconds elapsed");
            Check(std::strcmp(ui_adv_clock_get_text(clock),"23:59\n2028-02-29")==0,"Clock changed before its timer elapsed");
            lv_tick_inc(1);lv_timer_handler();
            Check(source.calls==calls+1,"Clock did not refresh at 30 seconds");
            Check(std::strcmp(ui_adv_clock_get_text(clock),"00:00\n2028-03-01")==0,"Midnight/date transition was not rendered");
            Check(ui_adv_clock_set_format(clock,false,false),"12-hour time-only format was rejected");
            Check(std::strcmp(ui_adv_clock_get_text(clock),"12:00 AM")==0,"12-hour time-only display is incorrect");
            const auto saved=ObjectSerializer::SerializeObject(clock).at("clock");
            Check(saved==nlohmann::json{{"use24Hour",false},{"showDate",false},{"useCompactFont",false}},"Clock persisted generated time instead of configuration");
            Check(!ui_adv_clock_set_compact_font(clock,true),"Unbundled compact font was silently enabled");
            lv_refr_now(display);
            const auto finalCalls=source.calls;
            lvgl_runtime_destroy(runtime);
            Check(TimerCount()==baselineTimers,"Clock timer survived runtime destruction");
            lv_tick_inc(30000);lv_timer_handler();Check(source.calls==finalCalls,"Deleted Clock still requested time");
        }
        lv_display_delete(display);std::free(pixels);lv_deinit();
        std::puts("PASS: label-only Clock profile, 30-second rollover, format switching and timer cleanup");return 0;
    }catch(const std::exception& error){std::fprintf(stderr,"%s\n",error.what());return 1;}
}
