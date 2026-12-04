#include "PersistentSettingsProperties.h"
#include "../PropertyWindow.h"
#include "../../Utils/PersistentSettingsBinding.h"
#include "../../Utils/EditorControls.h"
#include "../../Utils/EditorStyle.h"
#include <algorithm>

#if LVGL_VERSION_MAJOR >= 9
using namespace Serialization;
struct PersistentSettingsProperties::State {
    PropertyWindow* window;
    std::weak_ptr<void> lifetime;
    CollapsableWindow* panel;
    lv_obj_t *object=nullptr,*enabled=nullptr,*property=nullptr,*key=nullptr,*store=nullptr,
             *type=nullptr,*direction=nullptr,*save=nullptr,*delay=nullptr,*apply=nullptr,*status=nullptr;
    json widget;
    size_t screen=0;int oid=-1;
    bool loading=false;
    std::vector<PersistentSettings::PropertyChoice> choices;

    lv_obj_t* Label(const char* text) {return EditorStyle::Help(panel->GetWindow(),text);}
    lv_obj_t* Dropdown(const char* label,const char* options) {
        Label(label);auto* control=lv_dropdown_create(panel->GetWindow());
        lv_obj_set_width(control,LV_PCT(100));lv_dropdown_set_options(control,options);EditorStyle::Control(control);return control;
    }
    lv_obj_t* Entry(const char* label) {
        Label(label);auto* control=lv_textarea_create(panel->GetWindow());
        lv_textarea_set_one_line(control,true);lv_obj_set_width(control,LV_PCT(100));EditorStyle::Control(control);return control;
    }
    void Message(const std::string& text,bool error=false) {
        lv_label_set_text(status,text.c_str());
        lv_obj_set_style_text_color(status,lv_color_hex(error?0xe46c73:EditorStyle::Muted),LV_PART_MAIN);
    }
    const PersistentSettings::PropertyChoice& Choice() const {return choices.at(lv_dropdown_get_selected(property));}
    void Controls() {
        const bool on=lv_obj_has_state(enabled,LV_STATE_CHECKED);
        for(auto* control:{key,store,type,direction,save,delay})lv_obj_set_state(control,LV_STATE_DISABLED,!on);
        const bool loadOnly=!Choice().readable || lv_dropdown_get_selected(direction)==1;
        lv_obj_set_state(save,LV_STATE_DISABLED,!on || loadOnly);
        lv_obj_set_state(delay,LV_STATE_DISABLED,!on || loadOnly || lv_dropdown_get_selected(save)!=1);
        lv_label_set_text(lv_obj_get_child(apply,0),on?"Connect setting":"Remove connection");
    }
    static unsigned Index(const std::vector<std::string>& values,const std::string& value) {
        const auto found=std::find(values.begin(),values.end(),value);return found==values.end()?0:unsigned(found-values.begin());
    }
    void LoadProperty() {
        loading=true;
        const auto& choice=Choice();std::string types;
        for(const auto& name:choice.types){if(!types.empty())types+='\n';types+=name;}
        lv_dropdown_set_options(type,types.c_str());
        lv_dropdown_set_options(direction,choice.readable?"Load and save\nLoad only\nSave only":"Load only");
        auto config=json{{"key","value"}};VariableBindingDirection mode=choice.readable?VariableBindingDirection::TwoWay:VariableBindingDirection::ToWidget;
        const auto records=window->persistentSettingsVariables();
        const auto index=PersistentSettingsBinding::Find(records,screen,oid,choice.path);
        if(index>=0) {
            const auto variable=LVVariable::FromJSON(records.at(index));config=variable.extra.at("persistentSetting");
            for(const auto& binding:LVVariable::Bindings(variable))if(PersistentSettingsBinding::Target(binding,screen,oid,choice.path)){mode=binding.direction;break;}
        } else {
            config["type"]=choice.types.front();
            std::string name=widget.value("base",json::object()).value("name",std::string{});
            config["key"]=name.empty()?"value_"+std::to_string(oid):name;
            try {PersistentSettings::Normalize(config);}
            catch(const std::exception&) {config["key"]="value_"+std::to_string(oid);}
        }
        config=PersistentSettings::Normalize(config);
        lv_obj_set_state(enabled,LV_STATE_CHECKED,index>=0);
        lv_textarea_set_text(key,config.at("key").get_ref<const std::string&>().c_str());
        lv_dropdown_set_selected(store,Index({"default","nvs","fat"},config.at("store")));
        lv_dropdown_set_selected(type,Index(choice.types,config.at("type")));
        lv_dropdown_set_selected(direction,choice.readable?(mode==VariableBindingDirection::ToWidget?1:mode==VariableBindingDirection::FromWidget?2:0):0);
        lv_dropdown_set_selected(save,Index({"on-edit","debounced","manual"},config.at("save")));
        lv_textarea_set_text(delay,std::to_string(config.at("debounceMs").get<int>()).c_str());
        Controls();
        Message(index>=0?"Connected. Widgets using the same store and key share this value.":"Enable, enter a key, then choose Connect setting. Defaults remain available in the designer.");
        loading=false;
    }
    bool MatchSetting() {
        const auto selectedStore=std::vector<std::string>{"default","nvs","fat"}.at(lv_dropdown_get_selected(store));
        const std::string selectedKey=lv_textarea_get_text(key);
        for(const auto& record:window->persistentSettingsVariables()) {
            const auto variable=LVVariable::FromJSON(record);if(!PersistentSettings::Contains(variable))continue;
            const auto config=PersistentSettings::Normalize(variable.extra.at("persistentSetting"));
            if(config.at("store")!=selectedStore || config.at("key")!=selectedKey)continue;
            const auto selectedType=config.at("type").get<std::string>();
            if(std::find(Choice().types.begin(),Choice().types.end(),selectedType)==Choice().types.end()) {
                Message("This existing setting has a value type that this widget property cannot use.",true);return true;
            }
            loading=true;
            lv_dropdown_set_selected(type,Index(Choice().types,selectedType));
            lv_dropdown_set_selected(save,Index({"on-edit","debounced","manual"},config.at("save")));
            lv_textarea_set_text(delay,std::to_string(config.at("debounceMs").get<int>()).c_str());
            loading=false;Controls();
            Message("Existing setting found. Its value type and save policy have been selected. Choose Connect setting to share it.");return true;
        }
        return false;
    }
    void Apply() {
        const auto records=window->persistentSettingsVariables();auto updated=records;
        if(!lv_obj_has_state(enabled,LV_STATE_CHECKED))updated=PersistentSettingsBinding::Detach(records,screen,oid,Choice().path);
        else {
            const auto milliseconds=json::parse(lv_textarea_get_text(delay));
            const auto config=json{{"provider","esp-os"},{"store",std::vector<std::string>{"default","nvs","fat"}.at(lv_dropdown_get_selected(store))},
                {"key",lv_textarea_get_text(key)},{"type",Choice().types.at(lv_dropdown_get_selected(type))},
                {"save",std::vector<std::string>{"on-edit","debounced","manual"}.at(lv_dropdown_get_selected(save))},{"debounceMs",milliseconds}};
            const auto mode=!Choice().readable || lv_dropdown_get_selected(direction)==1?VariableBindingDirection::ToWidget:
                lv_dropdown_get_selected(direction)==2?VariableBindingDirection::FromWidget:VariableBindingDirection::TwoWay;
            // Capture the current authored default, including changes made since selection.
            widget=ObjectSerializer::SerializeObject(object);
            updated=PersistentSettingsBinding::Bind(records,widget,screen,oid,Choice().path,config,mode);
        }
        window->applyPersistentSettingsVariables(updated);
        Message(lv_obj_has_state(enabled,LV_STATE_CHECKED)?"Connected. The settings value is shared with other widgets using this key. Changes are included in project exports.":"Connection removed. Other widgets keep their connections.");
    }
    static void Event(lv_event_t* event) {
        auto* holder=static_cast<std::shared_ptr<State>*>(lv_event_get_user_data(event));
        if(lv_event_get_code(event)==LV_EVENT_DELETE){delete holder;return;}
        const auto self=*holder;
        if(self->lifetime.expired() || self->loading || self->window->Drawing() || self->window->ShowingProjectProperties())return;
        auto* control=lv_event_get_current_target_obj(event);const auto code=lv_event_get_code(event);
        if(self->window->GetSelectedObject()!=self->object || !self->object || !lv_obj_is_valid(self->object))return;
        try {
            if(code==LV_EVENT_CLICKED) {
                FocusEditorControl(self->window->GetKBGroup(),control);
                if(control==self->apply)self->Apply();
            } else if(code==LV_EVENT_VALUE_CHANGED) {
                if(control==self->property)self->LoadProperty();
                else {
                    self->Controls();
                    if((control==self->key || control==self->store) && self->MatchSetting())return;
                    self->Message("Changes are ready to apply. Choose the connection button below.");
                }
            }
        } catch(const std::exception& error){self->Message(error.what(),true);}
    }
};

PersistentSettingsProperties::PersistentSettingsProperties(PropertyWindow* window):state(std::make_shared<State>()) {
    auto& s=*state;s.window=window;s.lifetime=window->InspectorLifetime();
    s.panel=new CollapsableWindow(window->GetWindow(),"ESP-OS persistent setting",false,10,0,375,0);
    auto* content=s.panel->GetWindow();lv_obj_set_flex_flow(content,LV_FLEX_FLOW_COLUMN);
    s.enabled=lv_checkbox_create(content);lv_checkbox_set_text(s.enabled,"Connect to persistent storage");
    s.property=s.Dropdown("Widget data","");s.key=s.Entry("Setting key");
    s.store=s.Dropdown("Store","Default\nNVS\nFAT");s.type=s.Dropdown("Value type","");
    s.direction=s.Dropdown("Connection","Load and save\nLoad only\nSave only");
    s.save=s.Dropdown("Save changes","When editing finishes\nAfter a short delay\nManual commit");
    s.delay=s.Entry("Delay (milliseconds)");lv_textarea_set_accepted_chars(s.delay,"0123456789");
    s.apply=lv_button_create(content);lv_obj_set_width(s.apply,LV_PCT(100));
    auto* text=lv_label_create(s.apply);lv_label_set_text(text,"Connect setting");lv_obj_center(text);
    s.status=s.Label("");
    s.Label("Requires the ESP-OS settings adapter on the device. Keys must match the firmware settings. Shared keys use the same type and save policy. Manual changes require an explicit commit.");
    for(auto* control:{s.enabled,s.property,s.key,s.store,s.type,s.direction,s.save,s.delay,s.apply})
        lv_obj_add_event_cb(control,State::Event,LV_EVENT_ALL,new std::shared_ptr<State>(state));
    s.panel->UpdateHeight(LV_SIZE_CONTENT);s.panel->SetVisible(false);window->GetCWM()->AddWindow(s.panel);
}
PersistentSettingsProperties::~PersistentSettingsProperties()=default;
CollapsableWindow* PersistentSettingsProperties::Panel() const {return state->panel;}
void PersistentSettingsProperties::Update() {
    auto& s=*state;auto* object=s.window->GetSelectedObject();
    const bool available=object && object!=s.window->ProjectScreen() && s.window->SelectedObjects().size()==1 &&
        s.window->persistentSettingsVariables && s.window->applyPersistentSettingsVariables && s.window->persistentSettingsScreen;
    if(!available){s.panel->SetVisible(false);return;}
    const auto widget=ObjectSerializer::SerializeObject(object);const auto choices=PersistentSettings::Properties(widget);
    if(choices.empty()){s.panel->SetVisible(false);return;}
    const auto objects=s.window->GetObjectTree()->GetObjects();const auto found=std::find(objects.begin(),objects.end(),object);
    if(found==objects.end()){s.panel->SetVisible(false);return;}
    const auto oldProperty=s.object==object&&!s.choices.empty()?s.Choice().path:std::string{};
    s.loading=true;s.object=object;s.widget=widget;s.choices=choices;s.oid=int(found-objects.begin());s.screen=s.window->persistentSettingsScreen();
    std::string options;unsigned selected=0;
    for(size_t i=0;i<choices.size();++i){if(i)options+='\n';options+=choices[i].label;if(choices[i].path==oldProperty)selected=unsigned(i);}
    lv_dropdown_set_options(s.property,options.c_str());lv_dropdown_set_selected(s.property,selected);
    s.LoadProperty();s.panel->SetVisible(true);s.panel->UpdateHeight(LV_SIZE_CONTENT);
}
#else
struct PersistentSettingsProperties::State {};
PersistentSettingsProperties::PersistentSettingsProperties(PropertyWindow*){}
PersistentSettingsProperties::~PersistentSettingsProperties()=default;
void PersistentSettingsProperties::Update(){}
CollapsableWindow* PersistentSettingsProperties::Panel() const{return nullptr;}
#endif
