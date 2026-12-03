#include "TextNumericProperties.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include "../../../UICreator/Windows/PropertyWindows/PropertyControls.h"
#include <Serialization/Protobuf.h>
#include <Serialization/Xml.h>
#include <iostream>

namespace {
namespace Input=EditorInputTest;
lv_obj_t* Checkbox(lv_obj_t* root,const char* caption)
{
    if(lv_obj_has_class(root,&lv_checkbox_class)&&std::string(lv_checkbox_get_text(root))==caption)return root;
    for(uint32_t i=0;i<lv_obj_get_child_count(root);++i)if(auto* result=Checkbox(lv_obj_get_child(root,i),caption))return result;
    return nullptr;
}
json Record(UI& editor,int id){const auto document=editor.ProjectDocument();for(const auto& item:document.at("obj"))if(item.at("oid")==id)return item;throw std::runtime_error("Text/numeric object is missing");}
}
void CheckTextNumericProperties(UI& editor,SdlSimulator& simulator)
{
    json fixture={{"formatVersion",2},{"lvglVersion","9.6.0"},{"canvas",{{"width",480},{"height",320}}},{"variables",json::array()},
        {"obj",json::array({
            {{"oid",0},{"par",-1},{"base",{{"name","Inline label"},{"drag",true},{"coords",{{"x",12},{"y",12},{"width",260},{"height",40}}}}},
                {"text","Ready #ff0000 alarm#"},{"longmode",1},{"recolor",false}},
            {{"oid",1},{"par",-1},{"base",{{"name","Editable number"},{"drag",true},{"coords",{{"x",12},{"y",70},{"width",180},{"height",40}}}}},
                {"spinbox",{{"min",-99999},{"max",99999},{"digits",5},{"decimalPlaces",2},{"step",1},{"value",12345}}}}
        })}};
    editor.ApplyDocument(fixture);editor.SelectObjectIds({0});Input::Drain(simulator);
    auto* propertyFrame=Input::WindowFromTitle("Properties");auto* x=Input::FindField(propertyFrame,"X");
    Input::Require(x,"Text/numeric inspector is missing");auto* window=static_cast<sPropChange*>(lv_obj_get_user_data(x))->pw;
    auto* recolor=Checkbox(window->ObjectPropWin()->GetWindow(),"Inline text colors");Input::Require(recolor,"Inline text colors checkbox is missing");
    Input::Click(recolor,simulator);
    Input::Require(Record(editor,0).at("recolor")==true,"Inline text colors checkbox did not update the label");
    Input::Require(editor.Undo(),"Inline text color edit is not undoable");Input::Drain(simulator);
    Input::Require(!Record(editor,0).value("recolor",false),"Inline color undo did not restore the label");
    Input::Require(editor.Redo(),"Inline color redo is missing");Input::Drain(simulator);
    editor.SelectObjectIds({1});Input::Drain(simulator);
    auto field=[&](const char* title,const lv_obj_class_t* kind=&lv_textarea_class){auto* value=Input::FindField(window->ObjectPropWin()->GetWindow(),title,kind);Input::Require(value,std::string("Missing numeric property: ")+title);return value;};
    auto* digit=field("Initially selected digit",&lv_dropdown_class);Input::Require(lv_dropdown_get_option_count(digit)==5,"Initial digit options do not match the spinbox format/range");
    lv_dropdown_set_selected(digit,2);lv_obj_send_event(digit,LV_EVENT_VALUE_CHANGED,nullptr);Input::Drain(simulator);
    Input::Require(Record(editor,1).at("spinbox").at("step")==100,"Choosing the initial digit did not select its native step");
    Input::Require(std::string(lv_textarea_get_text(field("Step")))=="100","Initial digit did not refresh the Step property");
    Input::Require(editor.Undo(),"Initial digit edit is not undoable");Input::Drain(simulator);
    Input::Require(Record(editor,1).at("spinbox").at("step")==1,"Initial digit undo did not restore the step");
    Input::Require(editor.Redo(),"Initial digit redo is missing");Input::Drain(simulator);
    auto* step=field("Step");Input::Replace(step,"25",simulator);
    Input::AssertFocused(step,simulator);
    Input::Require(Record(editor,1).at("spinbox").at("step")==25,"Typing a custom step was not preserved");
    Input::Require(lv_dropdown_get_selected(field("Initially selected digit",&lv_dropdown_class))==1,"Typing Step did not update the initial digit without losing focus");
    const auto saved=editor.ProjectDocument();const auto binary=Serialization::Protobuf::Encode(Serialization::EntityKind::Project,"project",saved);
    Input::Require(Serialization::Protobuf::Decode(binary).data==saved,"Text/numeric settings changed during Protobuf roundtrip");
    Input::Require(Serialization::Xml::Decode(Serialization::Xml::Encode(Serialization::EntityKind::Project,"project",saved)).data==saved,"Text/numeric settings changed during XML roundtrip");
    editor.ApplyDocument(saved);editor.SelectObjectIds({1});Input::Drain(simulator);
    Input::Require(Record(editor,0).at("recolor")==true && Record(editor,1).at("spinbox").at("step")==25,"Text/numeric settings changed during project reload");
    Input::Require(lv_dropdown_get_selected(field("Initially selected digit",&lv_dropdown_class))==1,"Initial digit was not restored from the custom step");
    auto* maximum=field("Max");Input::Replace(maximum,"99",simulator);
    auto* minimum=field("Min");Input::Replace(minimum,"-99",simulator);
    const auto finalNumber=Record(editor,1).at("spinbox");
    Input::Require(finalNumber.at("min")==-99 && finalNumber.at("max")==99,"Typing a bound changed the opposite spinbox bound");
    const auto options=lv_dropdown_get_option_count(field("Initially selected digit",&lv_dropdown_class));
    Input::Require(options==2,"Initial digit choices did not update with the numeric range: min="+finalNumber.at("min").dump()+", max="+finalNumber.at("max").dump()+", options="+std::to_string(options));
    std::cout<<"Inline label colors and initial numeric digit: inspector, physical input, synchronization, undo/redo and project roundtrip passed\n";
}
