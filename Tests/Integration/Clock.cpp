#include <Serialization/AdvancedControls.h>
#include <Serialization/ObjectSerializer.h>
#include <Serialization/Project.h>
#include <Serialization/Xml.h>
#include <lvgl_runtime.h>
#include <climits>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace Serialization;
namespace {
void Check(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
void Flush(lv_display_t* display,const lv_area_t*,uint8_t*){lv_display_flush_ready(display);}
struct Source {struct tm value{};unsigned calls=0;bool available=true;};
bool Read(void* context,struct tm* output){auto& source=*static_cast<Source*>(context);++source.calls;*output=source.value;return source.available;}
void Set(Source& source,int year,int month,int day,int hour,int minute){source.value={};source.value.tm_year=year-1900;source.value.tm_mon=month-1;source.value.tm_mday=day;source.value.tm_hour=hour;source.value.tm_min=minute;}
bool TimerExists(lv_timer_t* expected){for(auto* timer=lv_timer_get_next(nullptr);timer;timer=lv_timer_get_next(timer))if(timer==expected)return true;return false;}
json Fixture(){return {{"formatVersion",2},{"runtimeTarget","9.6"},{"canvas",{{"width",320},{"height",240}}},
    {"obj",json::array({{{"oid",0},{"par",-1},{"base",{{"name","Clock"},{"coords",{{"x",10},{"y",12},{"width",220},{"height",84}}}}},{"clock",{{"use24Hour",true},{"showDate",true},{"useCompactFont",false}}}}})}};}
void FormatAndTimer()
{
    auto* clock=AdvancedControls::Create("clock");Check(clock,"Clock creation failed");
    Source source;Set(source,2028,2,29,13,5);
    Check(ui_adv_clock_set_time_source(clock,Read,&source),"Clock source registration failed");
    Check(std::string(ui_adv_clock_get_text(clock))=="1:05 PM","Default 12-hour time format is incorrect");
    AdvancedControls::Apply(clock,{{"use24Hour",true},{"showDate",true}});
    Check(std::string(ui_adv_clock_get_text(clock))=="13:05\n2028-02-29","24-hour time/date options did not update immediately");
    Set(source,2028,3,1,0,7);const auto calls=source.calls;
    lv_tick_inc(29999);lv_timer_handler();Check(source.calls==calls,"Clock refreshed before 30 seconds");
    lv_tick_inc(1);lv_timer_handler();Check(source.calls==calls+1,"Clock did not refresh at 30 seconds");
    Check(std::string(ui_adv_clock_get_text(clock))=="00:07\n2028-03-01","Clock did not refresh its date at midnight");
    AdvancedControls::Apply(clock,{{"use24Hour",false},{"showDate",false}});
    Check(std::string(ui_adv_clock_get_text(clock))=="12:07 AM","Midnight should display 12 AM");
    Set(source,2028,3,1,12,0);Check(ui_adv_clock_refresh(clock),"Explicit clock refresh failed");
    Check(std::string(ui_adv_clock_get_text(clock))=="12:00 PM","Noon should display 12 PM");
    auto* label=AdvancedControls::Part(clock,"Display");Check(label&&label==AdvancedControls::Part(clock,"Label"),"Clock display part is unavailable");
    lv_obj_set_style_text_color(clock,lv_color_hex(0x765432),LV_PART_MAIN);
    Check(lv_color_to_u32(lv_obj_get_style_text_color(label,LV_PART_MAIN))==lv_color_to_u32(lv_color_hex(0x765432)),"Clock label does not inherit text styling");
    auto* timer=ui_adv_clock_state(clock)->timer;Check(timer&&TimerExists(timer),"Clock timer is missing");
    const auto deletedCalls=source.calls;lv_obj_delete(clock);Check(!TimerExists(timer),"Deleting a clock leaked its refresh timer");
    lv_tick_inc(30000);lv_timer_handler();Check(source.calls==deletedCalls,"Deleted clock source was called again");
}
void InvalidAndReentry()
{
    auto* clock=ui_adv_clock_create(lv_screen_active());Source source;Set(source,2028,2,29,1,2);
    Check(ui_adv_clock_set_time_source(clock,Read,&source),"Clock source failed");
    source.value.tm_year=INT_MAX;Check(!ui_adv_clock_refresh(clock),"Out-of-range year was accepted");
    Check(std::string(ui_adv_clock_get_text(clock))=="--:--","Unavailable time needs a clear placeholder");
    Set(source,2027,2,29,1,2);Check(!ui_adv_clock_refresh(clock),"Invalid leap day was accepted");
    Set(source,2028,2,29,24,0);Check(!ui_adv_clock_refresh(clock),"Invalid hour was accepted");
    Set(source,2028,2,29,23,59);Check(ui_adv_clock_refresh(clock),"Valid time did not recover after unavailable time");
    source.available=false;Check(!ui_adv_clock_refresh(clock),"Unavailable time source was accepted");
    lv_obj_delete(clock);
    struct DeleteSource {lv_obj_t* root;bool called=false;} deleting{ui_adv_clock_create(lv_screen_active())};
    auto* timer=ui_adv_clock_state(deleting.root)->timer;
    const auto destroy=[](void* context,struct tm*)->bool {auto& state=*static_cast<DeleteSource*>(context);state.called=true;lv_obj_delete(state.root);return false;};
    Check(!ui_adv_clock_set_time_source(deleting.root,destroy,&deleting),"Source deletion was not reported by registration");
    Check(deleting.called&&!TimerExists(timer),"Source callback deletion leaked the clock timer");
}
void FontOptions()
{
    auto* clock=ui_adv_clock_create(lv_screen_active());Check(clock,"Clock creation failed for font options");
    auto* label=ui_adv_clock_part(clock,"Label");Check(label,"Clock font test has no label");
    Check(!ui_adv_clock_get_use_compact_font(clock),"Compact clock typography must be opt-in");
    Check(lv_obj_get_style_text_font(label,LV_PART_MAIN)==lv_obj_get_style_text_font(clock,LV_PART_MAIN),"Default clock font does not inherit the selected project font");
    lv_font_t projectFont=*LV_FONT_DEFAULT;
    lv_obj_set_style_text_font(clock,&projectFont,LV_PART_MAIN);
    Check(lv_obj_get_style_text_font(label,LV_PART_MAIN)==&projectFont,"A selected project font did not update the clock immediately");
#if UI_ADV_CLOCK_COMPACT_FONT
    const auto* compact=ui_adv_clock_font();Check(compact&&compact->fallback==nullptr,"Compact clock font must be self-contained");
    for(const unsigned char glyph:std::string("0123456789:- APM")) {
        lv_font_glyph_dsc_t descriptor{};
        Check(lv_font_get_glyph_dsc(compact,&descriptor,glyph,0),"Compact clock font is missing a required glyph");
        Check(descriptor.resolved_font==compact,"Clock glyph used a fallback font");
    }
    Check(ui_adv_clock_set_compact_font(clock,true),"Compact font could not be enabled");
    Check(ui_adv_clock_get_use_compact_font(clock)&&lv_obj_get_style_text_font(label,LV_PART_MAIN)==compact,"Compact opt-in did not update the label immediately");
    Check(lv_obj_get_style_text_font(clock,LV_PART_MAIN)==&projectFont,"Compact opt-in overwrote the selected project font");
    lv_obj_set_style_text_font(clock,LV_FONT_DEFAULT,LV_PART_MAIN);
    Check(lv_obj_get_style_text_font(label,LV_PART_MAIN)==compact,"An opted-in compact font lost its explicit setting");
    Check(ui_adv_clock_set_compact_font(clock,false),"Compact font could not be disabled");
    Check(lv_obj_get_style_text_font(label,LV_PART_MAIN)==LV_FONT_DEFAULT,"Disabling compact typography did not restore the default font immediately");
    lv_obj_set_style_text_font(clock,&projectFont,LV_PART_MAIN);
    Check(lv_obj_get_style_text_font(label,LV_PART_MAIN)==&projectFont,"Disabling compact typography prevented later custom font changes");
    lv_obj_set_style_text_font(label,&projectFont,LV_PART_MAIN);
    Check(ui_adv_clock_set_compact_font(clock,false)&&lv_obj_get_style_text_font(label,LV_PART_MAIN)==&projectFont,"Disabling compact typography removed an external label font override");
#else
    Check(!ui_adv_clock_set_compact_font(clock,true),"A profile without compact font data accepted compact typography");
    Check(ui_adv_clock_set_compact_font(clock,false),"Default typography failed without compact font data");
#endif
    auto* timer=ui_adv_clock_state(clock)->timer;
    lv_obj_set_hidden(clock,true);lv_obj_delete(clock);
    Check(!TimerExists(timer),"Deleting a hidden clock leaked its timer after font changes");
#if UI_ADV_CLOCK_COMPACT_FONT
    auto* deleting=ui_adv_clock_create(lv_screen_active());
    auto* deletingTimer=ui_adv_clock_state(deleting)->timer;
    auto* deletingLabel=ui_adv_clock_part(deleting,"Label");
    lv_obj_add_event_cb(deletingLabel,[](lv_event_t* event){lv_obj_delete(static_cast<lv_obj_t*>(lv_event_get_user_data(event)));},LV_EVENT_STYLE_CHANGED,deleting);
    Check(!ui_adv_clock_set_compact_font(deleting,true),"Font-style callback deletion was not reported by the clock setter");
    Check(!TimerExists(deletingTimer),"Font-style callback deletion leaked a clock timer");
#endif
}
void Persistence(const std::filesystem::path& output)
{
    Check(AdvancedControls::Normalize("clock",json::object())==json{{"use24Hour",false},{"showDate",false},{"useCompactFont",false}},"Clock defaults are incorrect");
    for(const auto* option:{"use24Hour","showDate","useCompactFont"}) {
        bool rejected=false;try{AdvancedControls::Normalize("clock",{{option,1}});}catch(const std::exception&){rejected=true;}
        Check(rejected,"Clock accepted a nonboolean property");
    }
    auto document=Fixture();const auto binary=Protobuf::Encode(EntityKind::Project,"project",document);const auto xml=Xml::Encode(EntityKind::Project,"project",document);
    Check(Protobuf::Decode(binary).data==document,"Protobuf lost clock options");Check(Xml::Decode(xml).data==document,"XML lost clock options");
    auto* object=ObjectSerializer::DeserializeObject(document.at("obj")[0]);Check(object&&AdvancedControls::Type(object)&&std::string(AdvancedControls::Type(object))=="clock","Clock was not deserialized");
    const auto saved=ObjectSerializer::SerializeObject(object);Check(saved.at("clock")==document.at("obj")[0].at("clock"),"Clock options changed on save");
    Check(!saved.at("clock").contains("text")&&!saved.at("clock").contains("time"),"A live clock reading was persisted");lv_obj_delete(object);
    for(bool borrowed:{false,true}) {
        lvgl_runtime_t* runtime=nullptr;char error[512]{};
        const bool loaded=borrowed?lvgl_runtime_load_memory_borrowed_assets(binary.data(),binary.size(),nullptr,&runtime,error,sizeof error):lvgl_runtime_load_memory(binary.data(),binary.size(),nullptr,&runtime,error,sizeof error);
        Check(loaded,error);auto* clock=lvgl_runtime_object(runtime,0,0);Check(clock&&AdvancedControls::Type(clock)&&std::string(AdvancedControls::Type(clock))=="clock","Runtime lost the clock");
        Source source;Set(source,2030,12,31,23,59);Check(ui_adv_clock_set_time_source(clock,Read,&source),"Runtime clock source failed");
        Check(std::string(ui_adv_clock_get_text(clock))=="23:59\n2030-12-31","Runtime did not load clock options");auto* timer=ui_adv_clock_state(clock)->timer;
        lvgl_runtime_destroy(runtime);Check(!TimerExists(timer),"Runtime teardown leaked its clock timer");
    }
    std::filesystem::create_directories(output);std::ofstream(output/"fixture.json")<<document.dump(2);std::ofstream(output/"fixture.xml")<<xml;
    std::ofstream file(output/"fixture.pb",std::ios::binary);file.write(reinterpret_cast<const char*>(binary.data()),static_cast<std::streamsize>(binary.size()));Check(bool(file),"Clock fixture could not be written");
}
}
int main(int argc,char** argv)
{
    try {
        Check(argc==2,"Pass the clock fixture output directory");lv_init();auto* display=lv_display_create(320,240);Check(display,"Display creation failed");
        uint8_t pixels[320*8*4]{};lv_display_set_buffers(display,pixels,nullptr,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);lv_display_set_flush_cb(display,Flush);
        lv_timer_handler();FormatAndTimer();InvalidAndReentry();FontOptions();Persistence(std::filesystem::u8path(argv[1]));lv_display_delete(display);lv_deinit();
        std::cout<<"PASS: clock formats, 30-second refresh, invalid time, lifecycle, JSON/Protobuf/XML and runtime\n";return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
