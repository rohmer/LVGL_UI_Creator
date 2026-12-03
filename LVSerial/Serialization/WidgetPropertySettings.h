#pragma once
#include "WidgetRecords.h"
#include "NativeStyles.h"
#include <limits>
#include <map>
#include <stdexcept>

#if LVGL_VERSION_MAJOR >= 9 || defined(LV_RUNTIME_PORTABLE)
namespace Serialization::WidgetPropertySettings {
inline int32_t Integer(const json& value, const char* name, int32_t fallback, int32_t minimum, int32_t maximum) {
    const auto found=value.find(name);
    if(found==value.end())return fallback;
    if(!found->is_number_integer() || (found->is_number_unsigned() && found->get<uint64_t>()>uint64_t(maximum)))
        throw std::invalid_argument(std::string(name)+" must be an integer in its supported range");
    const auto number=found->get<int64_t>();
    if(number<minimum || number>maximum)throw std::invalid_argument(std::string(name)+" is outside its supported range");
    return static_cast<int32_t>(number);
}
inline int32_t MaxLines(const json& record) { return Integer(record,"maxLines",0,-1,65535); }
inline bool LabelRecolor(const json& record) {
    const auto found=record.find("recolor");
    if(found==record.end())return false;
    if(!found->is_boolean())throw std::invalid_argument("Label inline colors must be enabled or disabled");
    return found->get<bool>();
}
inline int32_t Orientation(const json& record) { return Integer(record,"orientation",0,0,2); }
inline json Scale(json record) {
    if(!record.is_object())throw std::invalid_argument("Scale settings must be an object");
    for(const auto* key:{"postDraw","ticksOnTop"}) {
        if(record.contains(key) && !record.at(key).is_boolean())throw std::invalid_argument(std::string(key)+" must be a boolean");
        if(!record.contains(key))record[key]=false;
    }
    if(!record.contains("labels"))record["labels"]=json::array();
    auto& labels=record["labels"];
    if(!labels.is_array() || labels.size()>256)throw std::invalid_argument("Scale supports at most 256 custom tick labels");
    for(const auto& item:labels)if(!item.is_string() || item.get_ref<const std::string&>().size()>512 || item.get_ref<const std::string&>().find('\0')!=std::string::npos)
        throw std::invalid_argument("Scale labels must be strings of at most 512 bytes without NUL");
    if(!record.contains("sections"))record["sections"]=json::array();
    if(!record["sections"].is_array() || record["sections"].size()>64)throw std::invalid_argument("Scale supports at most 64 colored sections");
    for(auto& section:record["sections"]) {
        if(!section.is_object())throw std::invalid_argument("Each scale section must be an object");
        section["min"]=Integer(section,"min",0,INT32_MIN,INT32_MAX);
        section["max"]=Integer(section,"max",100,INT32_MIN,INT32_MAX);
        if(section["min"].get<int32_t>()>section["max"].get<int32_t>())throw std::invalid_argument("Scale section minimum must not exceed maximum");
        if(!section.contains("styles"))section["styles"]=json::object();
        if(!section["styles"].is_object())throw std::invalid_argument("Scale section styles must be an object");
        for(const auto& part:section["styles"].items())if(part.key()!="Main" && part.key()!="Indicator" && part.key()!="Items")
            throw std::invalid_argument("Unknown scale section style part: "+part.key());
        for(const auto* part:{"Main","Indicator","Items"}) {
            if(!section["styles"].contains(part))section["styles"][part]=json::object();
            const auto& style=section["styles"][part];
            if(!style.is_object() || style.size()>256)throw std::invalid_argument("Scale section style must be a bounded flat style object");
            for(const auto& property:style.items()) {
                if(property.key()=="text_font") {
                    if(!property.value().is_object() && property.value()!="default")throw std::invalid_argument("Scale section font must be portable font data or default");
                    continue;
                }
                uint32_t id=0;bool color=false;
                if(!NativeStyles::FindScalarProperty(property.key(),id,color))throw std::invalid_argument("Unsupported scale section style property: "+property.key());
                const auto& value=property.value();
                if(!value.is_number_integer())throw std::invalid_argument("Scale section scalar styles must be integers");
                if(color) {
                    if((value.is_number_integer() && !value.is_number_unsigned() && value.get<int64_t>()<0) || value.get<uint64_t>()>UINT32_MAX)
                        throw std::invalid_argument("Scale section color is outside 32 bits");
                } else if((value.is_number_unsigned() && value.get<uint64_t>()>INT32_MAX) || (!value.is_number_unsigned() && (value.get<int64_t>()<INT32_MIN || value.get<int64_t>()>INT32_MAX)))
                    throw std::invalid_argument("Scale section style value is outside 32 bits");
            }
        }
    }
    return record;
}
inline json Calendar(json record) {
    if(!record.is_object())throw std::invalid_argument("Calendar settings must be an object");
    const auto header=record.value("header",std::string("arrow"));
    if(header!="arrow" && header!="dropdown")throw std::invalid_argument("Calendar header must be arrow or dropdown");
    const auto years=record.value("yearList",std::string{});
    if(years.size()>8192 || years.find('\0')!=std::string::npos)throw std::invalid_argument("Calendar year list exceeds its supported size");
    if(!years.empty()) {
        size_t start=0,count=0;int previous=0;
        if(years.back()=='\n')throw std::invalid_argument("Calendar year list must not end with a blank entry");
        while(start<years.size()) {
            auto end=years.find('\n',start);if(end==std::string::npos)end=years.size();
            auto token=years.substr(start,end-start);
            if(token.size()!=4 || token.find_first_not_of("0123456789")!=std::string::npos || std::stoul(token)<1000 || ++count>1024)
                throw std::invalid_argument("Calendar year list requires consecutive descending four-digit years, one per line");
            const int year=std::stoi(token);
            if(previous && year!=previous-1)throw std::invalid_argument("Calendar years must be consecutive and descending");
            previous=year;
            start=end+1;
        }
    }
    record["header"]=header;record["yearList"]=years;
    return record;
}
}
#endif
