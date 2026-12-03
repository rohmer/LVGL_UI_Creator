#include "ScaleNeedles.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include <Serialization/Base64.h>
#include <Serialization/ExtendedWidgets.h>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace {
namespace Input=EditorInputTest;
json Image() {
    const auto root=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path();
    std::ifstream stream(root/"Tests/Fixtures/Images/sample.png",std::ios::binary);
    Input::Require(bool(stream),"Scale needle project-image fixture is missing");
    const std::string raw((std::istreambuf_iterator<char>(stream)),{});
    return {{"name","needle.png"},{"sourceData",base64_encode(reinterpret_cast<const unsigned char*>(raw.data()),raw.size())}};
}
lv_obj_t* Object() {
    auto* frame=Input::WindowFromTitle("Simulator [Size:480x320]");Input::Require(frame,"Scale needle canvas is missing");
    return lv_obj_get_child(lv_obj_get_child(EditorWindow::Content(frame),0),0);
}
PropertyWindow* Properties() {
    auto* data=static_cast<ObjectUserData*>(lv_obj_get_user_data(Object()));
    Input::Require(data&&data->toolTray,"Scale needle editor metadata is missing");
    return data->toolTray->GetPropertyWindow();
}
json Settings(UI& editor) {return editor.ProjectDocument().at("obj").at(0).at("scale");}
lv_obj_t* Field(const char* name,const lv_obj_class_t* type=&lv_dropdown_class) {
    auto* field=Input::FindField(Properties()->ObjectPropWin()->GetWindow(),name,type);
    Input::Require(field,std::string("Missing scale needle inspector control: ")+name);return field;
}
void Choose(const char* caption,const char* option,SdlSimulator& simulator) {
    auto* control=Field(caption);const auto index=lv_dropdown_get_option_index(control,option);
    Input::Require(index>=0,std::string("Missing scale needle option: ")+option);
    lv_dropdown_set_selected(control,static_cast<uint32_t>(index));lv_obj_send_event(control,LV_EVENT_VALUE_CHANGED,nullptr);Input::Drain(simulator);
}
lv_obj_t* OpenPivot() {
    auto* title=Input::FindLabel(Properties()->ObjectPropWin()->GetWindow(),"Needle Pivot");
    Input::Require(title,"Scale needle pivot group is missing");
    auto* button=lv_obj_get_parent(title);auto* content=lv_obj_get_child(lv_obj_get_parent(button),1);
    if(lv_obj_is_hidden(content))lv_obj_send_event(button,LV_EVENT_CLICKED,nullptr);
    return content;
}
}

void CheckScaleNeedleEditor(UI& editor,SdlSimulator& simulator) {
    json document={{"formatVersion",2},{"lvglVersion","9.6.0"},{"canvas",{{"width",480},{"height",320}}},
        {"images",json::array({{{"id","needle"},{"name","Pointer image"},{"image",Image()}}})},
        {"variables",json::array()},{"obj",json::array({{{"oid",0},{"par",-1},{"base",{{"name","Scale needle test"},{"drag",true},
            {"coords",{{"x",20},{"y",20},{"width",200},{"height",200}}}}},{"scale",{{"mode",LV_SCALE_MODE_HORIZONTAL_TOP},{"min",0},{"max",100},{"needleType","none"}}}}})}};
    editor.ApplyDocument(document);editor.SelectObjectIds({0});Input::Drain(simulator);
    Input::Require(Settings(editor).at("needleType")=="none","A plain scale unexpectedly started with a needle");
    Choose("Needle Type","Image",simulator);
    Input::Require(Settings(editor).at("mode")==LV_SCALE_MODE_ROUND_INNER,"Choosing a needle did not make the scale round");
    Choose("Needle image","Pointer image",simulator);
    auto settings=Settings(editor);
    Input::Require(settings.at("needleImage").at("imageId")=="needle","Project image selector did not retain its stable project ID");
    auto* image=lv_obj_get_child(Object(),0);
    Input::Require(image&&lv_obj_has_class(image,&lv_image_class)&&lv_image_get_src(image),"Selected needle image did not appear in the live editor");
    Input::Require(Properties()->Images().Usage(Properties()->ProjectScreen(),"needle")==1,"Needle image usage is not counted once for its scale");
    Choose("Needle image","None / placeholder",simulator);
    Input::Require(Settings(editor).at("needleImage").is_null()&&!lv_image_get_src(lv_obj_get_child(Object(),0)),"Clearing the needle image kept the old asset visible");
    Choose("Needle image","Pointer image",simulator);
    auto* pivot=OpenPivot();auto* x=Input::FindField(pivot,"X");Input::Require(x,"Needle pivot X is not editable");
    Input::Replace(x,"2",simulator);
    pivot=OpenPivot();auto* y=Input::FindField(pivot,"Y");Input::Require(y,"Needle pivot Y is not editable");
    Input::Replace(y,"3",simulator);
    settings=Settings(editor);Input::Require(settings.at("needlePivot")==json({{"x",2},{"y",3}}),"Typed needle pivot was not saved");
    lv_point_t point{};lv_image_get_pivot(lv_obj_get_child(Object(),0),&point);
    Input::Require(point.x==2&&point.y==3,"Needle pivot did not reach the live LVGL image");
    const auto imageProject=editor.ProjectDocument();
    Choose("Needle Type","Line",simulator);
    Input::Require(lv_obj_has_class(lv_obj_get_child(Object(),0),&lv_line_class),"Choosing Line did not replace the image needle");
    Input::Require(Settings(editor).at("needleImage").at("imageId")=="needle","Switching to Line discarded the remembered image");
    Input::Require(editor.Undo(),"Needle type change has no undo step");Input::Drain(simulator);
    Input::Require(editor.ProjectDocument()==imageProject&&lv_obj_has_class(lv_obj_get_child(Object(),0),&lv_image_class),"Needle undo did not restore the image and pivot");
    Input::Require(editor.Redo(),"Needle type change has no redo step");Input::Drain(simulator);
    Choose("Needle Type","None",simulator);
    Input::Require(lv_obj_get_child_count(Object())==0,"Choosing None left a maintained needle child behind");
    Choose("Needle Type","Image",simulator);
    Input::Require(Settings(editor).at("needleImage").at("imageId")=="needle"&&lv_image_get_src(lv_obj_get_child(Object(),0)),"Switching back to Image did not restore its remembered project image");
    const auto saved=editor.ProjectDocument();editor.ApplyDocument(saved);editor.SelectObjectIds({0});Input::Drain(simulator);
    Input::Require(Settings(editor).at("needlePivot")==json({{"x",2},{"y",3}})&&Settings(editor).at("needleImage").at("imageId")=="needle","Needle project reload lost the image or pivot");
    lv_image_get_pivot(lv_obj_get_child(Object(),0),&point);Input::Require(point.x==2&&point.y==3,"Reloaded live image pivot is incorrect");
    std::cout<<"Scale needle project-image picker, typed pivot, line/image/none switching, undo/redo and reload passed\n";
}
