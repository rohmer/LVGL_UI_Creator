#pragma once
#include "../../3rdParty/JSON/json.hpp"
#include <array>
#include <stdexcept>
#include <string>

namespace Serialization::ChartSettings {
using json = nlohmann::json;
inline bool ModernEnums(const std::string& version)
{
    const auto dot = version.find('.');
    try {
        const int major = std::stoi(version.substr(0, dot));
        const int minor = dot == std::string::npos ? 0 : std::stoi(version.substr(dot + 1));
        return major > 9 || (major == 9 && minor >= 5);
    } catch (const std::exception&) { throw std::invalid_argument("Invalid chart source LVGL version"); }
}
inline std::string Name(int type, bool modern)
{
    static const std::array<const char*, 6> names{{"none", "line", "curve", "bar", "stacked", "scatter"}};
    if (!modern) {
        if (type == 2) return "bar";
        if (type == 3) return "scatter";
        if (type < 0 || type > 3) throw std::invalid_argument("Invalid legacy chart type");
    }
    if (type < 0 || type >= static_cast<int>(names.size())) throw std::invalid_argument("Invalid chart type");
    return names[static_cast<size_t>(type)];
}
inline int Value(const std::string& name, bool modern)
{
    if (name == "none") return 0;
    if (name == "line") return 1;
    if (name == "bar") return modern ? 3 : 2;
    if (name == "scatter") return modern ? 5 : 3;
    if (name == "curve" || name == "stacked") {
        if (!modern) throw std::invalid_argument("Curve and Stacked charts require LVGL 9.5 or later");
        return name == "curve" ? 2 : 4;
    }
    throw std::invalid_argument("Unknown chart type: " + name);
}
inline std::string Type(const json& data, bool modern = true)
{
    const auto name = data.contains("chartType") ? data.at("chartType").get<std::string>() : Name(data.value("type", 1), modern);
    Value(name, true);
    return name;
}
inline void NormalizeDocument(json& value, const std::string& inherited = "9.6")
{
    if (value.is_array()) { for (auto& child : value) NormalizeDocument(child, inherited); return; }
    if (!value.is_object()) return;
    const auto version = value.value("lvglVersion", inherited);
    if (value.contains("chart") && value["chart"].is_object()) {
        auto& chart = value["chart"];
        chart["chartType"] = Type(chart, ModernEnums(version));
    }
    for (auto& child : value.items()) NormalizeDocument(child.value(), version);
}
inline void Target(json& value, const std::string& target)
{
    if (value.is_array()) { for (auto& child : value) Target(child, target); return; }
    if (!value.is_object()) return;
    if (value.contains("chart") && value["chart"].is_object()) {
        auto& chart = value["chart"];
        chart["type"] = Value(Type(chart), ModernEnums(target));
    }
    for (auto& child : value.items()) Target(child.value(), target);
}
} // namespace Serialization::ChartSettings
