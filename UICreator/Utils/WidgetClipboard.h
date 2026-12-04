#pragma once
#include "../../3rdParty/JSON/json.hpp"
#include <cstddef>
#include <string>
#include <vector>

namespace WidgetClipboard {
using json=nlohmann::json;
struct PasteResult {json document;std::vector<int> selected;};
// rootGeometry optionally contains screen-relative frames keyed by source ID;
// x/y exclude the widget's own translation. The editor supplies these for
// transformed/internal hosts. Resolved width/height freeze percentage sizing.
json Pack(const json& document,const std::vector<int>& roots,std::size_t sourceScreen,
          const json& rootGeometry=json::object());
std::string Encode(const json& payload);
json Decode(const std::string& text);
bool CanDecode(const std::string& text) noexcept;
// Only the caller can know whether the clipboard came from this same project.
// Cross-project copies get independent variables unless storage identity agrees.
PasteResult Paste(const json& document,const json& payload,std::size_t destinationScreen,
                  int offsetX=16,int offsetY=16,bool preserveExistingVariables=false);
}
