#include "CommonProperties.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Windows/PropertyWindows/CommonProperties.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include <Serialization/ObjectSerializer.h>
#include <Serialization/Protobuf.h>
#include <iostream>

namespace {
namespace Input=EditorInputTest;
lv_obj_t* FindCheck(lv_obj_t* root,const char* title)
{
    if(lv_obj_get_class(root)==&lv_checkbox_class&&std::string(lv_checkbox_get_text(root))==title)return root;
    for(uint32_t i=0;i<lv_obj_get_child_count(root);++i)if(auto* field=FindCheck(lv_obj_get_child(root,i),title))return field;
    return nullptr;
}
lv_obj_t* Shared()
{
    auto* window=Input::WindowFromTitle("Properties");Input::Require(window,"Properties window is missing");
    auto* group=FindCheck(window,"Sizing and layout items");Input::Require(group,"Shared property groups are missing");
    return lv_obj_get_parent(lv_obj_get_parent(group));
}
PropertyWindow* Properties()
{
    auto* window=Input::WindowFromTitle("Properties");auto* field=Input::FindField(window,"X");
    Input::Require(field,"Legacy geometry field is missing");return static_cast<sPropChange*>(lv_obj_get_user_data(field))->pw;
}
void Toggle(const char* title,bool checked)
{
    auto* control=FindCheck(Shared(),title);Input::Require(control,std::string("Missing shared checkbox: ")+title);
    lv_obj_set_state(control,LV_STATE_CHECKED,checked);lv_obj_send_event(control,LV_EVENT_VALUE_CHANGED,nullptr);
}
lv_obj_t* Field(const char* title,const lv_obj_class_t* type=&lv_textarea_class)
{
    auto* field=Input::FindField(Shared(),title,type);Input::Require(field,std::string("Missing shared field: ")+title);return field;
}
void Text(const char* title,const char* value)
{
    auto* field=Field(title);lv_textarea_set_text(field,value);lv_obj_send_event(field,LV_EVENT_VALUE_CHANGED,nullptr);
}
void Choose(const char* title,const std::string& value)
{
    auto* field=Field(title,&lv_dropdown_class);std::istringstream stream(lv_dropdown_get_options(field));std::string option;uint32_t index=0;
    while(std::getline(stream,option)){if(option==value){lv_dropdown_set_selected(field,index);lv_obj_send_event(field,LV_EVENT_VALUE_CHANGED,nullptr);return;}++index;}
    throw std::runtime_error(std::string("Missing option ")+title+": "+value);
}
json Base(UI& editor)
{
    return editor.ProjectDocument().at("obj").at(0).at("base");
}
void Select(UI& editor,SdlSimulator& simulator)
{
    editor.SelectObjectIds({0});Input::Drain(simulator);
}
}

void CheckCommonProperties(UI& editor,SdlSimulator& simulator)
{
    std::string stage="fixture";
    try {
    const json fixture={{"formatVersion",2},{"lvglVersion","9.6.0"},{"canvas",{{"width",480},{"height",400}}},
        {"obj",json::array({{{"oid",0},{"par",-1},{"base",{{"name","Shared bar"},{"coords",{{"x",20},{"y",20},{"width",180},{"height",40}}}}},
             {"bar",{{"range",{{"min",0},{"max",100}}},{"value",30},{"mode",0}}}}})}};
    editor.ApplyDocument(fixture);Select(editor,simulator);auto* properties=Properties();auto* original=properties->GetSelectedObject();
    stage="scoped inspector snapshot reads";
    {
        json backing=Serialization::ObjectSerializer::SerializeObject(original).at("base");size_t reads=0;
        auto probe=std::unique_ptr<lv_obj_t,decltype(&lv_obj_delete)>(lv_obj_create(lv_layer_top()),lv_obj_delete);
        lv_obj_set_hidden(probe.get(),true);
        auto* controls=CommonProperties::Build(properties,probe.get(),[&]{++reads;return backing;},[&](const json& value){backing=value;},original);
        Input::Require(reads==1,"Initial shared inspector construction repeatedly serialized its widget");
        // Only construction uses a snapshot. A later edit must read the current
        // record, including changes made after these controls were built.
        backing["opascale"]=176;backing["opascaleen"]=true;
        auto* width=Input::FindField(controls,"Width");Input::Require(width,"Snapshot probe width is missing");
        lv_textarea_set_text(width,"61%");lv_obj_send_event(width,LV_EVENT_VALUE_CHANGED,nullptr);
        Input::Require(reads>1&&backing.at("opascale")==176&&CommonProperties::Values(backing,0).at("width")==LV_PCT(61),"A shared edit reused its construction snapshot over a later mutation");
        CommonProperties::SetStyle(backing,0,"bg_color",0x123456u);reads=0;
        auto* group=Input::FindField(controls,"Style group",&lv_dropdown_class);Input::Require(group,"Snapshot probe style group is missing");
        lv_obj_send_event(group,LV_EVENT_VALUE_CHANGED,nullptr);
        auto* color=Input::FindField(controls,"Background color");Input::Require(color,"Snapshot probe color is missing");
        Input::Require(reads==1&&std::string(lv_textarea_get_text(color))=="#123456","Style rebuild did not take exactly one fresh current snapshot");
    }
    stage="friendly geometry";Toggle("Sizing and layout items",true);
    // Exercise physical keyboard input in the actual friendly-unit field.
    Input::Replace(Field("Width"),"50%",simulator);
    Input::Require(lv_obj_get_style_width(original,LV_PART_MAIN)==LV_PCT(50),"Percentage width was flattened to pixels");
    Input::Require(CommonProperties::Values(Base(editor),0).at("width")==LV_PCT(50),"Percentage width was not persisted");
    Input::Require(properties->GetSelectedObject()==original,"A shared geometry edit replaced the authored object");
    auto* primaryWidth=Input::FindField(properties->GetWindow(),"Width");
    Input::Require(primaryWidth&&std::string(lv_textarea_get_text(primaryWidth))=="50%","Primary geometry exposed an encoded percentage instead of friendly units");
    lv_textarea_set_text(primaryWidth,"60%");lv_obj_send_event(primaryWidth,LV_EVENT_VALUE_CHANGED,nullptr);
    Input::Require(lv_obj_get_style_width(original,LV_PART_MAIN)==LV_PCT(60),"Primary geometry did not accept a percentage");
    Text("Width","50%");
    Text("Height","content");Input::Require(lv_obj_get_style_height(original,LV_PART_MAIN)==LV_SIZE_CONTENT,"Content height was not applied");
    Serialization::LVObject::SetValue(original,"/base/opascale",176);
    stage="constraints and layout items";Text("Min width","80px");Text("Max width","75%");Text("Flex grow","2");Text("Grid cell column span","2");
    const auto values=CommonProperties::Values(Base(editor),0);
    Input::Require(values.at("min_width")==80&&values.at("max_width")==LV_PCT(75)&&values.at("flex_grow")==2&&values.at("grid_cell_column_span")==2,"Sizing constraints or layout item settings were lost");
    Input::Require(lv_obj_get_style_opa(original,LV_PART_MAIN)==176,"An inspector edit restored an old snapshot over a newer property");
    const auto beforeInvalid=CommonProperties::Values(Base(editor),0);Text("Min width","-4");
    Input::Require(CommonProperties::Values(Base(editor),0)==beforeInvalid,"An invalid negative size changed the model");
    Text("Min width","80px");
    stage="scrolling and flags";Toggle("Scrolling",true);Toggle("Scrollable",false);
    Input::Require(!lv_obj_is_scrollable(original)&&Base(editor)["scroll"]["enabled"]==false&&Base(editor)["flags"]["scrollable"]==false,"Scroll flag aliases conflicted with the authored setting");
    Toggle("Scrollable",true);Choose("Scroll direction","Horizontal");Choose("SnapX","Center");
    Input::Require(lv_obj_get_scroll_dir(original)==LV_DIR_HOR&&lv_obj_get_scroll_snap_x(original)==LV_SCROLL_SNAP_CENTER,"Scroll direction or snap was not applied");
    Toggle("Behavior and initial states",true);Toggle("Press lock",true);Toggle("State user 1",true);
    Input::Require(lv_obj_is_press_lock(original)&&lv_obj_is_state_user_1(original),"Behavior or user-state controls did not affect LVGL");
    stage="part/state color and history";Toggle("Styles by part and state",true);Choose("Style part","Indicator");Choose("Style state","Pressed");
    Text("Background color","#1a8cce");const auto selector=uint32_t(LV_PART_INDICATOR|LV_STATE_PRESSED);
    Input::Require((CommonProperties::Values(Base(editor),selector).at("bg_color").get<uint32_t>()&0xffffffu)==0x1a8cce,"Part/state color was saved to the wrong selector");
    lv_obj_add_state(original,LV_STATE_PRESSED);Input::Require((lv_color_to_u32(lv_obj_get_style_bg_color(original,LV_PART_INDICATOR))&0xffffffu)==0x1a8cce,"Part/state color did not reach the live widget");lv_obj_remove_state(original,LV_STATE_PRESSED);
    Input::Require(editor.Undo(),"Shared style edit has no undo transaction");Input::Drain(simulator);
    Input::Require(!CommonProperties::Values(Base(editor),selector).contains("bg_color"),"Undo retained the new part/state override");
    Input::Require(editor.Redo(),"Shared style redo is unavailable");Input::Drain(simulator);
    Input::Require((CommonProperties::Values(Base(editor),selector).at("bg_color").get<uint32_t>()&0xffffffu)==0x1a8cce,"Redo lost the part/state override");
    Select(editor,simulator);Toggle("Styles by part and state",true);Choose("Style part","Indicator");Choose("Style state","Pressed");
    stage="combined states";const auto beforeCombination=editor.ProjectDocument();Toggle("Combine states",true);
    auto* combined=lv_obj_get_parent(FindCheck(Shared(),"Combine states"));auto* checked=FindCheck(combined,"Checked");
    Input::Require(checked,"Combined-state checkbox is missing");lv_obj_set_state(checked,LV_STATE_CHECKED,true);lv_obj_send_event(checked,LV_EVENT_VALUE_CHANGED,nullptr);
    Input::Require(editor.ProjectDocument()==beforeCombination,"Choosing a combined style target changed the authored widget state");
    Text("Background color","#cc2211");const auto combinedSelector=uint32_t(LV_PART_INDICATOR|LV_STATE_CHECKED|LV_STATE_PRESSED);
    Input::Require((CommonProperties::Values(Base(editor),combinedSelector).at("bg_color").get<uint32_t>()&0xffffffu)==0xcc2211,"Checkbox state combination did not author a separate selector");
    Input::Require((CommonProperties::Values(Base(editor),selector).at("bg_color").get<uint32_t>()&0xffffffu)==0x1a8cce,"Combined-state styling overwrote a simpler state");
    Choose("Style state","Pressed");Input::Require(!lv_obj_is_checked(checked),"Preset selection did not synchronize the state checkboxes");
    Text("Background color","");Input::Require(!CommonProperties::Values(Base(editor),selector).contains("bg_color"),"Clearing a field did not restore inheritance");
    stage="native and protobuf roundtrip";const auto saved=editor.ProjectDocument();editor.ApplyDocument(saved);Select(editor,simulator);
    Input::Require(CommonProperties::Values(Base(editor),0).at("width")==LV_PCT(50)&&Base(editor)["flags"]["state_user_1"]==true,"Native save/load lost shared settings");
    const auto protobuf=Serialization::Protobuf::Encode(Serialization::EntityKind::Project,"project",saved);
    const auto restored=Serialization::Protobuf::Decode(protobuf).data;
    Input::Require(restored.at("obj").at(0).at("base")==saved.at("obj").at(0).at("base"),"Protobuf changed shared style/flag/scroll values");
    Input::Require(CommonProperties::Format("x",CommonProperties::Parse("x","-25%"))=="-25%","Signed percentage units do not round-trip");
    Toggle("Sizing and layout items",true);Text("Height","40px");Toggle("Styles by part and state",true);
    Choose("Style part","Main");Choose("Style state","Default");Text("Background opacity","255");
    for(const auto* direction:{"Radial","Linear","Conical"}) {
        stage=std::string(direction)+" direction selection";Choose("Gradient direction",direction);Input::Drain(simulator);
        const auto gradient=CommonProperties::Values(Base(editor),0).at("bg_grad");
        Input::Require(gradient.contains("points")&&!gradient.at("points").empty(),"Complex gradient direction did not seed its required geometry");
        stage=std::string(direction)+" native draw";auto* live=properties->GetSelectedObject();lv_obj_invalidate(live);lv_refr_now(lv_display_get_default());Input::Drain(simulator);
        if(std::string(direction)=="Radial") {
            stage="radial invalid-point rejection";const auto before=CommonProperties::Values(Base(editor),0).at("bg_grad");
            Text("Gradient point 4","50%,50%");
            Input::Require(CommonProperties::Values(Base(editor),0).at("bg_grad")==before,"Zero-radius radial geometry mutated the model");
            Text("Gradient point 4","100%,50%");Text("Gradient point 2","100%,50%");
            Input::Require(CommonProperties::Values(Base(editor),0).at("bg_grad")==before,"Identical concentric radial circles mutated the model");
            lv_obj_invalidate(live);lv_refr_now(lv_display_get_default());Input::Drain(simulator);
        }
        if(std::string(direction)=="Conical") {
            Input::Require(gradient.at("endAngle")==360,"Conical default did not use degree units");
            stage="conical angle validation";Text("Gradient startAngle","30");Text("Gradient endAngle","270");
            const auto before=CommonProperties::Values(Base(editor),0).at("bg_grad");
            Text("Gradient endAngle","40000");Text("Gradient startAngle","-40000");
            Input::Require(CommonProperties::Values(Base(editor),0).at("bg_grad")==before,"Out-of-range conical angles mutated the model");
            lv_obj_invalidate(live);lv_refr_now(lv_display_get_default());Input::Drain(simulator);
        }
    }
    std::cout<<"Shared inspector physical input, units, constraints, layout items, fresh snapshots, flags, scrolling, part/state styles, inheritance, undo/redo and persistence passed\n";
    } catch(const std::exception& error) {
        std::cerr<<"Common inspector stage: "<<stage<<"\n"<<error.what()<<'\n';
        try {std::cerr<<"Saved native styles: "<<Base(editor).value("nativeStyles",json::array()).dump(2)<<'\n';}catch(const std::exception&){}
        throw;
    }
}
