#include "InteractionEditor.h"
#include "../Windows/PropertyWindow.h"
#include "../Widgets/TreeView.h"
#include "../Utils/EditorWindow.h"
#include "../Utils/EditorControls.h"
#include "../Utils/EditorEdit.h"
#include "../Utils/EditorDrag.h"
#include "../Fonts/BuiltinFonts.h"
#include "../Fonts/FontConverter.h"
#include <Serialization/InteractionActions.h>
#include <Serialization/InteractionEvents.h>
#include <Serialization/ObjectSerializer.h>
#include <Serialization/ObjectUserData.h>
#include <Serialization/LVVariable.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <set>
#include <unordered_map>

namespace InteractionEditor {
namespace {
using json = nlohmann::json;
namespace Events = Serialization::InteractionEvents;
struct Draft {json actions, baseline; size_t selected=0; bool pointer=false, originalPointer=false;};
struct Window {
    PropertyWindow* properties; std::weak_ptr<void> lifetime; std::function<json()> document;
    lv_obj_t *root,*sourceLabel,*sourcePicker,*summary,*list,*detail,*empty,*search,*event,*eventHelp,*action,*enabled;
    lv_obj_t *target,*screen,*variable,*value,*required,*minimum,*maximum,*conditionVariable,*conditionOp,*conditionValue,*conditionFields;
    lv_obj_t *targetFields,*screenFields,*variableFields,*validationFields,*codeFields,*bodyFields,*handler,*language,*code,*signature;
    lv_obj_t *pointerFields,*pointerInput,*pointerHelp,*status,*apply,*discard;
    lv_obj_t* source=nullptr; lv_timer_t* timer=nullptr;
    std::vector<lv_obj_t*> objects,watched,rowLabels; std::vector<std::string> variables,eventNames;
    std::vector<json> targets,history; std::vector<size_t> choiceIndices;
    std::map<lv_obj_t*,Draft> drafts;
    json actions=json::array(),baseline=json::array(),sourceRecord=json::object(); size_t selected=0,historyPosition=0;
    bool loading=false,pointer=false,originalPointer=false;
    lv_font_t* codeFont=nullptr; std::vector<uint8_t> fontBytes;
};
Window* active=nullptr;
struct Choice {const char *id,*label; bool external=false;};
constexpr Choice choices[]={{"code","Run C/C++ code"},{"code","Call application function",true},
    {"navigate","Navigate to screen"},{"set_variable","Set variable"},{"increment_variable","Increment variable"},
    {"show","Show widget"},{"hide","Hide widget"},{"toggle","Toggle widget"},{"validate","Validate text box"}};
constexpr const char* operators[]={"eq","ne","gt","lt","truthy"};

lv_obj_t* Column(lv_obj_t* parent,int padding=0) {
    auto* object=lv_obj_create(parent);lv_obj_set_size(object,LV_PCT(100),LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(object,LV_FLEX_FLOW_COLUMN);lv_obj_set_scrollable(object,false);
    lv_obj_set_style_border_width(object,0,0);lv_obj_set_style_radius(object,0,0);lv_obj_set_style_bg_opa(object,LV_OPA_TRANSP,0);
    lv_obj_set_style_pad_all(object,padding,0);lv_obj_set_style_pad_row(object,8,0);return object;
}
lv_obj_t* Row(lv_obj_t* parent) {
    auto* object=Column(parent);lv_obj_set_flex_flow(object,LV_FLEX_FLOW_ROW);lv_obj_set_style_pad_column(object,8,0);
    lv_obj_set_flex_align(object,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_CENTER);return object;
}
lv_obj_t* Label(lv_obj_t* parent,const std::string& text,bool muted=false) {
    auto* label=lv_label_create(parent);lv_obj_set_width(label,LV_PCT(100));lv_label_set_long_mode(label,LV_LABEL_LONG_MODE_WRAP);lv_label_set_text(label,text.c_str());
    if(muted)lv_obj_set_style_text_color(label,lv_color_hex(EditorStyle::Muted),0);return label;
}
void Status(Window* w,const std::string& text,bool error=false) {
    lv_label_set_text(w->status,text.c_str());lv_obj_set_style_text_color(w->status,lv_color_hex(error?EditorStyle::Error:EditorStyle::Muted),0);
}
lv_obj_t* Button(lv_obj_t* parent,const char* caption,std::function<void()> action,int width=0) {
    auto* button=lv_button_create(parent);lv_obj_set_size(button,width?width:LV_PCT(100),36);EditorStyle::Button(button);
    auto* label=lv_label_create(button);lv_label_set_text(label,caption);lv_obj_center(label);
    lv_obj_add_event_cb(button,[](lv_event_t* event){auto* callback=static_cast<std::function<void()>*>(lv_event_get_user_data(event));
        if(lv_event_get_code(event)==LV_EVENT_DELETE){delete callback;return;}
        if(lv_event_get_code(event)==LV_EVENT_CLICKED){auto action=*callback;action();}},LV_EVENT_ALL,new std::function<void()>(std::move(action)));return button;
}
void Edited(lv_event_t* event);
void Bind(Window* w,lv_obj_t* object) {BindEditorControl(w->properties->GetKBGroup(),object);lv_obj_add_event_cb(object,Edited,LV_EVENT_VALUE_CHANGED,w);}
lv_obj_t* Select(Window* w,lv_obj_t* parent,const char* title,const std::string& options) {
    Label(parent,title);auto* control=lv_dropdown_create(parent);lv_obj_set_width(control,LV_PCT(100));lv_dropdown_set_options(control,options.c_str());EditorStyle::Control(control);Bind(w,control);return control;
}
lv_obj_t* Input(Window* w,lv_obj_t* parent,const char* title,const char* text="",bool multiline=false) {
    Label(parent,title);auto* control=lv_textarea_create(parent);lv_obj_set_width(control,LV_PCT(100));lv_textarea_set_one_line(control,!multiline);
    lv_obj_set_height(control,multiline?220:36);lv_textarea_set_max_length(control,multiline?65536:1024);lv_textarea_set_text(control,text);EditorStyle::Control(control);Bind(w,control);return control;
}
std::string Name(lv_obj_t* object,size_t index) {
    auto* data=static_cast<ObjectUserData*>(lv_obj_get_user_data(object));auto name=data?data->objectName:std::string{};std::replace(name.begin(),name.end(),'\n',' ');
    return (name.empty()?"Widget":name)+"  #"+std::to_string(index);
}
std::string EventLabel(const std::string& id) {const auto* event=Events::Find(id);return event?event->label:id;}
size_t ActionIndex(const json& action) {
    const auto id=action.value("action",std::string{});const bool external=action.value("code",std::string{}).empty();
    for(size_t i=0;i<sizeof choices/sizeof *choices;++i)if(id==choices[i].id&&(id!="code"||choices[i].external==external))return i;return 0;
}
size_t SelectedChoice(Window* w) {const auto index=lv_dropdown_get_selected(w->action);return index<w->choiceIndices.size()?w->choiceIndices[index]:0;}
json Parse(const char* text) {auto value=json::parse(text,nullptr,false);return value.is_discarded()?json(text):value;}
bool Dirty(Window* w) {return w->actions!=w->baseline||w->pointer!=w->originalPointer;}
bool AnyDirty(Window* w);
std::unordered_map<lv_obj_t*,int> Indices(Window* w) {std::unordered_map<lv_obj_t*,int> indices;for(size_t i=0;i<w->objects.size();++i)indices[w->objects[i]]=int(i);return indices;}
json Saved(Window* w,lv_obj_t* source) {return Serialization::InteractionActions::EventsForSave(source,Indices(w));}
std::string SelectedEvent(Window* w) {const auto index=lv_dropdown_get_selected(w->event);return index<w->eventNames.size()?w->eventNames[index]:"clicked";}
void ActionChoices(Window* w,size_t selected) {
    const bool previous=w->loading;w->loading=true;const auto* event=Events::Find(SelectedEvent(w));std::string options;w->choiceIndices.clear();
    for(size_t i=0;i<sizeof choices/sizeof *choices;++i)if(!event||!event->codeOnly||std::string(choices[i].id)=="code") {
        if(!options.empty())options+='\n';options+=choices[i].label;w->choiceIndices.push_back(i);
    }
    lv_dropdown_set_options(w->action,options.c_str());const auto found=std::find(w->choiceIndices.begin(),w->choiceIndices.end(),selected);
    lv_dropdown_set_selected(w->action,found==w->choiceIndices.end()?0:uint32_t(found-w->choiceIndices.begin()));w->loading=previous;
}
void ShowFields(Window* w) {
    const auto& choice=choices[SelectedChoice(w)];const std::string id=choice.id;const bool native=id=="code";
    lv_obj_set_hidden(w->codeFields,!native);lv_obj_set_hidden(w->bodyFields,!native||choice.external);
    lv_obj_set_hidden(w->targetFields,id!="show"&&id!="hide"&&id!="toggle"&&id!="validate");
    lv_obj_set_hidden(w->screenFields,id!="navigate");lv_obj_set_hidden(w->variableFields,id!="set_variable"&&id!="increment_variable");lv_obj_set_hidden(w->validationFields,id!="validate");
    lv_obj_set_hidden(w->conditionFields,lv_dropdown_get_selected(w->conditionVariable)==0);
    const auto* event=Events::Find(SelectedEvent(w));lv_label_set_text(w->eventHelp,event?event->description:"");
    const bool entry=Events::UsesTextEntry(w->sourceRecord,SelectedEvent(w));
    lv_obj_set_hidden(w->pointerFields,!entry&&(!event||std::string(event->category)!="Pointer"));lv_obj_set_hidden(w->pointerInput,entry);
    lv_label_set_text(w->pointerHelp,entry?"This event comes from the editable Entry inside the text box. The frame's pointer setting is unchanged.":w->pointer?"This widget accepts pointer input. Its disabled state is still respected.":"Pointer input is off. Enable it above if this widget should receive clicks or presses.");
    lv_obj_set_style_text_color(w->pointerHelp,lv_color_hex(entry||w->pointer?EditorStyle::Muted:EditorStyle::Accent),0);
    lv_label_set_text(w->signature,("void "+std::string(lv_textarea_get_text(w->handler))+"(lv_event_t *event)").c_str());
}
void UpdateEventChoices(Window* w,const std::string& selected) {
    const bool previous=w->loading;w->loading=true;w->eventNames.clear();std::string query=lv_textarea_get_text(w->search);
    std::transform(query.begin(),query.end(),query.begin(),[](unsigned char c){return char(std::tolower(c));});
    auto options=Events::ForWidget(w->sourceRecord);std::string labels;
    auto add=[&](const Events::EventDefinition* event){if(!labels.empty())labels+='\n';labels+=std::string(event->category)+" / "+event->label;w->eventNames.push_back(event->name);};
    const auto document=w->document();unsigned major=9,minor=6;
    const auto target=document.value("runtimeTarget",std::string("9.6"));std::sscanf(target.c_str(),"%u.%u",&major,&minor);
    for(const auto* event:options) {if(!Events::Supports(event->name,major,minor))continue;std::string text=std::string(event->category)+" "+event->label+" "+event->name;
        std::transform(text.begin(),text.end(),text.begin(),[](unsigned char c){return char(std::tolower(c));});if(query.empty()||text.find(query)!=std::string::npos)add(event);}
    if(std::find(w->eventNames.begin(),w->eventNames.end(),selected)==w->eventNames.end())if(const auto* event=Events::Find(selected))add(event);
    lv_dropdown_set_options(w->event,labels.empty()?"No matching events":labels.c_str());const auto found=std::find(w->eventNames.begin(),w->eventNames.end(),selected);
    lv_dropdown_set_selected(w->event,found==w->eventNames.end()?0:uint32_t(found-w->eventNames.begin()));w->loading=previous;
}
void UpdateTargets(Window* w,const json& action) {
    std::string options="This widget";w->targets={{{"targetOid",-1}}};
    for(size_t i=0;i<w->objects.size();++i){options+='\n'+Name(w->objects[i],i);w->targets.push_back({{"targetOid",int(i)}});}
    const int id=action.value("targetOid",-1);uint32_t selected=id>=0&&size_t(id)<w->objects.size()?id+1:0;
    if(action.contains("targetScreen")||id<-1||id>=int(w->objects.size())) {
        options+='\n';options+=action.contains("targetScreen")?"Screen "+std::to_string(action.at("targetScreen").get<int>()+1)+" / widget #"+std::to_string(id):"Missing widget - select a new target";
        json target={{"targetOid",id}};if(action.contains("targetScreen"))target["targetScreen"]=action["targetScreen"];
        w->targets.push_back(std::move(target));selected=uint32_t(w->targets.size()-1);
    }
    lv_dropdown_set_options(w->target,options.c_str());lv_dropdown_set_selected(w->target,selected);
}
json ReadForm(Window* w) {
    const auto& choice=choices[SelectedChoice(w)];json result={{"event",SelectedEvent(w)},{"action",choice.id}};
    if(!lv_obj_has_state(w->enabled,LV_STATE_CHECKED))result["enabled"]=false;const std::string action=choice.id;
    if(action=="code") {result["handler"]=lv_textarea_get_text(w->handler);result["language"]=lv_dropdown_get_selected(w->language)?"cpp":"c";if(!choice.external)result["code"]=lv_textarea_get_text(w->code);}
    else if(action=="navigate") {const auto value=Parse(lv_textarea_get_text(w->screen));
        if(value.is_number_integer()&&(!value.is_number_unsigned()||value.get<uint64_t>()<=INT32_MAX)) {
            const auto screen=value.get<int64_t>();result["screen"]=screen>0?screen-1:-1;
        }else result["screen"]=value;
    }
    else if(action=="set_variable"||action=="increment_variable") {const auto i=lv_dropdown_get_selected(w->variable);result["variable"]=i<w->variables.size()?w->variables[i]:"";result["value"]=Parse(lv_textarea_get_text(w->value));}
    else {const auto index=lv_dropdown_get_selected(w->target);result.update(index<w->targets.size()?w->targets[index]:json{{"targetOid",-1}});
        if(action=="validate") {result["required"]=lv_obj_has_state(w->required,LV_STATE_CHECKED);
            for(auto field:{std::make_pair("min",w->minimum),std::make_pair("max",w->maximum)})if(*lv_textarea_get_text(field.second))result[field.first]=Parse(lv_textarea_get_text(field.second));}}
    const auto condition=lv_dropdown_get_selected(w->conditionVariable);
    if(condition&&condition<=w->variables.size())result["condition"]={{"variable",w->variables[condition-1]},{"op",operators[std::min<uint32_t>(lv_dropdown_get_selected(w->conditionOp),4)]},{"value",Parse(lv_textarea_get_text(w->conditionValue))}};
    return result;
}
void MarkDirty(Window* w) {
    const bool dirty=AnyDirty(w);lv_obj_set_state(w->apply,LV_STATE_DISABLED,!dirty);lv_obj_set_state(w->discard,LV_STATE_DISABLED,!dirty);
    lv_label_set_text_fmt(w->summary,"%zu binding%s%s",w->actions.size(),w->actions.size()==1?"":"s",dirty?" | Unsaved changes":"");
}
void LoadAction(Window* w,bool resetHistory=true) {
    w->loading=true;const bool available=w->source&&w->selected<w->actions.size();lv_obj_set_hidden(w->detail,!available);lv_obj_set_hidden(w->empty,available);
    if(available) {const auto& action=w->actions[w->selected];UpdateEventChoices(w,action.value("event",std::string("clicked")));ActionChoices(w,ActionIndex(action));
        lv_obj_set_state(w->enabled,LV_STATE_CHECKED,action.value("enabled",true));UpdateTargets(w,action);
        lv_textarea_set_text(w->screen,action.contains("screen")&&action["screen"].is_number_integer()?std::to_string(action["screen"].get<int64_t>()+1).c_str():"1");
        auto variable=[&](lv_obj_t* field,const std::string& name,bool optional){const auto it=std::find(w->variables.begin(),w->variables.end(),name);lv_dropdown_set_selected(field,it==w->variables.end()?0:uint32_t(it-w->variables.begin())+(optional?1:0));};
        variable(w->variable,action.value("variable",std::string{}),false);lv_textarea_set_text(w->value,action.value("value",json(1)).dump().c_str());lv_obj_set_state(w->required,LV_STATE_CHECKED,action.value("required",true));
        lv_textarea_set_text(w->minimum,action.contains("min")?action["min"].dump().c_str():"");lv_textarea_set_text(w->maximum,action.contains("max")?action["max"].dump().c_str():"");
        const auto condition=action.value("condition",json::object());variable(w->conditionVariable,condition.value("variable",std::string{}),true);uint32_t op=0;for(uint32_t i=0;i<5;++i)if(condition.value("op",std::string("eq"))==operators[i])op=i;
        lv_dropdown_set_selected(w->conditionOp,op);lv_textarea_set_text(w->conditionValue,condition.value("value",json(true)).dump().c_str());
        lv_textarea_set_text(w->handler,action.value("handler",std::string{}).c_str());lv_dropdown_set_selected(w->language,action.value("language",std::string("c"))=="cpp"?1:0);lv_textarea_set_text(w->code,action.value("code",std::string{}).c_str());
        lv_obj_set_state(w->pointerInput,LV_STATE_CHECKED,w->pointer);ShowFields(w);
        if(resetHistory){w->history={{{"action",action},{"pointer",w->pointer}}};w->historyPosition=0;}
    }
    w->loading=false;MarkDirty(w);
}
void RefreshList(Window* w) {
    w->rowLabels.clear();lv_obj_clean(w->list);if(w->actions.empty())Label(w->list,w->source?"No events yet. Add a binding to respond to this widget.":"Select a widget in the Hierarchy to configure its events.",true);
    for(size_t i=0;i<w->actions.size();++i) {const auto& action=w->actions[i];const auto choice=ActionIndex(action);
        const auto title=EventLabel(action.value("event",std::string("clicked")));
        const auto description=action.value("action",std::string{})=="code"?action.value("handler",std::string("Unnamed handler")):std::string(choices[choice].label);
        auto* button=Button(w->list,(title+"\n"+description+(action.value("enabled",true)?"":"  (disabled)")).c_str(),[w,i]{w->selected=i;LoadAction(w);RefreshList(w);});
        lv_obj_set_height(button,68);lv_obj_set_style_pad_all(button,10,0);lv_obj_set_style_bg_color(button,lv_color_hex(i==w->selected?0x395771:EditorStyle::Input),0);
        lv_obj_set_style_border_width(button,i==w->selected?1:0,0);lv_obj_set_style_border_color(button,lv_color_hex(EditorStyle::Accent),0);
        auto* label=lv_obj_get_child(button,0);w->rowLabels.push_back(label);lv_obj_set_width(label,LV_PCT(100));lv_label_set_long_mode(label,LV_LABEL_LONG_MODE_DOTS);lv_obj_set_style_text_align(label,LV_TEXT_ALIGN_LEFT,0);
    }
    MarkDirty(w);
}
void Stash(Window* w) {if(w->source)w->drafts[w->source]={w->actions,w->baseline,w->selected,w->pointer,w->originalPointer};}
void SourceDeleted(lv_event_t* event) {
    auto* w=static_cast<Window*>(lv_event_get_user_data(event));auto* object=lv_event_get_current_target_obj(event);w->drafts.erase(object);
    w->watched.erase(std::remove(w->watched.begin(),w->watched.end(),object),w->watched.end());if(w->source==object){w->source=nullptr;w->actions=json::array();w->baseline=json::array();w->pointer=w->originalPointer=false;}
}
void Refresh(Window* w) {
    if(w->lifetime.expired())return;Stash(w);w->objects=w->properties->GetObjectTree()->GetObjects();w->source=w->properties->GetSelectedObject();
    const auto found=std::find(w->objects.begin(),w->objects.end(),w->source);
    w->loading=true;std::string widgetOptions="Choose a widget";for(size_t i=0;i<w->objects.size();++i){widgetOptions+='\n'+Name(w->objects[i],i);
        const auto draft=w->drafts.find(w->objects[i]);if(draft!=w->drafts.end()&&(draft->second.actions!=draft->second.baseline||draft->second.pointer!=draft->second.originalPointer))widgetOptions+="  (unsaved)";}
    lv_dropdown_set_options(w->sourcePicker,widgetOptions.c_str());lv_dropdown_set_selected(w->sourcePicker,found==w->objects.end()?0:uint32_t(found-w->objects.begin()+1));w->loading=false;
    lv_obj_set_hidden(w->sourceLabel,found!=w->objects.end());
    if(found==w->objects.end()){w->source=nullptr;w->actions=json::array();w->baseline=json::array();w->pointer=w->originalPointer=false;lv_label_set_text(w->sourceLabel,"Choose a widget above or select one in the Hierarchy.");LoadAction(w);RefreshList(w);return;}
    if(std::find(w->watched.begin(),w->watched.end(),w->source)==w->watched.end()){lv_obj_add_event_cb(w->source,SourceDeleted,LV_EVENT_DELETE,w);w->watched.push_back(w->source);}
    w->sourceRecord=Serialization::ObjectSerializer::SerializeObject(w->source);
    lv_label_set_text(w->sourceLabel,Name(w->source,size_t(found-w->objects.begin())).c_str());w->loading=true;
    const auto document=w->document();w->variables.clear();std::string variables;
    for(const auto& variable:document.value("variables",json::array())){const auto name=Serialization::LVVariable::FromJSON(variable).name;if(!name.empty()){if(!variables.empty())variables+='\n';variables+=name;w->variables.push_back(name);}}
    lv_dropdown_set_options(w->variable,variables.empty()?"(No variables)":variables.c_str());lv_dropdown_set_options(w->conditionVariable,("Always"+(variables.empty()?std::string{}:"\n"+variables)).c_str());w->loading=false;
    const auto draft=w->drafts.find(w->source);
    if(draft!=w->drafts.end()){w->actions=draft->second.actions;w->baseline=draft->second.baseline;w->selected=draft->second.selected;w->pointer=draft->second.pointer;w->originalPointer=draft->second.originalPointer;}
    else {w->actions=Saved(w,w->source);w->baseline=w->actions;w->selected=0;w->pointer=w->originalPointer=lv_obj_is_clickable(w->source);}
    if(w->selected>=w->actions.size())w->selected=0;LoadAction(w);RefreshList(w);Status(w,Dirty(w)?"Draft restored. Apply changes to save these bindings.":w->actions.empty()?"Add event code or an action for this widget.":"Binding saved. Edit its fields or add another binding.");
}
bool Apply(Window* w) {
    try {if(!w->source)throw std::invalid_argument("Select a widget first");
        if(w->objects!=w->properties->GetObjectTree()->GetObjects()){Refresh(w);throw std::invalid_argument("The widget list changed. Review the event targets before applying.");}
        auto normalized=Serialization::InteractionActions::Normalize(w->actions);
        const auto document=w->document();const size_t count=document.contains("screens")?document["screens"].size():1;
        for(const auto& action:normalized)if(action.value("action",std::string{})=="navigate"&&action.at("screen").get<size_t>()>=count)throw std::invalid_argument("The destination screen does not exist");
        if(Saved(w,w->source)!=w->baseline)throw std::invalid_argument("This widget's events changed elsewhere. Discard changes to reload them before applying.");
        const bool pointerChanged=w->pointer!=w->originalPointer;
        {EditorEdit::Scope edit;std::map<int,lv_obj_t*> objects;for(size_t i=0;i<w->objects.size();++i)objects.emplace(int(i),w->objects[i]);Serialization::InteractionActions::SetEvents(w->source,normalized,objects);lv_obj_set_clickable(w->source,w->pointer);}
        if(pointerChanged)BaseProperties::UpdateGlobalProps(w->properties,Serialization::ObjectSerializer::SerializeObject(w->source));
        w->actions=normalized;w->baseline=normalized;w->originalPointer=w->pointer;Stash(w);w->properties->RefreshEventSummary();
        if(w->selected<w->actions.size()){w->history={{{"action",w->actions[w->selected]},{"pointer",w->pointer}}};w->historyPosition=0;}RefreshList(w);
        Status(w,"Saved. Built-in actions run in F6; native code runs in compiled exports or registered application handlers.");return true;
    }catch(const std::exception& error){Status(w,error.what(),true);return false;}
}
std::string SuggestedHandler(Window* w) {
    auto* data=static_cast<ObjectUserData*>(lv_obj_get_user_data(w->source));std::string stem="on_";
    for(unsigned char c:data?data->objectName:std::string("widget")) {
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9'))stem+=char(c);
        else if(stem.back()!='_')stem+='_';
        if(stem.size()>=60)break;
    }
    while(!stem.empty()&&stem.back()=='_')stem.pop_back();
    const auto source=std::find(w->objects.begin(),w->objects.end(),w->source);
    stem+='_'+std::to_string(size_t(source-w->objects.begin()))+"_clicked";auto result=stem;size_t suffix=2;
    std::set<std::string> used;
    auto collect=[&](const json& actions){if(actions.is_array())for(const auto& action:actions)if(action.is_object()&&action.contains("handler")&&action["handler"].is_string())used.insert(action["handler"].get<std::string>());};
    collect(w->actions);for(const auto& draft:w->drafts)collect(draft.second.actions);
    const auto document=w->document();const auto screens=document.contains("screens")?document["screens"]:json::array({document});
    for(const auto& screen:screens)for(const auto& object:screen.value("obj",json::array()))collect(object.value("base",json::object()).value("events",json::array()));
    while(used.count(result))result=stem+'_'+std::to_string(suffix++);return result;
}
void Edited(lv_event_t* event) {
    auto* w=static_cast<Window*>(lv_event_get_user_data(event));if(w->loading||!w->source||w->selected>=w->actions.size())return;
    try {if(lv_event_get_current_target_obj(event)==w->event){const auto choice=SelectedChoice(w);ActionChoices(w,choice);
            if(SelectedChoice(w)<2&&choice>=2){w->loading=true;lv_textarea_set_text(w->handler,SuggestedHandler(w).c_str());lv_textarea_set_text(w->code,"/* Add your event code here. */");w->loading=false;}}
        if(lv_event_get_current_target_obj(event)==w->action&&SelectedChoice(w)<2&&!*lv_textarea_get_text(w->handler)) {
            w->loading=true;lv_textarea_set_text(w->handler,SuggestedHandler(w).c_str());
            if(!choices[SelectedChoice(w)].external&&!*lv_textarea_get_text(w->code))lv_textarea_set_text(w->code,"/* Add your event code here. */");w->loading=false;
        }
        w->pointer=lv_obj_has_state(w->pointerInput,LV_STATE_CHECKED);w->actions[w->selected]=ReadForm(w);ShowFields(w);MarkDirty(w);
        const json snapshot={{"action",w->actions[w->selected]},{"pointer",w->pointer}};
        if(w->history.empty()||w->history[w->historyPosition]!=snapshot){w->history.resize(w->historyPosition+1);w->history.push_back(snapshot);if(w->history.size()>32)w->history.erase(w->history.begin());w->historyPosition=w->history.size()-1;}
        if(w->selected<w->rowLabels.size()) {const auto& action=w->actions[w->selected];const auto description=action.value("action",std::string{})=="code"?action.value("handler",std::string("Unnamed handler")):std::string(choices[ActionIndex(action)].label);
            lv_label_set_text(w->rowLabels[w->selected],(EventLabel(action.value("event",std::string("clicked")))+"\n"+description+(action.value("enabled",true)?"":"  (disabled)")).c_str());}
        Status(w,"Unsaved changes. Apply to save; Ctrl+S applies changes before saving the project.");
    }catch(const std::exception& error){Status(w,error.what(),true);}
}
void Add(Window* w,bool code) {
    if(!w->source){Status(w,"Select a widget first.",true);return;}if(w->actions.size()>=256){Status(w,"A widget supports at most 256 bindings.",true);return;}
    if(code)w->actions.push_back({{"event","clicked"},{"action","code"},{"handler",SuggestedHandler(w)},{"language","c"},{"code","/* Add your event code here. */"}});
    else w->actions.push_back({{"event","clicked"},{"action","toggle"},{"targetOid",-1}});
    w->selected=w->actions.size()-1;LoadAction(w);RefreshList(w);Status(w,"New binding. Choose an event, edit its behavior, then Apply changes.");
}
void Discard(Window* w) {
    w->drafts.clear();w->actions=w->source?Saved(w,w->source):json::array();w->baseline=w->actions;w->pointer=w->originalPointer=w->source&&lv_obj_is_clickable(w->source);
    if(w->selected>=w->actions.size())w->selected=0;Stash(w);LoadAction(w);RefreshList(w);Status(w,"Unsaved drafts discarded. Showing saved widget events.");
}
void CodeFont(Window* w) {
    try {if(const auto* font=BuiltinFonts::Find("jetbrains-mono-regular")){if(!std::filesystem::is_regular_file(font->path))return;
        FontConversion::Options options;options.sources.push_back({font->path,"0x20-0x7E"});options.name="editor_event_code";options.size=14;options.kerning=false;
        auto converted=FontConversion::Prepare(options);if(!converted.success||converted.preview.empty())return;w->fontBytes=std::move(converted.preview);
        w->codeFont=lv_binfont_create_from_buffer(w->fontBytes.data(),static_cast<uint32_t>(w->fontBytes.size()));if(w->codeFont){w->codeFont->fallback=LV_FONT_DEFAULT;lv_obj_set_style_text_font(w->code,w->codeFont,0);lv_obj_set_style_text_font(w->signature,w->codeFont,0);}
    }}catch(const std::exception&){/* Editing is available even when optional desktop font resources are missing. */}
}
bool AnyDirty(Window* w) {if(Dirty(w))return true;for(const auto& entry:w->drafts)if(entry.second.actions!=entry.second.baseline||entry.second.pointer!=entry.second.originalPointer)return true;return false;}
}

void Close(){if(active){EditorWindow::ReleaseFocus(active->root);lv_obj_delete(active->root);}}
bool ApplyPending() {
    if(!active||active->lifetime.expired())return true;auto* w=active;auto* original=w->properties->GetSelectedObject();auto* focused=lv_group_get_focused(w->properties->GetKBGroup());
    const auto cursor=focused&&lv_obj_has_class(focused,&lv_textarea_class)?lv_textarea_get_cursor_pos(focused):0;
    EditorEdit::Scope transaction(w);
    if(Dirty(w)&&!Apply(w))return false;Stash(w);
    std::vector<lv_obj_t*> pending;
    for(const auto& entry:w->drafts)if(entry.second.actions!=entry.second.baseline||entry.second.pointer!=entry.second.originalPointer)pending.push_back(entry.first);
    for(auto* source:pending){if(!lv_obj_is_valid(source))continue;w->properties->SetSelectedObject(source);Refresh(w);if(!Apply(w))return false;}
    if(original&&lv_obj_is_valid(original)&&original!=w->properties->GetSelectedObject()){w->properties->SetSelectedObject(original);Refresh(w);}
    if(focused&&lv_obj_is_valid(focused)&&IsEditorControlAvailable(focused)){if(lv_obj_has_class(focused,&lv_textarea_class))lv_textarea_set_cursor_pos(focused,cursor);FocusEditorControl(w->properties->GetKBGroup(),focused);}
    return true;
}
bool HandleKey(int key,bool control,bool shift,bool alt) {
    if(!active||alt||active->lifetime.expired())return false;auto* w=active;auto* focused=lv_group_get_focused(w->properties->GetKBGroup());bool inside=false;
    for(auto* object=focused;object;object=lv_obj_get_parent(object))if(object==w->root){inside=true;break;}if(!inside)return false;
    if(!control&&!shift&&key==SDLK_TAB&&focused==w->code){lv_textarea_add_text(w->code,"    ");return true;}
    if(!control&&key==SDLK_ESCAPE){if(AnyDirty(w))Status(w,"Apply or discard your changes before closing.",true);else Close();return true;}
    const bool redo=key=='y'||shift;
    if(control&&(key=='z'||key=='y')&&(Dirty(w)||(redo&&w->historyPosition+1<w->history.size()))){if(w->history.empty())return true;
        if(redo&&w->historyPosition+1<w->history.size())++w->historyPosition;else if(!redo&&w->historyPosition)--w->historyPosition;
        w->actions[w->selected]=w->history[w->historyPosition].at("action");w->pointer=w->history[w->historyPosition].at("pointer");LoadAction(w,false);Status(w,"Draft edited. Apply changes to save the binding.");return true;}
    return false;
}
bool BeforeAction(const std::string& action) {
    if(!active||!AnyDirty(active))return true;
    if(action.rfind("menu:",0)==0||action.rfind("view:",0)==0||action.rfind("zoom",0)==0||
       action=="events-editor"||action=="commands"||action=="property-search"||action=="fit-canvas"||
       action=="actual-size"||action=="problems"||action=="performance"||action=="run-stop"||action=="debug-stop"||action=="cancel-file")return true;
    return ApplyPending();
}
void Open(PropertyWindow* properties,std::function<json()> document) {
    if(active){lv_obj_move_foreground(active->root);Refresh(active);return;}auto* w=new Window{};w->properties=properties;w->lifetime=properties->InspectorLifetime();w->document=std::move(document);
    w->root=EditorWindow::Create(lv_layer_top());active=w;EditorWindow::SetTitle(w->root,"Widget events");
    EditorDrag::Attach(EditorWindow::Header(w->root),w->root);
    EditorWindow::SetCloseHandler(w->root,[w]{if(AnyDirty(w)){Status(w,"Apply or discard your changes before closing.",true);return;}Close();});
    const int width=std::max(360,std::min(1000,lv_display_get_horizontal_resolution(nullptr)-40));const int height=std::max(300,std::min(780,lv_display_get_vertical_resolution(nullptr)-60));lv_obj_set_size(w->root,width,height);lv_obj_center(w->root);
    auto* body=EditorWindow::Content(w->root);lv_obj_set_flex_flow(body,LV_FLEX_FLOW_COLUMN);lv_obj_set_scrollable(body,false);lv_obj_set_style_pad_all(body,16,0);lv_obj_set_style_pad_row(body,10,0);
    auto* sourceRow=Row(body);auto* widgetLabel=Label(sourceRow,"Widget");lv_obj_set_width(widgetLabel,65);
    w->sourcePicker=lv_dropdown_create(sourceRow);lv_obj_set_width(w->sourcePicker,0);lv_obj_set_flex_grow(w->sourcePicker,1);EditorStyle::Control(w->sourcePicker);BindEditorControl(w->properties->GetKBGroup(),w->sourcePicker);
    lv_obj_add_event_cb(w->sourcePicker,[](lv_event_t* event){auto* w=static_cast<Window*>(lv_event_get_user_data(event));if(!w->loading&&w->objects!=w->properties->GetObjectTree()->GetObjects())Refresh(w);},LV_EVENT_CLICKED,w);
    lv_obj_add_event_cb(w->sourcePicker,[](lv_event_t* event){auto* w=static_cast<Window*>(lv_event_get_user_data(event));if(w->loading)return;const auto selected=lv_dropdown_get_selected(w->sourcePicker);
        if(w->objects!=w->properties->GetObjectTree()->GetObjects()){Refresh(w);return;}
        if(selected&&selected<=w->objects.size()){w->properties->SetSelectedObject(w->objects[selected-1]);Refresh(w);}},LV_EVENT_VALUE_CHANGED,w);
    w->sourceLabel=Label(body,"Select a widget");lv_obj_set_style_text_color(w->sourceLabel,lv_color_hex(EditorStyle::Accent),0);Label(body,"Choose what happens when a widget is clicked, edited, focused or updated.",true);
    auto* panes=Row(body);lv_obj_set_height(panes,0);lv_obj_set_flex_grow(panes,1);lv_obj_set_style_pad_column(panes,16,0);
    const int sidebarWidth=width>=760?250:180;auto* sidebar=Column(panes);lv_obj_set_width(sidebar,sidebarWidth);lv_obj_set_height(sidebar,LV_PCT(100));
    w->summary=Label(sidebar,"0 bindings",true);w->list=Column(sidebar);lv_obj_set_height(w->list,0);lv_obj_set_flex_grow(w->list,1);lv_obj_set_scroll_dir(w->list,LV_DIR_VER);lv_obj_set_scrollable(w->list,true);
    Button(sidebar,"Add event code",[w]{Add(w,true);});Button(sidebar,"Add action",[w]{Add(w,false);});
    auto* order=Row(sidebar);Button(order,"Move up",[w]{if(w->selected&&w->selected<w->actions.size()){std::swap(w->actions[w->selected],w->actions[w->selected-1]);--w->selected;LoadAction(w);RefreshList(w);}},sidebarWidth/2-4);
    Button(order,"Move down",[w]{if(w->selected+1<w->actions.size()){std::swap(w->actions[w->selected],w->actions[w->selected+1]);++w->selected;LoadAction(w);RefreshList(w);}},sidebarWidth/2-4);
    Button(sidebar,"Remove binding",[w]{if(w->selected<w->actions.size()){w->actions.erase(w->actions.begin()+w->selected);if(w->selected>=w->actions.size())w->selected=0;LoadAction(w);RefreshList(w);Status(w,"Binding removed from draft. Apply changes to save.");}});
    auto* editor=Column(panes);lv_obj_set_width(editor,0);lv_obj_set_flex_grow(editor,1);lv_obj_set_height(editor,LV_PCT(100));lv_obj_set_scrollable(editor,true);lv_obj_set_scroll_dir(editor,LV_DIR_VER);
    w->empty=Column(editor,16);Label(w->empty,"Connect this widget to your application");Label(w->empty,"Add event code to write a C/C++ handler, or add an action for navigation, variables and validation.",true);
    w->detail=Column(editor);w->enabled=lv_checkbox_create(w->detail);lv_checkbox_set_text(w->enabled,"Binding enabled");Bind(w,w->enabled);
    w->search=Input(w,w->detail,"Find an event");lv_textarea_set_placeholder_text(w->search,"Search click, text, focus, scroll...");lv_obj_remove_event_cb(w->search,Edited);
    lv_obj_add_event_cb(w->search,[](lv_event_t* event){auto* w=static_cast<Window*>(lv_event_get_user_data(event));if(!w->loading)UpdateEventChoices(w,SelectedEvent(w));},LV_EVENT_VALUE_CHANGED,w);
    w->event=Select(w,w->detail,"When","Pointer / Clicked");w->eventHelp=Label(w->detail,"",true);w->action=Select(w,w->detail,"Behavior","Run C/C++ code");w->choiceIndices={0};
    w->pointerFields=Column(w->detail);w->pointerInput=lv_checkbox_create(w->pointerFields);lv_checkbox_set_text(w->pointerInput,"Accept pointer input on this widget");Bind(w,w->pointerInput);w->pointerHelp=Label(w->pointerFields,"",true);
    w->codeFields=Column(w->detail);w->handler=Input(w,w->codeFields,"Function name");lv_textarea_set_max_length(w->handler,128);lv_textarea_set_placeholder_text(w->handler,"on_button_clicked");w->signature=Label(w->codeFields,"void on_button_clicked(lv_event_t *event)",true);
    w->bodyFields=Column(w->codeFields);w->language=Select(w,w->bodyFields,"Source language","C\nC++");w->code=Input(w,w->bodyFields,"Code body","",true);lv_textarea_set_placeholder_text(w->code,"/* Write the function body here. */");lv_obj_set_style_text_line_space(w->code,4,0);lv_textarea_set_text_selection(w->code,true);
    Label(w->bodyFields,"The function signature is generated for you. Use event to access the widget and event parameters. Tab inserts four spaces.",true);
    Label(w->codeFields,"C/C++ bodies run in compiled exports and include ui.h. For application headers or full source files, choose Call application function and implement the callback in your app including ui_events.h. F6 traces requests; protobuf/XML apps register native handlers.",true);
    w->targetFields=Column(w->detail);w->target=Select(w,w->targetFields,"Target widget","This widget");w->screenFields=Column(w->detail);w->screen=Input(w,w->screenFields,"Destination screen (starts at 1)","1");
    w->variableFields=Column(w->detail);w->variable=Select(w,w->variableFields,"Variable","(No variables)");w->value=Input(w,w->variableFields,"Value (JSON or plain text)","1");
    w->validationFields=Column(w->detail);w->required=lv_checkbox_create(w->validationFields);lv_checkbox_set_text(w->required,"A value is required");Bind(w,w->required);w->minimum=Input(w,w->validationFields,"Minimum numeric value (optional)");w->maximum=Input(w,w->validationFields,"Maximum numeric value (optional)");
    w->conditionVariable=Select(w,w->detail,"Only when","Always");w->conditionFields=Column(w->detail);w->conditionOp=Select(w,w->conditionFields,"Comparison","Equals\nDoes not equal\nGreater than\nLess than\nIs true / nonempty");w->conditionValue=Input(w,w->conditionFields,"Condition value","true");
    auto* footer=Row(body);w->status=Label(footer,"");lv_obj_set_width(w->status,0);lv_obj_set_flex_grow(w->status,1);w->discard=Button(footer,"Discard changes",[w]{Discard(w);},135);w->apply=Button(footer,"Apply changes",[]{ApplyPending();},135);
    CodeFont(w);Refresh(w);
    w->timer=lv_timer_create([](lv_timer_t* timer){auto* w=static_cast<Window*>(lv_timer_get_user_data(timer));if(w->lifetime.expired()){Close();return;}const auto objects=w->properties->GetObjectTree()->GetObjects();
        if(w->source!=w->properties->GetSelectedObject()||objects!=w->objects)Refresh(w);
        else if(w->source&&!Dirty(w)&&(Saved(w,w->source)!=w->baseline||lv_obj_is_clickable(w->source)!=w->originalPointer)){w->drafts.erase(w->source);w->source=nullptr;Refresh(w);}},150,w);
    lv_obj_add_event_cb(w->root,[](lv_event_t* event){auto* w=static_cast<Window*>(lv_event_get_user_data(event));if(w->timer)lv_timer_delete(w->timer);
        for(auto* source:w->watched)if(lv_obj_is_valid(source))lv_obj_remove_event_cb_with_user_data(source,SourceDeleted,w);
        if(w->codeFont){lv_obj_set_style_text_font(w->code,LV_FONT_DEFAULT,0);lv_obj_set_style_text_font(w->signature,LV_FONT_DEFAULT,0);lv_binfont_destroy(w->codeFont);}active=nullptr;delete w;},LV_EVENT_DELETE,w);
}
}
