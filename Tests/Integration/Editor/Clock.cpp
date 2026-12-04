#include "Clock.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include "../../../UICreator/Utils/ObjectIcons.h"
#include "../../../UICreator/Fonts/FontMemory.h"
#include <Serialization/AdvancedControls.h>
#include <Serialization/Xml.h>
#include <src/core/lv_obj_class_private.h>
#include <fstream>
#include <iostream>

namespace {
namespace Input=EditorInputTest;
lv_obj_t* Check(lv_obj_t* root,const char* caption) {
    if(lv_obj_has_class(root,&lv_checkbox_class) && std::string(lv_checkbox_get_text(root))==caption)return root;
    for(uint32_t i=0;i<lv_obj_get_child_count(root);++i)if(auto* found=Check(lv_obj_get_child(root,i),caption))return found;
    return nullptr;
}
std::string Face(lv_obj_t* root) {
    if(lv_obj_has_class(root,&lv_label_class))return lv_label_get_text(root);
    for(uint32_t i=0;i<lv_obj_get_child_count(root);++i) {
        auto text=Face(lv_obj_get_child(root,i));if(!text.empty())return text;
    }
    return {};
}
void Choose(lv_obj_t* field,unsigned selected,SdlSimulator& simulator) {
    Input::Click(field,simulator);Input::AssertFocused(field,simulator);
    const auto previous=lv_dropdown_get_selected(field);
    for(unsigned i=0;i<(previous>selected?previous-selected:selected-previous);++i)
        Input::Key(previous>selected?SDLK_UP:SDLK_DOWN,previous>selected?SDL_SCANCODE_UP:SDL_SCANCODE_DOWN,simulator);
    Input::Key(SDLK_RETURN,SDL_SCANCODE_RETURN,simulator);
    Input::Require(lv_dropdown_get_selected(field)==selected,"Clock display choice did not accept keyboard input");
}
lv_obj_t* PrefixLabel(lv_obj_t* root,const std::string& prefix) {
    if(lv_obj_has_class(root,&lv_label_class)&&std::string(lv_label_get_text(root)).rfind(prefix,0)==0)return root;
    for(uint32_t i=0;i<lv_obj_get_child_count(root);++i)if(auto* found=PrefixLabel(lv_obj_get_child(root,i),prefix))return found;
    return nullptr;
}
size_t InstanceBytes(lv_obj_t* object) {
    const auto* klass=lv_obj_get_class(object);while(klass&&!klass->instance_size)klass=klass->base_class;
    size_t bytes=klass?klass->instance_size:0;
    for(uint32_t i=0;i<lv_obj_get_child_count(object);++i)bytes+=InstanceBytes(lv_obj_get_child(object,i));
    return bytes;
}
size_t FontBytes(const lv_font_t* font) {
    ScreenFontMemory memory;memory.Begin();memory.Include(font);return memory.End();
}
size_t ScreenBytes(SdlSimulator& simulator) {
    // Wait for the real workspace refresh; do not invoke a test-only counter.
    const auto deadline=SDL_GetTicks()+260;
    do {Input::Require(simulator.ProcessEvents(),"Editor stopped during Clock memory verification");}while(SDL_GetTicks()<deadline);
    auto* frame=Input::WindowFromTitle("Simulator [Size:480x320]");Input::Require(frame,"Clock memory frame is missing");
    auto* badge=PrefixLabel(EditorWindow::Header(frame),"Screen Memory: ");Input::Require(badge,"Clock screen memory total is missing");
    return std::stoull(std::string(lv_label_get_text(badge)).substr(std::string("Screen Memory: ").size()));
}
lv_obj_t* ClockLabel(lv_obj_t* clock) {
    auto* label=ui_adv_clock_part(clock,"Label");Input::Require(label,"Clock display label is missing");return label;
}
void ToggleCompact(PropertyWindow* properties,SdlSimulator& simulator) {
    auto* compact=Check(properties->ObjectPropWin()->GetWindow(),"Use compact clock font");
    Input::Require(compact,"Compact clock font checkbox is missing");Input::Click(compact,simulator);Input::Drain(simulator);
}
}

void CheckClockEditor(UI& editor,SdlSimulator& simulator,const std::filesystem::path& outputDirectory) {
    editor.ApplyDocument({{"formatVersion",2},{"canvas",{{"width",480},{"height",320}}},{"obj",json::array()},{"variables",json::array()}});
    auto* tray=Input::WindowFromTitle("Tool Tray");Input::Require(tray,"Clock widget palette is missing");
    auto* palette=EditorWindow::Content(tray);auto* tab=Input::FindLabel(palette,"Advanced\nWidgets");
    Input::Require(tab,"Advanced Widgets category is missing");lv_obj_send_event(lv_obj_get_parent(tab),LV_EVENT_CLICKED,nullptr);
    auto* caption=Input::FindLabel(palette,"Clock");Input::Require(caption,"Clock is missing from the Advanced Widgets palette");
    Input::Click(lv_obj_get_parent(caption),simulator);Input::Drain(simulator);
    auto document=editor.ProjectDocument();Input::Require(document.at("obj").size()==1&&document.at("obj")[0].contains("clock"),"Clock palette command created the wrong widget");
    auto* surfaceFrame=Input::WindowFromTitle("Simulator [Size:480x320]");Input::Require(surfaceFrame,"Clock canvas is missing");
    auto* surface=lv_obj_get_child(EditorWindow::Content(surfaceFrame),0);auto* object=lv_obj_get_child(surface,0);
    auto* data=static_cast<ObjectUserData*>(lv_obj_get_user_data(object));Input::Require(data&&data->toolTray,"Clock editor metadata is missing");
    auto* properties=data->toolTray->GetPropertyWindow();
    Input::Require(Serialization::AdvancedControls::Type(object)&&std::string(Serialization::AdvancedControls::Type(object))=="clock","Clock type was lost in the editor");
    Input::Require(ObjectIcons::ForObject(object)==ObjectIcons::Widget(40),"Clock hierarchy and palette icons differ");
    Input::Require(!document["obj"][0]["clock"].at("use24Hour").get<bool>()&&!document["obj"][0]["clock"].at("showDate").get<bool>(),"Clock defaults must be 12-hour time without a date");
    Input::Require(!document["obj"][0]["clock"].at("useCompactFont").get<bool>()&&!ui_adv_clock_get_use_compact_font(object),"Clock must preserve current typography until compact mode is explicitly enabled");
    const auto* currentFont=lv_obj_get_style_text_font(object,LV_PART_MAIN);
    Input::Require(lv_obj_get_style_text_font(ClockLabel(object),LV_PART_MAIN)==currentFont,"Default Clock replaced the current font");
    const auto widgetBytes=InstanceBytes(surface),currentFontBytes=FontBytes(currentFont),compactFontBytes=FontBytes(ui_adv_clock_font());
    const auto normalMemory=ScreenBytes(simulator);
    Input::Require(normalMemory==widgetBytes+currentFontBytes,"Clock screen memory did not include the current font exactly once");
    ToggleCompact(properties,simulator);object=properties->GetSelectedObject();
    Input::Require(editor.ProjectDocument()["obj"][0]["clock"].at("useCompactFont")==true&&ui_adv_clock_get_use_compact_font(object),"Clock compact-font option was not saved");
    Input::Require(lv_obj_get_style_text_font(ClockLabel(object),LV_PART_MAIN)==ui_adv_clock_font(),"Clock compact-font option did not use the compact clock font");
    Input::Require(lv_obj_get_style_text_font(object,LV_PART_MAIN)==currentFont,"Compact mode replaced the selected root font");
    const auto compactMemory=ScreenBytes(simulator);
    Input::Require(compactMemory==widgetBytes+compactFontBytes,"Compact Clock memory did not include its actual native tables exactly once");
    Input::Require(compactFontBytes<currentFontBytes/4&&compactMemory<normalMemory/4,"Compact Clock did not substantially reduce its font footprint");
    Input::Require(editor.Undo(),"Compact Clock font change cannot be undone");Input::Drain(simulator);
    object=properties->GetSelectedObject();Input::Require(!ui_adv_clock_get_use_compact_font(object)&&lv_obj_get_style_text_font(ClockLabel(object),LV_PART_MAIN)==currentFont,"Undo did not restore current Clock typography");
    Input::Require(editor.Redo(),"Compact Clock font change cannot be redone");Input::Drain(simulator);
    object=properties->GetSelectedObject();Input::Require(ui_adv_clock_get_use_compact_font(object)&&lv_obj_get_style_text_font(ClockLabel(object),LV_PART_MAIN)==ui_adv_clock_font(),"Redo did not restore compact Clock typography");
    const auto initial=Face(object);Input::Require(initial.find("AM")!=std::string::npos||initial.find("PM")!=std::string::npos,"Clock initial face does not show its 12-hour time");
    auto* format=Check(properties->ObjectPropWin()->GetWindow(),"24-hour time");Input::Require(format,"Clock 24-hour time checkbox is missing");
    Input::Click(format,simulator);
    Input::Require(editor.ProjectDocument()["obj"][0]["clock"].at("use24Hour")==true,"Clock 24-hour property was not saved");
    const auto twentyFour=Face(properties->GetSelectedObject());
    Input::Require(twentyFour.find("AM")==std::string::npos&&twentyFour.find("PM")==std::string::npos&&twentyFour.find(':')!=std::string::npos,"Clock did not immediately apply 24-hour formatting");
    auto* display=Input::FindField(properties->ObjectPropWin()->GetWindow(),"Display",&lv_dropdown_class);Input::Require(display,"Clock display dropdown is missing");
    Choose(display,1,simulator);Input::Drain(simulator);
    document=editor.ProjectDocument();Input::Require(document["obj"][0]["clock"].at("showDate")==true,"Clock time-and-date option was not saved");
    const auto withDate=Face(properties->GetSelectedObject());
    Input::Require(withDate.find('\n')!=std::string::npos&&withDate.find('-')!=std::string::npos,"Clock did not immediately show an ISO date");
    Input::Require(editor.Undo(),"Clock display change cannot be undone");Input::Drain(simulator);
    Input::Require(editor.ProjectDocument()["obj"][0]["clock"].at("showDate")==false,"Undo did not restore time-only display");
    Input::Require(editor.Redo(),"Clock display change cannot be redone");Input::Drain(simulator);
    Input::Require(editor.ProjectDocument()==document,"Clock redo changed authored data");
    const auto binary=Serialization::Protobuf::Encode(Serialization::EntityKind::Project,"project",document);
    Input::Require(Serialization::Protobuf::Decode(binary).data==document,"Clock configuration was lost in Protobuf");
    Input::Require(Serialization::Xml::Decode(Serialization::Xml::Encode(Serialization::EntityKind::Project,"project",document)).data==document,"Clock configuration was lost in XML");
    editor.ApplyDocument(json::parse(document.dump()));editor.SelectObjectIds({0});Input::Drain(simulator);
    Input::Require(editor.ProjectDocument()==document,"Clock save/reload changed its configuration");
    object=properties->GetSelectedObject();Input::Require(Face(object).find('\n')!=std::string::npos,"Reloaded Clock did not resume time-and-date display");
    Input::Require(document["obj"][0]["clock"].at("useCompactFont")==true&&ui_adv_clock_get_use_compact_font(object)&&lv_obj_get_style_text_font(ClockLabel(object),LV_PART_MAIN)==ui_adv_clock_font(),"Reloaded Clock lost its compact-font selection");
    Input::Require(ScreenBytes(simulator)==compactMemory,"Clock reload changed its compact memory footprint");
    auto shared=document;auto second=shared["obj"][0];second["oid"]=1;second["base"]["name"]="Second clock";second["base"]["coords"]["y"]=150;shared["obj"].push_back(second);
    editor.ApplyDocument(shared);editor.SelectObjectIds({0});Input::Drain(simulator);
    const auto objects=properties->GetObjectTree()->GetObjects();Input::Require(objects.size()==2,"Two-Clock memory fixture contains unexpected objects");
    Input::Require(lv_obj_get_style_text_font(ClockLabel(objects[0]),LV_PART_MAIN)==ui_adv_clock_font()&&lv_obj_get_style_text_font(ClockLabel(objects[1]),LV_PART_MAIN)==ui_adv_clock_font(),"Two Clocks do not share their compact font identity");
    Input::Require(ScreenBytes(simulator)==compactMemory+InstanceBytes(objects[1]),"A second Clock counted the compact font tables again");
    editor.ApplyDocument(document);editor.SelectObjectIds({0});Input::Drain(simulator);
    ToggleCompact(properties,simulator);object=properties->GetSelectedObject();
    Input::Require(!ui_adv_clock_get_use_compact_font(object)&&lv_obj_get_style_text_font(ClockLabel(object),LV_PART_MAIN)==currentFont,"Disabling compact mode did not restore the current Clock font");

    // Select an actual project font through the regular Font dropdown. Compact
    // display overrides must never discard that separate authored selection.
    auto custom=Serialization::LVFont::ToJSON(*currentFont);custom["lineHeight"]=currentFont->line_height+1;
    const auto fontId=properties->Fonts().Add("Clock typography",custom);properties->SetSelectedObject(object);Input::Drain(simulator);
    auto* fontChoice=Input::FindField(properties->ObjectPropWin()->GetWindow(),"Font",&lv_dropdown_class);Input::Require(fontChoice,"Clock Font selector is missing");
    unsigned fontIndex=1;for(const auto& entry:properties->Fonts().ToJSON()){if(entry.at("id")==fontId)break;++fontIndex;}
    Choose(fontChoice,fontIndex,simulator);Input::Drain(simulator);object=properties->GetSelectedObject();
    const auto* selectedFont=properties->Fonts().Get(fontId);
    Input::Require(FontLibrary::Selection(object)==fontId&&lv_obj_get_style_text_font(ClockLabel(object),LV_PART_MAIN)==selectedFont,"Clock did not apply its project font");
    ToggleCompact(properties,simulator);object=properties->GetSelectedObject();
    Input::Require(FontLibrary::Selection(object)==fontId&&lv_obj_get_style_text_font(object,LV_PART_MAIN)==selectedFont&&lv_obj_get_style_text_font(ClockLabel(object),LV_PART_MAIN)==ui_adv_clock_font(),"Enabling compact mode discarded the authored project font");
    ToggleCompact(properties,simulator);object=properties->GetSelectedObject();
    Input::Require(FontLibrary::Selection(object)==fontId&&lv_obj_get_style_text_font(ClockLabel(object),LV_PART_MAIN)==selectedFont,"Disabling compact mode did not restore the authored project font");
    editor.ApplyDocument(document);editor.SelectObjectIds({0});Input::Drain(simulator);
    const auto authored=document.at("obj")[0].at("clock");
    Input::Require(!authored.contains("text")&&!authored.contains("time")&&!authored.contains("date"),"Clock saved a running time instead of its display settings");
    std::filesystem::create_directories(outputDirectory);
    {std::ofstream output(outputDirectory/"clock-editor.json");output<<document.dump(2);Input::Require(bool(output),"Clock editor fixture could not be saved");}
    auto* renderer=static_cast<SDL_Renderer*>(lv_sdl_window_get_renderer(lv_display_get_default()));
    if(auto* image=SDL_RenderReadPixels(renderer,nullptr)){SDL_SaveBMP(image,(outputDirectory/"clock-editor.bmp").u8string().c_str());SDL_DestroySurface(image);}
    std::cout<<"Clock: palette/icon, formats, opt-in compact typography, shared native-font memory, selected-font restoration, undo/redo and JSON/Protobuf/XML reload passed (current "<<normalMemory<<", compact "<<compactMemory<<" bytes)\n";
}
