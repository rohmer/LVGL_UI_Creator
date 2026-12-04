#pragma once
#include <Serialization/PersistentSettings.h>
#include <cctype>

// Author settings through the existing variable model so screen/object remaps,
// undo, serialization, export and multiple widget targets share one authority.
namespace PersistentSettingsBinding {
using json = nlohmann::json;
using namespace Serialization;
inline bool Target(const VariableBinding& binding, size_t screen, int oid, const std::string& property) {
    const auto leaf=[](const std::string& path){const auto slash=path.find_last_of('/');return slash==std::string::npos?path:path.substr(slash+1);};
    return binding.screen == screen && binding.objectId == oid && leaf(binding.property) == leaf(property);
}
inline int Find(const json& records, size_t screen, int oid, const std::string& property) {
    for(size_t i=0;i<records.size();++i) {
        const auto variable=LVVariable::FromJSON(records.at(i));
        if(!PersistentSettings::Contains(variable))continue;
        for(const auto& binding:LVVariable::Bindings(variable))if(Target(binding,screen,oid,property))return int(i);
    }
    return -1;
}
inline json Detach(const json& records, size_t screen, int oid, const std::string& property) {
    auto result=json::array();
    for(const auto& record:records) {
        auto variable=LVVariable::FromJSON(record);
        if(!PersistentSettings::Contains(variable)) {result.push_back(record);continue;}
        auto bindings=json::array(); bool removed=false;
        for(const auto& binding:LVVariable::Bindings(variable)) {
            if(Target(binding,screen,oid,property))removed=true;
            else bindings.push_back(LVVariable::BindingToJSON(binding));
        }
        if(removed) {
            if(bindings.empty() && variable.extra.value("settingsManaged",false))continue;
            variable.extra["bindings"]=std::move(bindings);
            variable.objectId=-1;variable.property.clear();
            result.push_back(LVVariable::ToJSON(variable));
        } else result.push_back(record);
    }
    return result;
}
inline json Bind(const json& records, const json& widget, size_t screen, int oid,
                 const std::string& property, const json& draft, VariableBindingDirection direction) {
    const auto config=PersistentSettings::Normalize(draft);
    const auto sameKey=[&](const json& existing){return existing.at("provider")==config.at("provider")&&existing.at("store")==config.at("store")&&existing.at("key")==config.at("key");};
    const int connected=Find(records,screen,oid,property);
    auto initialWidget=widget;
    for(size_t i=0;i<records.size();++i){
        const auto variable=LVVariable::FromJSON(records.at(i));
        if(!PersistentSettings::Contains(variable))continue;
        const auto previous=PersistentSettings::Normalize(variable.extra.at("persistentSetting"));
        if(!sameKey(previous))continue;
        if(previous.at("type")==config.at("type")){
            // A new display target may contain a caption rather than a numeric
            // literal. Reusing a setting retains its established default; the
            // new widget's authored contents must not redefine shared storage.
            initialWidget[json::json_pointer(property)]=variable.defaultValue;
        } else if(int(i)!=connected)throw std::invalid_argument("This setting key is already connected using a different value type.");
        break;
    }
    auto candidate=PersistentSettings::MakeVariable(initialWidget,screen,oid,property,config,direction,"setting");
    if(connected>=0){
        auto variable=LVVariable::FromJSON(records.at(connected));
        const auto previous=PersistentSettings::Normalize(variable.extra.at("persistentSetting"));
        if(sameKey(previous)){
            auto result=records;const auto oldBindings=LVVariable::Bindings(variable);
            if(previous.at("type")!=config.at("type")){
                if(oldBindings.size()!=1)throw std::invalid_argument("Disconnect other widgets before changing a shared setting's value type.");
                variable.type=candidate.type;variable.defaultValue=candidate.defaultValue;variable.values=json::array();
                if(variable.extra.value("settingsManaged",false)&&variable.extra.contains("code"))
                    variable.extra["code"]["cType"]=LVVariable::CodeType(candidate);
            }
            auto bindings=json::array();
            for(auto binding:oldBindings){
                if(Target(binding,screen,oid,property)){binding.property=property;binding.direction=direction;}
                bindings.push_back(LVVariable::BindingToJSON(binding));
            }
            variable.extra["persistentSetting"]=config;variable.extra["bindings"]=std::move(bindings);
            result.at(connected)=LVVariable::ToJSON(variable);return LVVariable::NormalizeList(result);
        }
    }
    auto result=Detach(records,screen,oid,property);
    for(auto& record:result) {
        auto variable=LVVariable::FromJSON(record);
        if(!PersistentSettings::Contains(variable))continue;
        const auto existing=PersistentSettings::Normalize(variable.extra.at("persistentSetting"));
        if(!sameKey(existing))continue;
        if(existing.at("type")!=config.at("type"))throw std::invalid_argument("This setting key is already connected using a different value type.");
        if(existing.at("save")!=config.at("save") || (config.at("save")=="debounced"&&existing.at("debounceMs")!=config.at("debounceMs")))
            throw std::invalid_argument("This setting key is already connected using a different save policy. Edit its existing connection first.");
        auto bindings=json::array();
        for(const auto& binding:LVVariable::Bindings(variable))bindings.push_back(LVVariable::BindingToJSON(binding));
        bindings.push_back(LVVariable::BindingToJSON(LVVariable::Bindings(candidate).at(0)));
        variable.extra["bindings"]=std::move(bindings);
        variable.extra["persistentSetting"]=config;
        record=LVVariable::ToJSON(variable);
        return LVVariable::NormalizeList(result);
    }
    std::string base="setting_";
    for(const unsigned char c:config.at("key").get<std::string>())base+=std::isalnum(c) && c<128?char(c):'_';
    if(base.size()>55)base.resize(55);
    std::string name=base;size_t suffix=2;
    for(;;) {
        bool used=false;for(const auto& record:result)if(LVVariable::FromJSON(record).name==name){used=true;break;}
        if(!used)break;name=base+"_"+std::to_string(suffix++);
    }
    candidate.name=name;result.push_back(LVVariable::ToJSON(candidate));
    return LVVariable::NormalizeList(result);
}
}
