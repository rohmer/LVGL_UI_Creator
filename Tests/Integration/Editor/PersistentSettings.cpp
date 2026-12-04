#include "PersistentSettings.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include <Serialization/LVVariable.h>
#include <Serialization/Xml.h>
#include <fstream>
#include <iostream>
#include <cstdlib>

namespace {
namespace Input=EditorInputTest;
using json=nlohmann::json;
json Widget(int oid,const char* name,const char* kind,json settings)
{
    return {{"oid",oid},{"par",-1},{"base",{{"name",name},{"drag",true},{"coords",{{"x",20},{"y",20+oid*65},{"width",220},{"height",48}}}}},
        {kind,std::move(settings)}};
}
json Fixture()
{
    return {{"formatVersion",2},{"lvglVersion","9.6.0"},{"canvas",{{"width",480},{"height",320}}},{"variables",json::array()},
        {"obj",json::array({Widget(0,"First name","textarea",{{"text","Printer"}}),Widget(1,"Second name","textarea",{{"text","Other"}}),
            Widget(2,"Brightness","slider",{{"min",0},{"max",100},{"value",42}})})}};
}
lv_obj_t* Section()
{
    auto* frame=Input::WindowFromTitle("Properties");Input::Require(frame,"Persistent settings inspector frame is missing");
    auto* title=Input::FindLabel(frame,"ESP-OS persistent setting");Input::Require(title,"Persistent settings section is missing");
    auto* key=Input::FindField(frame,"Setting key");Input::Require(key,"Setting key editor is missing");return lv_obj_get_parent(key);
}
lv_obj_t* Field(const char* caption,const lv_obj_class_t* kind=&lv_textarea_class)
{
    auto* field=Input::FindField(Section(),caption,kind);Input::Require(field,std::string("Persistent settings control is missing: ")+caption);return field;
}
lv_obj_t* Enabled(lv_obj_t* root)
{
    if(lv_obj_has_class(root,&lv_checkbox_class)&&std::string(lv_checkbox_get_text(root))=="Connect to persistent storage")return root;
    for(uint32_t i=0;i<lv_obj_get_child_count(root);++i)if(auto* found=Enabled(lv_obj_get_child(root,i)))return found;
    return nullptr;
}
void Click(const char* caption,SdlSimulator& simulator)
{
    auto* label=Input::FindLabel(Section(),caption);Input::Require(label,std::string("Settings action is missing: ")+caption);
    auto* button=Input::ParentButton(label);Input::Require(button,"Settings action is not a button");Input::Click(button,simulator);
}
void Choose(const char* caption,const char* option,SdlSimulator& simulator)
{
    auto* field=Field(caption,&lv_dropdown_class);const auto selected=lv_dropdown_get_option_index(field,option);
    Input::Require(selected>=0,std::string("Settings choice is missing: ")+option);
    Input::Click(field,simulator);Input::AssertFocused(field,simulator);const int previous=lv_dropdown_get_selected(field);
    for(int i=0;i<std::abs(previous-selected);++i)Input::Key(previous>selected?SDLK_UP:SDLK_DOWN,previous>selected?SDL_SCANCODE_UP:SDL_SCANCODE_DOWN,simulator);
    Input::Key(SDLK_RETURN,SDL_SCANCODE_RETURN,simulator);Input::Require(lv_dropdown_get_selected(field)==selected,"Physical keyboard did not choose the setting option");
}
void Select(UI& editor,int oid,SdlSimulator& simulator)
{
    editor.SelectObjectIds({oid});Input::Drain(simulator);auto* frame=Input::WindowFromTitle("Properties");
    Input::Require(frame,"Settings properties window is missing");EditorWindow::Show(frame);lv_obj_move_foreground(frame);
}
void Connect(UI& editor,int oid,const char* key,SdlSimulator& simulator)
{
    Select(editor,oid,simulator);auto* enabled=Enabled(Section());Input::Require(enabled,"Persistent connection checkbox is missing");
    if(!lv_obj_has_state(enabled,LV_STATE_CHECKED))Input::Click(enabled,simulator);
    Input::Replace(Field("Setting key"),key,simulator);Click("Connect setting",simulator);Input::Drain(simulator);
}
json Variables(UI& editor){return editor.ProjectDocument().at("variables");}
}

void CheckPersistentSettingsEditor(UI& editor,SdlSimulator& simulator,const std::filesystem::path& outputDirectory)
{
    editor.ApplyDocument(Fixture());
    std::cout<<"Persistent settings: physical inspector input and shared peers"<<std::endl;
    Connect(editor,0,"printer/name",simulator);auto variables=Variables(editor);Input::Require(variables.size()==1,"Text setting connection was not saved");
    Input::Require(variables[0].at("var").at("persistentSetting").at("type")=="string","Text setting did not choose string by default");
    Input::Require(variables[0].at("var").at("default")=="Printer","Settings connection lost authored text default");
    Choose("Save changes","Manual commit",simulator);Click("Connect setting",simulator);
    Connect(editor,1,"printer/name",simulator);variables=Variables(editor);
    Input::Require(variables.size()==1&&variables[0].at("var").at("bindings").size()==2,"Matching store/key did not reuse one shared variable");
    Input::Require(variables[0].at("var").at("persistentSetting").at("save")=="manual"&&lv_dropdown_get_selected(Field("Save changes",&lv_dropdown_class))==2,"A matching setting key did not load its shared save policy into the draft");
    const auto peerName=variables[0].at("var").at("name");
    Select(editor,1,simulator);Input::Require(std::string(lv_textarea_get_text(Field("Setting key")))=="printer/name","Selecting a connected peer did not reload its key");
    const auto saved=Variables(editor);const auto draftDocument=editor.ProjectDocument();
    Input::Replace(Field("Setting key"),"",simulator);Click("Connect setting",simulator);
    if(Variables(editor)!=saved)std::cerr<<"Settings before invalid draft: "<<saved.dump()<<"\nSettings after invalid draft: "<<Variables(editor).dump()<<std::endl;
    Input::Require(Variables(editor)==saved,"Invalid settings draft changed the stored settings");
    // Revision is a cache invalidation counter, including harmless focus/layout
    // events. Compare the authored document and actual undo behavior instead.
    Input::Require(editor.ProjectDocument()==draftDocument,"Invalid settings draft changed the authored document");
    Input::Require(editor.Undo(),"Invalid draft interfered with undoing the last valid connection");Input::Drain(simulator);
    Input::Require(Variables(editor).size()==1&&Variables(editor)[0].at("var").at("bindings").size()==1,"Invalid draft inserted an extra authored undo step");
    Input::Require(editor.Redo(),"Last valid connection could not be restored after an invalid draft");Input::Drain(simulator);
    Input::Require(editor.ProjectDocument()==draftDocument,"Redo after an invalid draft did not restore the saved project");
    Select(editor,0,simulator);auto* enabled=Enabled(Section());Input::Click(enabled,simulator);Click("Remove connection",simulator);
    variables=Variables(editor);Input::Require(variables.size()==1&&variables[0].at("var").at("bindings").size()==1,"Disconnecting one text field lost its peer");
    Input::Require(variables[0].at("var").at("name")==peerName,"Disconnecting a peer recreated its variable");
    Input::Require(editor.Undo(),"Settings disconnect is not undoable");Input::Drain(simulator);
    Input::Require(Variables(editor)==saved,"Undo did not restore the exact shared setting connection");
    std::cout<<"Persistent settings: numeric settings, policy controls and undo"<<std::endl;
    Connect(editor,2,"display/brightness",simulator);variables=Variables(editor);
    Input::Require(variables.size()==2&&variables[1].at("var").at("default")==42,"Slider connection did not capture its numeric default");
    Input::Require(variables[1].at("var").at("persistentSetting").at("type")=="int64","Slider setting did not choose integer storage");
    Choose("Store","NVS",simulator);Choose("Save changes","After a short delay",simulator);
    Input::Replace(Field("Delay (milliseconds)"),"750",simulator);Click("Connect setting",simulator);Input::Drain(simulator);
    variables=Variables(editor);const auto policy=variables[1].at("var").at("persistentSetting");
    Input::Require(policy.at("store")=="nvs"&&policy.at("save")=="debounced"&&policy.at("debounceMs")==750,"Settings store/save policy did not persist");
    const auto before=editor.ProjectDocument();Input::Require(editor.Undo(),"Settings policy is not undoable");Input::Drain(simulator);
    Input::Require(Variables(editor)[1].at("var").at("persistentSetting").at("store")=="default","Undo did not restore settings store");
    Input::Require(editor.Redo(),"Settings policy is not redoable");Input::Drain(simulator);Input::Require(editor.ProjectDocument()==before,"Settings redo changed authored data");
    const auto binary=Serialization::Protobuf::Encode(Serialization::EntityKind::Project,"project",before);
    Input::Require(Serialization::Protobuf::Decode(binary).data==before,"Project protobuf lost persistent setting metadata");
    Input::Require(Serialization::Xml::Decode(Serialization::Xml::Encode(Serialization::EntityKind::Project,"project",before)).data==before,"Project XML lost persistent setting metadata");
    const auto reopened=json::parse(before.dump());editor.ApplyDocument(reopened);Select(editor,2,simulator);
    Input::Require(Variables(editor)==variables&&std::string(lv_textarea_get_text(Field("Delay (milliseconds)")))=="750","Reloading the project lost settings controls");
    const auto original=editor.ProjectDocument();
    editor.SelectObjectIds({0,1});Input::Drain(simulator);
    auto* frame=Input::WindowFromTitle("Properties");auto* title=Input::FindLabel(frame,"ESP-OS persistent setting");
    Input::Require(title&&!lv_obj_is_visible(title),"Multi-selection exposed settings for only one selected widget");
    Input::Require(Variables(editor)==variables,"Changing selection modified settings metadata");
    Select(editor,0,simulator);editor.MenuAction("duplicate");Input::Drain(simulator);
    Input::Require(Variables(editor).size()==2&&Variables(editor)[0].at("var").at("bindings").size()==3,"Duplicating a connected text field lost its shared setting connection");
    Input::Require(editor.Undo(),"Duplicating a setting-bound widget is not undoable");Input::Drain(simulator);
    Input::Require(editor.ProjectDocument()==original,"Undoing a duplicate changed shared settings");
    Select(editor,0,simulator);editor.MenuAction("delete");Input::Drain(simulator);
    Input::Require(Variables(editor).size()==2&&Variables(editor)[0].at("var").at("bindings").size()==1,"Deleting one connected widget lost its shared peer");
    Input::Require(editor.Undo(),"Deleting a setting-bound widget is not undoable");Input::Drain(simulator);
    Input::Require(editor.ProjectDocument()==original,"Undoing a widget deletion changed shared settings");
    auto mapped=original;mapped["variables"][1]["var"]["code"]={{"symbol","display_brightness"},{"cType","int64_t"}};
    const auto mappedName=mapped["variables"][1]["var"]["name"];
    editor.ApplyDocument(mapped);Select(editor,2,simulator);Input::Click(Enabled(Section()),simulator);Click("Remove connection",simulator);
    auto retained=Variables(editor);bool mappingPreserved=false;
    for(const auto& record:retained)if(record.at("var").at("name")==mappedName){
        const auto& variable=record.at("var");mappingPreserved=!variable.contains("persistentSetting")&&variable.at("bindings").empty()&&variable.at("code").at("symbol")=="display_brightness";
    }
    Input::Require(mappingPreserved,"Removing the final setting connection deleted an explicitly mapped C/C++ variable");
    Input::Require(editor.Undo(),"Disabling a mapped setting is not undoable");Input::Drain(simulator);
    Input::Require(Variables(editor)[1].at("var").contains("persistentSetting"),"Undo did not restore the mapped setting connection");
    Select(editor,2,simulator);
    std::filesystem::create_directories(outputDirectory);
    {std::ofstream output(outputDirectory/"persistent-settings-editor.json");output<<editor.ProjectDocument().dump(2);Input::Require(bool(output),"Could not write settings editor fixture");}
    Input::Drain(simulator);auto* renderer=static_cast<SDL_Renderer*>(lv_sdl_window_get_renderer(lv_display_get_default()));
    if(auto* image=SDL_RenderReadPixels(renderer,nullptr)){SDL_SaveBMP(image,(outputDirectory/"persistent-settings-editor.bmp").u8string().c_str());SDL_DestroySurface(image);}
    std::cout<<"Persistent settings: shared widgets, physical typing, invalid drafts, detach, undo/redo, policy controls and JSON/protobuf/XML passed\n";
}
