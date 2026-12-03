#pragma once
#include "ChartSettings.h"
#include <algorithm>
#include <array>

namespace Serialization::ImageFitSettings {
using json = nlohmann::json;
inline bool VersionAtLeast(const std::string& version, int major, int minor)
{
    const auto dot = version.find('.');
    const auto actualMajor = std::stoi(version.substr(0, dot));
    const auto actualMinor = dot == std::string::npos ? 0 : std::stoi(version.substr(dot + 1));
    return actualMajor > major || (actualMajor == major && actualMinor >= minor);
}
inline bool Composite8(const std::string& version) { return version.rfind("8.", 0) == 0; }
inline std::string Name(int value, const std::string& version = "9.6")
{
    static const std::array<const char*, 16> names{{"default", "top_left", "top_mid", "top_right", "bottom_left", "bottom_mid",
        "bottom_right", "left_mid", "right_mid", "center", "auto_transform", "stretch", "tile", "contain", "contain_downscale", "cover"}};
    if (!Composite8(version) && !VersionAtLeast(version, 9, 6) && value == 14) return "cover";
    if (value < 0 || value >= static_cast<int>(names.size()) || value == 10) throw std::invalid_argument("Invalid image alignment");
    return names[static_cast<size_t>(value)];
}
inline int Value(const std::string& name, const std::string& version = "9.6")
{
    static const std::array<const char*, 16> names{{"default", "top_left", "top_mid", "top_right", "bottom_left", "bottom_mid",
        "bottom_right", "left_mid", "right_mid", "center", "auto_transform", "stretch", "tile", "contain", "contain_downscale", "cover"}};
    const auto found = std::find(names.begin(), names.end(), name);
    if (found == names.end() || name == "auto_transform") throw std::invalid_argument("Unknown image fit: " + name);
    const int value = static_cast<int>(std::distance(names.begin(), found));
    if (Composite8(version)) {
        if (name == "stretch") throw std::invalid_argument("LVGL 8.3 does not support stretch image alignment");
        return value;
    }
    if (!VersionAtLeast(version, 9, 3) && value >= 13)
        throw std::invalid_argument("Contain and Cover image fit require LVGL 9.3 or later");
    if (!VersionAtLeast(version, 9, 6)) {
        if (name == "contain_downscale") throw std::invalid_argument("Contain-downscale image alignment requires LVGL 9.6");
        if (name == "cover") return 14;
    }
    return value;
}
inline std::string Fit(const json& image, const std::string& version = "9.6")
{
    const auto result = image.contains("imageFit") ? image.at("imageFit").get<std::string>() : Name(image.value("innerAlign", 0), version);
    // Version-independent validation; old composite8 can represent every
    // authoring mode except stretch, which the native9.6 authoring supports.
    Value(result, "9.6"); return result;
}
inline void NormalizeDocument(json& value, const std::string& inherited = "9.6")
{
    if (value.is_array()) { for (auto& child : value) NormalizeDocument(child, inherited); return; }
    if (!value.is_object()) return;
    const auto version = value.value("lvglVersion", inherited);
    if (value.contains("img") && value["img"].is_object()) value["img"]["imageFit"] = Fit(value["img"], version);
    for (auto& child : value.items()) NormalizeDocument(child.value(), version);
}
inline void Target(json& value, const std::string& target)
{
    if (value.is_array()) { for (auto& child : value) Target(child, target); return; }
    if (!value.is_object()) return;
    if (value.contains("img") && value["img"].is_object()) {
        auto& image = value["img"];
        image["innerAlign"] = Value(Fit(image), target);
        if ((!VersionAtLeast(target, 9, 3)) && image.value("blendMode", 0) == 4)
            throw std::invalid_argument("Difference image blending requires LVGL 9.3 or later");
    }
    for (auto& child : value.items()) Target(child.value(), target);
}
} // namespace Serialization::ImageFitSettings
