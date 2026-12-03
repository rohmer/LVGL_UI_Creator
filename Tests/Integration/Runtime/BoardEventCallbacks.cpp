#include "lvgl_pb_board.h"
#include <Serialization/Protobuf.h>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>

namespace {
void Check(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
void Flush(lvgl_pb_board_t* board,int32_t,int32_t,int32_t,int32_t,const void*,size_t,void*) {lvgl_pb_board_flush_ready(board);}
struct State {unsigned calls=0;bool valid=true;unsigned throwMode=0;bool updateVariable=true;};
bool Called(lvgl_pb_board_t* board,const char* handler,size_t screen,int32_t oid,void* event,void* context)
{
    auto& state=*static_cast<State*>(context);++state.calls;
    state.valid=state.valid && std::strcmp(handler,"app_board_clicked")==0 && screen==0 && oid==7 && event;
    if(state.throwMode==1)throw std::runtime_error("Native board callback failed");
    if(state.throwMode==2)throw 42;
    if(!state.updateVariable)return true;
    lvgl_pb_value_t value{};value.type=LVGL_PB_INTEGER;value.integer_value=state.calls;
    state.valid=state.valid && lvgl_pb_board_set_variable(board,"calls",&value);return true;
}
void Click(lvgl_pb_board_t* board)
{
    lvgl_pb_board_pointer(board,55,40,true);lvgl_pb_board_poll(board,40);
    lvgl_pb_board_pointer(board,55,40,false);lvgl_pb_board_poll(board,40);
}
}
int main()
{
    try {
        using json=nlohmann::json;
        json project={{"formatVersion",2},{"runtimeTarget","9.6"},{"canvas",{{"width",320},{"height",240}}}};
        json button={{"oid",7},{"par",-1},{"button",json::object()}};
        button["base"]={{"coords",{{"x",10},{"y",10},{"width",120},{"height",70}}}};
        button["base"]["events"]=json::array({{{"event","clicked"},{"action","code"},{"handler","app_board_clicked"}}});
        project["obj"]=json::array({button});
        project["variables"]=json::array({{{"var",{{"name","calls"},{"dataType",1},{"default",0},{"oid",-1},{"property",""}}}}});
        const auto bytes=Serialization::Protobuf::Encode(Serialization::EntityKind::Project,"project",project);
        char error[512]{};State state;
        std::unique_ptr<lvgl_pb_board_t,decltype(&lvgl_pb_board_destroy)> board(
            lvgl_pb_board_create(320,240,0,Flush,nullptr,error,sizeof error),lvgl_pb_board_destroy);
        Check(bool(board),error);
        Check(!lvgl_pb_board_set_event_callback(nullptr,Called,&state),"Null board callback owner accepted");
        Check(lvgl_pb_board_set_event_callback(board.get(),Called,&state),"Cannot register callback before loading");
        for(unsigned cycle=0;cycle<2;++cycle) {
            Check(lvgl_pb_board_load_memory(board.get(),bytes.data(),bytes.size()),lvgl_pb_board_error(board.get()));
            lvgl_pb_board_poll(board.get(),32);Check(state.calls==cycle,"Loading unexpectedly executed a callback");
            Click(board.get());Check(state.valid && state.calls==cycle+1,"Board callback failed across reload");
            lvgl_pb_value_t value{};Check(lvgl_pb_board_get_variable(board.get(),"calls",&value) && value.integer_value==state.calls,
                "Board callback could not update application data");
        }
        Check(lvgl_pb_board_set_event_callback(board.get(),nullptr,nullptr),"Cannot clear board callback");
        const char invalid[]="Invalid project data";
        Check(!lvgl_pb_board_load_memory(board.get(),invalid,sizeof invalid),"An invalid board project was accepted");
        Check(std::strlen(lvgl_pb_board_error(board.get()))>0,"A failed board load did not report an error");
        Click(board.get());
        Check(state.calls==2 && std::strstr(lvgl_pb_board_error(board.get()),"app_board_clicked"),"Unresolved board callback was ignored");
        Check(lvgl_pb_board_set_event_callback(board.get(),Called,&state),"Cannot restore board callback");
        Check(!*lvgl_pb_board_error(board.get()),"Restoring the board callback retained a stale error");Click(board.get());
        Check(state.valid && state.calls==3 && !*lvgl_pb_board_error(board.get()),"A handled board callback did not clear the previous failure");
        state.updateVariable=false;
        for(unsigned mode=1;mode<=2;++mode) {
            state.throwMode=mode;Click(board.get());
            Check(std::strstr(lvgl_pb_board_error(board.get()),mode==1 ? "Native board callback failed" : "Application event callback failed"),
                "A throwing board callback escaped dispatch or lost its diagnostic");
            state.throwMode=0;const auto before=state.calls;Click(board.get());
            Check(state.valid && state.calls==before+1 && !*lvgl_pb_board_error(board.get()),"Board dispatch did not recover after a throwing callback");
        }
        std::puts("Portable board callbacks supersede failed-load errors, contain native exceptions and recover on subsequent requests");return 0;
    }catch(const std::exception& error){std::fprintf(stderr,"%s\n",error.what());return 1;}
}
