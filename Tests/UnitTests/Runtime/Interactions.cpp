#include "catch.hpp"
#if __has_include(<RuntimeCompat.h>)
#include <RuntimeCompat.h>
#endif
#include "lvgl_runtime.h"
#include "CCodeGenerator.h"
#include <Serialization/InteractionActions.h>
#include <Serialization/LVVariable.h>
#include <Serialization/ObjectSerializer.h>
#include <Serialization/ObjectUserData.h>
#include <Serialization/Page.h>
#include <Serialization/Protobuf.h>
#include <Serialization/CustomWidgets.h>
#include <Serialization/Xml.h>
#if __has_include(<src/core/lv_obj_event_private.h>)
#include <src/core/lv_obj_event_private.h>
#endif
#include <cstring>
#include <memory>
#include <vector>
using json=nlohmann::json;
namespace {
json Widget(int oid,const char* kind,int x,int y,int width,int height) {return {{"oid",oid},{"par",-1},{"base",{{"coords",{{"x",x},{"y",y},{"width",width},{"height",height}}}}},{kind,json::object()}};}
json Document(){auto button=Widget(7,"button",10,10,100,50),entry=Widget(9,"textarea",10,70,150,50),panel=Widget(10,"text",180,70,80,50);entry["textarea"]["text"]="";panel["text"]="Result";button["base"]["events"]=json::array({{{"event","clicked"},{"action","validate"},{"targetOid",9},{"required",true},{"min",10},{"max",20}},{{"event","clicked"},{"action","increment_variable"},{"variable","count"},{"value",2},{"condition",{{"variable","enabled"},{"op","truthy"}}}},{{"event","clicked"},{"action","hide"},{"targetOid",10}}});Serialization::VariableData count;count.name="count";count.history=5;Serialization::VariableData enabled;enabled.name="enabled";enabled.type=Serialization::VariableType::Boolean;enabled.defaultValue=true;return {{"obj",json::array({button,entry,panel})},{"canvas",{{"width",320},{"height",240}}},{"variables",json::array({Serialization::LVVariable::ToJSON(count),Serialization::LVVariable::ToJSON(enabled)})}};}
}
TEST_CASE("Portable interactions validate input before typed variable and widget actions", "[runtime][interactions]") {
    auto document=Document();auto bytes=Serialization::Protobuf::Encode(Serialization::EntityKind::Project,"project",document);lvgl_runtime_t* raw=nullptr;char error[256]{};REQUIRE(lvgl_runtime_load_memory(bytes.data(),bytes.size(),nullptr,&raw,error,sizeof error));std::unique_ptr<lvgl_runtime_t,decltype(&lvgl_runtime_destroy)> runtime(raw,lvgl_runtime_destroy);
    auto* button=static_cast<lv_obj_t*>(lvgl_runtime_object(raw,0,7));auto* entry=static_cast<lv_obj_t*>(lvgl_runtime_object(raw,0,9));auto* panel=static_cast<lv_obj_t*>(lvgl_runtime_object(raw,0,10));REQUIRE(button);REQUIRE(entry);REQUIRE(panel);
    lv_obj_send_event(button,LV_EVENT_CLICKED,nullptr);lvgl_runtime_value_t value{};REQUIRE(lvgl_runtime_get_variable(raw,"count",&value));CHECK(value.integer_value==0);CHECK(lv_obj_has_state(entry,LV_STATE_USER_4));CHECK_FALSE(lv_obj_is_hidden(panel));
    lv_textarea_set_text(entry,"17");lv_obj_send_event(button,LV_EVENT_CLICKED,nullptr);REQUIRE(lvgl_runtime_get_variable(raw,"count",&value));CHECK(value.integer_value==2);CHECK_FALSE(lv_obj_has_state(entry,LV_STATE_USER_4));CHECK(lv_obj_is_hidden(panel));
    lvgl_runtime_value_t enabled{};enabled.type=LVGL_RUNTIME_BOOLEAN;enabled.boolean_value=false;REQUIRE(lvgl_runtime_set_variable(raw,"enabled",&enabled));lv_obj_send_event(button,LV_EVENT_CLICKED,nullptr);REQUIRE(lvgl_runtime_get_variable(raw,"count",&value));CHECK(value.integer_value==2);
    lv_obj_delete(panel);lv_obj_send_event(button,LV_EVENT_CLICKED,nullptr);CHECK(std::strstr(lvgl_runtime_error(raw),"missing widget")!=nullptr);lv_obj_delete(button);
}
TEST_CASE("Authored action targets follow objects through dense save IDs and deletion", "[runtime][interactions]") {
    auto record=Widget(50,"button",0,0,80,44);record["base"]["events"]=json::array({{{"action","toggle"},{"targetOid",90}}});auto target=Widget(90,"text",0,60,80,44);auto objects=Serialization::Page::FromJSON({{"obj",json::array({record,target})}});REQUIRE(objects.size()==2);
    static_cast<ObjectUserData*>(lv_obj_get_user_data(objects[0]))->objectID=1000;static_cast<ObjectUserData*>(lv_obj_get_user_data(objects[1]))->objectID=2000;
    auto saved=Serialization::Page::ToJSON({objects[1],objects[0]});CHECK(saved["obj"][1]["base"]["events"][0]["targetOid"]==0);
    auto* source=objects[0];lv_obj_delete(objects[1]);saved=Serialization::Page::ToJSON({source});CHECK(saved["obj"][0]["base"]["events"][0]["targetOid"]==-2);lv_obj_delete(source);
}
TEST_CASE("Runtime visibility actions preserve unrelated object flags", "[runtime][interactions]") {
    auto document = Document();
    document["obj"][0]["base"]["events"] = json::array({
        {{"event", "clicked"}, {"action", "toggle"}, {"targetOid", 10}},
        {{"event", "ready"}, {"action", "hide"}, {"targetOid", 10}},
        {{"event", "value_changed"}, {"action", "show"}, {"targetOid", 10}}
    });
    auto bytes = Serialization::Protobuf::Encode(Serialization::EntityKind::Project, "project", document);
    lvgl_runtime_t* raw = nullptr;
    char error[256]{};
    REQUIRE(lvgl_runtime_load_memory(bytes.data(), bytes.size(), nullptr, &raw, error, sizeof error));
    std::unique_ptr<lvgl_runtime_t, decltype(&lvgl_runtime_destroy)> runtime(raw, lvgl_runtime_destroy);
    auto* source = static_cast<lv_obj_t*>(lvgl_runtime_object(raw, 0, 7));
    auto* panel = static_cast<lv_obj_t*>(lvgl_runtime_object(raw, 0, 10));
    REQUIRE(source);
    REQUIRE(panel);
    lv_obj_set_clickable(panel, true);
    lv_obj_set_scrollable(panel, false);
    auto check = [&](bool hidden) {
        CHECK(lv_obj_is_hidden(panel) == hidden);
        CHECK(lv_obj_is_clickable(panel));
        CHECK_FALSE(lv_obj_is_scrollable(panel));
        CHECK(std::strlen(lvgl_runtime_error(raw)) == 0);
    };
    lv_obj_send_event(source, LV_EVENT_CLICKED, nullptr); check(true);
    lv_obj_send_event(source, LV_EVENT_CLICKED, nullptr); check(false);
    lv_obj_send_event(source, LV_EVENT_READY, nullptr); check(true);
    lv_obj_send_event(source, LV_EVENT_READY, nullptr); check(true);
    lv_obj_send_event(source, LV_EVENT_VALUE_CHANGED, nullptr); check(false);
    lv_obj_send_event(source, LV_EVENT_VALUE_CHANGED, nullptr); check(false);
}
TEST_CASE("Action schema rejects invalid bounds and conditions", "[runtime][interactions]") {
    CHECK_THROWS(Serialization::InteractionActions::Normalize(json::array({{{"action","validate"},{"min",20},{"max",10}}})));
    CHECK_THROWS(Serialization::InteractionActions::Normalize(json::array({{{"action","navigate"},{"screen",-1}}})));
    CHECK_THROWS(Serialization::InteractionActions::Normalize(json::array({{{"action","hide"},{"condition",{{"variable","count"},{"op","javascript"}}}}})));
}
TEST_CASE("C export emits portable interactions for each supported target", "[targets][interactions]") {
    for(const char* target:{"9.6","9.5","9.3","9.2","9.1","8.3"}){CCodeGenerator generator;generator.SetTargetVersion(target);REQUIRE(generator.LoadProject(Document()));json summary;bool okay=generator.Preflight(summary);INFO(generator.GetLastError());CHECK(okay);}
    auto document=Document();document["obj"][0]["base"]["events"][2]["targetOid"]=999;CCodeGenerator generator;REQUIRE(generator.LoadProject(document));json summary;CHECK_FALSE(generator.Preflight(summary));CHECK(generator.GetLastError().find("missing widget")!=std::string::npos);
}

namespace {
json Code(const char* event,const char* handler,const std::string& body={}) {
    return {{"event",event},{"action","code"},{"handler",handler},{"language","c"},{"code",body}};
}
using Loaded=std::unique_ptr<lvgl_runtime_t,decltype(&lvgl_runtime_destroy)>;
Loaded LoadCode(const json& document,const lvgl_runtime_options_t* options=nullptr,uint32_t flags=0) {
    const auto bytes=Serialization::Protobuf::Encode(Serialization::EntityKind::Project,"project",document);
    lvgl_runtime_t* value=nullptr;char error[512]{};
    const bool okay=lvgl_runtime_load_memory_ex(bytes.data(),bytes.size(),options,flags,&value,error,sizeof error);
    INFO(error);REQUIRE(okay);return Loaded(value,lvgl_runtime_destroy);
}
struct EventTrace {
    std::vector<std::string> names;
    std::vector<lv_event_code_t> codes;
    std::vector<int32_t> ids;
    std::vector<lv_obj_t*> targets;
    bool navigateOkay=false,callbackChangeRejected=false;
};
bool RecordEvent(lvgl_runtime_t* runtime,const char* name,size_t,int32_t oid,lv_event_t* event,void* data) {
    auto& trace=*static_cast<EventTrace*>(data);
    trace.names.emplace_back(name);trace.codes.push_back(lv_event_get_code(event));trace.ids.push_back(oid);
    trace.targets.push_back(static_cast<lv_obj_t*>(lv_event_get_current_target(event)));
    if(!std::strcmp(name,"remove_source"))lv_obj_delete(static_cast<lv_obj_t*>(lv_event_get_current_target(event)));
    else if(!std::strcmp(name,"go_to_second"))trace.navigateOkay=lvgl_runtime_show_screen(runtime,1);
    else if(!std::strcmp(name,"destroy_runtime")) {
        lvgl_runtime_destroy(runtime);
        // A reentrant host pump must not repeatedly reschedule destruction
        // while this very callback is still on the stack.
        lv_tick_inc(1);lv_timer_handler();
        trace.callbackChangeRejected=!lvgl_runtime_set_event_callback(runtime,RecordEvent,data);
    }
    return true;
}
void EventTimers() {for(unsigned i=0;i<4;++i){lv_tick_inc(2);lv_timer_handler();}}
struct TestGroup {
    lv_group_t* previous=lv_group_get_default();
    lv_group_t* group=lv_group_create();
    TestGroup(){lv_group_set_default(group);}
    ~TestGroup(){lv_group_set_default(previous);lv_group_delete(group);}
};
}

TEST_CASE("Event code schema preserves sources and rejects malformed callbacks", "[runtime][interactions][event-code]") {
    using namespace Serialization;
    const std::string body="const char *message = \"Caf\xc3\xa9 <ready> & saved\";\n(void)message;\n";
    auto action=Code("long_pressed","app_button_held",body);action["language"]="cpp";action["enabled"]=false;
    const auto normalized=InteractionActions::Normalize(json::array({action}));
    CHECK(normalized[0]["code"]==body);CHECK(normalized[0]["language"]=="cpp");CHECK(normalized[0]["enabled"]==false);
    auto document=Document();document["obj"][0]["base"]["events"]=normalized;
    const auto bytes=Protobuf::Encode(EntityKind::Project,"project",document);
    CHECK(Protobuf::Decode(bytes).data["obj"][0]["base"]["events"]==normalized);
    const auto xml=Xml::Encode(EntityKind::Project,"project",document);
    CHECK(Xml::Decode(xml).data["obj"][0]["base"]["events"]==normalized);
    for(const std::string& name:{"", "void", "class", "two words", "app::callback", "ui_create", "lv_obj_delete", "__reserved", "_Reserved", "caf\xc3\xa9"}) {
        auto invalid=Code("clicked",name.c_str());
        CHECK_THROWS(InteractionActions::Normalize(json::array({invalid})));
    }
    auto invalid=Code("clicked","on_clicked");invalid["code"]=std::string("a\0b",3);CHECK_THROWS(InteractionActions::Normalize(json::array({invalid})));
    invalid["code"]=std::string(64*1024+1,'x');CHECK_THROWS(InteractionActions::Normalize(json::array({invalid})));
    invalid=Code("clicked","on_clicked");invalid["language"]="python";CHECK_THROWS(InteractionActions::Normalize(json::array({invalid})));
    invalid=Code("clicked","on_clicked");invalid["enabled"]=1;CHECK_THROWS(InteractionActions::Normalize(json::array({invalid})));
    CHECK_THROWS(InteractionActions::Normalize(json::array({{{"event","delete"},{"action","hide"},{"targetOid",-1}}})));
    CHECK_THROWS(InteractionActions::Normalize(json::array({{{"event","draw_main"},{"action","navigate"},{"screen",0}}})));
    CHECK(InteractionActions::Normalize(json::array({{{"action","hide"},{"targetOid",-1}}}))[0]==json({{"event","clicked"},{"action","hide"},{"targetOid",-1}}));
}

TEST_CASE("The event catalog follows native widget aliases and backend versions", "[runtime][interactions][event-code]") {
    using namespace Serialization::InteractionEvents;
    auto offered=[](const char* kind,const char* event) {
        const auto values=ForWidget({{kind,json::object()}});
        return std::any_of(values.begin(),values.end(),[&](const EventDefinition* value){return std::strcmp(value->name,event)==0;});
    };
    for(const auto* kind:{"btnm","cal","cb","dropdown","roller","layerView","textBox","radioGroup","checkboxButton","labeledCheckbox","datePicker","menu"})CHECK(offered(kind,"value_changed"));
    for(const auto* kind:{"canvas","img","text","line","imagebutton","unknownWidget"})CHECK(offered(kind,"clicked"));
    CHECK(offered("cb","checked"));CHECK(offered("switch","unchecked"));CHECK_FALSE(offered("checkboxButton","checked"));CHECK_FALSE(offered("labeledCheckbox","unchecked"));
    CHECK(offered("messagebox","ready"));CHECK(offered("textBox","insert"));CHECK_FALSE(offered("text","insert"));
    CHECK_FALSE(Find("create"));CHECK_FALSE(Find("screen_loaded"));
    CHECK(Supports("clicked",8,3));CHECK_FALSE(Supports("hover_over",9,1));CHECK(Supports("hover_over",9,2));
    CHECK_FALSE(Supports("double_clicked",9,2));CHECK(Supports("double_clicked",9,3));CHECK_FALSE(Supports("checked",9,5));CHECK(Supports("checked",9,6));
    REQUIRE(FindCode(LV_EVENT_CLICKED));CHECK(std::strcmp(FindCode(LV_EVENT_CLICKED)->name,"clicked")==0);
}

TEST_CASE("Runtime resolves native callbacks without executing embedded source text", "[runtime][interactions][event-code]") {
    auto document=Document();
    const std::string body(32*1024,'x');
    document["obj"][0]["base"]["events"]=json::array({Code("pressed","on_pressed",body),Code("key","on_key"),Code("clicked","on_clicked"),Code("clicked","disabled_handler")});
    document["obj"][0]["base"]["events"][3]["enabled"]=false;
    auto runtime=LoadCode(document);auto* source=lvgl_runtime_object(runtime.get(),0,7);REQUIRE(source);
    lv_obj_send_event(source,LV_EVENT_CLICKED,nullptr);
    CHECK(std::strstr(lvgl_runtime_error(runtime.get()),"on_clicked")!=nullptr);
    EventTrace trace;REQUIRE(lvgl_runtime_set_event_callback(runtime.get(),RecordEvent,&trace));
    lv_obj_send_event(source,LV_EVENT_PRESSED,nullptr);uint32_t key='Q';lv_obj_send_event(source,LV_EVENT_KEY,&key);lv_obj_send_event(source,LV_EVENT_CLICKED,nullptr);
    CHECK(trace.names==std::vector<std::string>{"on_pressed","on_key","on_clicked"});
    CHECK(trace.codes==std::vector<lv_event_code_t>{LV_EVENT_PRESSED,LV_EVENT_KEY,LV_EVENT_CLICKED});
    CHECK(trace.ids==std::vector<int32_t>{7,7,7});CHECK(trace.targets[0]==source);CHECK(std::strlen(lvgl_runtime_error(runtime.get()))==0);
    const auto saved=Serialization::ObjectSerializer::SerializeObject(source);
    CHECK(saved["base"]["events"][0].value("code",std::string{}).empty());
    REQUIRE(lvgl_runtime_set_event_callback(runtime.get(),nullptr,nullptr));
    lv_obj_send_event(source,LV_EVENT_CLICKED,nullptr);CHECK(trace.names.size()==3);CHECK(std::strstr(lvgl_runtime_error(runtime.get()),"not registered")!=nullptr);
}

TEST_CASE("Code callbacks can delete their source and stop later actions", "[runtime][interactions][event-code]") {
    auto document=Document();document["obj"][0]["base"]["events"]=json::array({Code("clicked","remove_source"),Code("delete","on_delete"),{{"event","clicked"},{"action","hide"},{"targetOid",10}}});
    auto runtime=LoadCode(document);EventTrace trace;REQUIRE(lvgl_runtime_set_event_callback(runtime.get(),RecordEvent,&trace));
    auto* source=lvgl_runtime_object(runtime.get(),0,7);REQUIRE(source);lv_obj_send_event(source,LV_EVENT_CLICKED,nullptr);
    CHECK(trace.names==std::vector<std::string>{"remove_source","on_delete"});
    CHECK(lvgl_runtime_object(runtime.get(),0,7)==nullptr);CHECK_FALSE(lv_obj_is_hidden(lvgl_runtime_object(runtime.get(),0,10)));
    CHECK(std::strlen(lvgl_runtime_error(runtime.get()))==0);
    runtime.reset();CHECK(trace.names.size()==2);
}

TEST_CASE("Composite text boxes route native editing events but keep authored self targets", "[runtime][interactions][event-code]") {
    auto box=Widget(70,"textBox",8,8,220,60);box["textBox"]={{"text","start"},{"numeric",false}};
    box["base"]["events"]=json::array({Code("ready","on_ready"),Code("insert","on_insert"),Code("key","on_key"),{{"event","ready"},{"action","hide"},{"targetOid",-1}}});
    auto runtime=LoadCode({{"canvas",{{"width",320},{"height",240}}},{"obj",json::array({box})}});
    auto* root=lvgl_runtime_object(runtime.get(),0,70);REQUIRE(root);auto* entry=Serialization::CustomWidgets::Part(root,"Entry");REQUIRE(entry);
    EventTrace trace;REQUIRE(lvgl_runtime_set_event_callback(runtime.get(),RecordEvent,&trace));
    lv_textarea_add_text(entry,"x");uint32_t key=LV_KEY_LEFT;lv_obj_send_event(entry,LV_EVENT_KEY,&key);lv_obj_send_event(entry,LV_EVENT_READY,nullptr);
    CHECK(std::find(trace.names.begin(),trace.names.end(),"on_insert")!=trace.names.end());
    CHECK(std::find(trace.names.begin(),trace.names.end(),"on_key")!=trace.names.end());
    CHECK(std::find(trace.names.begin(),trace.names.end(),"on_ready")!=trace.names.end());
    CHECK(std::all_of(trace.ids.begin(),trace.ids.end(),[](int32_t id){return id==70;}));
    CHECK(std::all_of(trace.targets.begin(),trace.targets.end(),[&](lv_obj_t* value){return value==entry;}));
    CHECK(lv_obj_is_hidden(root));CHECK_FALSE(lv_obj_is_hidden(entry));
}

TEST_CASE("Runtime callbacks can request destruction during nested navigation safely", "[runtime][interactions][event-code]") {
    TestGroup group;
    auto first=Widget(7,"button",8,8,100,44);first["base"]["events"]=json::array({Code("clicked","go_to_second"),Code("clicked","must_not_run"),Code("delete","teardown_must_not_run")});
    auto second=Widget(20,"textarea",8,8,180,44);second["textarea"]={{"text","second"}};second["base"]["events"]=json::array({Code("focused","destroy_runtime"),Code("delete","teardown_must_not_run")});
    json document={{"canvas",{{"width",320},{"height",240}}},{"screens",json::array({{{"canvas",{{"width",320},{"height",240}}},{"obj",json::array({first})}},{{"canvas",{{"width",320},{"height",240}}},{"obj",json::array({second})}}})}};
    lvgl_runtime_options_t options{};options.load_initial_screen=false;
    auto runtime=LoadCode(document,&options);EventTrace trace;REQUIRE(lvgl_runtime_set_event_callback(runtime.get(),RecordEvent,&trace));
    REQUIRE(lvgl_runtime_show_screen(runtime.get(),0));
    auto* source=lvgl_runtime_object(runtime.get(),0,7);REQUIRE(source);
    unsigned deleted=0;
    lv_obj_add_event_cb(source,[](lv_event_t* event){++*static_cast<unsigned*>(lv_event_get_user_data(event));},LV_EVENT_DELETE,&deleted);
    auto* raw=runtime.release();lv_obj_send_event(source,LV_EVENT_CLICKED,nullptr);
    CHECK(trace.navigateOkay);CHECK(trace.callbackChangeRejected);
    CHECK(trace.names==std::vector<std::string>{"go_to_second","destroy_runtime"});
    CHECK(deleted==0);
    SECTION("The next async cycle completes destruction") {EventTimers();}
    SECTION("An explicit destroy cancels the queued cleanup") {
        // A second destroy before the async cycle completes exactly once,
        // instead of leaving a dangling async user pointer.
        lvgl_runtime_destroy(raw);EventTimers();
    }
    CHECK(deleted==1);
    CHECK(trace.names.size()==2);
}

TEST_CASE("Advanced drawing callbacks enable and release their opt-in flags", "[runtime][interactions][event-code]") {
    using namespace Serialization::InteractionActions;
    auto* source=lv_obj_create(lv_screen_active());
    bool called=false;Hooks hooks;hooks.callback=[&](const std::string&,lv_event_t* event,size_t,int){called=true;static_cast<lv_hit_test_info_t*>(lv_event_get_param(event))->res=false;return true;};
#if LV_VERSION_CHECK(9,6,0)
    CHECK_FALSE(lv_obj_is_adv_hittest(source));CHECK_FALSE(lv_obj_is_send_draw_task_events(source));
#endif
    {
        Context context(std::move(hooks));
        context.Bind(source,0,9,json::array({Code("hit_test","on_hit_test")
#if LVGL_VERSION_MAJOR >= 9
            ,Code("draw_task_added","on_draw_task")
#endif
        }));
#if LV_VERSION_CHECK(9,6,0)
        CHECK(lv_obj_is_adv_hittest(source));CHECK(lv_obj_is_send_draw_task_events(source));
#endif
        lv_point_t point{0,0};lv_hit_test_info_t info{&point,true};lv_obj_send_event(source,LV_EVENT_HIT_TEST,&info);CHECK(called);CHECK_FALSE(info.res);
    }
#if LV_VERSION_CHECK(9,6,0)
    CHECK_FALSE(lv_obj_is_adv_hittest(source));CHECK_FALSE(lv_obj_is_send_draw_task_events(source));
#endif
    lv_obj_delete(source);
}
