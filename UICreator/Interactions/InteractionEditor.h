#pragma once
#include "../../3rdParty/JSON/json.hpp"
#include <functional>
#include <string>
class PropertyWindow;
namespace InteractionEditor {
void Open(PropertyWindow* properties, std::function<nlohmann::json()> document);
void Close();
// Commit pending valid drafts before saving the project; keep invalid edits visible.
bool ApplyPending();
bool HandleKey(int key, bool control, bool shift, bool alt);
bool BeforeAction(const std::string& action);
}
