#include "WidgetProperties.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Windows/PropertyWindows/PropertyControls.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include <Serialization/ObjectSerializer.h>
#include <iostream>

namespace {
namespace Input=EditorInputTest;
json Widget(int id,const char* section,json data) {
    json result={{"oid",id},{"par",-1},{"base",{{"name","Property widget "+std::to_string(id)},
        {"coords",{{"x",12},{"y",id*42},{"width",180},{"height",36}}}}},{section,std::move(data)}};
    if(std::string(section)=="text"){result["longmode"]=1;result["maxLines"]=0;}
    return result;
}
json Record(UI& editor,int id) {
    const auto document=editor.ProjectDocument();
    for(const auto& record:document.at("obj"))if(record.at("oid")==id)return record;
    throw std::runtime_error("Property fixture object is missing");
}
lv_obj_t* Check(lv_obj_t* root,const char* caption) {
    if(lv_obj_get_class(root)==&lv_checkbox_class&&std::string(lv_checkbox_get_text(root))==caption)return root;
    for(uint32_t i=0;i<lv_obj_get_child_count(root);++i)if(auto* found=Check(lv_obj_get_child(root,i),caption))return found;
    return nullptr;
}
lv_obj_t* Field(PropertyWindow* window,const char* name,const lv_obj_class_t* type=&lv_textarea_class) {
    auto* field=Input::FindField(window->ObjectPropWin()->GetWindow(),name,type);
    Input::Require(field,std::string("Missing widget property: ")+name);return field;
}
void Number(PropertyWindow* window,const char* name,int value) {
    auto* field=Field(window,name);lv_textarea_set_text(field,std::to_string(value).c_str());
    lv_obj_send_event(field,LV_EVENT_VALUE_CHANGED,nullptr);
}
void Choose(PropertyWindow* window,const char* name,uint32_t value,SdlSimulator& simulator) {
    auto* field=Field(window,name,&lv_dropdown_class);lv_dropdown_set_selected(field,value);
    lv_obj_send_event(field,LV_EVENT_VALUE_CHANGED,nullptr);Input::Drain(simulator);
}
void Toggle(PropertyWindow* window,const char* name,bool checked) {
    auto* field=Check(window->ObjectPropWin()->GetWindow(),name);
    Input::Require(field,std::string("Missing optional property toggle: ")+name);
    lv_obj_set_state(field,LV_STATE_CHECKED,checked);lv_obj_send_event(field,LV_EVENT_VALUE_CHANGED,nullptr);
}
void Text(PropertyWindow* window,const char* name,const char* value) {
    auto* field=Field(window,name);lv_textarea_set_text(field,value);lv_obj_send_event(field,LV_EVENT_VALUE_CHANGED,nullptr);
}
}

void CheckWidgetProperties(UI& editor,SdlSimulator& simulator) {
    const json fixture={{"formatVersion",2},{"lvglVersion","9.6.0"},{"canvas",{{"width",480},{"height",400}}},
        {"obj",json::array({
            Widget(0,"arc",{{"min",-20},{"max",100},{"value",20},{"mode",0},{"angle",{{"start",30},{"end",300}}}}),
            Widget(1,"bar",{{"range",{{"min",-50},{"max",200}}},{"value",50},{"mode",0}}),
            Widget(2,"button",{{"text","Button"},{"toggle",false}}),
            Widget(3,"textarea",{{"text","Initial"},{"accepted",nullptr},{"oneLine",false},{"password",false}}),
            Widget(4,"dropdown",{{"options","First"},{"text",nullptr},{"symbol",nullptr}}),
            Widget(5,"text","Single line"),Widget(6,"switch",{{"checked",false},{"orientation",0}}),
            Widget(7,"led",{{"brightness",127},{"color",0x3399ffu}})
        })}};
    editor.ApplyDocument(fixture);Input::Drain(simulator);
    editor.ApplyDocument(editor.ProjectDocument());editor.SelectObjectIds({2});Input::Drain(simulator);
    auto* propertyWindow=Input::WindowFromTitle("Properties");Input::Require(propertyWindow,"Properties window is missing");
    auto* x=Input::FindField(propertyWindow,"X");Input::Require(x,"Coordinate field is missing");
    auto* properties=static_cast<sPropChange*>(lv_obj_get_user_data(x))->pw;

    Toggle(properties,"Toggle",true);
    Input::Require(Record(editor,2).at("button").at("toggle")==true,"Button Toggle did not update the widget");
    Input::Require(editor.Undo(),"Button Toggle did not create an undo transaction");Input::Drain(simulator);
    Input::Require(Record(editor,2).at("button").at("toggle")==false,"Undo did not restore Button Toggle");
    Input::Require(editor.Redo(),"Button Toggle redo is unavailable");Input::Drain(simulator);
    auto* sharedCheckable=Check(properties->GetWindow(),"Checkable");
    Input::Require(sharedCheckable,"Shared Button checkable setting is missing");
    lv_obj_set_state(sharedCheckable,LV_STATE_CHECKED,false);lv_obj_send_event(sharedCheckable,LV_EVENT_VALUE_CHANGED,nullptr);
    Input::Require(Record(editor,2).at("button").at("toggle")==false&&!lv_obj_is_checked(Check(properties->ObjectPropWin()->GetWindow(),"Toggle")),"Shared checkable edit left the Button Toggle control stale");
    Toggle(properties,"Toggle",true);
    editor.SelectObjectIds({0});editor.SelectObjectIds({2});Input::Drain(simulator);
    Input::Require(lv_obj_has_state(Check(properties->ObjectPropWin()->GetWindow(),"Toggle"),LV_STATE_CHECKED),"Button Toggle did not refresh after selection reload");

    editor.SelectObjectIds({0});Input::Drain(simulator);
    Number(properties,"Minimum",-30);Number(properties,"Maximum",130);Number(properties,"Value",44);
    Choose(properties,"Mode",LV_ARC_MODE_REVERSE,simulator);
    Number(properties,"Rotation",75);Number(properties,"Knob offset",12);Number(properties,"Change rate (degrees/sec)",360);
    Number(properties,"Arc Start",35);Number(properties,"Arc End",290);
    Number(properties,"Indicator start",50);Number(properties,"Indicator end",150);Number(properties,"Line opacity (0-255)",127);
    auto arc=Record(editor,0).at("arc");
    Input::Require(arc.at("min")==-30&&arc.at("max")==130&&arc.at("value")==44&&arc.at("mode")==int(LV_ARC_MODE_REVERSE),"Arc range/value/mode edits were lost");
    Input::Require(arc.at("rotation")==75&&arc.at("knobOffset")==12&&arc.at("changeRate")==360,"Arc input behavior edits were lost");
    Input::Require(arc.at("angle").at("start")==35&&arc.at("angle").at("end")==290&&arc.at("indicatorStart")==50&&arc.at("indicatorEnd")==150,"Arc angle edits were lost");
    Input::Require(arc.at("style").at("line.opa")==127,"Arc line opacity was lost");

    editor.SelectObjectIds({1});Input::Drain(simulator);
    auto* start=Field(properties,"Range start value");Input::Require(lv_obj_has_state(start,LV_STATE_DISABLED),"Normal bar range-start field should be disabled");
    Choose(properties,"Mode",LV_BAR_MODE_RANGE,simulator);
    Input::Require(!lv_obj_has_state(Field(properties,"Range start value"),LV_STATE_DISABLED),"Range mode did not enable its start value");
    Number(properties,"Range start value",10);Choose(properties,"Orientation",2,simulator);
    const auto bar=Record(editor,1).at("bar");
    Input::Require(bar.at("mode")==int(LV_BAR_MODE_RANGE)&&bar.at("startValue")==10&&bar.at("orientation")==2,"Bar range/orientation edits were lost");
    Input::Require(Input::FindField(properties->ObjectPropWin()->GetWindow(),"Style BG",&lv_dropdown_class)&&Input::FindField(properties->ObjectPropWin()->GetWindow(),"Style Indic",&lv_dropdown_class),"Existing Bar style fields disappeared");

    editor.SelectObjectIds({3});Input::Drain(simulator);
    Input::Require(lv_obj_has_state(Field(properties,"Accepted characters"),LV_STATE_DISABLED),"Unset character whitelist editor should remain visible and disabled");
    Toggle(properties,"Use accepted characters",true);
    Input::Require(Record(editor,3).at("textarea").at("accepted")=="","Enabled empty whitelist was confused with an unset whitelist");
    Text(properties,"Accepted characters","ABC123");
    Input::Require(Record(editor,3).at("textarea").at("accepted")=="ABC123","Authored character whitelist was lost");
    Toggle(properties,"Use accepted characters",false);
    Input::Require(Record(editor,3).at("textarea").at("accepted").is_null(),"Whitelist reset did not restore unrestricted input");
    auto* text=Field(properties,"Text");Input::Require(!lv_textarea_get_one_line(text),"Initially one-line text content prevented multiline authoring");
    Input::Replace(text,"First",simulator);Input::Key(SDLK_RETURN,SDL_SCANCODE_RETURN,simulator);Input::Text("Second",simulator);
    Input::Require(Record(editor,3).at("textarea").at("text")=="First\nSecond","Physical Enter did not author a new textarea line");
    Toggle(properties,"Password",true);Input::Drain(simulator);
    Input::Require(lv_textarea_get_one_line(Field(properties,"Text")),"Password text authoring should be single-line");

    editor.SelectObjectIds({4});Input::Drain(simulator);
    Input::Require(lv_obj_has_state(Field(properties,"Fixed caption"),LV_STATE_DISABLED),"Default dropdown fixed-caption control disappeared");
    Toggle(properties,"Use fixed caption",true);
    Input::Require(Record(editor,4).at("dropdown").at("text")=="","Blank fixed caption was confused with selected-option text");
    Text(properties,"Fixed caption","Choose a region");Toggle(properties,"Use fixed caption",false);
    Input::Require(Record(editor,4).at("dropdown").at("text").is_null(),"Dropdown caption reset did not restore selected-option text");
    Toggle(properties,"Show symbol",true);
    Input::Require(Record(editor,4).at("dropdown").at("symbol")=="","Empty authored dropdown symbol was confused with null");
    Text(properties,"Symbol",LV_SYMBOL_DOWN);Toggle(properties,"Show symbol",false);
    Input::Require(Record(editor,4).at("dropdown").at("symbol").is_null(),"Dropdown symbol reset did not clear the symbol");
    Input::Require(!lv_textarea_get_one_line(Field(properties,"Options")),"Single-option dropdown could not author additional option lines");
    Text(properties,"Options","First\nSecond");
    Input::Require(Record(editor,4).at("dropdown").at("options")=="First\nSecond","Dropdown options were not retained");

    editor.SelectObjectIds({5});Input::Drain(simulator);
    Number(properties,"Maximum lines (0 = unlimited)",2);
    Input::Require(Record(editor,5).at("maxLines")==2,"Label maximum lines was not authored");
    const auto beforeInvalidLines=Record(editor,5);
    Number(properties,"Maximum lines (0 = unlimited)",70000);
    Input::Require(Record(editor,5)==beforeInvalidLines,"An out-of-range maximum lines value changed the model");
    Input::Require(!lv_textarea_get_one_line(Field(properties,"Text")),"New label text editor should allow explicit line breaks");
    Text(properties,"Text","First\nSecond");
    Input::Require(Record(editor,5).at("text")=="First\nSecond","Label multiline text was lost");
    editor.SelectObjectIds({6});Input::Drain(simulator);Choose(properties,"Orientation",2,simulator);
    Input::Require(Record(editor,6).at("switch").at("orientation")==2,"Switch orientation dropdown did not persist its setting");
    editor.SelectObjectIds({7});Input::Drain(simulator);
    Input::Require(lv_obj_is_checked(Check(properties->ObjectPropWin()->GetWindow(),"On")),"A dimmed LED should start with On checked");
    Toggle(properties,"On",false);Input::Drain(simulator);
    Input::Require(Record(editor,7).at("led").at("brightness")==LV_LED_BRIGHT_MIN&&std::string(lv_textarea_get_text(Field(properties,"Brightness")))==std::to_string(LV_LED_BRIGHT_MIN),"Turning the LED off did not update its brightness");
    Input::Require(editor.Undo(),"LED On toggle did not create an undo transaction");Input::Drain(simulator);
    Input::Require(Record(editor,7).at("led").at("brightness")==127&&lv_obj_is_checked(Check(properties->ObjectPropWin()->GetWindow(),"On")),"LED undo did not restore the dimmed state");
    Input::Require(editor.Redo(),"LED On toggle redo is unavailable");Input::Drain(simulator);
    Input::Require(!lv_obj_is_checked(Check(properties->ObjectPropWin()->GetWindow(),"On")),"LED redo did not restore the off state");
    Toggle(properties,"On",true);Input::Drain(simulator);
    Input::Require(Record(editor,7).at("led").at("brightness")==LV_LED_BRIGHT_MAX&&std::string(lv_textarea_get_text(Field(properties,"Brightness")))==std::to_string(LV_LED_BRIGHT_MAX),"Turning the LED on did not update its brightness");
    Input::Replace(Field(properties,"Brightness"),"0",simulator);
    Input::Require(!lv_obj_is_checked(Check(properties->ObjectPropWin()->GetWindow(),"On")),"Brightness zero left the LED On checkbox checked");
    Input::Replace(Field(properties,"Brightness"),"123",simulator);
    Input::Require(lv_obj_is_checked(Check(properties->ObjectPropWin()->GetWindow(),"On"))&&Record(editor,7).at("led").at("brightness")==123,"Typing brightness did not preserve focus or synchronize the On checkbox");
    Toggle(properties,"On",false);Input::Drain(simulator);
    const auto saved=editor.ProjectDocument();editor.ApplyDocument(saved);Input::Drain(simulator);
    Input::Require(Record(editor,5).at("maxLines")==2&&Record(editor,6).at("switch").at("orientation")==2,"New label/switch settings did not survive reload");
    editor.SelectObjectIds({3});Input::Drain(simulator);
    Input::Require(Field(properties,"Accepted characters")&&Record(editor,3).at("textarea").at("accepted").is_null(),"Reset optional whitelist vanished after project reload");
    editor.SelectObjectIds({7});Input::Drain(simulator);
    Input::Require(Record(editor,7).at("led").at("brightness")==LV_LED_BRIGHT_MIN&&!lv_obj_is_checked(Check(properties->ObjectPropWin()->GetWindow(),"On")),"LED off state did not survive project reload");
    Toggle(properties,"On",true);Input::Drain(simulator);editor.ApplyDocument(editor.ProjectDocument());editor.SelectObjectIds({7});Input::Drain(simulator);
    Input::Require(Record(editor,7).at("led").at("brightness")==LV_LED_BRIGHT_MAX&&lv_obj_is_checked(Check(properties->ObjectPropWin()->GetWindow(),"On")),"LED on state did not survive project reload");
    std::cout<<"Widget inspector ranges, modes, Toggle undo/refresh, optional null resets, multiline input, max-lines, orientation and LED On state passed\n";
}
