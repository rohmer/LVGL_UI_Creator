#pragma once
#include "LVVariable.h"

namespace Serialization
{
    // Settings are carried by normal project variables so multiple widgets and
    // screens share one typed value, including in exported/runtime projects.
    class PersistentSettings
    {
    public:
        struct PropertyChoice
        {
            std::string path, label;
            bool readable = false;
            std::vector<std::string> types;
        };

        // Fills optional defaults, preserves extension fields, and rejects
        // malformed/unsupported ESP-OS keys, types, stores, and save policies.
        static nlohmann::json Normalize(const nlohmann::json& config);
        static VariableType Type(const std::string& settingType);
        static bool Contains(const VariableData& variable);
        static void Validate(const VariableData& variable);
        static std::vector<PropertyChoice> Properties(const nlohmann::json& widget);
        static VariableData MakeVariable(const nlohmann::json& widget, size_t screen,
            int objectId, const std::string& property, const nlohmann::json& config,
            VariableBindingDirection direction, const std::string& name);
    };
}
