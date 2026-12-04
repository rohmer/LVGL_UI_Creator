#include "CompositeDelete.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/EditorIcons.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include <Serialization/CustomWidgets.h>
#include <iostream>

namespace {
namespace Input=EditorInputTest;
json Fixture()
{
    return {{"formatVersion",2},{"lvglVersion","9.6.0"},{"canvas",{{"width",480},{"height",320}}},
        {"obj",json::array({
            {{"oid",0},{"par",-1},{"base",{{"name","Counter"},{"drag",true},{"coords",{{"x",20},{"y",20},{"width",300},{"height",54}}}}},
                {"textBox",{{"title","Counter"},{"text","1234"},{"value",1234},{"min",0},{"max",9999},{"step",1}}}},
            {{"oid",1},{"par",-1},{"base",{{"name","Keep label"},{"coords",{{"x",20},{"y",100},{"width",220},{"height",36}}}}},{"text","Keep me"}}
        })},
        {"variables",json::array({{{"var",{{"name","counter"},{"dataType",1},{"default",1234},{"history",1},
            {"persistentSetting",{{"key","counter"},{"type","int64"}}},{"settingsManaged",true},
            {"bindings",json::array({{{"screen",0},{"oid",0},{"property","/textBox/value"},{"direction","two-way"}}})}}}}})}};
}
lv_obj_t* Canvas()
{
    auto* frame=Input::WindowFromTitle("Simulator [Size:480x320]");Input::Require(frame,"Composite deletion canvas is missing");
    return lv_obj_get_child(EditorWindow::Content(frame),0);
}
lv_obj_t* Entry(UI& editor,SdlSimulator& simulator,bool readOnly=false)
{
    editor.SelectObjectIds({0});Input::Drain(simulator);
    auto* object=lv_obj_get_child(Canvas(),0);
    Input::Require(object&&Serialization::CustomWidgets::Type(object)&&std::string(Serialization::CustomWidgets::Type(object))=="textBox","Composite deletion fixture is missing its authored widget");
    auto* entry=Serialization::CustomWidgets::Part(object,"Entry");Input::Require(entry,"Composite deletion fixture has no entry");
    if(readOnly) {
        // Simulate an input becoming read-only while it retains keyboard focus.
        // The first Delete must still act on the authored selection in Design.
        lv_obj_remove_state(entry,LV_STATE_DISABLED);
        lv_group_focus_obj(entry);lv_obj_add_state(entry,LV_STATE_DISABLED);
    }
    Input::AssertFocused(entry,simulator);return entry;
}
void CheckDeleted(UI& editor,const json& before,SdlSimulator& simulator)
{
    const auto after=editor.ProjectDocument();
    Input::Require(after.at("obj").size()==1&&after.at("obj")[0].at("text")=="Keep me","Delete did not remove only the selected composite widget");
    Input::Require(after.at("variables").size()==1&&after.at("variables")[0].at("var").at("bindings").empty(),"Deleting the composite left a dangling setting connection");
    Input::Require(editor.Undo(),"Composite deletion cannot be undone");Input::Drain(simulator);
    if(editor.ProjectDocument()!=before)std::cerr<<"Composite deletion undo difference: "<<json::diff(before,editor.ProjectDocument()).dump(2)<<"\nBefore: "<<before.dump(2)<<"\nAfter undo: "<<editor.ProjectDocument().dump(2)<<std::endl;
    Input::Require(editor.ProjectDocument()==before,"Undo did not restore the exact widget and setting connection");
    Input::Require(editor.Redo(),"Composite deletion cannot be redone");Input::Drain(simulator);
    Input::Require(editor.ProjectDocument()==after,"Redo did not restore the exact deletion");
}
lv_obj_t* Action(lv_obj_t* root,const char* action)
{
    if(const auto* value=EditorIcons::Action(root))if(std::string(value)==action)return root;
    for(uint32_t i=0;i<lv_obj_get_child_count(root);++i)if(auto* found=Action(lv_obj_get_child(root,i),action))return found;
    return nullptr;
}
void RunPointer(UI& editor,SdlSimulator& simulator,int x,int y)
{
    lv_obj_update_layout(lv_layer_top());lv_area_t bounds{};lv_obj_get_coords(editor.RunImage(),&bounds);
    const auto window=SDL_GetWindowID(lv_sdl_window_get_window(lv_display_get_default()));
    SDL_Event move{};move.type=SDL_EVENT_MOUSE_MOTION;move.motion.windowID=window;move.motion.x=float(bounds.x1+x);move.motion.y=float(bounds.y1+y);SDL_PushEvent(&move);
    SDL_Event button{};button.type=SDL_EVENT_MOUSE_BUTTON_DOWN;button.button.windowID=window;button.button.button=SDL_BUTTON_LEFT;button.button.down=true;button.button.x=move.motion.x;button.button.y=move.motion.y;SDL_PushEvent(&button);Input::Drain(simulator);
    button.type=SDL_EVENT_MOUSE_BUTTON_UP;button.button.down=false;SDL_PushEvent(&button);Input::Drain(simulator);
}
lv_obj_t* OpenGroup(lv_obj_t* root,const char* title)
{
    auto* label=Input::FindLabel(root,title);Input::Require(label,std::string("Composite property group is missing: ")+title);
    auto* toggle=lv_obj_get_parent(label);auto* content=lv_obj_get_child(lv_obj_get_parent(toggle),1);
    if(lv_obj_is_hidden(content))lv_obj_send_event(toggle,LV_EVENT_CLICKED,nullptr);
    Input::Require(!lv_obj_is_hidden(content),"Composite property group did not open");return content;
}
uint32_t StyleValue(const json& document,uint32_t selector,const char* key)
{
    for(const auto& style:document.at("obj")[0].at("textBox").at("partBases").at("Entry").at("nativeStyles"))
        if(style.at("selector")==selector && style.at("values").contains(key))return style.at("values").at(key).get<uint32_t>();
    throw std::runtime_error(std::string("Composite explicit style is missing: ")+key);
}
void CheckPartStyles(UI& editor,SdlSimulator& simulator)
{
    std::cout<<"Composite styles: fresh and reloaded part-style edits"<<std::endl;
    editor.ApplyDocument(Fixture());auto* entry=Entry(editor,simulator);
    lv_obj_set_style_bg_color(entry,lv_color_hex(0xaa3355),LV_PART_MAIN|LV_STATE_FOCUSED);
    for(const auto* color:{"#123456","#654321"}) {
        auto* root=lv_obj_get_child(Canvas(),0);auto* data=static_cast<ObjectUserData*>(lv_obj_get_user_data(root));
        Input::Require(data&&data->toolTray,"Composite style editor metadata is missing");
        auto* properties=data->toolTray->GetPropertyWindow();auto* frame=Input::WindowFromTitle("Properties");Input::Require(frame,"Composite style properties window is missing");EditorWindow::Show(frame);lv_obj_move_foreground(frame);
        auto* group=OpenGroup(OpenGroup(properties->ObjectPropWin()->GetWindow(),"Styles"),"Entry");
        auto* background=Input::FindField(group,"Background color");Input::Require(background,"Composite background style field is missing");
        Input::Replace(background,color,simulator);
        const auto saved=editor.ProjectDocument();
        Input::Require((StyleValue(saved,0,"bg_color")&0xffffffu)==(std::string(color)=="#123456"?0x123456u:0x654321u),"Editing the composite style did not update its explicit native snapshot");
        Input::Require((StyleValue(saved,LV_PART_MAIN|LV_STATE_FOCUSED,"bg_color")&0xffffffu)==0xaa3355u,"Editing main style discarded a different state selector");
        editor.ApplyDocument(saved);Entry(editor,simulator);
        auto reloaded=editor.ProjectDocument();
        // The compatibility style snapshot contains resolved colors for the
        // current focus state. Explicit selector snapshots are authoritative.
        reloaded["obj"][0]["textBox"]["styles"]=saved.at("obj")[0].at("textBox").at("styles");
        if(reloaded!=saved)std::cerr<<"Composite part style reload difference: "<<json::diff(saved,reloaded).dump(2)<<std::endl;
        Input::Require(reloaded==saved,"Reloading the composite changed its explicit part styles or authored values");
    }
    auto legacy=Fixture();legacy["obj"][0]["textBox"]["styles"]={{"Entry",{{"body",{{"main_color",0xff195544u}}}}}};
    editor.ApplyDocument(legacy);Entry(editor,simulator);
    Input::Require((StyleValue(editor.ProjectDocument(),0,"bg_color")&0xffffffu)==0x195544u,"Legacy composite part styles were not restored");
    auto* root=lv_obj_get_child(Canvas(),0);
    Serialization::CustomWidgets::Apply(root,Serialization::CustomWidgets::ToJSON(root).at("textBox"));
    Serialization::CustomWidgets::Apply(root,{{"styles",{{"Entry",{{"body",{{"main_color",0xff778899u}}}}}}}});
    Input::Require((lv_color_to_u32(lv_obj_get_style_bg_color(Serialization::CustomWidgets::Part(root,"Entry"),LV_PART_MAIN))&0xffffffu)==0x778899u,
        "A legacy style-only patch was ignored after a modern snapshot had been restored");
}
}
void CheckCompositeDelete(UI& editor,SdlSimulator& simulator)
{
    std::cout<<"Composite deletion: physical Delete with internal entry focus"<<std::endl;
    for(int mode:{0,1,2}) {
        const bool selectedText=mode==1,readOnly=mode==2;
        auto fixture=Fixture();if(readOnly)fixture["obj"][0]["textBox"]["readOnly"]=true;
        editor.ApplyDocument(fixture);auto* entry=Entry(editor,simulator,readOnly);
        if(selectedText) {
            lv_textarea_set_text_selection(entry,true);auto* label=lv_textarea_get_label(entry);
            lv_label_set_text_selection_start(label,0);lv_label_set_text_selection_end(label,4);
        }
        const auto before=editor.ProjectDocument();Input::Key(SDLK_DELETE,SDL_SCANCODE_DELETE,simulator);
        CheckDeleted(editor,before,simulator);
    }
    std::cout<<"Composite deletion: hierarchy command and duplication"<<std::endl;
    editor.ApplyDocument(Fixture());Entry(editor,simulator);auto before=editor.ProjectDocument();
    auto* hierarchy=Input::WindowFromTitle("Hierarchy");Input::Require(hierarchy,"Hierarchy window is missing");
    auto* remove=Action(hierarchy,"delete");Input::Require(remove,"Hierarchy delete command is missing");Input::Click(remove,simulator);
    CheckDeleted(editor,before,simulator);
    editor.ApplyDocument(Fixture());Entry(editor,simulator);before=editor.ProjectDocument();
    editor.MenuAction("delete");Input::Drain(simulator);CheckDeleted(editor,before,simulator);
    editor.ApplyDocument(Fixture());Entry(editor,simulator);before=editor.ProjectDocument();
    Input::Key(SDLK_D,SDL_SCANCODE_D,simulator,SDL_KMOD_CTRL);
    Input::Require(editor.ProjectDocument().at("obj").size()==3,"Ctrl+D typed into the internal entry instead of duplicating the widget");
    Input::Require(editor.ProjectDocument().at("variables")[0].at("var").at("bindings").size()==2,"Duplicating the composite lost its setting connection");
    Input::Require(editor.Undo(),"Composite duplication cannot be undone");Input::Drain(simulator);Input::Require(editor.ProjectDocument()==before,"Duplicate undo did not restore the original document");

    std::cout<<"Composite deletion: inspector Delete edits text"<<std::endl;
    editor.ApplyDocument(Fixture());Entry(editor,simulator);
    auto* properties=Input::WindowFromTitle("Properties");Input::Require(properties,"Properties window is missing");EditorWindow::Show(properties);lv_obj_move_foreground(properties);
    auto* title=Input::FindField(properties,"Title");Input::Require(title,"Composite Title property is missing");
    Input::Replace(title,"Counter12",simulator);Input::Key(SDLK_HOME,SDL_SCANCODE_HOME,simulator);Input::Key(SDLK_DELETE,SDL_SCANCODE_DELETE,simulator);
    Input::Require(editor.ProjectDocument().at("obj").size()==2,"Delete in the inspector removed an authored widget");
    Input::Require(editor.ProjectDocument().at("obj")[0].at("textBox").at("title")=="ounter12","Delete did not edit the inspector's text field");

    std::cout<<"Composite deletion: F6 Delete edits runtime text"<<std::endl;
    editor.ApplyDocument(Fixture());Entry(editor,simulator);before=editor.ProjectDocument();
    if(properties){EditorWindow::ReleaseFocus(properties);lv_obj_set_hidden(properties,true);}
    Input::Key(SDLK_F6,SDL_SCANCODE_F6,simulator);Input::Require(editor.Running(),"F6 did not start the runtime");
    auto* runtimeObject=lvgl_runtime_object(editor.RunRuntime(),0,0);Input::Require(runtimeObject,"Runtime composite widget is missing");
    auto* runtimeEntry=Serialization::CustomWidgets::Part(runtimeObject,"Entry");Input::Require(runtimeEntry,"Runtime composite entry is missing");
    RunPointer(editor,simulator,80,45);Input::Key(SDLK_HOME,SDL_SCANCODE_HOME,simulator);Input::Key(SDLK_DELETE,SDL_SCANCODE_DELETE,simulator);
    Input::Require(editor.Running()&&lvgl_runtime_object(editor.RunRuntime(),0,0)==runtimeObject,"Delete in Run mode removed the runtime widget");
    Input::Require(std::string(lv_textarea_get_text(runtimeEntry))=="234","Delete did not edit the runtime composite's numeric text");
    Input::Key(SDLK_F6,SDL_SCANCODE_F6,simulator);Input::Require(!editor.Running(),"F6 did not return to Design mode");
    Input::Require(editor.ProjectDocument()==before,"Runtime typing changed the authored document");
    CheckPartStyles(editor,simulator);
    std::cout<<"Composite deletion: selection, text selections, hierarchy/menu commands, duplication, undo/redo, settings, inspector and Run keyboard routing passed\n";
}
