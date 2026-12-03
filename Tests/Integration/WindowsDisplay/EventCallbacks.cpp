#define SDL_MAIN_HANDLED
#include "lvgl_pb_display.h"
#include <Serialization/Protobuf.h>
#include <SDL3/SDL.h>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>

namespace {
void Check(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
struct State {unsigned calls=0;bool valid=true;unsigned throwMode=0;bool updateVariable=true;};
bool Called(lvgl_pb_window_t* window,const char* name,size_t screen,int32_t oid,void* event,void* data)
{
    auto& state=*static_cast<State*>(data);++state.calls;
    state.valid=state.valid && std::strcmp(name,"app_button_clicked")==0 && screen==0 && oid==7 && event;
    if(state.throwMode==1)throw std::runtime_error("Native window callback failed");
    if(state.throwMode==2)throw 42;
    if(!state.updateVariable)return true;
    lvgl_pb_value_t value{};value.type=LVGL_PB_INTEGER;value.integer_value=state.calls;
    state.valid=state.valid && lvgl_pb_window_set_variable(window,"calls",&value);
    return true;
}
void Pump(lvgl_pb_window_t* window)
{
    for(unsigned i=0;i<12;++i) {Check(lvgl_pb_window_poll(window),"Display closed during event test");SDL_Delay(5);}
}
void Click(lvgl_pb_window_t* window)
{
    int count=0;auto** windows=SDL_GetWindows(&count);Check(windows && count==1,"Expected one SDL display");
    const auto id=SDL_GetWindowID(windows[0]);SDL_free(windows);
    SDL_Event motion{};motion.type=SDL_EVENT_MOUSE_MOTION;motion.motion.windowID=id;motion.motion.x=55;motion.motion.y=40;
    Check(SDL_PushEvent(&motion),"Cannot queue pointer motion");
    SDL_Event button{};button.type=SDL_EVENT_MOUSE_BUTTON_DOWN;button.button.windowID=id;button.button.button=SDL_BUTTON_LEFT;
    button.button.down=true;button.button.x=55;button.button.y=40;Check(SDL_PushEvent(&button),"Cannot queue pointer press");Pump(window);
    button.type=SDL_EVENT_MOUSE_BUTTON_UP;button.button.down=false;Check(SDL_PushEvent(&button),"Cannot queue pointer release");Pump(window);
}
}
int main()
{
    try {
        using json=nlohmann::json;
        json document={{"formatVersion",2},{"runtimeTarget","9.6"},{"canvas",{{"width",320},{"height",240}}}};
        json button={{"oid",7},{"par",-1},{"button",json::object()}};
        button["base"]={{"name","Action"},{"coords",{{"x",10},{"y",10},{"width",120},{"height",70}}}};
        button["base"]["events"]=json::array({{{"event","clicked"},{"action","code"},{"handler","app_button_clicked"}}});
        document["obj"]=json::array({button});
        document["variables"]=json::array({{{"var",{{"name","calls"},{"dataType",1},{"default",0},{"oid",-1},{"property",""}}}}});
        const auto bytes=Serialization::Protobuf::Encode(Serialization::EntityKind::Project,"project",document);
        char error[512]{};State state;
        std::unique_ptr<lvgl_pb_window_t,decltype(&lvgl_pb_window_destroy)> window(
            lvgl_pb_window_create(320,240,"Widget callback test",error,sizeof error),lvgl_pb_window_destroy);
        Check(bool(window),error);
        Check(!lvgl_pb_window_set_event_callback(nullptr,Called,&state),"Null callback owner was accepted");
        Check(lvgl_pb_window_set_event_callback(window.get(),Called,&state),"Cannot register callback before loading");
        for(unsigned cycle=0;cycle<2;++cycle) {
            Check(lvgl_pb_window_load_memory(window.get(),bytes.data(),bytes.size()),lvgl_pb_window_error(window.get()));Pump(window.get());
            Check(state.calls==cycle,"Loading unexpectedly executed authored native callbacks");Click(window.get());
            Check(state.valid && state.calls==cycle+1,"The window did not dispatch the native callback across reload");
            lvgl_pb_value_t value{};Check(lvgl_pb_window_get_variable(window.get(),"calls",&value) && value.integer_value==state.calls,
                "The callback could not update application variables through the window API");
        }
        Check(lvgl_pb_window_set_event_callback(window.get(),nullptr,nullptr),"Cannot clear callback");
        const char invalid[]="Invalid project data";
        Check(!lvgl_pb_window_load_memory(window.get(),invalid,sizeof invalid),"An invalid project was accepted");
        Check(std::strlen(lvgl_pb_window_error(window.get()))>0,"A failed load did not report an error");
        Click(window.get());
        Check(state.calls==2 && std::strstr(lvgl_pb_window_error(window.get()),"app_button_clicked"),"An unresolved native callback was silently ignored");
        Check(lvgl_pb_window_set_event_callback(window.get(),Called,&state),"Cannot restore callback");
        Check(!*lvgl_pb_window_error(window.get()),"Restoring the callback retained a stale error");Click(window.get());
        Check(state.valid && state.calls==3 && !*lvgl_pb_window_error(window.get()),"A handled callback did not clear the previous failure");
        state.updateVariable=false;
        for(unsigned mode=1;mode<=2;++mode) {
            state.throwMode=mode;Click(window.get());
            Check(std::strstr(lvgl_pb_window_error(window.get()),mode==1 ? "Native window callback failed" : "Application event callback failed"),
                "A throwing native callback escaped dispatch or lost its diagnostic");
            state.throwMode=0;const auto before=state.calls;Click(window.get());
            Check(state.valid && state.calls==before+1 && !*lvgl_pb_window_error(window.get()),"Dispatch did not recover after a throwing callback");
        }
        std::puts("Window callbacks survive reload, supersede failed-load errors, contain native exceptions and recover on subsequent requests");
        return 0;
    }catch(const std::exception& error){std::fprintf(stderr,"%s\n",error.what());return 1;}
}
