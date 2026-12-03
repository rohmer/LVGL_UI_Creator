#include "CCodeGenerator.h"
#include "MicroPythonCodeGenerator.h"
#include <Serialization/BasicWidgets.h>
#include <Serialization/ExtendedWidgets.h>
#include <Serialization/LVCalendar.h>
#include <Serialization/LVLabel.h>
#include <Serialization/Protobuf.h>
#include <Serialization/Xml.h>
#include <Serialization/ResourceArena.h>
#include <Serialization/WidgetPropertySettings.h>
#include <lvgl_runtime.h>
#include <src/widgets/scale/lv_scale_private.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#define CHECK(x) do {if(!(x))throw std::runtime_error(std::string("Line ")+std::to_string(__LINE__)+": " #x);}while(0)
using json=nlohmann::json;
namespace fs=std::filesystem;
using namespace Serialization;
json Settings() {
    json first={{"min",0},{"max",49}};
    first["styles"]["Main"]={{"arc_color",0xffcc2200u},{"arc_width",6}};
    first["styles"]["Indicator"]={{"text_color",0xff112233u},{"text_font","default"}};
    first["styles"]["Items"]={{"line_width",3}};
    json second={{"min",50},{"max",100}};
    second["styles"]["Main"]={{"line_color",0xff00bb44u},{"line_width",2}};
    return {{"min",0},{"max",100},{"ticks",11},{"majorEvery",5},{"postDraw",true},{"ticksOnTop",true},
        {"labels",{"Low","Middle","High"}},{"sections",json::array({first,second})}};
}
json Project() {
    return {{"canvas",{{"width",320},{"height",240}}},{"obj",json::array({
        {{"oid",1},{"base",{{"coords",{{"width",100},{"height",60}}},{"nativeStyles",json::array({{{"selector",0},{"values",{{"width",LV_PCT(50)},{"min_width",40},{"max_width",250},{"pad_left",7},{"bg_color",0xff123456u}}}}})},{"flags",{{"clickable",true},{"scrollable",true}}},{"scroll",{{"enabled",true},{"direction",LV_DIR_VER},{"scrollbar",LV_SCROLLBAR_MODE_ON},{"elastic",false},{"momentum",false}}}}},{"text","One\nTwo\nThree"},{"longmode",1},{"maxLines",2}},
        {{"oid",2},{"base",json::object()},{"switch",{{"checked",true},{"orientation",2}}}},
        {{"oid",3},{"base",{{"coords",{{"width",150},{"height",100}}}}},{"scale",Settings()}},
        {{"oid",4},{"base",json::object()},{"cal",{{"header","dropdown"},{"yearList","2028\n2027\n2026"},{"shown",{{"year",2026},{"month",6}}}}}},
        {{"oid",5},{"base",json::object()},{"window",{{"title","Window"},{"headerHeight",40},{"headerBase",{{"coords",{{"height",57}}},{"nativeStyles",json::array({{{"selector",0},{"values",{{"bg_color",0xff123456u},{"flex_flow",LV_FLEX_FLOW_COLUMN}}}}})}}},{"contentBase",{{"nativeStyles",json::array({{{"selector",0},{"values",{{"flex_grow",2}}}}})}}}}}},
        {{"oid",6},{"base",json::object()},{"arc",{{"min",0},{"max",100},{"value",40},{"mode",LV_ARC_MODE_REVERSE},{"rotation",90},{"knobOffset",15},{"changeRate",360},{"angle",{{"start",0},{"end",300}}},{"indicatorStart",40},{"indicatorEnd",200}}}},
        {{"oid",7},{"base",json::object()},{"bar",{{"range",{{"min",10},{"max",90}}},{"value",70},{"mode",LV_BAR_MODE_RANGE},{"startValue",25},{"orientation",LV_BAR_ORIENTATION_VERTICAL}}}},
        {{"oid",8},{"base",{{"flags",{{"checked",true}}}}},{"button",{{"text","Toggle"},{"toggle",true}}}},
        {{"oid",9},{"base",json::object()},{"led",{{"brightness",LV_LED_BRIGHT_MIN},{"color",0x3399ffu}}}},
        {{"oid",10},{"base",json::object()},{"led",{{"brightness",LV_LED_BRIGHT_MAX},{"color",0xff9933u}}}}
    })}};
}
void InspectCommon(lvgl_runtime_t* runtime) {
    auto* label=lvgl_runtime_object(runtime,0,1);
    CHECK(lv_obj_get_style_width(label,LV_PART_MAIN)==LV_PCT(50));CHECK(lv_obj_get_style_min_width(label,LV_PART_MAIN)==40 && lv_obj_get_style_max_width(label,LV_PART_MAIN)==250);
    CHECK(lv_obj_get_style_pad_left(label,LV_PART_MAIN)==7 && (lv_color_to_u32(lv_obj_get_style_bg_color(label,LV_PART_MAIN))&0xffffffu)==0x123456u);
    CHECK(lv_obj_is_clickable(label) && lv_obj_is_scrollable(label) && lv_obj_get_scroll_dir(label)==LV_DIR_VER && !lv_obj_is_scroll_elastic(label));
    auto* window=lvgl_runtime_object(runtime,0,5);auto* header=ExtendedWidgets::WindowHeader(window);auto* content=ExtendedWidgets::WindowContent(window);
    CHECK(lv_obj_get_style_height(header,LV_PART_MAIN)==57 && lv_obj_get_style_flex_flow(header,LV_PART_MAIN)==LV_FLEX_FLOW_COLUMN && lv_obj_get_style_flex_grow(content,LV_PART_MAIN)==2);
    auto* arc=lvgl_runtime_object(runtime,0,6);CHECK(lv_arc_get_min_value(arc)==0 && lv_arc_get_max_value(arc)==100 && lv_arc_get_value(arc)==40 && lv_arc_get_mode(arc)==LV_ARC_MODE_REVERSE);
    CHECK(lv_arc_get_rotation(arc)==90 && lv_arc_get_knob_offset(arc)==15 && lv_arc_get_change_rate(arc)==360 && lv_arc_get_angle_start(arc)==40 && lv_arc_get_angle_end(arc)==200);
    auto* bar=lvgl_runtime_object(runtime,0,7);CHECK(lv_bar_get_min_value(bar)==10 && lv_bar_get_max_value(bar)==90 && lv_bar_get_value(bar)==70 && lv_bar_get_start_value(bar)==25 && lv_bar_get_mode(bar)==LV_BAR_MODE_RANGE && lv_bar_get_orientation(bar)==LV_BAR_ORIENTATION_VERTICAL);
    auto* button=lvgl_runtime_object(runtime,0,8);CHECK(lv_obj_is_checkable(button) && lv_obj_is_checked(button));
    CHECK(lv_led_get_brightness(lvgl_runtime_object(runtime,0,9))==LV_LED_BRIGHT_MIN);
    CHECK(lv_led_get_brightness(lvgl_runtime_object(runtime,0,10))==LV_LED_BRIGHT_MAX);
}
void InspectScale(lv_obj_t* object) {
    const auto* native=reinterpret_cast<const lv_scale_t*>(object);
    CHECK(native->post_draw && native->draw_ticks_on_top);
    CHECK(native->custom_label_cnt==3 && std::string(native->txt_src[0])=="Low" && std::string(native->txt_src[2])=="High" && native->txt_src[3]==nullptr);
    CHECK(lv_ll_get_len(&native->section_ll)==2);
    bool found=false;
    for(auto* section=static_cast<lv_scale_section_t*>(lv_ll_get_head(&native->section_ll));section;section=static_cast<lv_scale_section_t*>(lv_ll_get_next(&native->section_ll,section))) {
        if(section->range_min!=0)continue;
        lv_style_value_t value{};
        CHECK(section->range_max==49 && section->main_style && section->indicator_style);
        CHECK(lv_style_get_prop(section->main_style,LV_STYLE_ARC_WIDTH,&value)==LV_STYLE_RES_FOUND && value.num==6);
        CHECK(lv_style_get_prop(section->indicator_style,LV_STYLE_TEXT_FONT,&value)==LV_STYLE_RES_FOUND && value.ptr==LV_FONT_DEFAULT);
        found=true;
    }
    CHECK(found);
}
void InspectCalendar(lv_obj_t* object) {
    lv_obj_t* header=nullptr;
    for(uint32_t i=0;i<lv_obj_get_child_count(object);++i)if(lv_obj_get_class(lv_obj_get_child(object,i))==&lv_calendar_header_dropdown_class)header=lv_obj_get_child(object,i);
    CHECK(header);auto* years=lv_obj_get_child(header,0);
    CHECK(std::string(lv_dropdown_get_options(years))=="2028\n2027\n2026");
    lv_dropdown_set_selected(years,1);lv_obj_send_event(years,LV_EVENT_VALUE_CHANGED,nullptr);
    CHECK(lv_calendar_get_showed_date(object)->year==2027);
}
void Reject(const std::function<void()>& action) {bool rejected=false;try{action();}catch(const std::exception&){rejected=true;}CHECK(rejected);}
json ConicalSnapshot(lv_obj_t* object) {
    for(const auto& style:NativeStyles::Read(object))
        if(style.value("selector",0u)==0 && style.at("values").contains("bg_grad"))return style.at("values").at("bg_grad");
    throw std::runtime_error("Missing conical gradient in native snapshot");
}
void CheckConicalSnapshotRoundtrip() {
    const auto points=json::array({json::array({LV_PCT(25),LV_PCT(60)})});
    json gradient={{"direction",LV_GRAD_DIR_CONICAL},{"extend",LV_GRAD_EXTEND_REPEAT},{"points",points},
        {"startAngle",30},{"endAngle",270},{"stops",json::array({
            {{"color",0xff112233u},{"opacity",255},{"fraction",0}},
            {{"color",0xffaabbccu},{"opacity",200},{"fraction",255}}
        })}};
    json base={{"coords",{{"width",120},{"height",90}}},
        {"nativeStyles",json::array({{{"selector",0},{"values",{{"bg_grad",gradient}}}}})}};
    auto* original=LVObject::FromJSON(base,lv_obj_create(lv_screen_active()));
    const auto snapshot=ConicalSnapshot(original);
    CHECK(snapshot.at("points").is_array() && snapshot.at("points").size()==1);
    CHECK(snapshot.at("points")[0].is_array() && snapshot.at("points")[0].size()==2);
    CHECK(snapshot.at("points")==points && snapshot.at("startAngle")==30 && snapshot.at("endAngle")==270);
    const json record={{"base",LVObject::ToJSON(original)}};
    const auto protobuf=Protobuf::Encode(EntityKind::Widget,"object",record);
    const auto xml=Xml::Encode(EntityKind::Widget,"object",record);
    for(bool asXml:{false,true}) {
        auto decoded=asXml?Xml::Decode(xml).data:Protobuf::Decode(protobuf).data;
        CHECK(decoded==record);
        auto* restored=LVObject::FromJSON(decoded.at("base"),lv_obj_create(lv_screen_active()));
        decoded=json::object(); // Restored descriptors must own their geometry.
        const auto restoredSnapshot=ConicalSnapshot(restored);
        CHECK(restoredSnapshot.at("points")==points && restoredSnapshot.at("points")[0].is_array());
        const auto* native=lv_obj_get_style_bg_grad(restored,LV_PART_MAIN);
        CHECK(native && native->dir==LV_GRAD_DIR_CONICAL);
        CHECK(native->params.conical.center.x==LV_PCT(25) && native->params.conical.center.y==LV_PCT(60));
        CHECK(native->params.conical.start_angle==30 && native->params.conical.end_angle==270);
        lv_obj_delete(restored);
    }
    base["nativeStyles"][0]["values"]["bg_grad"].erase("endAngle");
    NativeStyles::Apply(original,base.at("nativeStyles"));
    CHECK(ConicalSnapshot(original).at("endAngle")==360);
    CHECK(lv_obj_get_style_bg_grad(original,LV_PART_MAIN)->params.conical.end_angle==360);
    lv_obj_delete(original);
}
int main(int argc,char** argv) {
    try {
        CHECK(argc==2);fs::path output=fs::u8path(argv[1]);fs::create_directories(output);
        lv_init();auto* display=lv_display_create(320,240);CHECK(display);
        static uint8_t pixels[320*16*4];lv_display_set_buffers(display,pixels,nullptr,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(display,[](lv_display_t* d,const lv_area_t*,uint8_t*){lv_display_flush_ready(d);});
        ResourceArena arena;ResourceScope resources(arena);
        CheckConicalSnapshotRoundtrip();
        auto document=Project();
        auto* label=LVLabel::FromJSON(document["obj"][0]);CHECK(lv_label_get_max_lines(label)==2 && LVLabel::ToJSON(label).at("maxLines")==2);
        auto* toggle=BasicWidgets::FromJSON(document["obj"][1]);CHECK(lv_switch_get_orientation(toggle)==LV_SWITCH_ORIENTATION_VERTICAL);
        CHECK(BasicWidgets::ToJSON(toggle)["switch"]["orientation"]==2);
        auto* scale=ExtendedWidgets::FromJSON(document["obj"][2]);InspectScale(scale);
        auto* calendar=LVCalendar::FromJSON(document["obj"][3]);InspectCalendar(calendar);
        CHECK(LVCalendar::ToJSON(calendar)["cal"]["header"]=="dropdown");
        auto settings=Settings();settings["labels"][0]="Caller text changed";InspectScale(scale);
        for(int i=0;i<50;++i) {ExtendedWidgets::Apply(scale,{{"sections",json::array()}});ExtendedWidgets::Apply(scale,Settings());}
        InspectScale(scale);
        settings=Settings();settings["sections"][0]["styles"]["Indicator"]["text_font"]=LVFont::ToJSON(*const_cast<lv_font_t*>(LV_FONT_DEFAULT));
        ExtendedWidgets::Apply(scale,settings);const auto allocations=arena.allocations.size();
        for(int i=0;i<10;++i) {settings["sections"][0]["styles"]["Main"]["arc_width"]=5+i;ExtendedWidgets::Apply(scale,settings);}
        CHECK(arena.allocations.size()==allocations);
        LVCalendar::Apply(calendar,{{"header","arrow"}});CHECK(LVCalendar::ToJSON(calendar)["cal"]["header"]=="arrow");
        LVCalendar::Apply(calendar,document["obj"][3]["cal"]);InspectCalendar(calendar);
        auto* dropdown=BasicWidgets::Create("dropdown",lv_screen_active());LVObject::FromJSON(json::object(),dropdown);
        BasicWidgets::Apply(dropdown,{{"symbol",""}});CHECK(BasicWidgets::ToJSON(dropdown)["dropdown"]["symbol"]=="");
        BasicWidgets::Apply(dropdown,{{"symbol",nullptr}});CHECK(BasicWidgets::ToJSON(dropdown)["dropdown"]["symbol"].is_null());
        Reject([]{WidgetPropertySettings::Scale({{"labels",json::array({42})}});});
        Reject([]{WidgetPropertySettings::Scale({{"sections",std::vector<json>(65,json::object())}});});
        Reject([]{WidgetPropertySettings::Scale({{"sections",json::array({{{"min",50},{"max",10}}})}});});
        Reject([]{WidgetPropertySettings::Calendar({{"header","unknown"}});});
        for(const auto* invalid:{"2026\n2024","26","2026\n","2026\n2027"})Reject([&]{WidgetPropertySettings::Calendar({{"yearList",invalid}});});
        Reject([]{WidgetPropertySettings::MaxLines({{"maxLines",65536}});});
        Reject([]{WidgetPropertySettings::Orientation({{"orientation",3}});});
        const auto protobuf=Protobuf::Encode(EntityKind::Project,"project",document);CHECK(Protobuf::Decode(protobuf).data==document);
        const auto xml=Xml::Encode(EntityKind::Project,"project",document);CHECK(Xml::Decode(xml).data==document);
        for(bool asXml:{false,true}) {
            std::vector<uint8_t> bytes=asXml?std::vector<uint8_t>(xml.begin(),xml.end()):protobuf;lvgl_runtime_t* loaded=nullptr;char error[512]{};
            CHECK(lvgl_runtime_load_memory(bytes.data(),bytes.size(),nullptr,&loaded,error,sizeof error));
            std::unique_ptr<lvgl_runtime_t,decltype(&lvgl_runtime_destroy)> runtime(loaded,lvgl_runtime_destroy);
            CHECK(lv_label_get_max_lines(lvgl_runtime_object(loaded,0,1))==2);CHECK(lv_switch_get_orientation(lvgl_runtime_object(loaded,0,2))==LV_SWITCH_ORIENTATION_VERTICAL);
            InspectScale(lvgl_runtime_object(loaded,0,3));InspectCalendar(lvgl_runtime_object(loaded,0,4));
            InspectCommon(loaded);
        }
        CCodeGenerator code;CHECK(code.LoadProject(document));CHECK(code.ExportProject((output/"c").u8string()));
        for(const auto* target:{"9.5","9.3","9.2","9.1","8.3"}){CCodeGenerator old;old.SetTargetVersion(target);CHECK(old.LoadProject(document));CHECK(!old.ExportProject((output/target).u8string()));}
        MicroPythonCodeGenerator python;CHECK(python.LoadProject(document));CHECK(!python.ExportProject((output/"unsupported-mpy").u8string()));
        CHECK(python.GetLastError().find("maximum lines")!=std::string::npos);
        document["obj"][0]["maxLines"]=0;
        auto unsupported=document;unsupported["obj"][2]["scale"]["sections"][0]["styles"]["Main"]["text_leading_trim"]=1;
        CHECK(python.LoadProject(unsupported));CHECK(!python.ExportProject((output/"unsupported-section-mpy").u8string()));
        CHECK(python.GetLastError().find("text_leading_trim")!=std::string::npos);
        CHECK(python.LoadProject(document));CHECK(python.ExportProject((output/"micropython").u8string()));
        std::ofstream(output/"project.json")<<Project().dump(2);
        lv_display_delete(display);lv_deinit();
        std::cout<<"Widget properties: native settings, pooled lifetimes, reset, PB/XML/runtime, C and supported MicroPython export passed\n";
        return 0;
    } catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
