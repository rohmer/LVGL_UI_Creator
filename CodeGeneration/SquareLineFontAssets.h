#pragma once
#include "../3rdParty/JSON/json.hpp"
#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

namespace SquareLineImport {
struct FontAsset {
    nlohmann::json font = nullptr;
    std::vector<std::string> warnings;
};
// Read a local SquareLine assets/fonts/ui_font_<alias>.fcfg as data and
// rasterize its OTF/TTF through the native converter. No output files, custom
// commands, C sources, or scripts are executed. A missing configuration returns
// a null font; malformed/unsafe configurations throw. Cancellation throws.
// Budgets: 256 KiB JSON, 16 MiB source font, 1..256 px, 1/2/4/8 bpp,
// 1024 selected characters and 16 Mi estimated raster pixels per font.
FontAsset LoadFontAsset(const std::filesystem::path& projectRoot,
                        const std::string& alias,
                        const std::atomic_bool* cancel = nullptr);
}
