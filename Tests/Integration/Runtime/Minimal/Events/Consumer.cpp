#include <lvgl_pb_esp32.h>
#include <Serialization/CustomWidgets.h>
#include <Serialization/InteractionEvents.h>
#include <Serialization/ObjectSerializer.h>
#include <Serialization/Protobuf.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>

#if !LVSERIAL_EMBEDDED_RUNTIME || !LVSERIAL_MINIMAL_RUNTIME
#error The event fixture must use the generated embedded/minimal runtime
#endif
#if !LV_USE_BUTTON || !LV_USE_LABEL || !LV_USE_TEXTAREA || !LV_USE_FLEX || !LVSERIAL_USE_TEXTBOX
#error The event fixture needs only button, label, textarea and the Text box flex composite
#endif
#if LV_USE_SLIDER || LV_USE_DROPDOWN || LV_USE_ROLLER || LV_USE_CHART || LV_USE_CANVAS || LV_USE_IMAGE || LV_USE_KEYBOARD || LV_USE_BUTTONMATRIX || LV_USE_CHECKBOX || LV_USE_TABLE || LVSERIAL_USE_ADVANCED_KEYBOARD
#error Unrelated controls must not enter the minimal event source closure
#endif

namespace {
using json=nlohmann::json;
using Runtime=std::unique_ptr<lvgl_runtime_t,decltype(&lvgl_runtime_destroy)>;
void Check(bool okay,const char* message){if(!okay)throw std::runtime_error(message);}
unsigned flushes=0;
void Flush(lv_display_t* display,const lv_area_t*,uint8_t*){++flushes;lv_display_flush_ready(display);}
struct Trace {
    unsigned clicked=0,ready=0,insert=0,key=0;
    int32_t lastId=-1;
    lv_obj_t* lastTarget=nullptr;
};
bool HostCallback(lvgl_runtime_t* runtime,const char* handler,size_t screen,int32_t oid,lv_event_t* event,void* data)
{
    auto& trace=*static_cast<Trace*>(data);
    trace.lastId=oid;trace.lastTarget=static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    if(screen!=0)return false;
    if(!std::strcmp(handler,"on_button_clicked")) {
        ++trace.clicked;lvgl_runtime_value_t count{};
        if(!lvgl_runtime_get_variable(runtime,"count",&count))return false;
        count.integer_value+=10;
        return lvgl_runtime_set_variable(runtime,"count",&count);
    }
    if(!std::strcmp(handler,"on_box_ready")){++trace.ready;return true;}
    if(!std::strcmp(handler,"on_box_insert")){++trace.insert;return true;}
    if(!std::strcmp(handler,"on_box_key")){++trace.key;return true;}
    return false;
}
int64_t Count(lvgl_runtime_t* runtime)
{
    lvgl_runtime_value_t count{};Check(lvgl_runtime_get_variable(runtime,"count",&count),"Cannot read count");
    Check(count.type==LVGL_RUNTIME_INTEGER,"Count lost its integer type");return count.integer_value;
}
void CheckNoPrivateBodies(lv_obj_t* object)
{
    const auto saved=Serialization::ObjectSerializer::SerializeObject(object);
    for(const auto& action:saved.at("base").value("events",json::array()))
        if(action.at("action")=="code")Check(action.value("code",std::string{}).empty(),"Runtime widget metadata retained authoring code text");
}
}
int main()
{
    try {
        for(const auto& definition:Serialization::InteractionEvents::Definitions()) {
            Check(std::strcmp(definition.name,definition.label)==0,"Rich event labels entered embedded metadata");
            Check(!*definition.description&&!*definition.category,"Event help/category strings entered embedded metadata");
        }
        const auto types=Serialization::ObjectSerializer::SupportedTypes();
        for(const auto* type:{"button","label","textBox"})Check(std::find(types.begin(),types.end(),type)!=types.end(),"Required widget is missing");
        for(const auto* type:{"chart","slider","dropdown","advancedKeyboard","checkbox","qrcode"})Check(std::find(types.begin(),types.end(),type)==types.end(),"An unrelated widget entered the registry");
        Check(lvgl_pb_embedded_project_count==1,"Expected one embedded event project");
        const auto& project=lvgl_pb_embedded_projects[0];
        const auto original=Serialization::Protobuf::Decode(project.data,project.size);
        Check(original.data.at("obj")[0].at("base").at("events")[0].at("code").get<std::string>().find("UI_CREATOR_BODY_MUST_NOT_EXECUTE")!=std::string::npos,
              "The codec did not preserve authoring code before runtime load");
        lv_init();auto* display=lv_display_create(320,240);Check(display,"Cannot create display");
        lv_display_set_color_format(display,LV_COLOR_FORMAT_RGB565);
        std::unique_ptr<void,decltype(&std::free)> pixels(std::malloc(320*16*2),std::free);Check(bool(pixels),"Cannot allocate draw buffer");
        lv_display_set_buffers(display,pixels.get(),nullptr,320*16*2,LV_DISPLAY_RENDER_MODE_PARTIAL);lv_display_set_flush_cb(display,Flush);
        auto* previous=lv_screen_active();
        for(unsigned cycle=0;cycle<3;++cycle) {
            Trace trace;lvgl_runtime_t* raw=nullptr;char error[512]{};
            Check(lvgl_pb_esp32_load_embedded(project.name,nullptr,&raw,error,sizeof error),error);Runtime runtime(raw,lvgl_runtime_destroy);
            Check(std::strlen(lvgl_runtime_error(raw))==0,"Loading executed an unregistered native callback");
            Check(lvgl_runtime_set_event_callback(raw,HostCallback,&trace),"Cannot register host callbacks");
            auto* button=lvgl_runtime_object(raw,0,7);auto* box=lvgl_runtime_object(raw,0,9);auto* label=lvgl_runtime_object(raw,0,10);
            Check(button&&box&&label,"Event fixture objects are missing");auto* entry=Serialization::CustomWidgets::Part(box,"Entry");Check(entry,"Text box entry is missing");
            CheckNoPrivateBodies(button);CheckNoPrivateBodies(box);
            lv_obj_send_event(button,LV_EVENT_CLICKED,nullptr);
            Check(trace.clicked==1&&trace.lastId==7&&trace.lastTarget==button,"Button callback lost its source identity");
            Check(Count(raw)==12&&!std::strcmp(lv_label_get_text(label),"12"),"Host and built-in actions did not execute in order");
            Check(lvgl_runtime_set_event_callback(raw,nullptr,nullptr),"Cannot clear callbacks");
            lv_obj_send_event(button,LV_EVENT_CLICKED,nullptr);
            Check(trace.clicked==1&&Count(raw)==12,"An unresolved callback ran later actions");
            Check(std::strstr(lvgl_runtime_error(raw),"on_button_clicked")!=nullptr,"Unresolved callback did not report its name");
            Check(lvgl_runtime_set_event_callback(raw,HostCallback,&trace),"Cannot restore callbacks");
            lv_textarea_add_text(entry,"x");Check(trace.insert>0&&trace.lastId==9&&trace.lastTarget==entry,"Text box insertion did not route the real Entry event");
            uint32_t key=LV_KEY_LEFT;lv_obj_send_event(entry,LV_EVENT_KEY,&key);
            Check(trace.key==1&&trace.lastId==9&&trace.lastTarget==entry,"Text box key event lost its authored widget ID");
            lv_obj_send_event(entry,LV_EVENT_READY,nullptr);
            Check(trace.ready==1&&trace.lastId==9&&trace.lastTarget==entry,"Text box Ready callback did not use native Entry");
            Check(lv_obj_is_hidden(box)&&!lv_obj_is_hidden(entry),"This widget action targeted Entry instead of the authored Text box root");
            Check(std::strlen(lvgl_runtime_error(raw))==0,"Native event execution reported an error");
            CheckNoPrivateBodies(button);CheckNoPrivateBodies(box);
            lv_refr_now(display);Check(flushes>0,"Minimal event component did not render");
            runtime.reset();Check(lv_screen_active()==previous,"Runtime cleanup did not restore the previous screen");
        }
        const auto unchanged=Serialization::Protobuf::Decode(project.data,project.size);
        Check(unchanged.data==original.data,"Runtime changed its immutable embedded input");
        lv_display_delete(display);pixels.reset();lv_deinit();
        std::puts("Embedded metadata stripping, minimal source closure, host callbacks, Text box Entry routing, authored self targets and code-body disposal passed");
        return 0;
    }catch(const std::exception& error){std::fprintf(stderr,"%s\n",error.what());return 1;}
}
