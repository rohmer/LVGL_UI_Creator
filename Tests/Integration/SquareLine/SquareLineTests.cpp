#include <SquareLineImporter.h>
#include <CCodeGenerator.h>
#include <MicroPythonCodeGenerator.h>
#include <XmlCodeGenerator.h>
#include <Serialization/Base64.h>
#include <Serialization/Project.h>
#include <Serialization/ProjectScreens.h>
#include <Serialization/RuntimeFeatures.h>
#include <Serialization/Xml.h>
#include <lvgl_runtime.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#define CHECK(value) do { if (!(value)) throw std::runtime_error(std::string("Line ") + std::to_string(__LINE__) + ": " #value); } while (0)
void SquareLineFontAssetRegression(const std::filesystem::path& sourceRoot);
namespace {
using json = nlohmann::json;
namespace fs = std::filesystem;
using Runtime = std::unique_ptr<lvgl_runtime_t, decltype(&lvgl_runtime_destroy)>;
fs::path Root() { return fs::u8path(UICREATOR_SQUARELINE_SOURCE_ROOT); }
fs::path Fixture(const char* version, const char* name) { return Root() / "Tests/Integration/SquareLine/fixtures" / version / name; }
std::string Read(const fs::path& path) {
    std::ifstream file(path, std::ios::binary); CHECK(file);
    return {std::istreambuf_iterator<char>(file), {}};
}
void Write(const fs::path& path, const std::string& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary); CHECK(file);
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size())); CHECK(file);
}
json Source15() { return json::parse(Read(Fixture("v15", "Dashboard.spj"))); }
json Source16() { return json::parse(Read(Fixture("v16", "Controls.spj"))); }
SquareLineImport::Options Options15() {
    SquareLineImport::Options options;
    options.metadata = json::parse(Read(Fixture("v15", "Dashboard.sll")));
    options.themes = json::parse(Read(Fixture("v15", "Themes.slt")));
    return options;
}
const json& Named(const json& objects, const std::string& name) {
    for (const auto& object : objects)
        if (object.at("base").value("name", std::string{}) == name) return object;
    throw std::runtime_error("Imported object is missing: " + name);
}
json& Guid(json& node, const std::string& guid) {
    if (node.value("guid", std::string{}) == guid) return node;
    if (node.contains("children")) for (auto& child : node["children"]) {
        try { return Guid(child, guid); } catch (const std::out_of_range&) {}
    }
    throw std::out_of_range("Source GUID is missing: " + guid);
}
json& Property(json& node, const std::string& name) {
    for (auto& property : node.at("properties")) if (property.value("strtype", std::string{}) == name) return property;
    throw std::out_of_range("Source property is missing: " + name);
}
const json& Styles(const json& object, lv_style_selector_t selector = 0) {
    for (const auto& style : object.at("base").at("nativeStyles"))
        if (style.at("selector").get<lv_style_selector_t>() == selector) return style.at("values");
    throw std::runtime_error("Native style selector is missing: " + std::to_string(selector));
}
template<class Action> void Reject(Action action) {
    bool rejected = false;
    try { action(); } catch (const std::exception&) { rejected = true; }
    CHECK(rejected);
}
bool Warns(const SquareLineImport::Result& result, const std::string& fragment) {
    return std::any_of(result.warnings.begin(), result.warnings.end(), [&](const std::string& warning) {
        return warning.find(fragment) != std::string::npos;
    });
}
void CheckDocument(const SquareLineImport::Result& result, bool completeObjectCount = true) {
    const auto& document = result.project;
    CHECK(document.at("screens").is_array() && !document.at("screens").empty());
    std::set<std::string> screens;
    size_t total = 0;
    for (size_t screenIndex = 0; screenIndex < document.at("screens").size(); ++screenIndex) {
        const auto& screen = document.at("screens")[screenIndex];
        CHECK(screens.insert(screen.at("id").get<std::string>()).second);
        CHECK(screen.at("canvas").at("width").get<int>() > 0 && screen.at("canvas").at("height").get<int>() > 0);
        std::set<int> ids;
        auto hierarchy = [&](const auto& self, const json& objects) -> void {
            for (const auto& object : objects) {
                CHECK(ids.insert(object.at("oid").get<int>()).second);
                const int parent = object.at("par");
                CHECK(parent == -1 || (ids.count(parent) && parent != object.at("oid").get<int>()));
                ++total;
                if (object.contains("tabview")) for (const auto& tab : object.at("tabview").at("tabs")) {
                    CHECK(ids.insert(tab.at("id").get<int>()).second); ++total;
                    self(self, tab.at("children"));
                }
            }
        };
        hierarchy(hierarchy, screen.at("obj"));
        for (const auto& object : screen.at("obj")) {
            const auto& base = object.at("base");
            for (const auto& action : base.value("events", json::array())) {
                const size_t targetScreen = action.value("targetScreen", screenIndex);
                if (action.value("action", std::string{}) == "navigate") CHECK(action.at("screen").get<size_t>() < document.at("screens").size());
                if (action.contains("targetOid") && action.at("targetOid").get<int>() >= 0) {
                    CHECK(targetScreen < document.at("screens").size());
                    bool target = false;
                    for (const auto& candidate : document.at("screens")[targetScreen].at("obj"))
                        if (candidate.at("oid") == action.at("targetOid")) target = true;
                    CHECK(target);
                }
            }
        }
    }
    if (completeObjectCount) CHECK(result.objects == total);
    CHECK(document.at("obj") == document.at("screens")[Serialization::ProjectScreens::Editing(document)].at("obj"));
}
struct Temporary {
    fs::path path;
    Temporary() : path(fs::temp_directory_path() / ("uicreator-squareline-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))) {
        CHECK(fs::create_directory(path));
    }
    ~Temporary() { std::error_code error; fs::remove_all(path, error); }
};
void Stage16(const fs::path& directory) {
    Write(directory / "Controls.spj", Read(Fixture("v16", "Controls.spj")));
    Write(directory / "Controls.sll", Read(Fixture("v16", "Controls.sll")));
    Write(directory / "Themes.slt", Read(Fixture("v16", "Themes.slt")));
    Write(directory / "project.info", Read(Fixture("v16", "project.info")));
    Write(directory / "assets/mark.png", Read(Root() / "Tests/Fixtures/Images/sample.png"));
}
int Id(const json& document, size_t screen, const std::string& name) { return Named(document.at("screens")[screen].at("obj"), name).at("oid"); }
const std::string MultilineLabel = "First\nSecond\rThird\tTab\\n literal \\ slash \\q";
json PlainPanelSource(const char* type) {
    auto source = Source15();
    auto& panel = Guid(source["root"], "GUID1010-1S1");
    panel["saved_objtypeKey"] = type;
    auto& properties = panel["properties"];
    properties.erase(std::remove_if(properties.begin(), properties.end(), [](const json& property) {
        return property.value("strtype", std::string{}) == "PANEL/Style_main";
    }), properties.end());
    Property(Guid(source["root"], "GUID1011-1S1"), "LABEL/Text")["strval"] = R"(First\nSecond\rThird\tTab\\n literal \\ slash \q)";
    return source;
}

void Mapping() {
    const auto source = Source15(); const auto options = Options15();
    const auto before = source.dump();
    const auto result = SquareLineImport::Convert(source, options);
    CHECK(source.dump() == before); CheckDocument(result);
    const auto& document = result.project;
    CHECK(document.at("screens").size() == 2);
    CHECK(document.at("screens")[0].at("name") == "Home" && document.at("screens")[1].at("name") == "Details");
    CHECK(document.at("canvas").at("width") == 320 && document.at("canvas").at("height") == 240);
    const auto& objects = document.at("screens")[0].at("obj");
    const auto& home = Named(objects, "Home"); const auto& card = Named(objects, "Card");
    const auto& heading = Named(objects, "Heading"); const auto& button = Named(objects, "OpenDetails");
    CHECK(home.at("par") == -1 && home.at("base").at("coords").at("x") == 0);
    CHECK(card.at("par") == home.at("oid") && heading.at("par") == card.at("oid") && button.at("par") == card.at("oid"));
    CHECK(card.at("base").at("coords").at("x") == 12 && card.at("base").at("coords").at("y") == 16);
    CHECK(heading.at("base").at("coords").at("x") == 8 && heading.at("base").at("coords").at("y") == 6);
    CHECK(heading.at("text") == "Ready & connected — café");
    CHECK(heading.at("longmode") == 1); // Serialized mode 1 wraps at the authored width.
    CHECK(Styles(home).at("bg_color") == 0x122233);
    CHECK(Styles(home).at("pad_row") == 0 && Styles(home).at("pad_column") == 0);
    CHECK(Styles(card).at("bg_color") == 0x284664 && Styles(card).at("bg_opa") == 128);
    CHECK(Styles(card).at("radius") == 9 && Styles(card).at("border_width") == 2);
    CHECK(Styles(card).at("border_color") == 0xf0f5fa);
    CHECK(Styles(heading).at("text_color") == 0xfff0dc);
    CHECK(Styles(heading).at("text_letter_space") == 1 && Styles(heading).at("text_line_space") == 3);
    CHECK(document.at("fonts").size() == 1 && Styles(heading).at("text_font").at("projectFont") == document.at("fonts")[0].at("id"));
    const auto& slider = Named(objects, "Volume");
    CHECK(slider.at("slider").at("min") == -20 && slider.at("slider").at("max") == 80);
    CHECK(slider.at("slider").at("value") == 37 && slider.at("slider").at("leftValue") == 10);
    CHECK(slider.at("slider").at("mode") == int(LV_SLIDER_MODE_RANGE));
    CHECK(Styles(slider, LV_PART_INDICATOR).at("bg_color") == 0x0ab464);
    const auto& knob = Styles(slider, LV_PART_KNOB | LV_STATE_CHECKED | LV_STATE_PRESSED);
    CHECK(knob.at("bg_color") == 0xfaa014 && knob.at("pad_top") == 3 && knob.at("pad_right") == 6);
    const auto& entry = Named(objects, "Entry").at("textarea");
    CHECK(entry.at("text") == "Bonjour" && entry.at("placeholder") == "Your name");
    CHECK(entry.at("oneLine") == true && entry.at("maxLength") == 24);
    const auto& keyboard = Named(objects, "EntryKeyboard");
    CHECK(keyboard.at("keyboard").at("mode") == int(LV_KEYBOARD_MODE_NUMBER));
    CHECK(keyboard.at("base").at("hidden") == true);
    // A standard keyboard target must either work or be called out explicitly;
    // silently binding it to a different input is never an acceptable import.
    CHECK(keyboard.at("keyboard").contains("targetOid") || Warns(result, "Target_textarea"));
    const auto& events = button.at("base").at("events"); CHECK(events.size() == 2);
    CHECK(events[0].at("event") == "clicked" && events[0].at("action") == "hide");
    CHECK(events[0].at("targetScreen") == 1 && events[0].at("targetOid") == Id(document, 1, "Status"));
    CHECK(events[1].at("action") == "navigate" && events[1].at("screen") == 1);
    for(const auto* type : {"PANEL", "CONTAINER"}) {
        const auto plain = SquareLineImport::Convert(PlainPanelSource(type), options); CheckDocument(plain);
        const auto& style = Styles(Named(plain.project.at("obj"), "Card"));
        CHECK(style.at("bg_opa") == 0 && style.at("border_width") == 0 && style.at("radius") == 0 && style.at("shadow_width") == 0);
        for(const auto* edge : {"pad_top", "pad_bottom", "pad_left", "pad_right", "pad_row", "pad_column"}) CHECK(style.at(edge) == 0);
        CHECK(Named(plain.project.at("obj"), "Heading").at("text") == MultilineLabel);
        auto themedOptions = options; themedOptions.metadata["theme_simplified"] = false;
        const auto themed = SquareLineImport::Convert(PlainPanelSource(type), themedOptions);
        const auto& themedStyle = Styles(Named(themed.project.at("obj"), "Card"));
        for(const auto* key : {"bg_opa", "border_width", "radius", "shadow_width", "pad_top", "pad_bottom", "pad_left", "pad_right", "pad_row", "pad_column"}) CHECK(!themedStyle.contains(key));
        const auto& themedScreenStyle = Styles(Named(themed.project.at("obj"), "Home"));
        CHECK(!themedScreenStyle.contains("pad_row") && !themedScreenStyle.contains("pad_column"));
        CHECK(themed.project.at("squareLine").at("metadata").at("theme_simplified") == false);
        CHECK(Warns(themed, "theme styling"));
    }
    auto padded = source;
    auto& authored = Property(Guid(padded["root"], "GUID1010-1S1"), "PANEL/Style_main")["childs"][0]["childs"];
    for(auto& property : authored) if(property.at("strtype") == "_style/Padding") property["intarray"] = {3,5,7,9};
    authored.push_back({{"strtype","_style/Shadow_params"},{"intarray",{4,1}}});
    authored.push_back({{"strtype","_style/Padding_RowCol"},{"intarray",{5,11}}});
    const auto preserved = SquareLineImport::Convert(padded, options);
    const auto& authoredStyle = Styles(Named(preserved.project.at("obj"), "Card"));
    CHECK(authoredStyle.at("bg_opa") == 128 && authoredStyle.at("border_width") == 2 && authoredStyle.at("radius") == 9);
    CHECK(authoredStyle.at("pad_top") == 3 && authoredStyle.at("pad_bottom") == 5 && authoredStyle.at("pad_left") == 7 && authoredStyle.at("pad_right") == 9);
    CHECK(authoredStyle.at("shadow_width") == 4 && authoredStyle.at("shadow_spread") == 1);
    CHECK(authoredStyle.at("pad_row") == 5 && authoredStyle.at("pad_column") == 11);
}

void Formats() {
    const auto result = SquareLineImport::Convert(Source16()); CheckDocument(result);
    CHECK(result.project.at("canvas").at("width") == 480 && result.project.at("canvas").at("height") == 320);
    const auto& objects = result.project.at("obj");
    CHECK(Named(objects, "Form").at("par") == Named(objects, "Controls").at("oid"));
    CHECK(Styles(Named(objects, "Form")).at("layout") == int(LV_LAYOUT_FLEX));
    CHECK(Styles(Named(objects, "Form")).at("flex_flow") == int(LV_FLEX_FLOW_COLUMN));
    CHECK(Styles(Named(objects, "Form")).at("flex_main_place") == int(LV_FLEX_ALIGN_CENTER));
    CHECK(Styles(Named(objects, "Form")).at("flex_cross_place") == int(LV_FLEX_ALIGN_END));
    CHECK(Named(objects, "Consent").at("cb").at("text") == "Receive alerts");
    CHECK(Styles(Named(objects, "Consent"), LV_PART_INDICATOR | LV_STATE_CHECKED).at("bg_color") == 0x506ec8);
    const auto& dropdown = Named(objects, "Region").at("dropdown");
    CHECK(dropdown.at("options") == "North\nEast\nWest" && dropdown.at("text") == "Choose region");
    CHECK(dropdown.at("direction") == int(LV_DIR_TOP));
    const auto& roller = Named(objects, "Hour").at("roller");
    CHECK(roller.at("selected") == 2 && roller.at("options") == "08\n09\n10\n11" && roller.at("mode") == int(LV_ROLLER_MODE_INFINITE));
    const auto& arc = Named(objects, "Temperature").at("arc");
    CHECK(arc.at("min") == -10 && arc.at("max") == 50 && arc.at("value") == 23);
    CHECK(arc.at("rotation") == 90 && arc.at("mode") == int(LV_ARC_MODE_REVERSE));
    CHECK(arc.at("angle").at("start") == 135 && arc.at("angle").at("end") == 45);
    const auto& arcStyle = Styles(Named(objects, "Temperature"), LV_PART_INDICATOR);
    CHECK(arcStyle.at("arc_width") == 7 && arcStyle.at("arc_rounded") == 1);
    const auto& bar = Named(objects, "Progress").at("bar");
    CHECK(bar.at("range").at("min") == 10 && bar.at("range").at("max") == 150);
    CHECK(bar.at("value") == 72 && bar.at("startValue") == 25 && bar.at("mode") == int(LV_BAR_MODE_RANGE));
    const auto& spinbox = Named(objects, "Amount").at("spinbox");
    CHECK(spinbox.at("min") == -500 && spinbox.at("max") == 2500 && spinbox.at("step") == 5 && spinbox.at("value") == 125);
    CHECK(spinbox.at("digits") == 4 && spinbox.at("decimalPlaces") == 2);
    const auto& calendar = Named(objects, "Date").at("cal");
    CHECK(calendar.at("today").at("day") == 29 && calendar.at("today").at("month") == 2 && calendar.at("today").at("year") == 2024);
    CHECK(Named(objects, "Logo").at("img").at("innerAlign") == int(LV_IMAGE_ALIGN_CENTER));
    auto tiledSource = Source16();
    Guid(tiledSource["root"], "GUID2020-1S1")["properties"].push_back({{"strtype","IMAGE/Inner_align"},{"strval","TILE"}});
    const auto tiled = SquareLineImport::Convert(tiledSource);
    CHECK(Named(tiled.project.at("obj"), "Logo").at("img").at("innerAlign") == int(LV_IMAGE_ALIGN_TILE));
    CHECK(!Warns(tiled, "Inner_align"));
    auto assetEscapes = Source16();
    const std::string assetPath = R"(assets\new\tile.png)";
    Property(Guid(assetEscapes["root"], "GUID2020-1S1"), "IMAGE/Asset")["strval"] = assetPath;
    const auto unchangedPath = SquareLineImport::Convert(assetEscapes);
    CHECK(Named(unchangedPath.project.at("obj"), "Logo").at("base").at("squareLine").at("asset") == assetPath);
    const auto& events = Named(objects, "Consent").at("base").at("events");
    CHECK(events.size() == 1 && events[0].at("event") == "value_changed" && events[0].at("action") == "toggle");
    CHECK(events[0].at("targetOid") == Named(objects, "Logo").at("oid"));
    auto metadata = Options15(); metadata.metadata["width"] = 640; metadata.metadata["height"] = 360;
    const auto overridden = SquareLineImport::Convert(Source16(), metadata);
    CHECK(overridden.project.at("canvas").at("width") == 640 && overridden.project.at("canvas").at("height") == 360);
}

void StyleStates() {
    const auto original = Read(Fixture("v163", "SparseStyles.spj"));
    const auto source = json::parse(original);
    const auto result = SquareLineImport::Convert(source); CheckDocument(result);
    CHECK(source.dump() == json::parse(original).dump());
    CHECK(result.project.at("screens").size() == 2 && result.objects == 6);
    const auto& overview = result.project.at("screens")[0].at("obj");
    const auto& preferences = result.project.at("screens")[1].at("obj");
    const auto& button = Named(overview, "Continue");
    CHECK(Styles(Named(overview, "Overview")).at("bg_color") == 0x101820);
    CHECK(Styles(button).at("bg_color") == 0x23558c && Styles(button).at("radius") == 11);
    CHECK(Styles(button, LV_STATE_PRESSED).at("bg_color") == 0x0d3465);
    CHECK(Styles(button, LV_STATE_PRESSED).at("border_width") == 3);
    CHECK(Styles(Named(overview, "Title")).at("text_color") == 0xf1e3c5);
    CHECK(Styles(Named(preferences, "Alerts"), LV_PART_INDICATOR | LV_STATE_CHECKED).at("bg_color") == 0x31976f);
    CHECK(button.at("base").at("nativeStyles").size() == 2);
    CHECK(Named(preferences, "Alerts").at("base").at("nativeStyles").size() == 2);
    CHECK(Named(preferences, "InheritedTitle").at("base").at("nativeStyles").size() == 1);
    for(const auto& screen : result.project.at("screens")) for(const auto& object : screen.at("obj"))
        for(const auto& style : object.at("base").at("nativeStyles")) CHECK(!style.at("values").empty());

    // An inherited state without local overrides must have the same effect as
    // leaving that state out altogether, including style order and selectors.
    auto authoredOnly = source;
    size_t inherited = 0;
    const auto removeInherited = [&](const auto& self, json& node) -> void {
        for(auto& property : node.at("properties")) {
            if(property.value("strtype", std::string{}).find("/Style_") == std::string::npos) continue;
            auto& states = property.at("childs");
            states.erase(std::remove_if(states.begin(), states.end(), [&](const json& state) {
                const bool omitted = state.value("strtype", std::string{}) == "_style/StyleState" && !state.contains("childs");
                if(omitted) ++inherited;
                return omitted;
            }), states.end());
        }
        if(node.contains("children")) for(auto& child : node["children"]) self(self, child);
    };
    removeInherited(removeInherited, authoredOnly.at("root"));
    CHECK(inherited == 15);
    const auto expected = SquareLineImport::Convert(authoredOnly);
    CHECK(result.project == expected.project && result.warnings == expected.warnings);

    Temporary temporary;
    const auto metadata = Read(Fixture("v163", "SparseStyles.sll"));
    Write(temporary.path / "SparseStyles.spj", original);
    Write(temporary.path / "SparseStyles.sll", metadata);
    for(const auto& path : {temporary.path / "SparseStyles.spj", temporary.path / "SparseStyles.sll", temporary.path}) {
        const auto loaded = SquareLineImport::Load(path); CheckDocument(loaded);
        CHECK(loaded.project == result.project && loaded.warnings == result.warnings);
    }
    CHECK(Read(temporary.path / "SparseStyles.spj") == original);
    CHECK(Read(temporary.path / "SparseStyles.sll") == metadata);

    // Omission is a valid inheritance marker; explicitly authored non-arrays
    // remain invalid, even when their JSON value happens to be empty.
    for(const auto& invalid : {json(nullptr), json::object(), json{{"bad", 1}}, json(""), json("invalid"), json(false), json(0)}) {
        auto malformed = source;
        auto& state = Property(Guid(malformed["root"], "GUID3010-1S1"), "BUTTON/Style_main")["childs"][1];
        CHECK(!state.contains("childs"));
        state["childs"] = invalid;
        bool rejected = false;
        try { SquareLineImport::Convert(malformed); }
        catch(const std::invalid_argument& error) {
            CHECK(std::string(error.what()).find("style properties must be an array") != std::string::npos);
            rejected = true;
        }
        CHECK(rejected);
    }
}

void Assets() {
    Temporary temporary; Stage16(temporary.path);
    const auto projectPath = temporary.path / "Controls.spj";
    const auto original = Read(projectPath);
    const auto result = SquareLineImport::Load(projectPath); CheckDocument(result);
    CHECK(Read(projectPath) == original);
    CHECK(result.project.at("images").size() == 1);
    const auto& image = result.project.at("images")[0];
    CHECK(base64_decode(image.at("image").at("sourceData").get<std::string>()) == Read(temporary.path / "assets/mark.png"));
    const auto& logo = Named(result.project.at("obj"), "Logo");
    CHECK(logo.at("img").at("asset").at("projectImage") == image.at("id"));
    // Every accepted entry point resolves its companion metadata and assets
    // against the project directory, independently of the process directory.
    const auto viaMetadata = SquareLineImport::Load(temporary.path / "Controls.sll");
    const auto viaFolder = SquareLineImport::Load(temporary.path);
    CHECK(viaMetadata.project == result.project && viaFolder.project == result.project);
    Write(temporary.path / "Controls.json", original);
    CHECK(SquareLineImport::Load(temporary.path / "Controls.json").project == result.project);
    auto metadata = json::parse(Read(temporary.path / "Controls.sll")); metadata["width"] = 512; metadata["height"] = 384;
    Write(temporary.path / "Controls.sll", metadata.dump());
    const auto resized = SquareLineImport::Load(projectPath);
    CHECK(resized.project.at("canvas").at("width") == 512 && resized.project.at("canvas").at("height") == 384);
    Write(temporary.path / "Themes.slt", "{ malformed theme");
    Reject([&] { SquareLineImport::Load(projectPath); });
    Write(temporary.path / "Themes.slt", Read(Fixture("v16", "Themes.slt")));
    Write(temporary.path / "Other.spj", Source15().dump());
    Reject([&] { SquareLineImport::Load(temporary.path); }); // An ambiguous folder cannot choose an arbitrary project.
}

void Malformed() {
    for (const auto& invalid : {json(nullptr), json::array(), json::object(), json{{"root", nullptr}}})
        Reject([&] { SquareLineImport::Convert(invalid); });
    auto source = Source15(); source["root"]["children"] = "screens"; Reject([&] { SquareLineImport::Convert(source); });
    source = Source15(); source["root"]["children"][1]["guid"] = source["root"]["children"][0]["guid"];
    Reject([&] { SquareLineImport::Convert(source); });
    source = Source15(); Property(Guid(source["root"], "GUID1010-1S1"), "OBJECT/Size")["intarray"] = {"wide", 88};
    Reject([&] { SquareLineImport::Convert(source); });
    source = Source15(); Property(Guid(source["root"], "GUID1011-1S1"), "LABEL/Text")["strval"] = std::string("Bad\0text", 8);
    Reject([&] { SquareLineImport::Convert(source); });
    source = Source15(); source["root"]["children"][0]["children"][0]["properties"] = json::object();
    Reject([&] { SquareLineImport::Convert(source); });
    auto options = Options15(); options.metadata["width"] = -1; Reject([&] { SquareLineImport::Convert(Source15(), options); });
    options.metadata["width"] = 0; Reject([&] { SquareLineImport::Convert(Source15(), options); });
    options.metadata["width"] = "wide"; Reject([&] { SquareLineImport::Convert(Source15(), options); });
    std::atomic_bool canceled{true};
    Reject([&] { SquareLineImport::Convert(Source15(), Options15(), &canceled); });
    Reject([&] { SquareLineImport::Load(Fixture("v15", "Dashboard.spj"), {}, &canceled); });
}

void Fonts() {
    const auto builtin = SquareLineImport::Convert(Source15(), Options15());
    const auto& font = builtin.project.at("fonts").at(0).at("font"); CHECK(!font.empty());
    Temporary temporary;
    Write(temporary.path / "Dashboard.sll", Read(Fixture("v15", "Dashboard.sll")));
    Write(temporary.path / "Themes.slt", Read(Fixture("v15", "Themes.slt")));
    Write(temporary.path / "assets/heading.json", json{{"font", font}}.dump());
    auto source = Source15();
    auto& textFont = Property(Guid(source["root"], "GUID1011-1S1"), "LABEL/Style_main")["childs"][0]["childs"][1];
    textFont["strval"] = "assets/heading.json";
    Write(temporary.path / "Dashboard.spj", source.dump());
    const auto imported = SquareLineImport::Load(temporary.path / "Dashboard.spj");
    CHECK(imported.project.at("fonts").size() == 1 && imported.project.at("fonts")[0].at("font") == font);
    CHECK(Styles(Named(imported.project.at("obj"), "Heading")).at("text_font").at("projectFont") == imported.project.at("fonts")[0].at("id"));
    auto truncated = font; truncated["dsc"]["bitmap"] = "";
    Write(temporary.path / "assets/heading.json", json{{"font", truncated}}.dump());
    Reject([&] { SquareLineImport::Load(temporary.path / "Dashboard.spj"); });
    auto invalidGlyph = font; invalidGlyph["dsc"]["GlyphDsc"][1]["bitmapIdx"] = 2147483647;
    Write(temporary.path / "assets/heading.json", json{{"font", invalidGlyph}}.dump());
    Reject([&] { SquareLineImport::Load(temporary.path / "Dashboard.spj"); });
    auto invalidMap = font; invalidMap["dsc"]["cmaps"][0]["glyphIDstart"] = 65535;
    Write(temporary.path / "assets/heading.json", json{{"font", invalidMap}}.dump());
    Reject([&] { SquareLineImport::Load(temporary.path / "Dashboard.spj"); });
    Write(temporary.path / "assets/heading.json", "{ not a valid font");
    Reject([&] { SquareLineImport::Load(temporary.path / "Dashboard.spj"); });
    textFont["strval"] = "../outside.json"; Write(temporary.path / "Dashboard.spj", source.dump());
    Reject([&] { SquareLineImport::Load(temporary.path / "Dashboard.spj"); });
    textFont["strval"] = "custom_font.c"; Write(temporary.path / "Dashboard.spj", source.dump());
    Write(temporary.path / "custom_font.c", "#error This imported source must never be compiled or executed\n");
    const auto fallback = SquareLineImport::Load(temporary.path / "Dashboard.spj");
    CHECK(Warns(fallback, "custom_font.c") && !fallback.project.at("fonts").empty());
}

void Limits() {
    auto source = Source15(); auto& screens = source["root"]["children"];
    const auto screen = screens[0]; screens = json::array();
    for (int i = 0; i < 257; ++i) { auto copy = screen; copy["guid"] = "screen-" + std::to_string(i); copy["children"] = json::array(); screens.push_back(std::move(copy)); }
    Reject([&] { SquareLineImport::Convert(source); });
    json leaf = {{"guid", "leaf"}, {"saved_objtypeKey", "PANEL"}, {"properties", json::array()}, {"children", json::array()}};
    for (int depth = 0; depth < 66; ++depth)
        leaf = {{"guid", "nested-" + std::to_string(depth)}, {"saved_objtypeKey", "PANEL"}, {"properties", json::array()}, {"children", json::array({leaf})}};
    source = Source15(); source["root"]["children"][0]["children"] = json::array({leaf});
    Reject([&] { SquareLineImport::Convert(source); });
    source = Source15(); auto& objects = source["root"]["children"][0]["children"]; objects = json::array();
    for (int i = 0; i < 50001; ++i) objects.push_back({{"guid", "object-" + std::to_string(i)}, {"saved_objtypeKey", "PANEL"}, {"properties", json::array()}, {"children", json::array()}});
    Reject([&] { SquareLineImport::Convert(source); });
    Temporary temporary;
    Write(temporary.path / "large.spj", "{}"); fs::resize_file(temporary.path / "large.spj", 64u * 1024u * 1024u + 1u);
    Reject([&] { SquareLineImport::Load(temporary.path / "large.spj"); });
}

void Paths() {
    Temporary temporary; Stage16(temporary.path / "project");
    const auto project = temporary.path / "project/Controls.spj";
    Write(temporary.path / "outside.png", Read(Root() / "Tests/Fixtures/Images/sample.png"));
    for (const auto& path : {std::string("../outside.png"), std::string("assets/../../outside.png"),
             std::string("assets\\..\\..\\outside.png"), std::string("https://example.invalid/image.png"),
             std::string("file:///outside.png"), std::string("C:/outside.png"), (temporary.path / "outside.png").u8string()}) {
        auto source = Source16(); Property(Guid(source["root"], "GUID2020-1S1"), "IMAGE/Asset")["strval"] = path;
        Write(project, source.dump()); Reject([&] { SquareLineImport::Load(project); });
    }
    auto source = Source16(); Property(Guid(source["root"], "GUID2020-1S1"), "IMAGE/Asset")["strval"] = "assets/missing.png";
    Write(project, source.dump()); const auto missing = SquareLineImport::Load(project);
    CHECK(!missing.warnings.empty() && missing.project.at("images").empty());
    Write(project, Source16().dump()); Write(temporary.path / "project/assets/mark.png", "not a PNG image");
    Reject([&] { SquareLineImport::Load(project); });
    fs::resize_file(temporary.path / "project/assets/mark.png", 16u * 1024u * 1024u + 1u);
    Reject([&] { SquareLineImport::Load(project); });
    // A path inside assets may still escape through a symlink. Windows may
    // disallow creating one; POSIX CI must exercise the real containment check.
    std::error_code error; fs::remove(temporary.path / "project/assets/mark.png", error);
    fs::create_symlink(temporary.path / "outside.png", temporary.path / "project/assets/mark.png", error);
    if (!error) { Reject([&] { SquareLineImport::Load(project); }); fs::remove(temporary.path / "project/assets/mark.png"); }
    else std::cout << "Symlink creation unavailable: " << error.message() << '\n';
    CHECK(Read(temporary.path / "outside.png") == Read(Root() / "Tests/Fixtures/Images/sample.png"));
    Stage16(temporary.path / "project");
    auto metadata = json::parse(Read(temporary.path / "project/Controls.sll")); metadata["name"] = "../outside.spj";
    Write(temporary.path / "project/Controls.sll", metadata.dump()); Write(temporary.path / "outside.spj", Source15().dump());
    Reject([&] { SquareLineImport::Load(temporary.path / "project/Controls.sll"); });
}

void Warnings() {
    auto source = Source15(); auto& button = Guid(source["root"], "GUID1012-1S1");
    button["properties"].push_back({{"strtype", "_event/EventHandler"}, {"strval", "CLICKED"}, {"InheritedType", 4},
        {"childs", json::array({{{"strtype", "_event/action"}, {"strval", "CALL FUNCTION"},
            {"childs", json::array({{{"strtype", "CALL FUNCTION/Function_name"}, {"strval", "DoNotExecuteImportedCode"}},
                {{"strtype", "CALL FUNCTION/CallC"}, {"strval", "system(\"DoNotExecuteImportedCode\");"}}})}}})}});
    button["properties"].push_back({{"strtype", "BUTTON/Unrecognized_future_option"}, {"strval", "value"}, {"InheritedType", 10}});
    auto unknown = Guid(source["root"], "GUID1010-1S1"); unknown["guid"] = "unknown-widget"; unknown["saved_objtypeKey"] = "FUTURE_GAUGE";
    unknown["children"] = json::array({{{"guid", "future-caption"}, {"saved_objtypeKey", "LABEL"}, {"children", json::array()},
        {"properties", json::array({{{"strtype", "OBJECT/Name"}, {"strval", "Future caption"}},
            {{"strtype", "LABEL/Text"}, {"strval", "Keep editable descendants"}}})}}});
    source["root"]["children"][0]["children"].push_back(std::move(unknown));
    const auto result = SquareLineImport::Convert(source, Options15()); CheckDocument(result);
    CHECK(Warns(result, "CALL FUNCTION") && Warns(result, "FUTURE_GAUGE") && Warns(result, "Unrecognized_future_option"));
    CHECK(result.project.dump().find("DoNotExecuteImportedCode") == std::string::npos);
    CHECK(Named(result.project.at("obj"), "OpenDetails").at("base").at("events").size() == 2);
    const auto& futureCaption = Named(result.project.at("obj"), "Future caption");
    CHECK(futureCaption.at("text") == "Keep editable descendants");
    bool hasContainer = false;
    for (const auto& object : result.project.at("obj"))
        if (object.at("oid") == futureCaption.at("par") && object.at("base").at("squareLine").at("guid") == "unknown-widget") hasContainer = true;
    CHECK(hasContainer);
    auto broken = Source15(); auto& event = Property(Guid(broken["root"], "GUID1012-1S1"), "_event/EventHandler");
    event["childs"][1]["childs"][0]["strval"] = "missing-target";
    const auto unresolved = SquareLineImport::Convert(broken, Options15());
    CHECK(!unresolved.warnings.empty());
    CHECK(Named(unresolved.project.at("obj"), "OpenDetails").at("base").at("events").size() == 1);
    // Disabled source events remain disabled; conditional/code-only handlers
    // must not turn into unconditional runtime actions.
    auto disabled = Source15(); Property(Guid(disabled["root"], "GUID1012-1S1"), "_event/EventHandler")["disabled"] = true;
    const auto disabledResult = SquareLineImport::Convert(disabled, Options15());
    CHECK(Named(disabledResult.project.at("obj"), "OpenDetails").at("base").value("events", json::array()).empty());
    auto conditional = Source15();
    Property(Guid(conditional["root"], "GUID1012-1S1"), "_event/EventHandler")["childs"].push_back(
        {{"strtype", "_custom/condition_C"}, {"strval", "source_code_condition()"}, {"InheritedType", 10}});
    const auto conditionalResult = SquareLineImport::Convert(conditional, Options15());
    CHECK(!conditionalResult.warnings.empty());
    CHECK(Named(conditionalResult.project.at("obj"), "OpenDetails").at("base").value("events", json::array()).empty());

    // Timing cannot be reproduced exactly by an immediate action, but the
    // supported destination must remain usable with an explicit review note.
    auto delayed = Source15();
    auto& navigation = Property(Guid(delayed["root"], "GUID1012-1S1"), "_event/EventHandler")["childs"][2];
    CHECK(navigation.at("strval") == "CHANGE SCREEN");
    navigation["childs"].push_back({{"strtype","CHANGE SCREEN/Delay"},{"integer",75}});
    for(auto& parameter : navigation["childs"]) {
        if(parameter.at("strtype") == "CHANGE SCREEN/Speed") parameter["integer"] = 250;
        if(parameter.at("strtype") == "CHANGE SCREEN/Fade_mode") parameter["strval"] = "OVER_LEFT";
    }
    const auto delayedResult = SquareLineImport::Convert(delayed, Options15());
    const auto& actions = Named(delayedResult.project.at("obj"), "OpenDetails").at("base").at("events");
    CHECK(actions.size() == 2 && actions[0].at("action") == "hide");
    CHECK(actions[1].at("action") == "navigate" && actions[1].at("screen") == 1);
    CHECK(Warns(delayedResult, "imported as immediate navigation") && Warns(delayedResult, "per-event screen transitions"));
    for(const auto& timing : {json(-1), json("custom_delay()")}) {
        auto invalid = delayed;
        auto& parameter = Property(Guid(invalid["root"], "GUID1012-1S1"), "_event/EventHandler")["childs"][2]["childs"].back();
        CHECK(parameter.at("strtype") == "CHANGE SCREEN/Delay");
        parameter.erase("integer");
        if(timing.is_string()) parameter["strval"] = timing;
        else parameter["integer"] = timing;
        const auto ignored = SquareLineImport::Convert(invalid, Options15());
        const auto& kept = Named(ignored.project.at("obj"), "OpenDetails").at("base").at("events");
        CHECK(kept.size() == 1 && kept[0].at("action") == "hide");
        CHECK(Warns(ignored, timing.is_string() ? "expression-valued timing" : "negative timing"));
        CHECK(ignored.project.dump().find("custom_delay()") == std::string::npos);
    }
}

void Append() {
    const auto first = SquareLineImport::Load(Fixture("v15", "Dashboard.spj"));
    auto current = first.project;
    current["variables"] = {{{"var", {{"name", "retained_count"}, {"dataType", 1}, {"default", 7}, {"value", {3, 7}}, {"history", 2},
        {"bindings", {{{"screen", 0}, {"oid", Id(current, 0, "Heading")}, {"property", "/text"}, {"direction", "to-widget"}}}}}}}};
    current["projectKeyboard"] = {{"enabled", false}, {"language", "fr"}};
    const auto original = current;
    const auto appended = SquareLineImport::Append(current, first); CheckDocument(appended, false);
    CHECK(appended.objects == first.objects); // Review count describes the added objects.
    CHECK(current == original && first.project.at("screens").size() == 2);
    CHECK(appended.project.at("screens").size() == 4 && appended.project.at("variables") == current.at("variables"));
    CHECK(appended.project.at("projectKeyboard") == current.at("projectKeyboard"));
    CHECK(appended.project.at("screens")[0] == current.at("screens")[0] && appended.project.at("screens")[1] == current.at("screens")[1]);
    const auto& actions = Named(appended.project.at("screens")[2].at("obj"), "OpenDetails").at("base").at("events");
    CHECK(actions[0].at("targetScreen") == 3 && actions[0].at("targetOid") == Id(appended.project, 3, "Status"));
    CHECK(actions[1].at("screen") == 3);
    Temporary temporary; Stage16(temporary.path);
    const auto imported = SquareLineImport::Load(temporary.path);
    auto resourceCollision = imported.project;
    auto& existing = resourceCollision["images"][0];
    const auto jpeg = Read(Root() / "Tests/Fixtures/Images/sample.jpg");
    existing["image"]["sourceData"] = base64_encode(reinterpret_cast<const unsigned char*>(jpeg.data()), static_cast<unsigned int>(jpeg.size()));
    const auto originalImageId = existing.at("id");
    const auto merged = SquareLineImport::Append(resourceCollision, imported); CheckDocument(merged, false);
    CHECK(merged.objects == imported.objects);
    CHECK(merged.project.at("images").size() == 2);
    const auto& oldLogo = Named(merged.project.at("screens")[0].at("obj"), "Logo");
    const auto& newLogo = Named(merged.project.at("screens")[1].at("obj"), "Logo");
    CHECK(oldLogo.at("img").at("asset").at("projectImage") == originalImageId);
    CHECK(newLogo.at("img").at("asset").at("projectImage") != originalImageId);
    CHECK(merged.project.at("images")[0].at("name") != merged.project.at("images")[1].at("name"));
    const auto repeated = SquareLineImport::Append(merged.project, imported);
    CHECK(repeated.project.at("screens").size() == 3 && repeated.project.at("images").size() == 2);
    auto full = current; for (int i = 2; i < 256; ++i) Serialization::ProjectScreens::Add(full, "Existing " + std::to_string(i));
    Reject([&] { SquareLineImport::Append(full, first); });
}

struct Display {
    lv_display_t* value = nullptr;
    std::vector<uint32_t> pixels = std::vector<uint32_t>(640 * 480);
    Display() {
        value = lv_display_create(640, 480); CHECK(value);
        lv_display_set_color_format(value, LV_COLOR_FORMAT_XRGB8888);
        lv_display_set_buffers(value, pixels.data(), nullptr, static_cast<uint32_t>(pixels.size() * sizeof(uint32_t)), LV_DISPLAY_RENDER_MODE_DIRECT);
        lv_display_set_flush_cb(value, [](lv_display_t* display, const lv_area_t*, uint8_t*) { lv_display_flush_ready(display); });
    }
    ~Display() { lv_display_delete(value); }
};
Runtime LoadBytes(const void* bytes, size_t count) {
    lvgl_runtime_t* runtime = nullptr; char error[1024]{};
    if (!lvgl_runtime_load_memory(bytes, count, nullptr, &runtime, error, sizeof error)) throw std::runtime_error(error);
    CHECK(runtime); return Runtime(runtime, lvgl_runtime_destroy);
}
void Geometry() {
    // Size flags contain independent unit nibbles, not boolean bit flags.
    // Original geometry-only records isolate those units from image/font IO.
    const auto node = [](const char* guid, const char* type, const char* name, int width, int height, int flags) {
        return json{{"guid",guid},{"saved_objtypeKey",type},{"children",json::array()},
            {"properties",json::array({
                {{"strtype","OBJECT/Name"},{"strval",name}},
                {{"strtype","OBJECT/Size"},{"intarray",{width,height}},{"flags",flags}},
                {{"strtype","OBJECT/Scrollable"},{"strval","False"}},
                {{"strtype",std::string(type)+"/Style_main"},{"childs",json::array({
                    {{"strtype","_style/StyleState"},{"strval","DEFAULT"},{"childs",json::array({
                        {{"strtype","_style/Padding"},{"intarray",{0,0,0,0}}},
                        {{"strtype","_style/Padding_RowCol"},{"intarray",{0,0}}},
                        {{"strtype","_style/Border width"},{"integer",0}},
                        {{"strtype","_style/Text_Spacing"},{"intarray",{0,0}}}
                    })}}
                })}}
            })}};
    };
    const auto label = [&](const char* guid, const char* name, int width, int height, int flags) {
        auto value=node(guid,"LABEL",name,width,height,flags);
        value["properties"].push_back({{"strtype","LABEL/Text"},{"strval","One line"}});
        return value;
    };
    const auto layout = [](json& parent, int flow) {
        parent["properties"].push_back({{"strtype","OBJECT/Layout_type"},{"LayoutType",1},{"Flow",flow},
            {"Wrap",false},{"Reversed",false},{"MainAlignment",0},{"CrossAlignment",0},{"TrackAlignment",0}});
    };
    auto screen=node("GUID4001-1S1","SCREEN","Geometry",640,480,0x11);screen["isPage"]=true;
    auto plain=node("GUID4010-1S1","CONTAINER","Plain",200,120,0x11);
    plain["children"].push_back(label("GUID4011-1S1","PercentWidth",50,22,0x12));
    plain["children"][0]["properties"].push_back({{"strtype","OBJECT/Position"},{"intarray",{15,25}},{"flags",0x22}});
    plain["children"].push_back(label("GUID4012-1S1","PercentBoth",25,40,0x22));
    plain["children"].push_back(label("GUID4013-1S1","PercentContent",60,97,0x32));
    auto row=node("GUID4020-1S1","CONTAINER","Row",240,60,0x11);layout(row,0);
    row["children"].push_back(label("GUID4021-1S1","FixedWidth",40,20,0x11));
    row["children"].push_back(label("GUID4022-1S1","RowGrow",2,93,0x36));
    auto column=node("GUID4030-1S1","CONTAINER","Column",100,160,0x11);layout(column,1);
    column["children"].push_back(label("GUID4031-1S1","FixedHeight",100,30,0x11));
    column["children"].push_back(label("GUID4032-1S1","ColumnGrow",50,3,0x62));
    screen["children"]={plain,row,column,label("GUID4040-1S1","PixelsWithUpperFlags",73,27,0x10011)};
    const json source={{"info",{{"width",640},{"height",480},{"editor_version","1.6.3"},{"lvgl_version","9.3.0"}}},
        {"root",{{"guid","GUID4000-1S1"},{"saved_objtypeKey","STARTEVENTS"},{"properties",json::array()},{"children",json::array({screen})}}}};
    const auto result=SquareLineImport::Convert(source);CheckDocument(result);
    const auto& document=result.project;const auto& objects=document.at("obj");
    const auto& percentWidth=Named(objects,"PercentWidth");
    CHECK(percentWidth.at("base").at("coords").at("width")==50 && percentWidth.at("base").at("coords").at("height")==22);
    CHECK(percentWidth.at("base").at("coords").at("x")==15 && percentWidth.at("base").at("coords").at("y")==25);
    CHECK(Styles(percentWidth).at("width")==static_cast<int>(LV_PCT(50)) && !Styles(percentWidth).contains("height"));
    CHECK(Styles(percentWidth).at("x")==static_cast<int>(LV_PCT(15)) && Styles(percentWidth).at("y")==static_cast<int>(LV_PCT(25)));
    const auto& percentBoth=Named(objects,"PercentBoth");
    CHECK(Styles(percentBoth).at("width")==static_cast<int>(LV_PCT(25)) && Styles(percentBoth).at("height")==static_cast<int>(LV_PCT(40)));
    const auto& percentContent=Named(objects,"PercentContent");
    CHECK(Styles(percentContent).at("width")==static_cast<int>(LV_PCT(60)) && Styles(percentContent).at("height")==static_cast<int>(LV_SIZE_CONTENT));
    const auto& rowGrow=Named(objects,"RowGrow");
    CHECK(rowGrow.at("base").at("coords").at("width")==2 && rowGrow.at("base").at("coords").at("height")==93);
    CHECK(Styles(rowGrow).at("width")==0 && Styles(rowGrow).at("height")==static_cast<int>(LV_SIZE_CONTENT) && Styles(rowGrow).at("flex_grow")==2);
    const auto& columnGrow=Named(objects,"ColumnGrow");
    CHECK(columnGrow.at("base").at("coords").at("width")==50 && columnGrow.at("base").at("coords").at("height")==3);
    CHECK(Styles(columnGrow).at("width")==static_cast<int>(LV_PCT(50)) && Styles(columnGrow).at("height")==0 && Styles(columnGrow).at("flex_grow")==3);
    const auto& pixels=Named(objects,"PixelsWithUpperFlags");
    CHECK(pixels.at("base").at("coords").at("width")==73 && pixels.at("base").at("coords").at("height")==27);
    CHECK(!Styles(pixels).contains("width") && !Styles(pixels).contains("height") && !Styles(pixels).contains("flex_grow"));

    const auto checkNative=[&](const auto& object) {
        lv_obj_update_layout(lv_screen_active());
        CHECK(lv_obj_get_content_width(object("Plain"))==200 && lv_obj_get_content_height(object("Plain"))==120);
        CHECK(lv_obj_get_width(object("PercentWidth"))==100 && lv_obj_get_height(object("PercentWidth"))==22);
        CHECK(lv_obj_get_x(object("PercentWidth"))==30 && lv_obj_get_y(object("PercentWidth"))==30);
        CHECK(lv_obj_get_width(object("PercentBoth"))==50 && lv_obj_get_height(object("PercentBoth"))==48);
        CHECK(lv_obj_get_width(object("PercentContent"))==120);
        CHECK(lv_obj_get_height(object("PercentContent"))==lv_font_get_line_height(lv_obj_get_style_text_font(object("PercentContent"),LV_PART_MAIN)));
        CHECK(lv_obj_get_style_flex_flow(object("Row"),LV_PART_MAIN)==LV_FLEX_FLOW_ROW);
        CHECK(lv_obj_get_style_flex_grow(object("RowGrow"),LV_PART_MAIN)==2);
        CHECK(lv_obj_get_width(object("FixedWidth"))==40 && lv_obj_get_width(object("RowGrow"))==200);
        CHECK(lv_obj_get_height(object("RowGrow"))==lv_font_get_line_height(lv_obj_get_style_text_font(object("RowGrow"),LV_PART_MAIN)));
        CHECK(lv_obj_get_style_flex_flow(object("Column"),LV_PART_MAIN)==LV_FLEX_FLOW_COLUMN);
        CHECK(lv_obj_get_style_flex_grow(object("ColumnGrow"),LV_PART_MAIN)==3);
        CHECK(lv_obj_get_height(object("FixedHeight"))==30 && lv_obj_get_height(object("ColumnGrow"))==130);
        CHECK(lv_obj_get_width(object("ColumnGrow"))==50);
        CHECK(lv_obj_get_width(object("PixelsWithUpperFlags"))==73 && lv_obj_get_height(object("PixelsWithUpperFlags"))==27);
    };
    Display display;
    {
        auto loaded=Serialization::Project::FromJSON(document);
        checkNative([&](const char* name){return loaded.objects.at(size_t(Id(document,0,name)));});
        std::vector<lv_obj_t*> roots;
        for(auto* object:loaded.objects)if(lv_obj_get_parent(object)==lv_screen_active())roots.push_back(object);
        for(auto* object:roots)lv_obj_delete(object);
    }
    const auto bytes=Serialization::Protobuf::Encode(Serialization::EntityKind::Project,"project",document);
    CHECK(Serialization::Protobuf::Decode(bytes).data==document);
    auto runtime=LoadBytes(bytes.data(),bytes.size());
    checkNative([&](const char* name){auto* object=lvgl_runtime_object(runtime.get(),0,Id(document,0,name));CHECK(object);return object;});
}
void Native() {
    Display display; const auto document = SquareLineImport::Load(Fixture("v15", "Dashboard.spj")).project;
    auto loaded = Serialization::Project::FromJSON(document);
    CHECK(loaded.objects.size() == document.at("obj").size());
    auto* slider = loaded.objects.at(size_t(Id(document, 0, "Volume")));
    CHECK(lv_obj_has_class(slider, &lv_slider_class) && lv_slider_get_value(slider) == 37 && lv_slider_get_left_value(slider) == 10);
    auto* heading = loaded.objects.at(size_t(Id(document, 0, "Heading")));
    CHECK(lv_obj_has_class(heading, &lv_label_class) && std::string(lv_label_get_text(heading)) == "Ready & connected — café");
    lv_obj_update_layout(lv_screen_active());
    CHECK(lv_obj_get_width(heading) == 260 && lv_obj_get_height(heading) == 25);
    CHECK(lv_color_to_u32(lv_obj_get_style_bg_color(slider, LV_PART_INDICATOR)) == lv_color_to_u32(lv_color_hex(0x0ab464)));
    auto* card = loaded.objects.at(size_t(Id(document, 0, "Card")));
    CHECK(lv_obj_get_style_bg_opa(card, LV_PART_MAIN) == 128 && lv_obj_get_style_border_width(card, LV_PART_MAIN) == 2);
    CHECK(lv_obj_get_style_radius(card, LV_PART_MAIN) == 9 && lv_color_to_u32(lv_obj_get_style_bg_color(card, LV_PART_MAIN)) == lv_color_to_u32(lv_color_hex(0x284664)));
    const auto saved = Serialization::Project::ToJSON(loaded.objects, lv_screen_active(), loaded.variables, 320, 240, loaded.fonts, loaded.images, loaded.tries);
    CHECK(Named(saved.at("obj"), "Heading").at("text") == "Ready & connected — café");
    CHECK(Named(saved.at("obj"), "Volume").at("slider").at("value") == 37);
    std::vector<lv_obj_t*> roots;
    for (auto* object : loaded.objects) if (lv_obj_get_parent(object) == lv_screen_active()) roots.push_back(object);
    for (auto* object : roots) lv_obj_delete(object);
    for(const auto* type : {"PANEL", "CONTAINER"}) {
        const auto plain = SquareLineImport::Convert(PlainPanelSource(type), Options15()).project;
        auto native = Serialization::Project::FromJSON(plain);
        auto* panel = native.objects.at(size_t(Id(plain, 0, "Card")));
        auto* label = native.objects.at(size_t(Id(plain, 0, "Heading")));
        CHECK(lv_obj_get_style_bg_opa(panel, LV_PART_MAIN) == LV_OPA_TRANSP);
        CHECK(lv_obj_get_style_border_width(panel, LV_PART_MAIN) == 0 && lv_obj_get_style_radius(panel, LV_PART_MAIN) == 0);
        CHECK(lv_obj_get_style_shadow_width(panel, LV_PART_MAIN) == 0);
        CHECK(lv_obj_get_style_pad_top(panel, LV_PART_MAIN) == 0 && lv_obj_get_style_pad_bottom(panel, LV_PART_MAIN) == 0);
        CHECK(lv_obj_get_style_pad_left(panel, LV_PART_MAIN) == 0 && lv_obj_get_style_pad_right(panel, LV_PART_MAIN) == 0);
        CHECK(lv_obj_get_style_pad_row(panel, LV_PART_MAIN) == 0 && lv_obj_get_style_pad_column(panel, LV_PART_MAIN) == 0);
        CHECK(std::string(lv_label_get_text(label)) == MultilineLabel);
        std::vector<lv_obj_t*> panelRoots;
        for(auto* object : native.objects) if(lv_obj_get_parent(object) == lv_screen_active()) panelRoots.push_back(object);
        for(auto* object : panelRoots) lv_obj_delete(object);
    }
    const auto bytes = Serialization::Protobuf::Encode(Serialization::EntityKind::Project, "project", document);
    CHECK(Serialization::Protobuf::Decode(bytes).data == document);
    auto runtime = LoadBytes(bytes.data(), bytes.size());
    CHECK(lvgl_runtime_screen_count(runtime.get()) == 2 && lvgl_runtime_active_screen(runtime.get()) == 0);
    auto* status = lvgl_runtime_object(runtime.get(), 1, Id(document, 1, "Status")); CHECK(status && !lv_obj_is_hidden(status));
    auto* button = lvgl_runtime_object(runtime.get(), 0, Id(document, 0, "OpenDetails")); CHECK(button);
    const auto fontId = document.at("fonts")[0].at("id").get<std::string>();
    const auto* font = lvgl_runtime_font(runtime.get(), fontId.c_str()); CHECK(font && font->line_height > 0);
    auto* runtimeHeading = lvgl_runtime_object(runtime.get(), 0, Id(document, 0, "Heading"));
    CHECK(runtimeHeading && lv_obj_get_style_text_font(runtimeHeading, LV_PART_MAIN) == font);
    lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
    CHECK(lv_obj_is_hidden(status) && lvgl_runtime_active_screen(runtime.get()) == 1);
    CHECK(lvgl_runtime_error(runtime.get()) == nullptr || std::string(lvgl_runtime_error(runtime.get())).empty());
}

void ExportDocument(const SquareLineImport::Result& result, const fs::path& output, bool fixtureAssertions, bool completeObjectCount = true, bool includeMicroPython = true) {
    CheckDocument(result, completeObjectCount); fs::create_directories(output); Display display;
    Write(output / "imported.json", result.project.dump(2));
    Write(output / "warnings.json", json(result.warnings).dump(2));
    CHECK(json::parse(Read(output / "warnings.json")) == json(result.warnings));
    const auto saved = json::parse(Read(output / "imported.json")); CHECK(saved == result.project);
    const auto bytes = Serialization::Protobuf::Encode(Serialization::EntityKind::Project, "project", saved);
    CHECK(Serialization::Protobuf::Decode(bytes).data == saved);
    Write(output / "imported.pb", std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    {
        auto runtime = LoadBytes(bytes.data(), bytes.size());
        CHECK(lvgl_runtime_screen_count(runtime.get()) == saved.at("screens").size());
        for (size_t screen = 0; screen < saved.at("screens").size(); ++screen) {
            CHECK(lvgl_runtime_show_screen(runtime.get(), screen));
            for (const auto& object : saved.at("screens")[screen].at("obj"))
                CHECK(lvgl_runtime_object(runtime.get(), screen, object.at("oid").get<int>()));
        }
        lv_refr_now(display.value);
    }
#if LVSERIAL_USE_XML
    const auto xml = Serialization::Xml::Encode(Serialization::EntityKind::Project, "project", saved);
    CHECK(Serialization::Xml::Decode(xml).data == saved);
    { auto runtime = LoadBytes(xml.data(), xml.size()); CHECK(lvgl_runtime_screen_count(runtime.get()) == saved.at("screens").size()); }
    XmlCodeGenerator xmlGenerator; CHECK(xmlGenerator.LoadProject(saved));
    if (!xmlGenerator.ExportProject((output / "imported.xml").u8string())) throw std::runtime_error(xmlGenerator.GetLastError());
#endif
    CCodeGenerator c; CHECK(c.LoadProject(saved));
    if (!c.ExportProject((output / "c").u8string())) throw std::runtime_error(c.GetLastError());
    CHECK(fs::file_size(output / "c/ui.c") > 0);
    if (fixtureAssertions) {
        CHECK(Read(output / "c/ui.c").find("Ready & connected") != std::string::npos);
        CHECK(Read(output / "c/ui.c").find("lv_slider_set_range") != std::string::npos);
    }
    if (includeMicroPython) {
        MicroPythonCodeGenerator python; CHECK(python.LoadProject(saved));
        if (!python.ExportProject((output / "micropython").u8string())) throw std::runtime_error(python.GetLastError());
        CHECK(fs::file_size(output / "micropython/ui.py") > 0);
        if (fixtureAssertions) {
            const auto pythonDocument = json::parse(Read(output / "micropython/ui.json"));
            CHECK(pythonDocument.at("screens").size() == 3);
            CHECK(Named(pythonDocument.at("screens")[0].at("obj"), "Heading").at("text") == "Ready & connected — café");
            CHECK(Read(output / "micropython/ui.py").find("ui.json") != std::string::npos);
        }
    }
    std::cout << result.objects << " editable objects in " << saved.at("screens").size() << " screens; " << result.warnings.size() << " review warnings\n";
}
void Exports(const fs::path& output) {
    Temporary temporary; Stage16(temporary.path);
    const auto first = SquareLineImport::Load(Fixture("v15", "Dashboard.spj"));
    const auto result = SquareLineImport::Append(first.project, SquareLineImport::Load(temporary.path));
    ExportDocument(result, output, true, false);
}
}
int main(int argc, char** argv) {
    try {
        CHECK(argc >= 2); lv_init(); const std::string test = argv[1];
        if (test == "mapping") Mapping(); else if (test == "formats") Formats(); else if (test == "stylestates") StyleStates();
        else if (test == "assets") Assets(); else if (test == "fonts") Fonts();
        else if (test == "fontassets") SquareLineFontAssetRegression(Root()); else if (test == "malformed") Malformed();
        else if (test == "limits") Limits(); else if (test == "paths") Paths();
        else if (test == "warnings") Warnings(); else if (test == "append") Append();
        else if (test == "native") Native(); else if (test == "geometry") Geometry();
        else if (test == "exports" && argc == 3) Exports(fs::u8path(argv[2]));
        else if (test == "external" && argc == 4) ExportDocument(SquareLineImport::Load(fs::u8path(argv[2])), fs::u8path(argv[3]), false);
        else if (test == "external-native" && argc == 4) ExportDocument(SquareLineImport::Load(fs::u8path(argv[2])), fs::u8path(argv[3]), false, true, false);
        else throw std::invalid_argument("Unknown SquareLine test case or arguments");
        lv_deinit(); std::cout << "SquareLine " << test << " checks passed\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
