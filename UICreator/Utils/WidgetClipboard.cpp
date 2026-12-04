#include "WidgetClipboard.h"
#include <Serialization/ProjectDesign.h>
#include <Serialization/ProjectScreens.h>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace WidgetClipboard {
namespace {
constexpr const char* Format="PanelForgeStudio.WidgetClipboard";
constexpr const char* Prefix="PanelForgeStudio.WidgetClipboard/1\n";
namespace Screens=Serialization::ProjectScreens;
namespace Design=Serialization::ProjectDesign;
using Ids=std::map<int,int>;
using Names=std::map<std::string,std::string>;
std::set<std::string> References(const json&,const char*,const char*);
int Integer(const json& value) {
    if(!value.is_number_integer()||
        (value.is_number_unsigned()&&value.get<uint64_t>()>INT32_MAX)||
        (!value.is_number_unsigned()&&(value.get<int64_t>()<INT32_MIN||value.get<int64_t>()>INT32_MAX)))
        throw std::invalid_argument("Clipboard contains an invalid widget ID or coordinate");
    return value.get<int>();
}
int Add(int first,int second) {
    const auto sum=int64_t(first)+second;
    if(sum<INT32_MIN||sum>INT32_MAX)throw std::invalid_argument("Pasted widget position is outside the supported range");
    return int(sum);
}
const json& Object(const json& value,const char* key) {
    static const json empty=json::object();const auto entry=value.find(key);
    return entry!=value.end()&&entry->is_object()?*entry:empty;
}
const json& Source(const json& document,size_t screen) {
    if(screen>=Screens::Count(document))throw std::out_of_range("Clipboard screen is missing");
    if(Screens::Multiple(document)) {
        if(screen==Screens::Editing(document)&&document.contains("obj"))return document;
        return document.at("screens").at(screen);
    }
    return document;
}
void Walk(json& value,const std::function<void(json&)>& visit) {
    if(value.is_array()){for(auto& child:value)Walk(child,visit);return;}
    if(!value.is_object())return;
    visit(value);
    for(auto& child:value.items())Walk(child.value(),visit);
}
void Visit(const json& value,const std::function<void(const json&)>& visit) {
    if(value.is_array()){for(const auto& child:value)Visit(child,visit);return;}
    if(!value.is_object())return;
    visit(value);
    for(const auto& child:value.items())Visit(child.value(),visit);
}
json MainStyle(const json& base) {
    json result=json::object();
    for(const auto& style:base.value("nativeStyles",json::array()))
        if(style.is_object()&&style.value("selector",0u)==0u)
            for(const auto& property:Object(style,"values").items())result[property.key()]=property.value();
    return result;
}
int Translation(const json& base,const char* axis,int extent) {
    const auto styles=MainStyle(base);const auto value=styles.find(axis);
    if(value==styles.end()||!value->is_number_integer())return 0;
    int coordinate=Integer(*value);
    // Canonical project native coordinates use LVGL 9's 32-bit tagged format.
    constexpr int tag=1<<29,plainMax=tag-1,positiveMax=(plainMax-1)/2;
    if((coordinate&(3<<29))==tag&&(coordinate&plainMax)<plainMax) {
        const int raw=coordinate&plainMax;const int percent=raw>positiveMax?positiveMax-raw:raw;
        return int(int64_t(extent)*percent/100);
    }
    return coordinate;
}
bool Percentage(const json& value) {
    if(!value.is_number_integer())return false;
    const auto number=Integer(value);return (number&(3<<29))==(1<<29)&&(number&((1<<29)-1))<((1<<29)-1);
}
void Position(json& record,int x,int y,bool rtl=false) {
    record["base"]["coords"]["x"]=x;record["base"]["coords"]["y"]=y;
    auto& style=Design::Style(record);style["x"]=x;style["y"]=y;
    // Select the logical corner that is the visual top-left in the new parent.
    style["align"]=rtl?3:1;
}
void LimitUtf8(std::string& text,size_t bytes) {
    if(text.size()<=bytes)return;
    // Keep the complete prefix before the first excluded code point. JSON text
    // is UTF-8; slicing a continuation byte would make the pasted document fail
    // serialization even though the source name was valid.
    while(bytes>0&&(static_cast<unsigned char>(text[bytes])&0xc0)==0x80)--bytes;
    text.resize(bytes);
}
std::string Unique(const std::string& original,std::set<std::string>& used,const char* suffix=" copy") {
    auto base=original.empty()?std::string("Widget"):original;
    LimitUtf8(base,128);
    if(used.insert(base).second)return base;
    LimitUtf8(base,110);
    auto candidate=base+suffix;for(unsigned i=2;!used.insert(candidate).second;++i)candidate=base+suffix+std::to_string(i);
    return candidate;
}
json Bindings(const json& variable) {
    if(variable.contains("bindings")) {
        if(!variable.at("bindings").is_array())throw std::invalid_argument("Clipboard variable bindings must be an array");
        return variable.at("bindings");
    }
    if(variable.value("oid",-1)<0||variable.value("property",std::string{}).empty())return json::array();
    json binding=variable;for(const auto* key:{"name","dataType","default","history","value","code","persistentSetting","settingsManaged"})binding.erase(key);
    return json::array({std::move(binding)});
}
void SyncAliases(json& variable) {
    const auto& bindings=variable.at("bindings");
    variable["oid"]=bindings.empty()?-1:bindings[0].at("oid").get<int>();
    variable["property"]=bindings.empty()?"":bindings[0].value("property",std::string{});
    if(bindings.empty())variable.erase("screen");else variable["screen"]=bindings[0].value("screen",size_t(0));
}
std::map<int,const json*> Index(const json& records) {
    if(!records.is_array())throw std::invalid_argument("Clipboard widgets must be an array");
    std::map<int,const json*> result;
    for(const auto& record:records) {
        if(!record.is_object()||!record.contains("oid")||!record.contains("base")||!record.at("base").is_object())throw std::invalid_argument("Clipboard contains an invalid widget");
        const int id=Integer(record.at("oid"));
        if(id<0||!result.emplace(id,&record).second)throw std::invalid_argument("Clipboard widget IDs must be unique and nonnegative");
    }
    return result;
}
void Validate(const json& payload) {
    if(!payload.is_object()||payload.value("format",std::string{})!=Format||payload.value("version",0)!=1)
        throw std::invalid_argument("Clipboard does not contain supported PanelForge widgets");
    const auto ids=Index(payload.at("obj"));
    if(ids.empty()||ids.size()>65534)throw std::invalid_argument("Clipboard selection is empty or too large");
    std::set<int> roots;
    for(const auto& id:payload.at("roots"))if(!roots.insert(Integer(id)).second)throw std::invalid_argument("Clipboard has duplicate selection roots");
    if(!payload.at("roots").is_array()||roots.empty())throw std::invalid_argument("Clipboard has no selection roots");
    for(const auto& entry:ids) {
        std::set<int> visited{entry.first};int parent=entry.second->contains("par")?Integer(entry.second->at("par")):-1;
        if(parent<-1)throw std::invalid_argument("Clipboard contains an invalid parent ID");
        if((parent<0)!=bool(roots.count(entry.first)))throw std::invalid_argument("Clipboard selection roots do not match its hierarchy");
        while(parent>=0) {
            const auto found=ids.find(parent);
            if(found==ids.end()||!visited.insert(parent).second)throw std::invalid_argument("Clipboard contains a missing parent or parenting cycle");
            parent=found->second->contains("par")?Integer(found->second->at("par")):-1;
        }
    }
    for(int root:roots)if(!ids.count(root))throw std::invalid_argument("Clipboard selection root is missing");
    for(const auto* key:{"variables","fonts","images","tries"})if(payload.contains(key)&&!payload.at(key).is_array())throw std::invalid_argument("Clipboard catalogs must be arrays");
    for(const auto* key:{"fonts","images","tries"}) {
        std::set<std::string> known;
        const auto used=std::string(key)=="fonts"?References(payload.at("obj"),"fontId","projectFont"):
            std::string(key)=="images"?References(payload.at("obj"),"imageId","projectImage"):References(payload.at("obj"),"trieId","trieId");
        for(const auto& asset:payload.value(key,json::array())) {
            const auto id=asset.at("id").get<std::string>();
            if(id.empty()||!known.insert(id).second)throw std::invalid_argument("Clipboard resource IDs must be unique and nonempty");
            if(!used.count(id))throw std::invalid_argument("Clipboard contains an unused resource");
        }
        for(const auto& id:used)if(!known.count(id))throw std::invalid_argument("Clipboard is missing a referenced resource: "+id);
    }
    std::set<std::string> variables;
    for(const auto& item:payload.value("variables",json::array())) {
        const auto& variable=item.at("var");const auto name=variable.at("name").get<std::string>();
        if(name.empty()||!variables.insert(name).second)throw std::invalid_argument("Clipboard variable names must be unique and nonempty");
        for(const auto& binding:Bindings(variable))if(!ids.count(Integer(binding.at("oid")))||binding.value("screen",size_t(0))!=0)throw std::invalid_argument("Clipboard variable references an external widget");
    }
    for(const auto& name:References(payload.at("obj"),"variable","variable"))if(!variables.count(name))throw std::invalid_argument("Clipboard is missing a referenced variable: "+name);
    Visit(payload.at("obj"),[&](const json& object) {
        if(!object.contains("events"))return;
        if(!object.at("events").is_array())throw std::invalid_argument("Clipboard events must be an array");
        for(const auto& action:object.at("events")) {
            if(action.value("action",std::string{})=="navigate"&&action.value("screen",0)!=0)throw std::invalid_argument("Clipboard navigation references an external screen");
            if(action.contains("targetOid")) {
                const int target=Integer(action.at("targetOid"));
                if(target<-2||(target>=0&&!ids.count(target))||(target!=-1&&action.value("targetScreen",0)!=0))throw std::invalid_argument("Clipboard event references an external widget");
            }
        }
    });
}
void FreezeDesign(json& records,const json& context) {
    Walk(records,[&](json& value) {
        if(!value.contains("base")||!value["base"].is_object())return;
        Design::ResolveTheme(value,context);
        auto& base=value["base"];
        if(base.contains("design")&&base["design"].is_object()) {
            base["design"].erase("component");base["design"].erase("theme");
            if(base["design"].empty())base.erase("design");
        }
    });
}
void Actions(json& records,const std::function<bool(json&)>& transform) {
    Walk(records,[&](json& object) {
        if(!object.contains("events"))return;
        auto& events=object["events"];if(!events.is_array())throw std::invalid_argument("Clipboard widget events must be an array");
        events.erase(std::remove_if(events.begin(),events.end(),[&](json& action){return !transform(action);}),events.end());
    });
}
std::set<std::string> References(const json& records,const char* direct,const char* wrapped) {
    std::set<std::string> references;
    Visit(records,[&](const json& object) {
        for(const auto* key:{direct,wrapped})if(object.contains(key)&&object.at(key).is_string()) {
            const auto id=object.at(key).get<std::string>();if(!id.empty()&&!(std::string(direct)=="trieId"&&id=="builtin-en-us"))references.insert(id);
        }
    });
    return references;
}
void Assets(json& payload,const json& source,const char* catalog,const char* direct,const char* wrapped) {
    auto used=References(payload.at("obj"),direct,wrapped);json selected=json::array();
    const auto found=source.find(catalog);
    if(found!=source.end()) {
        if(!found->is_array())throw std::invalid_argument("Project asset catalog must be an array");
        for(const auto& entry:*found)if(used.erase(entry.at("id").get<std::string>()))selected.push_back(entry);
    }
    if(!used.empty())throw std::invalid_argument("Copied widgets reference a missing project asset: "+*used.begin());
    payload[catalog]=std::move(selected);
}
void RemapNames(json& records,const Names& names,const std::set<std::string>& keys) {
    Walk(records,[&](json& value){for(auto& property:value.items())if(keys.count(property.key())&&property.value().is_string()) {
        const auto found=names.find(property.value().get<std::string>());if(found!=names.end())property.value()=found->second;
    }});
}
json AssetContent(json asset,const char* catalog) {
    if(std::string(catalog)=="fonts")return asset.at("font");
    if(std::string(catalog)=="images")return asset.at("image");
    json result;result["data"]=asset.at("data");if(asset.contains("indexData"))result["indexData"]=asset.at("indexData");return result;
}
void MergeAssets(json& document,json& records,const json& payload,const char* catalog,const char* direct,const char* wrapped) {
    const auto incoming=payload.find(catalog);if(incoming==payload.end()||incoming->empty())return;
    auto& target=document[catalog];if(target.is_null())target=json::array();if(!target.is_array())throw std::invalid_argument("Destination asset catalog must be an array");
    std::set<std::string> ids,names;for(const auto& old:target){ids.insert(old.at("id"));names.insert(old.value("name",std::string{}));}
    Names remap;
    for(auto asset:*incoming) {
        const auto original=asset.at("id").get<std::string>();std::string identical;
        const auto content=AssetContent(asset,catalog);
        for(const auto& old:target)if(AssetContent(old,catalog)==content){identical=old.at("id");break;}
        if(!identical.empty()){remap[original]=identical;continue;}
        auto id=original;
        if(ids.count(id)){const auto prefix=std::string(catalog)+"-clipboard-";for(unsigned n=1;;++n)if(!ids.count(prefix+std::to_string(n))){id=prefix+std::to_string(n);break;}}
        ids.insert(id);remap[original]=id;asset["id"]=id;
        asset["name"]=Unique(asset.value("name",id),names);target.push_back(std::move(asset));
    }
    RemapNames(records,remap,{direct,wrapped});
}
bool StorageCompatible(const json& old,const json& incoming) {
    return old.value("dataType",1)==incoming.value("dataType",1)&&
        old.value("code",json::object())==incoming.value("code",json::object())&&
        old.value("persistentSetting",json())==incoming.value("persistentSetting",json());
}
bool SameSetting(const json& old,const json& incoming) {
    const auto& a=Object(old,"persistentSetting");const auto& b=Object(incoming,"persistentSetting");
    return !a.empty()&&!b.empty()&&a.value("provider",std::string{})==b.value("provider",std::string{})&&
        a.value("store",std::string{})==b.value("store",std::string{})&&a.value("key",std::string{})==b.value("key",std::string{});
}
}

json Pack(const json& document,const std::vector<int>& supplied,size_t sourceScreen,const json& rootGeometry) {
    const auto& screen=Source(document,sourceScreen);const auto& records=screen.at("obj");const auto index=Index(records);
    if(supplied.empty())throw std::invalid_argument("Select a widget to copy first");
    std::set<int> selection(supplied.begin(),supplied.end());
    for(int id:selection)if(!index.count(id))throw std::invalid_argument("A selected widget no longer exists");
    std::vector<int> roots;
    for(const auto& record:records)if(selection.count(record.at("oid").get<int>())) {
        bool child=false;std::set<int> seen;int parent=record.value("par",-1);
        while(parent>=0) {if(!seen.insert(parent).second)throw std::invalid_argument("Project hierarchy contains a cycle");if(selection.count(parent)){child=true;break;}const auto found=index.find(parent);if(found==index.end())break;parent=found->second->value("par",-1);}
        if(!child)roots.push_back(record.at("oid").get<int>());
    }
    json view={{"obj",records}};const auto included=Design::Subtree(view,roots);view["obj"]=json::array();
    for(const auto& record:records)if(included.count(record.at("oid").get<int>()))view["obj"].push_back(record);
    if(document.contains("projectTheme"))view["projectTheme"]=document.at("projectTheme");
    if(screen.contains("projectTheme"))view["projectTheme"]=screen.at("projectTheme");
    FreezeDesign(view["obj"],view);
    const std::set<int> rootSet(roots.begin(),roots.end());
    for(auto& record:view["obj"])if(rootSet.count(record.at("oid").get<int>())) {
        auto& base=record["base"];const auto coords=Object(base,"coords");int x=coords.value("x",0),y=coords.value("y",0);
        const auto suppliedFrame=rootGeometry.find(std::to_string(record.at("oid").get<int>()));
        if(suppliedFrame!=rootGeometry.end()&&suppliedFrame->is_object()) {
            x=suppliedFrame->value("x",x);y=suppliedFrame->value("y",y);
            for(const auto* axis:{"width","height"})if(suppliedFrame->contains(axis))base["coords"][axis]=suppliedFrame->at(axis);
        } else {
            for(int parent=record.value("par",-1);parent>=0;) {
                const auto found=index.find(parent);if(found==index.end())break;
                const auto& ancestorBase=Object(*found->second,"base");const auto& ancestorCoords=Object(ancestorBase,"coords");
                const auto styles=MainStyle(ancestorBase);const auto& body=Object(Object(ancestorBase,"style"),"body");const auto& padding=Object(body,"padding");
                const int border=styles.value("border_width",Object(body,"border").value("width",0));
                x=Add(x,ancestorCoords.value("x",0));y=Add(y,ancestorCoords.value("y",0));
                x=Add(x,styles.value("pad_left",padding.value("left",0))+border-Object(ancestorBase,"scroll").value("x",0));
                y=Add(y,styles.value("pad_top",padding.value("top",0))+border-Object(ancestorBase,"scroll").value("y",0));
                parent=found->second->value("par",-1);
            }
            x=Add(x,-Translation(base,"translate_x",coords.value("width",0)));y=Add(y,-Translation(base,"translate_y",coords.value("height",0)));
        }
        // Resolve inherited project fonts before severing the parent chain.
        if(!base.contains("fontId")&&!MainStyle(base).contains("text_font")) {
            const json* inherited=nullptr;int parent=record.value("par",-1);
            while(parent>=0) {const auto found=index.find(parent);if(found==index.end())break;const auto& candidate=Object(*found->second,"base");if(candidate.contains("fontId")||MainStyle(candidate).contains("text_font")){inherited=&candidate;break;}parent=found->second->value("par",-1);}
            if(!inherited)inherited=&Object(Object(screen,"canvas"),"base");
            if(inherited->contains("fontId"))base["fontId"]=inherited->at("fontId");
            const auto style=MainStyle(*inherited);if(style.contains("text_font"))Design::Style(record)["text_font"]=style.at("text_font");
        }
        for(const auto* axis:{"width","height"}) {const auto style=MainStyle(base);if(style.contains(axis)&&Percentage(style.at(axis))&&base["coords"].contains(axis))Design::Style(record)[axis]=base["coords"][axis];}
        record["par"]=-1;record.erase("hostPath");record.erase("hostIndex");Position(record,x,y);
    }
    Actions(view["obj"],[&](json& action) {
        if(action.value("action",std::string{})=="navigate") {if(action.value("screen",size_t(0))!=sourceScreen)return false;action["screen"]=0;}
        if(action.contains("targetOid")) {
            const int target=Integer(action.at("targetOid"));
            if(target>=0&&(action.value("targetScreen",sourceScreen)!=sourceScreen||!included.count(target)))return false;
            if(target!=-1)action["targetScreen"]=0;
        }
        return true;
    });
    const auto referencedVariables=References(view["obj"],"variable","variable");
    json variables=json::array(),locals=json::array();
    for(const auto& item:document.value("variables",json::array())) {
        const auto& original=item.at("var");auto variable=original;json bindings=json::array();
        for(auto binding:Bindings(original))if(binding.value("screen",size_t(0))==sourceScreen&&included.count(binding.value("oid",-1))) {binding["screen"]=0;bindings.push_back(std::move(binding));}
        const auto name=variable.at("name").get<std::string>();
        if(bindings.empty()&&!referencedVariables.count(name))continue;
        if(!original.contains("bindings")&&!bindings.empty())locals.push_back(name);
        variable["bindings"]=std::move(bindings);SyncAliases(variable);variables.push_back({{"var",std::move(variable)}});
    }
    json payload={{"format",Format},{"version",1},{"sourceScreen",sourceScreen},{"roots",roots},{"obj",std::move(view["obj"])},{"variables",std::move(variables)},{"localVariables",std::move(locals)}};
    Assets(payload,document,"fonts","fontId","projectFont");Assets(payload,document,"images","imageId","projectImage");Assets(payload,document,"tries","trieId","trieId");
    Validate(payload);return payload;
}
std::string Encode(const json& payload) {Validate(payload);return std::string(Prefix)+payload.dump();}
json Decode(const std::string& text) {
    const std::string prefix=Prefix;if(text.compare(0,prefix.size(),prefix)!=0)throw std::invalid_argument("Clipboard does not contain PanelForge widgets");
    auto payload=json::parse(text.begin()+prefix.size(),text.end(),[](int depth,json::parse_event_t,json&){if(depth>128)throw std::invalid_argument("Clipboard nesting is too deep");return true;});
    Validate(payload);return payload;
}
bool CanDecode(const std::string& text) noexcept {try{Decode(text);return true;}catch(...){return false;}}

PasteResult Paste(const json& document,const json& payload,size_t destinationScreen,int offsetX,int offsetY,bool preserveExistingVariables) {
    Validate(payload);PasteResult result{document,{}};auto& output=result.document;
    Screens::Normalize(output,true);Screens::Select(output,destinationScreen);
    if(!output.contains("obj")||!output["obj"].is_array())throw std::invalid_argument("Destination has no widget array");
    const auto existing=Index(output["obj"]);int next=0;for(const auto& entry:existing){if(entry.first==INT32_MAX)throw std::invalid_argument("No widget IDs are available");next=(std::max)(next,entry.first+1);}
    if(existing.size()+payload.at("obj").size()>65534||int64_t(next)+payload.at("obj").size()>INT32_MAX)throw std::invalid_argument("The destination has too many widgets");
    Ids ids;for(const auto& record:payload.at("obj"))ids[record.at("oid").get<int>()]=next++;
    auto records=payload.at("obj");Design::RemapReferences(records,ids);
    std::set<std::string> usedNames;for(const auto& record:output["obj"])usedNames.insert(Object(record,"base").value("name",std::string{}));
    const auto canvasStyles=MainStyle(Object(Object(output,"canvas"),"base"));const bool rtl=canvasStyles.value("base_dir",0)==1;
    for(auto& record:records) {
        record["base"]["name"]=Unique(Object(record,"base").value("name",std::string("Widget")),usedNames);
        if(record.value("par",-1)<0) {const auto& coords=Object(Object(record,"base"),"coords");Position(record,Add(coords.value("x",0),offsetX),Add(coords.value("y",0),offsetY),rtl);result.selected.push_back(record.at("oid").get<int>());}
    }
    Actions(records,[&](json& action){if(action.value("action",std::string{})=="navigate")action["screen"]=destinationScreen;if(action.contains("targetScreen"))action["targetScreen"]=destinationScreen;return true;});
    MergeAssets(output,records,payload,"fonts","fontId","projectFont");MergeAssets(output,records,payload,"images","imageId","projectImage");MergeAssets(output,records,payload,"tries","trieId","trieId");
    auto& variables=output["variables"];if(variables.is_null())variables=json::array();if(!variables.is_array())throw std::invalid_argument("Destination variables must be an array");
    std::set<std::string> names,locals;for(const auto& item:variables)names.insert(item.at("var").at("name"));for(const auto& name:payload.value("localVariables",json::array()))locals.insert(name.get<std::string>());
    Names variableNames;
    for(const auto& item:payload.value("variables",json::array())) {
        auto variable=item.at("var");const auto original=variable.at("name").get<std::string>();
        auto bindings=Bindings(variable);for(auto& binding:bindings){binding["oid"]=ids.at(binding.at("oid").get<int>());binding["screen"]=destinationScreen;}variable["bindings"]=std::move(bindings);SyncAliases(variable);
        json* reuse=nullptr;
        for(auto& prior:variables) {
            auto& old=prior["var"];
            const bool sameSetting=SameSetting(old,variable);
            const auto oldSymbol=Object(old,"code").value("symbol",std::string{}),symbol=Object(variable,"code").value("symbol",std::string{});
            const bool sameSymbol=!symbol.empty()&&symbol==oldSymbol;
            const bool sameName=old.value("name",std::string{})==original&&preserveExistingVariables&&
                !(locals.count(original)&&destinationScreen!=payload.value("sourceScreen",size_t(0)));
            if(!sameSetting&&!sameSymbol&&!sameName)continue;
            if(!StorageCompatible(old,variable)) {
                if(sameSetting||sameSymbol)throw std::invalid_argument("Copied variable storage conflicts with the destination: "+original);
                continue;
            }
            reuse=&old;break;
        }
        if(reuse) {
            variableNames[original]=reuse->at("name").get<std::string>();auto combined=Bindings(*reuse);
            for(const auto& binding:variable["bindings"])if(std::find(combined.begin(),combined.end(),binding)==combined.end())combined.push_back(binding);
            (*reuse)["bindings"]=std::move(combined);SyncAliases(*reuse);
        } else {
            const auto name=Unique(original,names,"_copy");variableNames[original]=name;variable["name"]=name;
            variables.push_back({{"var",std::move(variable)}});
        }
    }
    RemapNames(records,variableNames,{"variable"});
    for(auto& record:records)output["obj"].push_back(std::move(record));
    Screens::SyncVariableBindingAliases(output);Screens::SyncAlias(output);return result;
}
}
