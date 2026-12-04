#include "catch.hpp"
#include <Serialization/PersistentSettings.h>
#include <Serialization/Xml.h>
#include <Serialization/ProjectScreens.h>
#include <algorithm>
#include <climits>
#include <limits>
#include "../../../UICreator/Utils/PersistentSettingsBinding.h"

namespace {
using namespace Serialization;
using json=nlohmann::json;
json Config(const std::string& type="string")
{return {{"key","user/preferences"},{"type",type}};}
VariableData Setting(const std::string& type,json value)
{
    VariableData variable;variable.name="preference";variable.type=PersistentSettings::Type(type);variable.defaultValue=std::move(value);
    variable.extra["persistentSetting"]=Config(type);return variable;
}
PersistentSettings::PropertyChoice Property(const json& widget,const std::string& path)
{
    const auto properties=PersistentSettings::Properties(widget);
    const auto item=std::find_if(properties.begin(),properties.end(),[&](const auto& property){return property.path==path;});
    REQUIRE(item!=properties.end());return *item;
}
}

TEST_CASE("ESP-OS setting metadata validates UTF-8 byte limits stores types and save policies", "[variables][persistent-settings]")
{
    const auto normalized=PersistentSettings::Normalize(Config());
    CHECK(normalized.at("provider")=="esp-os");CHECK(normalized.at("store")=="default");
    CHECK(normalized.at("save")=="on-edit");CHECK(normalized.at("debounceMs")==500);
    CHECK(PersistentSettings::Normalize(normalized)==normalized);
    for(const auto& key:std::vector<std::string>{"room/name", "Display brightness",std::string(63,'x'),u8"pr\u00e9f\u00e9rences/\u4e2d\u6587"}){
        auto config=Config();config["key"]=key;CHECK_NOTHROW(PersistentSettings::Normalize(config));
    }
    for(const auto& key:std::vector<std::string>{"",std::string(64,'x'),std::string("a\0b",3),"\n","\x7f","\x80","\xc0\xaf","\xe0\x80\xaf","\xed\xa0\x80","\xf4\x90\x80\x80","\xe2\x82"}){
        auto config=Config();config["key"]=key;CHECK_THROWS(PersistentSettings::Normalize(config));
    }
    for(const auto* store:{"default","nvs","fat"})for(const auto* save:{"on-edit","debounced","manual"}){
        auto config=Config();config["store"]=store;config["save"]=save;CHECK_NOTHROW(PersistentSettings::Normalize(config));
    }
    for(const auto& replacement:std::vector<json>{{{"provider","other"}},{{"provider",1}},{{"store","NVS"}},{{"store",false}},{{"key",3}},
        {{"type","float"}},{{"type",false}},{{"save","instant"}},{{"save",1}},{{"debounceMs",0}},{{"debounceMs",uint32_t(0)}},{{"debounceMs",-1}},
        {{"debounceMs",1.5}},{{"debounceMs","500"}},{{"debounceMs",uint64_t(INT32_MAX)+1}}}){
        auto config=Config();config.update(replacement);CHECK_THROWS(PersistentSettings::Normalize(config));
    }
    CHECK_THROWS(PersistentSettings::Normalize(nullptr));CHECK_THROWS(PersistentSettings::Normalize(json::array()));
}

TEST_CASE("Persistent settings retain typed metadata and shared connections through JSON protobuf and XML", "[variables][persistent-settings]")
{
    for(const auto& example:std::vector<std::pair<std::string,json>>{{"string","printer"},{"bool",true},{"int64",-7},{"uint64",INT64_MAX},
        {"double",1.25},{"date","2028-02-29"},{"time","23:59:59"},{"timestamp",int64_t(1840000000000)},{"duration",-1234}}){
        auto variable=Setting(example.first,example.second);
        variable.values=json::array({example.second});variable.extra["settingsManaged"]=true;
        variable.extra["persistentSetting"]["note"]="Preserve extension metadata";
        variable.extra["bindings"]=json::array({{{"screen",0},{"oid",7},{"property","/text"},{"direction","to-widget"}},
            {{"screen",1},{"oid",8},{"property","/text"},{"direction","to-widget"}}});
        const auto record=LVVariable::ToJSON(variable);const auto restored=LVVariable::FromJSON(record);
        CHECK(PersistentSettings::Contains(restored));CHECK(LVVariable::ToJSON(restored)==record);
        CHECK(LVVariable::ToJSON(LVVariable::FromProtobuf(LVVariable::ToProtobuf(variable)))==record);
        const auto xml=Xml::Encode(EntityKind::Variable,"variable",record);
        CHECK(LVVariable::ToJSON(LVVariable::FromJSON(Xml::Decode(xml).data))==record);
        CHECK(LVVariable::Bindings(restored).size()==2);CHECK(restored.extra.at("persistentSetting").at("debounceMs")==500);
        CHECK(record.at("var").at("persistentSetting").at("note")=="Preserve extension metadata");
        CHECK_FALSE(LVVariable::ToJSON(variable,false).at("var").contains("value"));
    }
    // Normalization also applies to an unbound legacy variable without an
    // explicit binding list, keeping load/save behavior consistent.
    const auto restored=LVVariable::FromJSON({{"var",{{"name","unbound"},{"dataType",0},{"default",""},{"persistentSetting",{{"key","unset"}}}}}});
    CHECK(restored.extra.at("persistentSetting").at("type")=="string");
}

TEST_CASE("Setting values require lossless transport and preserve editable date and time text", "[variables][persistent-settings]")
{
    auto value=Setting("uint64",INT64_MAX);CHECK_NOTHROW(LVVariable::ToJSON(value));
    value.defaultValue=uint64_t(INT64_MAX)+1;CHECK_THROWS(LVVariable::ToJSON(value));
    value.defaultValue=-1;CHECK_THROWS(LVVariable::ToJSON(value));
    value.defaultValue=0;value.values=json::array({-1});CHECK_THROWS(LVVariable::ToJSON(value));
    value.values=json::array();CHECK_THROWS(LVVariable::ValidateValue(value,-1));
    CHECK_NOTHROW(LVVariable::ValidateValue(value,INT64_MAX));
    for(const auto& example:std::vector<std::pair<std::string,json>>{{"double",2.5},{"int64",1},{"bool",true},{"string","hello"}}){
        auto wrong=Setting(example.first,example.second);wrong.type=VariableType::DateTime;wrong.defaultValue=0;
        CHECK_THROWS(LVVariable::ToJSON(wrong));
    }
    value=Setting("int64",1);value.extra["code"]={{"cType","int32_t"}};CHECK_THROWS(LVVariable::ToJSON(value));
    value=Setting("double",1.25);value.extra["code"]={{"cType","float"}};CHECK_THROWS(LVVariable::ToJSON(value));
    value=Setting("double",int64_t(9007199254740993));CHECK_THROWS(LVVariable::ToJSON(value));
    value.defaultValue=int64_t(9007199254740992);CHECK_NOTHROW(LVVariable::ToJSON(value));
    CHECK_THROWS(LVVariable::ValidateValue(value,int64_t(9007199254740993)));
    value.defaultValue=std::numeric_limits<double>::infinity();CHECK_THROWS(LVVariable::ToJSON(value));
    for(const auto* type:{"date","time"})for(const auto* text:{"","2","2028-","12:"}){
        value=Setting(type,text);CHECK_NOTHROW(LVVariable::ToJSON(value));CHECK_NOTHROW(LVVariable::ValidateValue(value,text));
    }
}

TEST_CASE("The settings property catalog exposes widget data and sensible preferred types", "[variables][persistent-settings]")
{
    CHECK(PersistentSettings::Properties({{"base",json::object()}}).empty());
    CHECK(PersistentSettings::Properties({{"button",{{"toggle",false}}}}).empty());
    for(const auto& widget:std::vector<json>{{{"cb",{{"text","Save"}}}},{{"switch",json::object()}},{{"button",{{"toggle",true}}}},
        {{"checkboxButton",json::object()}},{{"labeledCheckbox",json::object()}}}){
        const auto properties=PersistentSettings::Properties(widget);REQUIRE_FALSE(properties.empty());
        for(const auto& property:properties)if(property.path.find("checked")!=std::string::npos){
            CHECK(property.readable);CHECK(property.types==std::vector<std::string>{"bool"});
        }
    }
    for(const auto* type:{"slider","arc","spinbox","bar"}){
        const auto property=Property({{type,{{"value",12}}}},"/"+std::string(type)+"/value");
        CHECK(property.types.front()=="int64");CHECK(property.readable==(std::string(type)!="bar"));
    }
    CHECK_FALSE(Property({{"led",json::object()}},"/led/brightness").readable);
    CHECK_FALSE(Property({{"text","Name"}},"/text").readable);
    CHECK(Property({{"text","Name"}},"/text").types.front()=="string");
    CHECK(Property({{"textarea",json::object()}},"/textarea/text").readable);
    CHECK(Property({{"textarea",json::object()}},"/textarea/text").types.front()=="string");
    CHECK(Property({{"datePicker",json::object()}},"/datePicker/date").types.front()=="date");
    for(const auto* type:{"dropdown","roller","radioGroup","menu","layerView"}){
        const auto property=Property({{type,json::object()}},"/"+std::string(type)+"/selected");
        CHECK(property.readable);CHECK(property.types==std::vector<std::string>{"int64","uint64"});
    }
    for(const auto& property:PersistentSettings::Properties({{"slider",json::object()}})){
        CHECK(property.path.find("coords")==std::string::npos);CHECK(property.path.find("hidden")==std::string::npos);
        CHECK(property.path.find("disabled")==std::string::npos);CHECK(property.path.find("opascale")==std::string::npos);
    }
}

TEST_CASE("Creating a setting connection captures widget defaults and rejects duplicate ownership", "[variables][persistent-settings]")
{
    const json slider={{"slider",{{"value",42}}}};
    auto variable=PersistentSettings::MakeVariable(slider,2,7,"/slider/value",Config("int64"),VariableBindingDirection::TwoWay,"brightness");
    CHECK(variable.defaultValue==42);CHECK(variable.history==1);CHECK(variable.extra.at("settingsManaged")==true);
    CHECK(LVVariable::CodeType(variable)=="int64_t");REQUIRE(LVVariable::Bindings(variable).size()==1);
    CHECK(LVVariable::Bindings(variable)[0].screen==2);CHECK(LVVariable::Bindings(variable)[0].objectId==7);
    const auto record=LVVariable::ToJSON(variable);auto other=record;other["var"]["name"]="collision";
    CHECK_THROWS(LVVariable::NormalizeList(json::array({record,other})));
    other["var"]["bindings"][0]["screen"]=3;other["var"]["persistentSetting"]["key"]="other";
    CHECK_NOTHROW(LVVariable::NormalizeList(json::array({record,other})));
    variable=PersistentSettings::MakeVariable({{"textarea",{{"text","Printer"}}}},0,8,"/textarea/text",Config(),VariableBindingDirection::TwoWay,"name");
    CHECK(variable.defaultValue=="Printer");CHECK(LVVariable::CodeType(variable)=="char");
    variable=PersistentSettings::MakeVariable({{"base",{{"checked",true}}},{"switch",json::object()}},0,9,"/base/checked",Config("bool"),VariableBindingDirection::TwoWay,"enabled");
    CHECK(variable.defaultValue==true);
    variable=PersistentSettings::MakeVariable({{"datePicker",{{"date","2028-02-29"}}}},0,10,"/datePicker/date",Config("date"),VariableBindingDirection::TwoWay,"date");
    CHECK(variable.defaultValue=="2028-02-29");
    variable=PersistentSettings::MakeVariable({{"text","123"}},0,11,"/text",Config("int64"),VariableBindingDirection::ToWidget,"readout");
    CHECK(variable.defaultValue==123);
    CHECK_THROWS(PersistentSettings::MakeVariable({{"text","Hello"}},0,11,"/text",Config("int64"),VariableBindingDirection::ToWidget,"bad"));
    CHECK_THROWS(PersistentSettings::MakeVariable({{"text","123"}},0,11,"/text",Config("int64"),VariableBindingDirection::TwoWay,"bad"));
    CHECK_THROWS(PersistentSettings::MakeVariable(slider,0,7,"/slider/value",Config(),VariableBindingDirection::TwoWay,"bad"));
    CHECK_THROWS(PersistentSettings::MakeVariable(slider,0,7,"/base/hidden",Config("bool"),VariableBindingDirection::ToWidget,"bad"));
}

TEST_CASE("Settings connections reuse one identity preserve authored metadata and detach only their own target", "[variables][persistent-settings]")
{
    namespace B=PersistentSettingsBinding;
    const json widget={{"textarea",{{"text","Printer"}}}};
    auto records=B::Bind(json::array(),widget,0,7,"/textarea/text",Config(),VariableBindingDirection::TwoWay);
    REQUIRE(records.size()==1);records[0]["var"]["name"]="application_name";
    records[0]["var"]["code"]={{"symbol","printer_name"},{"cType","char"}};
    records[0]["var"]["value"]=json::array({"Stored"});
    records[0]["var"]["bindings"][0]["note"]="Keep peer metadata";
    records=B::Bind(records,{{"textarea",{{"text","Changed authored text"}}}},0,7,"/textarea/text",Config(),VariableBindingDirection::TwoWay);
    REQUIRE(records.size()==1);CHECK(records[0]["var"]["name"]=="application_name");
    CHECK(records[0]["var"]["code"]["symbol"]=="printer_name");CHECK(records[0]["var"]["default"]=="Printer");
    CHECK(records[0]["var"]["value"]==json::array({"Stored"}));
    CHECK(records[0]["var"]["bindings"][0]["note"]=="Keep peer metadata");
    records=B::Bind(records,widget,1,8,"/textarea/text",Config(),VariableBindingDirection::TwoWay);
    REQUIRE(records.size()==1);CHECK(records[0]["var"]["bindings"].size()==2);
    CHECK(B::Find(records,0,7,"text")==0);CHECK(B::Find(records,1,8,"/textarea/text")==0);
    auto changed=Config();changed["save"]="manual";
    records=B::Bind(records,widget,0,7,"/textarea/text",changed,VariableBindingDirection::ToWidget);
    CHECK(records[0]["var"]["persistentSetting"]["save"]=="manual");
    CHECK(records[0]["var"]["bindings"][0]["direction"]=="to-widget");
    CHECK(records[0]["var"]["bindings"][1]["direction"]=="two-way");
    const auto original=records;
    CHECK_THROWS(B::Bind(records,widget,0,9,"/textarea/text",Config(),VariableBindingDirection::TwoWay));
    CHECK(records==original);
    CHECK_THROWS(B::Bind(records,{{"textarea",{{"text","2028-02-29"}}}},0,7,"/textarea/text",Config("date"),VariableBindingDirection::TwoWay));
    records=B::Detach(records,0,7,"text");REQUIRE(records.size()==1);
    CHECK(records[0]["var"]["bindings"].size()==1);CHECK(B::Find(records,1,8,"text")==0);
    CHECK(records[0]["var"]["code"]["symbol"]=="printer_name");
    records=B::Detach(records,1,8,"text");CHECK(records.empty());
    // A user-authored variable survives its last widget being disconnected.
    records=original;records[0]["var"]["settingsManaged"]=false;
    records=B::Detach(B::Detach(records,0,7,"text"),1,8,"text");
    REQUIRE(records.size()==1);CHECK(records[0]["var"]["bindings"].empty());
    CHECK(records[0]["var"]["name"]=="application_name");
}

TEST_CASE("Settings binding edits reject conflicting owners and preserve source records on failure", "[variables][persistent-settings]")
{
    namespace B=PersistentSettingsBinding;
    const json widget={{"slider",{{"value",7}}}};
    VariableData ordinary;ordinary.name="ordinary";ordinary.defaultValue=4;
    ordinary.extra["bindings"]=json::array({{{"oid",7},{"property","/slider/value"},{"direction","two-way"}}});
    auto records=json::array({LVVariable::ToJSON(ordinary)});const auto before=records;
    CHECK_THROWS(B::Bind(records,widget,0,7,"/slider/value",Config("int64"),VariableBindingDirection::TwoWay));
    CHECK(records==before);
    // Distinct settings can read one source, but cannot compete to write it.
    records=B::Bind(records,widget,0,8,"/slider/value",Config("int64"),VariableBindingDirection::TwoWay);
    const auto shared=records;auto otherType=Config("double");
    CHECK_THROWS(B::Bind(records,widget,0,9,"/slider/value",otherType,VariableBindingDirection::TwoWay));CHECK(records==shared);
    auto malformed=Config("int64");malformed["key"]="";
    CHECK_THROWS(B::Bind(records,widget,0,8,"/slider/value",malformed,VariableBindingDirection::TwoWay));CHECK(records==shared);
    records=B::Detach(records,0,8,"value");CHECK(records==before);
    // A setting moved to another key cannot leave stale target ownership.
    records=B::Bind(json::array(),widget,0,7,"/slider/value",Config("int64"),VariableBindingDirection::TwoWay);
    auto renamed=Config("int64");renamed["key"]="renamed";
    records=B::Bind(records,widget,0,7,"/slider/value",renamed,VariableBindingDirection::TwoWay);
    REQUIRE(records.size()==1);CHECK(records[0]["var"]["persistentSetting"]["key"]=="renamed");
    auto duplicate=records[0];duplicate["var"]["name"]="same_key_other_variable";duplicate["var"]["bindings"][0]["oid"]=9;
    CHECK_THROWS(LVVariable::NormalizeList(json::array({records[0],duplicate})));
    records=B::Bind(json::array(),widget,0,7,"/slider/value",Config("int64"),VariableBindingDirection::TwoWay);
    records=B::Bind(records,{{"text","Brightness readout"}},0,8,"/text",Config("int64"),VariableBindingDirection::ToWidget);
    REQUIRE(records.size()==1);CHECK(records[0]["var"]["bindings"].size()==2);CHECK(records[0]["var"]["default"]==7);
    CHECK(records[0]["var"]["bindings"][1]["property"]=="/text");
}

TEST_CASE("Screen identity operations preserve one shared persistent setting and remap each peer", "[variables][persistent-settings][screens]")
{
    namespace P=ProjectScreens;
    const json slider={{"slider",{{"value",7}}}};
    auto variable=PersistentSettings::MakeVariable(slider,0,71,"/slider/value",Config("int64"),VariableBindingDirection::TwoWay,"brightness");
    variable.extra["bindings"].push_back({{"screen",1},{"oid",99},{"property","/slider/value"},{"direction","two-way"}});
    json document={{"screens",json::array({{{"id","a"},{"name","A"},{"canvas",{{"width",320},{"height",240}}},{"obj",json::array({{{"oid",71},{"par",-1},{"slider",{{"value",7}}}}})}},
        {{"id","b"},{"name","B"},{"canvas",{{"width",320},{"height",240}}},{"obj",json::array({{{"oid",99},{"par",-1},{"slider",{{"value",7}}}}})}}})},
        {"activeScreen",0},{"editorScreen",0},{"variables",json::array({LVVariable::ToJSON(variable)})}};
    P::Select(document,0);P::DenseIds(document);
    auto current=[&]{return LVVariable::FromJSON(document.at("variables").at(0));};
    REQUIRE(LVVariable::Bindings(current()).size()==2);CHECK(LVVariable::Bindings(current())[0].objectId==0);CHECK(LVVariable::Bindings(current())[1].objectId==0);
    CHECK(P::Duplicate(document,0)==2);REQUIRE(document.at("variables").size()==1);CHECK(LVVariable::Bindings(current()).size()==3);
    CHECK(current().extra.at("persistentSetting").at("key")=="user/preferences");
    P::Move(document,2,0);auto bindings=LVVariable::Bindings(current());
    CHECK(bindings[0].screen==1);CHECK(bindings[1].screen==2);CHECK(bindings[2].screen==0);
    P::Remove(document,1);bindings=LVVariable::Bindings(current());REQUIRE(bindings.size()==2);
    CHECK(bindings[0].screen==1);CHECK(bindings[1].screen==0);
    CHECK_NOTHROW(LVVariable::NormalizeList(document.at("variables")));
}
