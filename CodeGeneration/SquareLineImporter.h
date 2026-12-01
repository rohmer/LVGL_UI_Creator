#pragma once
#include "../3rdParty/JSON/json.hpp"
#include <atomic>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

// SquareLine Studio 1.5/1.6 JSON conversion. No project code is executed and
// none of these functions alter the editor, input document, or source files.
namespace SquareLineImport {
using json = nlohmann::json;
struct Options {
    json metadata = json::object(); // .sll; overrides embedded .spj info fields
    json themes = json::object();   // Themes.slt (preserved as provenance)
};
struct Result {
    json project;
    std::vector<std::string> warnings;
    size_t objects = 0; // includes screen root objects
};
// Limits: 256 screens, 50,000 objects, 64 nested widgets, 128 JSON levels,
// 64 MiB per JSON file, 16 MiB per image, 64 MiB total encoded assets.
// Convert performs no filesystem access; Load embeds supported relative assets.
Result Convert(const json& source, const Options& options = {}, const std::atomic_bool* cancel = nullptr);
Result Load(const std::filesystem::path& source, const Options& options = {}, const std::atomic_bool* cancel = nullptr);
// Keeps destination settings, appends screens/resources, and rewrites imported
// references to avoid collisions. The returned project is a new document.
Result Append(const json& current, const Result& imported);
}
