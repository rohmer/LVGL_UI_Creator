#include <Serialization/ProjectTries.h>
#include <Serialization/AdvancedKeyboard.h>
#include <lv_advanced_keyboard_prediction.h>
#include "../../Runtime/include/lvgl_runtime.h"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <stdexcept>

using namespace Serialization;
namespace {
void Check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
const uint8_t kModel[] = {'N','G','T','R',3,0,0,0,4,0,0,0,0,0,0,0,0,2,0,2,'a',1,1,'a',1,1};
void Predict(lv_obj_t* keyboard)
{
    auto* predictor = lv_advanced_keyboard_get_predictor(keyboard);
    Check(predictor && lv_advanced_keyboard_predictor_node_count(predictor) == 4, "Custom trie predictor missing");
    lv_advanced_keyboard_suggestion_t words[3]{};
    const auto count = lv_advanced_keyboard_predictor_suggest_folded(predictor, "a", 1, nullptr, 0, nullptr, 0, words, 3);
    Check(count == 1 && words[0].length == 1 && words[0].text[0] == 'a', "Custom model prediction changed");
}
void MultilingualLifetime(lv_obj_t* screen)
{
    auto* legacy = AdvancedKeyboard::Create(screen); Check(legacy, "Cannot create legacy language fixture");
    Check(lv_advanced_keyboard_set_language(legacy, "fr-FR"), "Cannot change a legacy keyboard language directly");
    const auto legacySaved = AdvancedKeyboard::ToJSON(legacy).at("advancedKeyboard");
    Check(legacySaved["language"] == "fr-FR" && legacySaved["languages"][0]["language"] == "fr-FR",
        "A direct legacy language change left a stale migrated profile");
    auto* restored = AdvancedKeyboard::FromJSON({{"advancedKeyboard", legacySaved}});
    Check(restored && AdvancedKeyboard::ToJSON(restored).at("advancedKeyboard") == legacySaved,
        "Legacy keyboard settings changed after saving and reloading their migrated profile");
    lv_obj_delete(restored); lv_obj_delete(legacy);
    auto modelB = std::vector<uint8_t>(std::begin(kModel), std::end(kModel));
    modelB[20] = modelB[23] = 'b';
    auto modelC = modelB; modelC[20] = modelC[23] = 'c';
    std::string a, b, c;
    auto tries = ProjectTries::Import(nlohmann::json::array(), "English.ngtr", kModel, sizeof kModel, &a);
    tries = ProjectTries::Import(tries, "French.ngtr", modelB.data(), modelB.size(), &b);
    tries = ProjectTries::Import(tries, "Unused.ngtr", modelC.data(), modelC.size(), &c);
    const nlohmann::json settings = {{"language", "en-US"}, {"trieId", a}, {"multiLanguage", true},
        {"languages", {{{"language", "en-US"}, {"trieId", a}}, {{"language", "fr-FR"}, {"trieId", b}}}}};
    nlohmann::json source = {{"tries", tries}, {"obj", nlohmann::json::array({
        {{"base", nlohmann::json::object()}, {"advancedKeyboard", settings}}
    })}};
    auto pruned = source; ProjectTries::PruneUnused(pruned);
    Check(pruned["tries"].size() == 2, "An alternate language's trie was omitted or an unused model was retained");
    auto single = source; single["obj"][0]["advancedKeyboard"]["multiLanguage"] = false;
    ProjectTries::PruneUnused(single);
    Check(single["tries"].size() == 1 && single["tries"][0]["id"] == a, "Disabled multilingual choices pulled unused tries into the device export");

    auto* keyboard = AdvancedKeyboard::Create(screen); Check(keyboard, "Cannot create multilingual keyboard");
    auto* field = lv_textarea_create(screen);
    Check(lv_advanced_keyboard_set_textarea(keyboard, field), "Cannot bind multilingual target");
    lv_textarea_set_text(field, u8"Café unchanged"); lv_textarea_set_cursor_pos(field, 3);
    {
        auto catalog = ProjectTries::LoadOwned(source);
        { ProjectTries::Scope scope(catalog); AdvancedKeyboard::Apply(keyboard, settings); }
        catalog.reset(); // Alternate languages must retain their own immutable asset leases.
    }
    Check(lv_advanced_keyboard_get_language_profile_count(keyboard) == 2, "Runtime lost configured language profiles");
    for (unsigned pass = 0; pass < 100; ++pass) {
        const bool french = (pass % 2) == 0;
        Check(lv_advanced_keyboard_set_language(keyboard, french ? "fr-FR" : "en-US"), "A repeated language switch failed after catalog release");
        auto* predictor = lv_advanced_keyboard_get_predictor(keyboard);
        Check(predictor && lv_advanced_keyboard_predictor_contains_folded(predictor, french ? "b" : "a", 1) &&
            !lv_advanced_keyboard_predictor_contains_folded(predictor, french ? "a" : "b", 1), "Keyboard layout and active prediction model became mismatched");
        Check(lv_advanced_keyboard_get_textarea(keyboard) == field && lv_textarea_get_cursor_pos(field) == 3 &&
            std::strcmp(lv_textarea_get_text(field), u8"Café unchanged") == 0, "Language switching changed target text or the cursor");
    }
    Check(lv_advanced_keyboard_set_language(keyboard, "fr-FR"), "Cannot select French for a style edit");
    AdvancedKeyboard::Apply(keyboard, {{"keyRadius", 11}, {"spellcheck", true}});
    Check(std::strcmp(lv_advanced_keyboard_get_language(keyboard), "fr-FR") == 0, "An unrelated property edit reset the user's active language");
    const auto saved = AdvancedKeyboard::ToJSON(keyboard).at("advancedKeyboard");
    Check(saved["language"] == "en-US" && saved["trieId"] == a && saved["languages"].size() == 2,
        "Saving a runtime-selected language rewrote the authored startup language");
    auto invalid = saved; invalid["languages"][1]["trieId"] = "missing-model";
    bool rejected = false;
    try { AdvancedKeyboard::Apply(keyboard, invalid); } catch (const std::exception&) { rejected = true; }
    Check(rejected && std::strcmp(lv_advanced_keyboard_get_language(keyboard), "fr-FR") == 0 &&
        lv_advanced_keyboard_predictor_contains_folded(lv_advanced_keyboard_get_predictor(keyboard), "b", 1),
        "An invalid alternate trie replaced the current language or predictor");
    AdvancedKeyboard::Apply(keyboard, {{"language", "fr-FR"}});
    Check(AdvancedKeyboard::ToJSON(keyboard).at("advancedKeyboard").at("trieId") == b,
        "Changing the authored default reused the previous language's trie");
    AdvancedKeyboard::Apply(keyboard, {{"language", "en-US"}});
    Check(AdvancedKeyboard::ToJSON(keyboard).at("advancedKeyboard").at("trieId") == a,
        "Returning to an enabled default lost its configured trie");
    AdvancedKeyboard::Apply(keyboard, {{"multiLanguage", false}});
    Check(lv_advanced_keyboard_get_language_profile_count(keyboard) == 0 &&
        std::strcmp(lv_advanced_keyboard_get_language(keyboard), "en-US") == 0 &&
        lv_advanced_keyboard_predictor_contains_folded(lv_advanced_keyboard_get_predictor(keyboard), "a", 1),
        "Returning to single-language mode lost the default model's retained bytes");
    lv_obj_delete(keyboard); lv_obj_delete(field);
}
}
int main()
{
    try {
        std::string id, sameId;
        auto tries = ProjectTries::Import(nlohmann::json::array(), "C:\\private\\sample.ngtr", kModel, sizeof kModel, &id);
        Check(tries.size() == 1 && tries[0]["name"] == "sample.ngtr", "Import retained an external path");
        Check(tries[0].contains("indexData"), "Import did not retain its generated index");
        auto duplicate = ProjectTries::Import(tries, "Other name.ngtr", kModel, sizeof kModel, &sameId);
        Check(duplicate == tries && sameId == id, "Import did not deduplicate byte-identical models");
        nlohmann::json document = {{"formatVersion", 2}, {"lvglVersion", "9.6.0"}, {"runtimeTarget", "9.6"},
            {"canvas", {{"width", 640}, {"height", 400}}}, {"tries", tries},
            {"extra", nlohmann::json::binary({0,1,255})},
            {"obj", {{{"oid", 7}, {"par", -1}, {"base", nlohmann::json::object()},
                       {"advancedKeyboard", {{"trieId", id}, {"targetOid", -1}, {"autoFocus", false}}}}}}};
        const auto bytes = Protobuf::Encode(EntityKind::Project, "project", document);
        auto owned = Protobuf::Decode(bytes);
        Check(owned.data["tries"][0]["data"].is_binary() && owned.data["tries"][0]["indexData"].is_binary(), "Wire trie payloads were not binary");
        Check(ProjectTries::Normalize(owned.data.at("tries")) == tries, "Binary catalog did not round-trip to canonical authoring data");
        auto borrowed = Protobuf::DecodeBorrowedAssets(bytes.data(), bytes.size());
        Check(borrowed.borrowedAssets.size() == 2 && borrowed.data["extra"].is_binary(), "Borrow mode captured unrelated binary data");
        for (const auto& item : borrowed.borrowedAssets) {
            Check(item.second.data >= bytes.data() && item.second.size <= bytes.size() &&
                  size_t(item.second.data - bytes.data()) <= bytes.size() - item.second.size,
                  "Borrowed trie bytes were copied or escaped the input range");
        }
        auto forged = borrowed.data;
        bool rejected = false;
        try { ProjectTries::Load(forged); } catch (const std::exception&) { rejected = true; }
        Check(rejected, "Borrowed markers without their trusted span table were accepted");
        lv_init(); auto* display = lv_display_create(640, 400);
        Check(display, "Cannot create display");
        auto* previous = lv_screen_active();
        {
            auto catalog = ProjectTries::Load(borrowed.data, borrowed.borrowedAssets);
            Check(!borrowed.data.contains("tries"), "Bulk catalog stayed in screen metadata");
            auto* keyboard = lv_advanced_keyboard_create(previous); Check(keyboard, "Cannot create keyboard");
            { ProjectTries::Scope scope(catalog); ProjectTries::Attach(keyboard, id, true, 0.3); }
            catalog.reset(); Predict(keyboard);
            ProjectTries::Attach(keyboard, id, false, 0.4); Predict(keyboard);
            lv_obj_delete(keyboard);
        }
        {
            auto temporary = bytes;
            auto decoded = Protobuf::DecodeBorrowedAssets(temporary.data(), temporary.size());
            auto catalog = ProjectTries::LoadOwned(decoded.data, decoded.borrowedAssets);
            std::fill(temporary.begin(), temporary.end(), 0); temporary.clear(); temporary.shrink_to_fit();
            auto* keyboard = lv_advanced_keyboard_create(previous); Check(keyboard, "Cannot create owned trie keyboard");
            { ProjectTries::Scope scope(catalog); ProjectTries::Attach(keyboard, id); }
            catalog.reset(); Predict(keyboard); lv_obj_delete(keyboard);
        }
        for (int cycle = 0; cycle < 3; ++cycle) {
            auto temporary = bytes; lvgl_runtime_t* runtime = nullptr; char error[512]{};
            Check(lvgl_runtime_load_memory(temporary.data(), temporary.size(), nullptr, &runtime, error, sizeof error), error);
            std::fill(temporary.begin(), temporary.end(), 0); temporary.clear(); temporary.shrink_to_fit();
            Predict(lvgl_runtime_object(runtime, 0, 7));
            lvgl_runtime_destroy(runtime); Check(lv_screen_active() == previous, "Owned runtime did not restore the previous screen");
            Check(lvgl_runtime_load_memory_borrowed_assets(bytes.data(), bytes.size(), nullptr, &runtime, error, sizeof error), error);
            Predict(lvgl_runtime_object(runtime, 0, 7));
            lvgl_runtime_destroy(runtime); Check(lv_screen_active() == previous, "Borrowed runtime did not restore the previous screen");
        }
        MultilingualLifetime(previous);
        lv_display_delete(display); lv_deinit();
        std::cout << "Trie asset import/dedup, binary wire data, trusted flash borrowing, retained lifetimes and owned-input release passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
