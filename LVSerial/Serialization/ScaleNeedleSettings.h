#pragma once
#include "WidgetPropertySettings.h"
#include <algorithm>
#include <functional>
#include <set>

#if LVGL_VERSION_MAJOR >= 9 || defined(LV_RUNTIME_PORTABLE)
namespace Serialization::ScaleNeedleSettings {
inline std::string Type(const json& record)
{
    const auto type = record.value("needleType", record.value("variant", std::string{}) == "gauge" ? "line" : "none");
    if (type != "none" && type != "line" && type != "image")
        throw std::invalid_argument("Needle type must be none, line or image");
    return type;
}
inline json Normalize(json record)
{
    if (!record.is_object()) throw std::invalid_argument("Scale settings must be an object");
    record["needleType"] = Type(record);
    if (!record.contains("needleImage")) record["needleImage"] = nullptr;
    const auto& image = record["needleImage"];
    if (!image.is_null() && (!image.is_object() || !image.contains("asset") || !image.at("asset").is_object()))
        throw std::invalid_argument("Choose a project image for the scale needle");
    if (!record.contains("needlePivot")) record["needlePivot"] = {{"x", 0}, {"y", 0}};
    if (!record["needlePivot"].is_object()) throw std::invalid_argument("Needle pivot needs x and y coordinates");
    auto& pivot = record["needlePivot"];
    pivot["x"] = WidgetPropertySettings::Integer(pivot, "x", 0, -32767, 32767);
    pivot["y"] = WidgetPropertySettings::Integer(pivot, "y", 0, -32767, 32767);
    record["value"] = WidgetPropertySettings::Integer(record, "value", 50, INT32_MIN, INT32_MAX);
    record["needleLength"] = WidgetPropertySettings::Integer(record, "needleLength", 50, -32767, 32767);
    record["needleWidth"] = WidgetPropertySettings::Integer(record, "needleWidth", 3, 1, 255);
    if (!record.contains("needleColor")) record["needleColor"] = 0xffeeeeeeu;
    if (!record["needleColor"].is_number_integer() ||
        (!record["needleColor"].is_number_unsigned() && record["needleColor"].get<int64_t>() < 0) ||
        record["needleColor"].get<uint64_t>() > UINT32_MAX)
        throw std::invalid_argument("Needle color must be a 32-bit color");
    if (record["needleType"] != "none" && record.value("mode", 0) != 8 && record.value("mode", 0) != 16)
        throw std::invalid_argument("A scale needle requires Round inner or Round outer mode");
    return record;
}
// Keep the editor's remembered image when changing needle types, but do not
// deploy an image/catalog entry referenced only by an inactive scale needle.
inline void PruneInactiveImages(json& document)
{
    std::set<std::string> inactive, used;
    std::function<void(json&)> prune = [&](json& value) {
        if(value.is_array()){for(auto& item:value)prune(item);return;}
        if(!value.is_object())return;
        if(value.contains("scale") && value["scale"].is_object()) {
            auto& scale=value["scale"];
            if(Type(scale)!="image" && scale.contains("needleImage")) {
                const auto& source=scale["needleImage"];
                if(source.is_object()) {
                    if(source.contains("imageId") && source["imageId"].is_string())inactive.insert(source["imageId"].get<std::string>());
                    if(source.contains("asset") && source["asset"].is_object() && source["asset"].contains("projectImage"))
                        inactive.insert(source["asset"]["projectImage"].get<std::string>());
                }
                scale["needleImage"]=nullptr;
            }
        }
        for(auto& item:value.items())if(item.key()!="images")prune(item.value());
    };
    prune(document);
    if(inactive.empty())return;
    std::function<void(const json&)> references = [&](const json& value) {
        if(value.is_array()){for(const auto& item:value)references(item);return;}
        if(!value.is_object())return;
        for(const auto* key:{"imageId","projectImage"})if(value.contains(key)&&value.at(key).is_string())used.insert(value.at(key).get<std::string>());
        for(const auto& item:value.items())if(item.key()!="images")references(item.value());
    };
    references(document);
    if(document.contains("images") && document["images"].is_array()) {
        auto& images=document["images"];
        images.erase(std::remove_if(images.begin(),images.end(),[&](const json& entry){
            const auto id=entry.value("id",std::string{});return inactive.count(id)&&!used.count(id);
        }),images.end());
    }
}
}
#endif
