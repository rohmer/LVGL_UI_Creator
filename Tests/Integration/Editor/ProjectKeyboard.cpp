#include "ProjectKeyboard.h"
#include "EditorInputTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include "../../../UICreator/Windows/PropertyWindows/ProjectKeyboardProperties.h"
#include "../../../UICreator/KeyboardModels/BundledTries.h"
#include <Serialization/Protobuf.h>
#include <lv_advanced_keyboard.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>

namespace {
namespace Input = EditorInputTest;
lv_obj_t* Checkbox(lv_obj_t* root,const char* caption="Enable Advanced Keyboard") {
    if(lv_obj_has_class(root,&lv_checkbox_class) && std::string(lv_checkbox_get_text(root))==caption)return root;
    for(uint32_t i=0;i<lv_obj_get_child_count(root);++i)if(auto* found=Checkbox(lv_obj_get_child(root,i),caption))return found;
    return nullptr;
}
lv_obj_t* Keyboard(lv_obj_t* root) {
    if(lv_advanced_keyboard_is_instance(root))return root;
    for(uint32_t i=0;i<lv_obj_get_child_count(root);++i)if(auto* found=Keyboard(lv_obj_get_child(root,i)))return found;
    return nullptr;
}
void Pointer(UI& editor,SdlSimulator& simulator,lv_obj_t* target) {
    lv_obj_update_layout(lv_obj_get_screen(target));lv_obj_update_layout(lv_layer_top());
    lv_area_t object{},image{};lv_obj_get_coords(target,&object);lv_obj_get_coords(editor.RunImage(),&image);
    const auto window=SDL_GetWindowID(lv_sdl_window_get_window(lv_display_get_default()));
    SDL_Event motion{};motion.type=SDL_EVENT_MOUSE_MOTION;motion.motion.windowID=window;
    motion.motion.x=float(image.x1+(object.x1+object.x2)/2);motion.motion.y=float(image.y1+(object.y1+object.y2)/2);SDL_PushEvent(&motion);
    SDL_Event button{};button.type=SDL_EVENT_MOUSE_BUTTON_DOWN;button.button.windowID=window;
    button.button.button=SDL_BUTTON_LEFT;button.button.down=true;button.button.x=motion.motion.x;button.button.y=motion.motion.y;
    SDL_PushEvent(&button);Input::Drain(simulator);
    button.type=SDL_EVENT_MOUSE_BUTTON_UP;button.button.down=false;SDL_PushEvent(&button);Input::Drain(simulator);
}
void Key(lv_obj_t* keyboard,const char* caption) {
    auto* label=Input::FindLabel(lv_advanced_keyboard_get_keyboard(keyboard),caption);
    Input::Require(label,std::string("Missing keyboard key: ")+caption);
    lv_obj_send_event(lv_obj_get_parent(label),LV_EVENT_CLICKED,nullptr);
}
bool Memory(lv_obj_t* root,size_t& bytes) {
    if(lv_obj_has_class(root,&lv_label_class)) {
        const std::string text=lv_label_get_text(root),prefix="Screen Memory: ";
        if(text.rfind(prefix,0)==0){bytes=std::stoull(text.substr(prefix.size()));return true;}
    }
    for(uint32_t i=0;i<lv_obj_get_child_count(root);++i)if(Memory(lv_obj_get_child(root,i),bytes))return true;
    return false;
}
bool RefreshMemory(UI& editor,SdlSimulator& simulator,lv_obj_t* root,size_t& bytes) {
    // The estimate is refreshed by the existing workspace timer every 200 ms.
    // Schedule that real callback now so assertions observe the current edit,
    // independent of compiler speed, model-import time or wall-clock sleeps.
    bool scheduled=false;
    for(auto* timer=lv_timer_get_next(nullptr);timer;timer=lv_timer_get_next(timer))
        if(lv_timer_get_user_data(timer)==&editor){lv_timer_ready(timer);scheduled=true;}
    Input::Require(scheduled,"Workspace refresh timer is missing");
    Input::Drain(simulator);
    return Memory(root,bytes);
}
}

void CheckProjectKeyboardEditor(UI& editor,SdlSimulator& simulator) {
    json document={{"formatVersion",2},{"lvglVersion","9.6.0"},{"canvas",{{"width",480},{"height",320}}},
        {"obj",json::array({
            {{"oid",0},{"par",-1},{"base",{{"name","Name"},{"coords",{{"x",20},{"y",20},{"width",280},{"height",48}}}}},{"textarea",{{"text",""},{"oneLine",true}}}},
            {{"oid",1},{"par",-1},{"base",{{"name","Number"},{"coords",{{"x",20},{"y",80},{"width",280},{"height",48}}}}},{"textarea",{{"text",""},{"oneLine",true},{"inputMode","numeric"}}}}
        })}};
    editor.ApplyDocument(document);Input::Drain(simulator);
    auto* canvasWindow=Input::WindowFromTitle("Simulator [Size:480x320]");Input::Require(canvasWindow,"Design canvas missing");
    auto* canvas=lv_obj_get_child(EditorWindow::Content(canvasWindow),0);
    auto* properties=static_cast<ObjectUserData*>(lv_obj_get_user_data(lv_obj_get_child(canvas,0)))->toolTray->GetPropertyWindow();
    auto* tray=Input::WindowFromTitle("Tool Tray");Input::Require(tray && !Input::FindLabel(tray,"Advanced Keyboard"),"Advanced Keyboard is still a manual palette widget");
    auto* navigator=Input::WindowFromTitle("Screens");auto* project=Input::FindLabel(EditorWindow::Content(navigator),"Project");
    Input::Require(project,"Project entry above Screens is missing");
    lv_obj_send_event(lv_obj_get_parent(project),LV_EVENT_CLICKED,nullptr);Input::Drain(simulator);
    Input::Require(properties->ShowingProjectProperties(),"Project navigation did not open project properties");
    auto toggle=[&](bool enabled) {
        auto* control=Checkbox(properties->ObjectPropWin()->GetWindow());Input::Require(control,"Project enable checkbox missing");
        lv_obj_set_state(control,LV_STATE_CHECKED,enabled);lv_obj_send_event(control,LV_EVENT_VALUE_CHANGED,nullptr);Input::Drain(simulator);
    };
    size_t beforeMemory=0;Input::Require(Memory(canvasWindow,beforeMemory),"Screen memory label missing");
    toggle(true);
    for(int i=0;i<20;++i){SDL_Delay(6);simulator.ProcessEvents();}
    size_t enabledMemory=0;Input::Require(Memory(canvasWindow,enabledMemory) && enabledMemory>beforeMemory,"Screen Memory excluded the enabled runtime keyboard");
    Input::Require(editor.ProjectDocument()["advancedKeyboard"]["enabled"]==true && !Keyboard(canvas),"Enabling project keyboard added an authoring widget or lost configuration");
    Input::Require(editor.Undo() && !editor.ProjectDocument().value("advancedKeyboard",json::object()).value("enabled",false),"Project keyboard enable is not undoable");
    Input::Require(properties->ShowingProjectProperties() && editor.Redo() && properties->ShowingProjectProperties(),"Undo/redo lost project property selection");
    auto* spelling=Checkbox(properties->ObjectPropWin()->GetWindow(),"Highlight misspelled words");
    Input::Require(spelling && !lv_obj_has_state(spelling,LV_STATE_CHECKED),"Project spelling checkbox is missing or enabled by default");
    auto* defaultThreshold=Input::FindField(properties->ObjectPropWin()->GetWindow(),"Autocorrect confidence (%)");
    Input::Require(defaultThreshold && std::stod(lv_textarea_get_text(defaultThreshold))==90,"Default confidence is not displayed as 90 percent");
    lv_obj_set_state(spelling,LV_STATE_CHECKED,true);lv_obj_send_event(spelling,LV_EVENT_VALUE_CHANGED,nullptr);Input::Drain(simulator);
    Input::Require(editor.ProjectDocument()["advancedKeyboard"]["spellcheck"]==true,"Spelling checkbox did not save its option");
    Input::Require(editor.Undo() && !editor.ProjectDocument()["advancedKeyboard"]["spellcheck"].get<bool>(),"Spelling option was not undoable");
    Input::Require(editor.Redo() && editor.ProjectDocument()["advancedKeyboard"]["spellcheck"].get<bool>(),"Redo lost the spelling option");
    auto* language=Input::FindField(properties->ObjectPropWin()->GetWindow(),"Language",&lv_dropdown_class);
    Input::Require(language,"Project language selector missing");
    uint32_t french=0;for(size_t i=0;i<lv_advanced_keyboard_language_count();++i)if(std::string(lv_advanced_keyboard_language_id(i))=="fr-FR")french=uint32_t(i);
    lv_dropdown_set_selected(language,french);lv_obj_send_event(language,LV_EVENT_VALUE_CHANGED,nullptr);Input::Drain(simulator);
    auto configured=editor.ProjectDocument();
    Input::Require(configured["advancedKeyboard"]["language"]=="fr-FR" && configured["advancedKeyboard"]["trieSizeKiB"]==16 && !configured["tries"].empty(),"Project language did not embed its bundled trie");
    const auto* model=BundledTries::Find("fr-FR",16);Input::Require(model,"French model fixture missing");
    const auto bytes=BundledTries::Read(*model);
    const auto path=std::filesystem::temp_directory_path()/("creator-project-keyboard-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".ngtr");
    {std::ofstream file(path,std::ios::binary);file.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));}
    try {ProjectKeyboardProperties::LoadTrie(properties,path);}catch(...){std::filesystem::remove(path);throw;}
    std::filesystem::remove(path);Input::Drain(simulator);
    auto* threshold=Input::FindField(properties->ObjectPropWin()->GetWindow(),"Autocorrect confidence (%)");
    Input::Require(threshold,"Project autocorrect threshold field missing");
    Input::Replace(threshold,"70",simulator);
    Input::Require(editor.ProjectDocument()["advancedKeyboard"]["autocorrectThreshold"]==0.7,"Physical typing did not update project keyboard options");
    lv_textarea_set_text(threshold,"101");lv_obj_send_event(threshold,LV_EVENT_VALUE_CHANGED,nullptr);Input::Drain(simulator);
    Input::Require(editor.ProjectDocument()["advancedKeyboard"]["autocorrectThreshold"]==0.7,"Out-of-range percentage changed saved confidence");
    Input::Replace(threshold,"70",simulator);
    configured=editor.ProjectDocument();const auto settings=configured.at("advancedKeyboard");
    Input::Require(settings["trieSizeKiB"]==0 && !settings.at("trieId").get<std::string>().empty(),"Project custom trie was not saved");
    toggle(false);Input::Require(editor.ProjectDocument()["advancedKeyboard"]["trieId"]==settings["trieId"],"Disabling discarded selected trie");
    toggle(true);
    const auto second=editor.AddScreen("Second");Input::Require(second==1,"Cannot add a second screen");
    auto multiple=editor.ProjectDocument();multiple["obj"]=document["obj"];editor.ApplyDocument(multiple);
    Input::Require(editor.ProjectDocument()["advancedKeyboard"]["trieId"]==settings["trieId"],"Adding a screen discarded project keyboard settings");
    for(size_t screen=0;screen<2;++screen) {
        Input::Require(editor.SelectScreen(screen),"Cannot select keyboard test screen");
        const auto authored=editor.ProjectDocument();
        Input::Require(editor.HandleShortcut(SDLK_F6,false) && editor.Running(),"F6 did not start project keyboard preview");Input::Drain(simulator);
        auto* runtime=editor.RunRuntime();auto* keyboard=Keyboard(lvgl_runtime_screen(runtime,screen));
        auto* entry=lvgl_runtime_object(runtime,screen,0);auto* numeric=lvgl_runtime_object(runtime,screen,1);
        Input::Require(keyboard && entry && numeric && lv_obj_is_hidden(keyboard),"Project keyboard was missing or opened before editing");
        Input::Require(std::string(lv_advanced_keyboard_get_language(keyboard))=="fr-FR" && lv_advanced_keyboard_get_predictor(keyboard),"Global language/trie was not applied on every screen");
        Input::Require(lv_advanced_keyboard_get_spellcheck(keyboard) && lv_advanced_keyboard_get_autocorrect_threshold(keyboard)==0.7,"F6 lost project spelling/confidence settings");
        Pointer(editor,simulator,entry);
        Input::Require(!lv_obj_is_hidden(keyboard) && lv_advanced_keyboard_get_textarea(keyboard)==entry,"Clicking text field did not show the project keyboard");
        Key(keyboard,"a");Input::Require(std::string(lv_textarea_get_text(entry))=="a","Project virtual key did not enter text");
        Pointer(editor,simulator,numeric);
        Input::Require(lv_advanced_keyboard_get_textarea(keyboard)==numeric && !Input::FindLabel(lv_advanced_keyboard_get_keyboard(keyboard),"a"),"Switching targets did not select numeric keyboard");
        Key(keyboard,"7");Input::Require(std::string(lv_textarea_get_text(numeric))=="7","Numeric target did not accept keypad input");
        lv_advanced_keyboard_close(keyboard);Input::Require(lv_obj_is_hidden(keyboard),"Project keyboard did not dismiss");
        Pointer(editor,simulator,numeric);Input::Require(!lv_obj_is_hidden(keyboard),"Project keyboard did not reopen on same field");
        editor.MenuAction("run-stop");Input::Drain(simulator);
        Input::Require(editor.ProjectDocument()==authored,"Run keyboard modified the authored project");
    }
    editor.MenuAction("project-settings");toggle(false);
    Input::Require(editor.HandleShortcut(SDLK_F6,false) && editor.Running(),"Disabled keyboard preview failed");Input::Drain(simulator);
    Input::Require(!Keyboard(lvgl_runtime_screen(editor.RunRuntime(),editor.ActiveScreenIndex())),"Disabled project still created a keyboard");
    editor.MenuAction("run-stop");editor.MenuAction("project-settings");toggle(true);
    const auto roundtrip=Serialization::Protobuf::Decode(Serialization::Protobuf::Encode(Serialization::EntityKind::Project,"project",editor.ProjectDocument())).data;
    Input::Require(roundtrip.at("advancedKeyboard")==editor.ProjectDocument().at("advancedKeyboard"),"Protobuf lost global keyboard options");
    editor.ApplyDocument(roundtrip);editor.MenuAction("project-settings");Input::Drain(simulator);
    Input::Require(properties->ShowingProjectProperties() && editor.ProjectDocument()["advancedKeyboard"]["enabled"]==true,"Reload lost project keyboard configuration");
    auto option=[&](const char* caption,bool checked) {
        auto* control=Checkbox(properties->ObjectPropWin()->GetWindow(),caption);
        Input::Require(control,std::string("Missing project keyboard option: ")+caption);
        lv_obj_set_state(control,LV_STATE_CHECKED,checked);lv_obj_send_event(control,LV_EVENT_VALUE_CHANGED,nullptr);Input::Drain(simulator);
    };
    option("Support multiple languages",true);
    Input::Require(editor.ProjectDocument()["advancedKeyboard"]["multiLanguage"]==true &&
        editor.ProjectDocument()["advancedKeyboard"]["languages"].size()==1,"Enabling multiple languages did not migrate the saved default");
    option("French",false);
    Input::Require(Checkbox(properties->ObjectPropWin()->GetWindow(),"French") &&
        lv_obj_has_state(Checkbox(properties->ObjectPropWin()->GetWindow(),"French"),LV_STATE_CHECKED) &&
        editor.ProjectDocument()["advancedKeyboard"]["languages"].size()==1,"The last enabled language could be removed");
    size_t singleLanguageMemory=0;
    Input::Require(RefreshMemory(editor,simulator,canvasWindow,singleLanguageMemory),"Single-language memory estimate is missing");
    option("English (US)",true);
    size_t multipleLanguageMemory=0;
    Input::Require(RefreshMemory(editor,simulator,canvasWindow,multipleLanguageMemory) && multipleLanguageMemory>singleLanguageMemory,
        "Screen Memory omitted the language button or reused a single-language estimate");
    auto multilingual=editor.ProjectDocument().at("advancedKeyboard");
    Input::Require(multilingual["language"]=="fr-FR" && multilingual["trieId"]==settings["trieId"] &&
        multilingual["languages"].size()==2,"Adding a language changed the default or reused its custom trie");
    Input::Require(editor.Undo() && editor.ProjectDocument()["advancedKeyboard"]["languages"].size()==1,
        "Enabled-language selection is not undoable");
    Input::Require(editor.Redo() && editor.ProjectDocument()["advancedKeyboard"]["languages"].size()==2,
        "Redo lost the enabled language");
    const auto* english=BundledTries::Find("en-US",256);Input::Require(english,"English model fixture missing");
    const auto englishBytes=BundledTries::Read(*english);
    {std::ofstream file(path,std::ios::binary);file.write(reinterpret_cast<const char*>(englishBytes.data()),std::streamsize(englishBytes.size()));}
    try {ProjectKeyboardProperties::LoadTrie(properties,path,"en-US");}catch(...){std::filesystem::remove(path);throw;}
    std::filesystem::remove(path);Input::Drain(simulator);
    multilingual=editor.ProjectDocument().at("advancedKeyboard");
    Input::Require(multilingual["trieId"]==settings["trieId"],"Loading a nondefault language trie changed the default trie");
    const auto englishFound=std::find_if(multilingual["languages"].begin(),multilingual["languages"].end(),
        [](const json& value){return value.at("language")=="en-US";});
    Input::Require(englishFound!=multilingual["languages"].end(),"Enabled English profile disappeared");
    const auto englishProfile=*englishFound;
    Input::Require(englishProfile["trieSizeKiB"]==0 && englishProfile["trieId"]!=settings["trieId"],
        "The per-language Load trie operation did not keep a separate model");
    auto selectDefault=[&](uint32_t index) {
        auto* control=Input::FindField(properties->ObjectPropWin()->GetWindow(),"Default language",&lv_dropdown_class);
        Input::Require(control,"Multiple-language default selector is missing");
        lv_dropdown_set_selected(control,index);lv_obj_send_event(control,LV_EVENT_VALUE_CHANGED,nullptr);Input::Drain(simulator);
    };
    selectDefault(0);
    Input::Require(editor.ProjectDocument()["advancedKeyboard"]["language"]=="en-US" &&
        editor.ProjectDocument()["advancedKeyboard"]["trieId"]==englishProfile["trieId"],"Selecting a default did not load its saved trie settings");
    option("English (US)",false);
    Input::Require(editor.ProjectDocument()["advancedKeyboard"]["language"]=="fr-FR" &&
        editor.ProjectDocument()["advancedKeyboard"]["trieId"]==settings["trieId"],"Removing the default language did not select a remaining profile");
    Input::Require(editor.Undo() && editor.ProjectDocument()["advancedKeyboard"]["language"]=="en-US",
        "Undo did not restore the removed default language");
    selectDefault(1);
    const auto savedLanguages=editor.ProjectDocument()["advancedKeyboard"]["languages"];
    option("Support multiple languages",false);
    Input::Require(editor.ProjectDocument()["advancedKeyboard"]["languages"]==savedLanguages,"Disabling multiple languages discarded profile choices");
    Input::Require(editor.HandleShortcut(SDLK_F6,false) && editor.Running(),"Single-language preview after disabling multiple languages failed");Input::Drain(simulator);
    auto* single=Keyboard(lvgl_runtime_screen(editor.RunRuntime(),editor.ActiveScreenIndex()));
    Input::Require(single && !lv_advanced_keyboard_get_language_button(single),"A single-language keyboard still shows the Lang button");
    editor.MenuAction("run-stop");editor.MenuAction("project-settings");option("Support multiple languages",true);
    const auto authoredLanguages=editor.ProjectDocument();
    Input::Require(editor.HandleShortcut(SDLK_F6,false) && editor.Running(),"Multiple-language F6 preview failed");Input::Drain(simulator);
    auto* runtime=editor.RunRuntime();auto* keyboard=Keyboard(lvgl_runtime_screen(runtime,editor.ActiveScreenIndex()));
    auto* entry=lvgl_runtime_object(runtime,editor.ActiveScreenIndex(),0);
    Input::Require(keyboard && entry && lv_advanced_keyboard_get_language_profile_count(keyboard)==2 &&
        lv_advanced_keyboard_get_language_button(keyboard),"F6 did not configure a language selector for both profiles");
    Pointer(editor,simulator,entry);lv_textarea_set_text(entry,"keep");lv_textarea_set_cursor_pos(entry,2);
    auto* languageKey=lv_advanced_keyboard_get_language_button(keyboard);
    auto checkLanguageKey=[&] {
        auto* grid=lv_advanced_keyboard_get_keyboard(keyboard);
        auto* current=lv_advanced_keyboard_get_language_button(keyboard);
        const bool french=std::string(lv_advanced_keyboard_get_language(keyboard))=="fr-FR";
        auto* spaceLabel=Input::FindLabel(grid,french?"espace":"space");
        Input::Require(current==languageKey && spaceLabel && lv_obj_get_parent(current)==grid && !lv_obj_is_hidden(current),
            "The F6 language key is missing from the actual key grid or changed identity");
        auto* space=lv_obj_get_parent(spaceLabel);
        lv_obj_update_layout(keyboard);
        Input::Require(lv_obj_get_y(current)==lv_obj_get_y(space) && lv_obj_get_height(current)==lv_obj_get_height(space) &&
            lv_obj_get_width(current)==lv_obj_get_height(current) && lv_obj_get_width(space)>lv_obj_get_width(current) &&
            lv_obj_get_x(space)==lv_obj_get_x(current)+lv_obj_get_width(current)+4,
            "The square F6 language key is not immediately left of the expanded Space key at normal key height");
        Input::Require(lv_obj_get_style_radius(current,LV_PART_MAIN)==lv_obj_get_style_radius(space,LV_PART_MAIN) &&
            lv_color_eq(lv_obj_get_style_bg_color(current,LV_PART_MAIN),lv_obj_get_style_bg_color(space,LV_PART_MAIN)) &&
            lv_color_eq(lv_obj_get_style_text_color(current,LV_PART_MAIN),lv_obj_get_style_text_color(space,LV_PART_MAIN)),
            "The F6 language key does not use the normal key style");
    };
    checkLanguageKey();
    lv_obj_send_event(languageKey,LV_EVENT_CLICKED,nullptr);
    auto* languageChoice=Input::FindLabel(lv_display_get_layer_top(lv_obj_get_display(keyboard)),"English (US)");
    Input::Require(languageChoice,"The F6 language menu did not open on its own runtime display");
    lv_obj_send_event(lv_obj_get_parent(languageChoice),LV_EVENT_CLICKED,nullptr);
    Input::Require(std::string(lv_advanced_keyboard_get_language(keyboard))=="en-US" && lv_advanced_keyboard_get_predictor(keyboard),
        "Choosing a language from the F6 menu did not switch its keyboard and trie");
    for(unsigned repeat=0;repeat<10;++repeat)for(const auto* locale:{"en-US","fr-FR"}) {
        Input::Require(lv_advanced_keyboard_set_language(keyboard,locale) && std::string(lv_advanced_keyboard_get_language(keyboard))==locale &&
            lv_advanced_keyboard_get_predictor(keyboard),"A repeated preview language switch lost its layout or trie");
        Input::Require(lv_advanced_keyboard_get_textarea(keyboard)==entry && std::string(lv_textarea_get_text(entry))=="keep" &&
            lv_textarea_get_cursor_pos(entry)==2,"A language switch changed the active field's text or cursor");
        checkLanguageKey();
    }
    auto* numericEntry=lvgl_runtime_object(runtime,editor.ActiveScreenIndex(),1);
    Input::Require(numericEntry,"The F6 numeric target is missing");
    const std::string selectedLocale=lv_advanced_keyboard_get_language(keyboard);
    auto* selectedPredictor=lv_advanced_keyboard_get_predictor(keyboard);
    Pointer(editor,simulator,numericEntry);
    auto* grid=lv_advanced_keyboard_get_keyboard(keyboard);unsigned visibleNumericKeys=0;
    for(uint32_t index=0;index<lv_obj_get_child_count(grid);++index) {
        auto* child=lv_obj_get_child(grid,index);
        if(lv_obj_has_class(child,&lv_button_class) && !lv_obj_is_hidden(child))++visibleNumericKeys;
    }
    Input::Require(visibleNumericKeys==12 && lv_obj_is_valid(languageKey) && lv_obj_is_hidden(languageKey),
        "A numeric F6 target did not hide the globe and retain the original twelve keys");
    Pointer(editor,simulator,entry);checkLanguageKey();
    Input::Require(lv_advanced_keyboard_get_textarea(keyboard)==entry && std::string(lv_textarea_get_text(entry))=="keep" &&
        std::string(lv_advanced_keyboard_get_language(keyboard))==selectedLocale &&
        lv_advanced_keyboard_get_predictor(keyboard)==selectedPredictor,
        "Returning from numeric input lost the text target, language or prediction model");
    editor.MenuAction("run-stop");Input::Drain(simulator);
    Input::Require(editor.ProjectDocument()==authoredLanguages,"Runtime language switching rewrote the authored default or profiles");
    const auto multilingualRoundtrip=Serialization::Protobuf::Decode(Serialization::Protobuf::Encode(
        Serialization::EntityKind::Project,"project",editor.ProjectDocument())).data;
    Input::Require(multilingualRoundtrip.at("advancedKeyboard")==authoredLanguages.at("advancedKeyboard"),"Protobuf lost language-profile settings");
    editor.MenuAction("project-settings");
    size_t latinMemory=0,hindiMemory=0,scriptMemory=0,restoredMemory=0;
    Input::Require(RefreshMemory(editor,simulator,canvasWindow,latinMemory),"Multilingual memory estimate is missing");
    option("Hindi",true);
    Input::Require(RefreshMemory(editor,simulator,canvasWindow,hindiMemory) && hindiMemory>latinMemory,
        "Screen Memory excluded an alternate language's font with an unchanged default");
    option("Mandarin (Pinyin)",true);
    Input::Require(RefreshMemory(editor,simulator,canvasWindow,scriptMemory) && scriptMemory>hindiMemory,
        "Screen Memory did not retain fonts for all enabled scripts");
    option("Mandarin (Pinyin)",false);option("Hindi",false);
    Input::Require(RefreshMemory(editor,simulator,canvasWindow,restoredMemory) && restoredMemory==latinMemory,
        "Removing alternate languages left stale script fonts in Screen Memory: Latin="+std::to_string(latinMemory)+
        ", Hindi="+std::to_string(hindiMemory)+", both="+std::to_string(scriptMemory)+", restored="+std::to_string(restoredMemory));
    std::cout<<"Project keyboard: global options, multi-language profile/trie editing, undo/redo, default changes, repeated F6 switching, target preservation, persistence and script-font memory passed\n";
}
