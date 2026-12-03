#include "InteractionActions.h"
#include "ObjectUserData.h"
#include "CustomWidgets.h"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <set>
#include <stdexcept>
#include <utility>

namespace Serialization::InteractionActions {
namespace {
bool Has(const std::set<std::string>& values, const std::string& value) { return values.count(value) != 0; }
bool HandlerName(const std::string& name) {
    if(name.empty() || name.size()>128 || name.find('\0')!=std::string::npos ||
       name.rfind("ui_",0)==0 || name.rfind("lv_",0)==0 || name.rfind("__",0)==0 ||
       (name.size()>1 && name[0]=='_' && name[1]>='A' && name[1]<='Z')) return false;
    auto letter=[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};
    if(!letter(static_cast<unsigned char>(name[0])))return false;
    for(unsigned char c:name)if(!letter(c)&&!(c>='0'&&c<='9'))return false;
    static const std::set<std::string> reserved={"alignas","alignof","and","and_eq","asm","atomic_cancel","atomic_commit","atomic_noexcept","auto","bitand","bitor","bool","break","case","catch","char","char16_t","char32_t","char8_t","class","compl","concept","const","consteval","constexpr","constinit","const_cast","continue","co_await","co_return","co_yield","decltype","default","delete","do","double","dynamic_cast","else","enum","explicit","export","extern","false","float","for","friend","goto","if","inline","int","long","mutable","namespace","new","noexcept","not","not_eq","nullptr","operator","or","or_eq","private","protected","public","register","reinterpret_cast","requires","return","short","signed","sizeof","static","static_assert","static_cast","struct","switch","synchronized","template","this","thread_local","throw","true","try","typedef","typeid","typename","union","unsigned","using","virtual","void","volatile","wchar_t","while","xor","xor_eq","_Alignas","_Alignof","_Atomic","_Bool","_Complex","_Generic","_Imaginary","_Noreturn","_Static_assert","_Thread_local","restrict"};
    return !reserved.count(name);
}
int Index(const json& item, const char* key, int fallback) {
    auto found=item.find(key);if(found==item.end())return fallback;
    if(!found->is_number_integer() || (found->is_number_unsigned() && found->get<uint64_t>()>INT32_MAX) || (!found->is_number_unsigned() && (found->get<int64_t>()<INT32_MIN || found->get<int64_t>()>INT32_MAX)))throw std::invalid_argument(std::string(key)+" must be a supported integer ID");
    return found->get<int>();
}
bool Truth(const json& x) { return x.is_boolean() ? x.get<bool>() : x.is_number() ? x.get<double>() != 0 : x.is_string() ? !x.get_ref<const std::string&>().empty() : !x.is_null(); }
struct Reference { lv_obj_t* object = nullptr; };
struct References { lv_obj_t* source; std::vector<std::unique_ptr<Reference>> targets; };
std::map<lv_obj_t*, std::unique_ptr<References>>& Registry() { static std::map<lv_obj_t*, std::unique_ptr<References>> value; return value; }
void TargetDeleted(lv_event_t* e) { static_cast<Reference*>(lv_event_get_user_data(e))->object = nullptr; }
void ReleaseReferences(lv_obj_t* source) {
    auto found = Registry().find(source); if (found == Registry().end()) return;
    for (auto& target : found->second->targets) if (target->object) lv_obj_remove_event_cb_with_user_data(target->object, TargetDeleted, target.get());
    Registry().erase(found);
}
void SourceDeleted(lv_event_t* e) { ReleaseReferences(static_cast<lv_obj_t*>(lv_event_get_current_target(e))); }
json Stored(lv_obj_t* object) {
    auto* data = static_cast<ObjectUserData*>(lv_obj_get_user_data(object));
    return data && data->objectJson.contains("base") ? data->objectJson["base"].value("events", json::array()) : json::array();
}
std::string Text(lv_obj_t* object) {
#if !LVSERIAL_MINIMAL_RUNTIME || LV_USE_TEXTAREA
    if (lv_obj_has_class(object, &lv_textarea_class)) return lv_textarea_get_text(object);
    if (CustomWidgets::Type(object) && std::string(CustomWidgets::Type(object)) == "textBox")
        return CustomWidgets::ToJSON(object).at("textBox").value("text", std::string{});
#endif
    throw std::invalid_argument("Validation target must be a text box");
}
}
json Normalize(const json& input) {
    if (!input.is_array()) throw std::invalid_argument("Events must be an array");
    if (input.size() > 256) throw std::invalid_argument("A widget supports at most 256 actions");
    json output = json::array();
    for (const auto& item : input) {
        if (!item.is_object()) throw std::invalid_argument("Each event action must be an object");
        const auto event = item.value("event", std::string("clicked"));
        const auto action = item.value("action", std::string{});
        const auto* definition=InteractionEvents::Find(event);
        if (!definition) throw std::invalid_argument("Unknown interaction event: " + event);
        if (!Has({"show", "hide", "toggle", "navigate", "set_variable", "increment_variable", "validate", "code"}, action)) throw std::invalid_argument("Unknown interaction action: " + action);
        if(definition->codeOnly && action!="code")throw std::invalid_argument(std::string(definition->label)+" supports only a native code callback");
        json record = {{"event", event}, {"action", action}};
        if(item.contains("enabled")) {
            if(!item.at("enabled").is_boolean())throw std::invalid_argument("Event enabled must be a boolean");
            record["enabled"]=item.at("enabled");
        }
        if(action=="code") {
            const auto handler=item.value("handler",std::string{});
            if(!HandlerName(handler))throw std::invalid_argument("Use a C/C++ function name (up to 128 characters); ui_, lv_ and reserved identifiers are unavailable");
            const auto language=item.value("language",std::string("c"));
            if(language!="c"&&language!="cpp")throw std::invalid_argument("Event code language must be c or cpp");
            const auto code=item.value("code",std::string{});
            if(code.size()>64*1024 || code.find('\0')!=std::string::npos)throw std::invalid_argument("Event code must contain at most 64 KiB without NUL characters");
            record["handler"]=handler;record["language"]=language;record["code"]=code;
            record["enabled"]=item.value("enabled",true);
        }
        else if (action == "navigate") { auto screen = Index(item,"screen",0); if (screen < 0) throw std::invalid_argument("Screen index cannot be negative"); record["screen"] = screen; }
        else if (action == "set_variable" || action == "increment_variable") {
            auto variable = item.value("variable", std::string{}); if (variable.empty()) throw std::invalid_argument("Select a variable for this action");
            record["variable"] = variable; record["value"] = item.value("value", json(action == "increment_variable" ? 1 : 0));
            if(record["value"].is_string() && record["value"].get_ref<const std::string&>().find('\0')!=std::string::npos)throw std::invalid_argument("Action values cannot contain NUL characters");
            if (action == "increment_variable" && (!record["value"].is_number() || !std::isfinite(record["value"].get<double>()))) throw std::invalid_argument("Increment must be a finite number");
            if(action == "increment_variable" && record["value"].is_number_unsigned() && record["value"].get<uint64_t>()>INT64_MAX)throw std::invalid_argument("Increment exceeds int64 range");
        } else {
            const int target=Index(item,"targetOid",-1);if(target < -2)throw std::invalid_argument("Invalid action target ID");record["targetOid"] = target;
            if (item.contains("targetScreen") && target!=-1) { int screen = Index(item,"targetScreen",0); if (screen < 0) throw std::invalid_argument("Target screen cannot be negative"); record["targetScreen"] = screen; }
            if (action == "validate") {
                record["required"] = item.value("required", true);
                for (auto key : {"min", "max"}) if (item.contains(key)) { if (!item.at(key).is_number() || !std::isfinite(item.at(key).get<double>())) throw std::invalid_argument("Validation bounds must be finite numbers"); record[key] = item.at(key); }
                if (record.contains("min") && record.contains("max") && record["min"].get<double>() > record["max"].get<double>()) throw std::invalid_argument("Minimum exceeds maximum");
            }
        }
        if (item.contains("condition") && !item.at("condition").is_null() && !item.at("condition").empty()) {
            const auto& c = item.at("condition"); auto variable = c.value("variable", std::string{}), op = c.value("op", std::string("eq"));
            if (variable.empty() || !Has({"eq", "ne", "gt", "lt", "truthy"}, op)) throw std::invalid_argument("Invalid action condition");
            record["condition"] = {{"variable", variable}, {"op", op}, {"value", c.value("value", json(true))}};
        }
        output.push_back(std::move(record));
    }
    return output;
}
bool ConditionMatches(const json& c, const std::function<json(const std::string&)>& read) {
    if (c.is_null() || c.empty()) return true;
    if (!read) return false;
    const auto actual = read(c.at("variable")), value = c.value("value", json(true)); const auto op = c.value("op", std::string("eq"));
    if (op == "truthy") return Truth(actual);
    if (op == "eq") return actual == value;
    if (op == "ne") return actual != value;
    if (!actual.is_number() || !value.is_number()) return false;
    return op == "gt" ? actual.get<double>() > value.get<double>() : actual.get<double>() < value.get<double>();
}
void ResolveReferences(lv_obj_t* object, const std::map<int, lv_obj_t*>& objects) {
    ReleaseReferences(object); auto events = Normalize(Stored(object)); if (events.empty()) return;
    auto refs = std::make_unique<References>(); refs->source = object;
    for (const auto& action : events) {
        auto target = std::make_unique<Reference>(); auto id = action.value("targetOid", -1);
        if (id >= 0 && !action.contains("targetScreen")) { auto found = objects.find(id); if (found != objects.end()) target->object = found->second; }
        if (target->object) lv_obj_add_event_cb(target->object, TargetDeleted, LV_EVENT_DELETE, target.get());
        refs->targets.push_back(std::move(target));
    }
    lv_obj_remove_event_cb(object, SourceDeleted); lv_obj_add_event_cb(object, SourceDeleted, LV_EVENT_DELETE, nullptr);
    Registry()[object] = std::move(refs);
}
void SetEvents(lv_obj_t* object, const json& events, const std::map<int, lv_obj_t*>& objects) {
    if (!object) throw std::invalid_argument("Select a widget first");
    auto* data = static_cast<ObjectUserData*>(lv_obj_get_user_data(object)); if (!data) throw std::invalid_argument("Select an authored widget");
    data->objectJson["base"]["events"] = Normalize(events); ResolveReferences(object, objects);
}
json EventsForSave(lv_obj_t* object, const std::unordered_map<lv_obj_t*, int>& indices) {
    auto events = Normalize(Stored(object)); auto found = Registry().find(object); if (found == Registry().end()) return events;
    for (size_t i = 0; i < events.size() && i < found->second->targets.size(); ++i) {
        auto& action = events[i]; if (!action.contains("targetOid") || action.at("targetOid").get<int>() < 0 || action.contains("targetScreen")) continue;
        auto target = indices.find(found->second->targets[i]->object); action["targetOid"] = target == indices.end() ? -2 : target->second;
    }
    return events;
}
struct Context::Binding : std::enable_shared_from_this<Binding> {
    std::weak_ptr<State> owner;
    lv_obj_t* source=nullptr;
    lv_obj_t* object=nullptr;
    size_t screen=0;
    int oid=-1;
    json actions;
    std::vector<lv_event_code_t> eventCodes;
    bool drawEventsAdded=false;
    bool hitTestAdded=false;
};
struct Context::State {
    Hooks hooks;
    bool active=true,executing=false;
    std::vector<std::shared_ptr<Binding>> bindings;
    explicit State(Hooks callbacks):hooks(std::move(callbacks)){}
};
Context::Context(Hooks callbacks) : state(std::make_shared<State>(std::move(callbacks))) {}
Context::~Context() {
    auto retained=std::move(state);if(!retained)return;
    retained->active=false;
    for(auto& binding:retained->bindings) {
        if(binding->object&&binding->object!=binding->source)lv_obj_remove_event_cb_with_user_data(binding->object,AuthoredDeleted,binding.get());
        if(!binding->source)continue;
        lv_obj_remove_event_cb_with_user_data(binding->source,Dispatch,binding.get());
#if LV_VERSION_CHECK(9,6,0)
        if(binding->drawEventsAdded)lv_obj_set_send_draw_task_events(binding->source,false);
        if(binding->hitTestAdded)lv_obj_set_adv_hittest(binding->source,false);
#elif LVGL_VERSION_MAJOR >= 9
        if(binding->drawEventsAdded)lv_obj_remove_flag(binding->source,LV_OBJ_FLAG_SEND_DRAW_TASK_EVENTS);
        if(binding->hitTestAdded)lv_obj_remove_flag(binding->source,LV_OBJ_FLAG_ADV_HITTEST);
#else
        if(binding->hitTestAdded)lv_obj_remove_flag(binding->source,LV_OBJ_FLAG_ADV_HITTEST);
#endif
    }
    retained->bindings.clear();
}
void Context::AuthoredDeleted(lv_event_t* event)
{
    static_cast<Binding*>(lv_event_get_user_data(event))->object=nullptr;
}
void Context::Bind(lv_obj_t* source, size_t screen, int oid, const json& events) {
    auto actions = Normalize(events); if (actions.empty() || !source) return;
    actions.erase(std::remove_if(actions.begin(),actions.end(),[](const json& action){return !action.value("enabled",true);}),actions.end());
    if(actions.empty())return;
    for(auto& action:actions)if(action.at("action")=="code")action.erase("code");
    for(const auto& action:actions)if(action.value("enabled",true)&&!InteractionEvents::Supports(action.at("event"),LVGL_VERSION_MAJOR,LVGL_VERSION_MINOR))
        throw std::invalid_argument("Interaction event is unavailable in this LVGL backend: "+action.at("event").get<std::string>());
    auto attach=[&](lv_obj_t* eventSource,json selected) {
        auto binding=std::make_shared<Binding>();binding->owner=state;binding->source=eventSource;binding->object=source;binding->screen=screen;binding->oid=oid;binding->actions=std::move(selected);
        binding->eventCodes.reserve(binding->actions.size());
        for(const auto& action:binding->actions)binding->eventCodes.push_back(InteractionEvents::Code(action.at("event")));
        state->bindings.push_back(binding);
        if(!lv_obj_add_event_cb(eventSource,Dispatch,LV_EVENT_ALL,binding.get())){state->bindings.pop_back();throw std::bad_alloc();}
        if(eventSource!=source&&!lv_obj_add_event_cb(source,AuthoredDeleted,LV_EVENT_DELETE,binding.get())) {
            lv_obj_remove_event_cb_with_user_data(eventSource,Dispatch,binding.get());state->bindings.pop_back();throw std::bad_alloc();
        }
#if LVGL_VERSION_MAJOR >= 9
        for(const auto& action:binding->actions)if(action.value("enabled",true)&&action.at("event")=="draw_task_added") {
#if LV_VERSION_CHECK(9,6,0)
            binding->drawEventsAdded=!lv_obj_is_send_draw_task_events(eventSource);
            if(binding->drawEventsAdded)lv_obj_set_send_draw_task_events(eventSource,true);
#else
            binding->drawEventsAdded=!lv_obj_has_flag(eventSource,LV_OBJ_FLAG_SEND_DRAW_TASK_EVENTS);
            if(binding->drawEventsAdded)lv_obj_add_flag(eventSource,LV_OBJ_FLAG_SEND_DRAW_TASK_EVENTS);
#endif
            break;
        }
#endif
        for(const auto& action:binding->actions)if(action.at("event")=="hit_test") {
#if LV_VERSION_CHECK(9,6,0)
            binding->hitTestAdded=!lv_obj_is_adv_hittest(eventSource);
            if(binding->hitTestAdded)lv_obj_set_adv_hittest(eventSource,true);
#else
            binding->hitTestAdded=!lv_obj_has_flag(eventSource,LV_OBJ_FLAG_ADV_HITTEST);
            if(binding->hitTestAdded)lv_obj_add_flag(eventSource,LV_OBJ_FLAG_ADV_HITTEST);
#endif
            break;
        }
    };
    attach(source,actions);
#if !LVSERIAL_MINIMAL_RUNTIME || LVSERIAL_USE_TEXTBOX
    const auto* type=CustomWidgets::Type(source);
    if(type&&std::string(type)=="textBox") {
        json entryActions=json::array();const json record={{"textBox",json::object()}};
        for(const auto& action:actions)if(InteractionEvents::UsesTextEntry(record,action.at("event")))entryActions.push_back(action);
        if(!entryActions.empty())if(auto* entry=CustomWidgets::Part(source,"Entry"))attach(entry,std::move(entryActions));
    }
#endif
}
void Context::Dispatch(lv_event_t* event) {
    auto binding=static_cast<Binding*>(lv_event_get_user_data(event))->shared_from_this();
    auto owner=binding->owner.lock();
    const auto code=lv_event_get_code(event);
    const bool deleting=code==LV_EVENT_DELETE;
    const bool sourceEvent=lv_event_get_target(event)==lv_event_get_current_target(event);
    auto clearDeleted=[&] {
        if(deleting&&sourceEvent) {
            if(binding->object==lv_event_get_current_target(event))binding->object=nullptr;
            binding->source=nullptr;
        }
    };
    // A DELETE may arrive nested inside user code. Keep the binding alive and
    // clear its borrowed source even if the ordinary action guard is active.
    if(!owner||!owner->active){clearDeleted();return;}
    if(std::find(binding->eventCodes.begin(),binding->eventCodes.end(),code)==binding->eventCodes.end()) {clearDeleted();return;}
    const auto* definition=InteractionEvents::FindCode(code);
    if(!definition||(!sourceEvent&&!definition->childEvent)||(!deleting&&owner->executing)||
       (owner->hooks.enabled&&!owner->hooks.enabled())){clearDeleted();return;}
    const bool wasExecuting=owner->executing;owner->executing=true;
    try {
        for(const auto& action:binding->actions) {
            if(!owner->active||(!deleting&&(!binding->source||!binding->object))||(owner->hooks.enabled&&!owner->hooks.enabled()))break;
            if(action.value("enabled",true)&&action.at("event")==definition->name&&!Execute(owner,*binding,action,event))break;
        }
    }
    catch(const std::exception& error){if(owner->active&&owner->hooks.error)owner->hooks.error(error.what());}
    catch(...){if(owner->active&&owner->hooks.error)owner->hooks.error("Application event callback failed");}
    clearDeleted();
    owner->executing=wasExecuting;
}
bool Context::Execute(const std::shared_ptr<State>& state,Binding& binding,const json& a,lv_event_t* event) {
    const auto& hooks=state->hooks;
    if (!ConditionMatches(a.value("condition", json()), hooks.read)) return true;
    auto action = a.at("action").get<std::string>();
    if(action=="code") {
        const auto& handler=a.at("handler").get_ref<const std::string&>();
        const bool handled=hooks.callback&&hooks.callback(handler,event,binding.screen,binding.oid);
        if(!state->active||(hooks.enabled&&!hooks.enabled()))return false;
        if(!handled)throw std::invalid_argument("Application callback is not registered: "+handler);
        return lv_event_get_code(event)==LV_EVENT_DELETE||(binding.source!=nullptr&&binding.object!=nullptr);
    }
    if (action == "navigate") { if (!hooks.navigate || !hooks.navigate(a.at("screen"))) throw std::invalid_argument("Action references a missing screen"); return true; }
    if (action == "set_variable" || action == "increment_variable") {
        if (!hooks.write || !hooks.read) throw std::invalid_argument("Variable actions are unavailable");
        auto variable = a.at("variable").get<std::string>(); auto value = a.at("value");
        if (action == "increment_variable") { auto previous = hooks.read(variable); if (!previous.is_number()) throw std::invalid_argument("Increment requires a numeric variable");
            if (previous.is_number_integer() && value.is_number_integer()) { auto x = previous.get<int64_t>(), y = value.get<int64_t>(); if ((y > 0 && x > INT64_MAX-y) || (y < 0 && x < INT64_MIN-y)) throw std::invalid_argument("Variable increment overflow"); value = x+y; }
            else { double x = previous.get<double>() + value.get<double>(); if (!std::isfinite(x)) throw std::invalid_argument("Variable increment overflow"); value = x; }
        }
        hooks.write(variable, value); return true;
    }
    int id = a.value("targetOid", -1); auto* target = id == -1 ? binding.object : hooks.object ? hooks.object(a.value("targetScreen", binding.screen), id) : nullptr;
    if (!target) throw std::invalid_argument("Action references a missing widget");
    if (action == "show") lv_obj_set_hidden(target, false);
    else if (action == "hide") lv_obj_set_hidden(target, true);
    else if (action == "toggle") lv_obj_set_hidden(target, !lv_obj_is_hidden(target));
    else if (action == "validate") {
        auto text = Text(target); const auto first = text.find_first_not_of(" \t\r\n"); bool valid = !a.value("required", true) || first != std::string::npos;
        if (valid && first != std::string::npos && (a.contains("min") || a.contains("max"))) { char* end = nullptr; double value = std::strtod(text.c_str(), &end); while (end && *end && std::isspace(static_cast<unsigned char>(*end))) ++end; valid = end != text.c_str() && end && !*end && std::isfinite(value) && (!a.contains("min") || value >= a.at("min").get<double>()) && (!a.contains("max") || value <= a.at("max").get<double>()); }
        lv_obj_set_style_border_color(target, lv_color_hex(0xd92d20), LV_PART_MAIN | LV_STATE_USER_4); lv_obj_set_style_border_width(target, 2, LV_PART_MAIN | LV_STATE_USER_4);
        if (valid) lv_obj_remove_state(target, LV_STATE_USER_4); else { lv_obj_add_state(target, LV_STATE_USER_4); lv_obj_scroll_to_view_recursive(target, LV_ANIM_OFF); if (hooks.error) hooks.error("Please enter a valid value"); }
        return valid;
    }
    return true;
}
}
