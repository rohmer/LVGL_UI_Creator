#pragma once
// Shared, LVGL-independent validation for widget and screen keyboard settings.
#include "../../3rdParty/JSON/json.hpp"
#include <cmath>
#include <cstdint>
#include <climits>
#include <stdexcept>
#include <string>
#include <set>
namespace Serialization {
inline bool AdvancedKeyboardLanguageSupported(const std::string& language)
{
    for (const auto* supported : {"en-US", "es-ES", "fr-FR", "de-DE", "it-IT", "pt-PT", "zh-CN",
                                  "ar-SA", "hi-IN", "bn-BD", "id-ID", "ur-PK", "ru-RU", "el-GR"})
        if (language == supported) return true;
    return false;
}
inline nlohmann::json NormalizeAdvancedKeyboardLanguageProfile(const nlohmann::json& input)
{
    if (!input.is_object()) throw std::invalid_argument("Keyboard language profiles must be objects");
    auto text = [&](const char* key, const std::string& fallback) {
        const auto found = input.find(key);
        if (found == input.end()) return fallback;
        if (!found->is_string()) throw std::invalid_argument(std::string(key) + " must be a string");
        auto value = found->get<std::string>();
        if (value.find('\0') != std::string::npos) throw std::invalid_argument(std::string(key) + " cannot contain NUL bytes");
        return value;
    };
    const auto language = text("language", "en-US");
    if (!AdvancedKeyboardLanguageSupported(language)) throw std::invalid_argument("Unsupported Advanced Keyboard language");
    if (input.contains("rightToLeft") && !input.at("rightToLeft").is_boolean())
        throw std::invalid_argument("rightToLeft must be a boolean");
    uint32_t size = 0;
    if (input.contains("trieSizeKiB")) {
        const auto& value = input.at("trieSizeKiB");
        if (!value.is_number_integer() || (!value.is_number_unsigned() && value.get<int64_t>() < 0) || value.get<uint64_t>() > 4096)
            throw std::invalid_argument("trieSizeKiB must be 0, 16, 64, 256 or 4096");
        size = value.get<uint32_t>();
    }
    if (size != 0 && size != 16 && size != 64 && size != 256 && size != 4096)
        throw std::invalid_argument("trieSizeKiB must be 0, 16, 64, 256 or 4096");
    return {{"language", language}, {"trieId", text("trieId", language == "en-US" ? "builtin-en-us" : "")},
            {"trieSizeKiB", size}, {"rightToLeft", input.value("rightToLeft", language == "ar-SA" || language == "ur-PK")}};
}
inline nlohmann::json NormalizeAdvancedKeyboardSettings(const nlohmann::json& input)
{
    if (!input.is_object()) throw std::invalid_argument("Advanced Keyboard properties must be an object");
    auto result = input;
    auto number = [&](const char* key, uint32_t fallback, uint32_t maximum) {
        const auto found = input.find(key);
        if (found == input.end()) return fallback;
        if (!found->is_number_integer() || (!found->is_number_unsigned() && found->get<int64_t>() < 0) || found->get<uint64_t>() > maximum)
            throw std::invalid_argument(std::string(key) + " must be an integer in its supported range");
        return found->get<uint32_t>();
    };
    for (const auto* old : {"text", "placeholder", "password", "maxLength"}) result.erase(old);
    const auto target = input.find("targetOid");
    if (target != input.end() && (!target->is_number_integer() ||
        (target->is_number_unsigned() && target->get<uint64_t>() > INT32_MAX) ||
        (!target->is_number_unsigned() && (target->get<int64_t>() < -1 || target->get<int64_t>() > INT32_MAX))))
        throw std::invalid_argument("targetOid must be -1 or a nonnegative object ID");
    result["targetOid"] = input.value("targetOid", -1);
    for (const auto* key : {"autoFocus", "hideOnDefocus", "autocorrect"}) {
        if (input.contains(key) && !input.at(key).is_boolean()) throw std::invalid_argument(std::string(key) + " must be a boolean");
        result[key] = input.value(key, true);
    }
    if (input.contains("spellcheck") && !input.at("spellcheck").is_boolean())
        throw std::invalid_argument("spellcheck must be a boolean");
    result["spellcheck"] = input.value("spellcheck", false);
    result["hideOnDefocus"] = false; // Upgrade earlier Creator records to explicit Enter/X dismissal.
    if (input.contains("multiLanguage") && !input.at("multiLanguage").is_boolean())
        throw std::invalid_argument("multiLanguage must be a boolean");
    const bool multiple = input.value("multiLanguage", false);
    auto profiles = nlohmann::json::array();
    std::set<std::string> identities;
    if (input.contains("languages")) {
        const auto& values = input.at("languages");
        if (!values.is_array() || values.size() > 14 || (multiple && values.empty()))
            throw std::invalid_argument("Keyboard languages must contain 1 to 14 unique language profiles");
        for (const auto& value : values) {
            if (!value.is_object() || !value.contains("language")) throw std::invalid_argument("Each keyboard profile needs a language");
            auto profile = NormalizeAdvancedKeyboardLanguageProfile(value);
            if (!identities.insert(profile.at("language").get<std::string>()).second)
                throw std::invalid_argument("Keyboard language profiles must be unique");
            profiles.push_back(std::move(profile));
        }
    }
    auto defaultSource = input;
    if (!input.contains("language") && !profiles.empty()) defaultSource["language"] = profiles.front().at("language");
    const auto language = defaultSource.value("language", nlohmann::json("en-US"));
    for (const auto& profile : profiles) if (profile.at("language") == language)
        for (const auto* key : {"trieId", "trieSizeKiB", "rightToLeft"})
            if (!input.contains(key)) defaultSource[key] = profile.at(key);
    const auto defaultProfile = NormalizeAdvancedKeyboardLanguageProfile(defaultSource);
    bool foundDefault = false;
    for (auto& profile : profiles) if (profile.at("language") == defaultProfile.at("language")) {
        profile = defaultProfile; foundDefault = true; break;
    }
    if (!foundDefault) {
        if (multiple && input.contains("languages")) throw std::invalid_argument("The default keyboard language must be enabled");
        // A migrated single-language record follows its new default without
        // accumulating every language previously selected in the inspector.
        if (profiles.size() <= 1) profiles.clear();
        profiles.push_back(defaultProfile);
    }
    result.update(defaultProfile);
    result["multiLanguage"] = multiple;
    result["languages"] = std::move(profiles);
    const auto threshold = input.find("autocorrectThreshold");
    if (threshold != input.end() && (!threshold->is_number() || !std::isfinite(threshold->get<double>()) || threshold->get<double>() < 0 || threshold->get<double>() > 1))
        throw std::invalid_argument("autocorrectThreshold must be between zero and one");
    result["autocorrectThreshold"] = input.value("autocorrectThreshold", 0.9);
    result["keyRadius"] = number("keyRadius", 6, 32767);
    result["keyBackground"] = 0xff000000u | (number("keyBackground", 0xffffffffu, UINT32_MAX) & 0xffffffu);
    result["keyForeground"] = 0xff000000u | (number("keyForeground", 0xff000000u, UINT32_MAX) & 0xffffffu);
    return result;
}
// Return only executable profiles. Inactive authoring choices stay in saved
// settings, but must not pull unused models or script fonts into an export.
inline nlohmann::json AdvancedKeyboardLanguageProfiles(const nlohmann::json& settings)
{
    const auto normalized = NormalizeAdvancedKeyboardSettings(settings);
    return normalized.at("multiLanguage").get<bool>() ? normalized.at("languages")
        : nlohmann::json::array({NormalizeAdvancedKeyboardLanguageProfile(normalized)});
}
}
