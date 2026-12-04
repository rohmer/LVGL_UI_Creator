#include "Clipboard.h"
#include "EditorInputTest.h"
#include "NativeProjectDialogTest.h"
#include "../../../UICreator/Windows/UI.h"
#include "../../../UICreator/Utils/EditorWindow.h"
#include "../../../UICreator/Utils/EditorFocus.h"
#include "../../../UICreator/Utils/SdlSimulator.h"
#include "../../../UICreator/Utils/WidgetClipboard.h"
#include <Serialization/Base64.h>
#include <Serialization/LVFont.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>

namespace {
namespace Input = EditorInputTest;
namespace fs = std::filesystem;
constexpr const char* WidgetMime = "application/x-panelforge-widgets+json";
std::string WidgetText()
{
    size_t size = 0; void* data = SDL_GetClipboardData(WidgetMime, &size);
    if (data) { std::string text(static_cast<const char*>(data), size); SDL_free(data); if (!text.empty() && !text.back()) text.pop_back(); return text; }
    char* value = SDL_GetClipboardText(); if (!value) return {};
    std::string text = value; SDL_free(value); return text;
}
struct ClipboardRestore {
    std::string text, widgets;
    ClipboardRestore() {
        char* value = SDL_GetClipboardText(); if (value) { text = value; SDL_free(value); }
        if (SDL_HasClipboardData(WidgetMime)) widgets = WidgetText();
    }
    ~ClipboardRestore() {
        if (widgets.empty()) { SDL_SetClipboardText(text.c_str()); return; }
        auto* saved = new std::string(std::move(widgets)); const char* types[] = {WidgetMime};
        if (!SDL_SetClipboardData([](void* data, const char*, size_t* size)->const void* {
            auto* text = static_cast<std::string*>(data); *size = text->size(); return text->data();
        }, [](void* data) { delete static_cast<std::string*>(data); }, saved, types, 1)) SDL_ClearClipboardData();
    }
};
std::string ClipboardText()
{
    char* value = SDL_GetClipboardText(); Input::Require(value, "Cannot read the SDL clipboard");
    std::string text = value; SDL_free(value); return text;
}
void ClipboardText(const std::string& text) { Input::Require(SDL_SetClipboardText(text.c_str()), "Cannot prepare clipboard fixture"); }
void Key(SdlSimulator& simulator, char key)
{
    const auto scan = key == 'c' ? SDL_SCANCODE_C : key == 'x' ? SDL_SCANCODE_X : key == 'v' ? SDL_SCANCODE_V : SDL_SCANCODE_A;
    Input::Key(static_cast<SDL_Keycode>(key), scan, simulator, SDL_KMOD_CTRL);
}
json Widget(int id, const char* name, int x, int y, int width, int height, int parent = -1)
{
    return {{"oid", id}, {"par", parent}, {"base", {{"name", name}, {"drag", true}, {"click", true},
        {"coords", {{"x", x}, {"y", y}, {"width", width}, {"height", height}}}}}};
}
json Fixture()
{
    auto panel = Widget(0, "Panel", 20, 20, 320, 220);
    panel["base"]["events"] = json::array({{{"event", "clicked"}, {"action", "hide"}, {"targetOid", 2}}});
    auto slider = Widget(1, "Level", 15, 20, 150, 24, 0); slider["slider"] = {{"value", 7}};
    slider["base"]["events"] = json::array({{{"event", "value_changed"}, {"action", "set_variable"}, {"variable", "level"}, {"value", 9}}});
    auto label = Widget(2, "Readout", 15, 65, 170, 34, 0); label["text"] = "7";
    label["base"]["events"] = json::array({{{"event", "clicked"}, {"action", "hide"}, {"targetOid", 4}}});
    auto image = Widget(3, "Picture", 210, 30, 48, 48, 0); image["img"] = {{"srcType", 2}, {"sym", LV_SYMBOL_IMAGE}};
    auto action = Widget(4, "External action", 360, 30, 100, 36); action["button"] = {{"text", "Outside"}};
    auto other = Widget(5, "External readout", 360, 90, 100, 36); other["text"] = "Outside";
    auto entry = Widget(6, "Entry", 360, 150, 100, 44); entry["textarea"] = {{"text", "Edit"}, {"oneLine", true}};
    return {{"formatVersion", 2}, {"canvas", {{"width", 480}, {"height", 320}}},
        {"obj", json::array({panel, slider, label, image, action, other, entry})},
        {"variables", json::array({{{"var", {{"name", "level"}, {"dataType", 1}, {"default", 7}, {"history", 1},
            {"bindings", json::array({{{"screen", 0}, {"oid", 1}, {"property", "/slider/value"}, {"direction", "two-way"}},
                {{"screen", 0}, {"oid", 2}, {"property", "/text"}, {"direction", "to-widget"}},
                {{"screen", 0}, {"oid", 5}, {"property", "/text"}, {"direction", "to-widget"}}})}}}}})}};
}
lv_obj_t* Surface()
{
    auto* frame = Input::WindowFromTitle("Simulator [Size:480x320]"); Input::Require(frame, "Clipboard canvas is missing");
    return lv_obj_get_child(EditorWindow::Content(frame), 0);
}
PropertyWindow* Properties()
{
    auto* first = lv_obj_get_child(Surface(), 0);
    auto* data = first ? static_cast<ObjectUserData*>(lv_obj_get_user_data(first)) : nullptr;
    Input::Require(data && data->toolTray, "Clipboard fixture has no authored widgets"); return data->toolTray->GetPropertyWindow();
}
lv_obj_t* Object(int id) { return Properties()->GetObjectTree()->GetObjects().at(id); }
const json& Record(const json& document, int id)
{
    for (const auto& record : document.at("obj")) if (record.at("oid") == id) return record;
    throw std::runtime_error("Clipboard object ID was not restored");
}
const json& FindClipboardVariable(const json& document, const std::string& name)
{
    for (const auto& record : document.at("variables")) if (record.at("var").at("name") == name) return record.at("var");
    throw std::runtime_error("Clipboard variable is missing: " + name);
}
const json& Asset(const json& document, const char* catalog, const std::string& id)
{
    for (const auto& record : document.at(catalog)) if (record.at("id") == id) return record;
    throw std::runtime_error("Clipboard asset reference is missing");
}
json Image(const char* name)
{
    const auto path = fs::path(__FILE__).parent_path().parent_path().parent_path() / "Fixtures" / "Images" / name;
    std::ifstream file(path, std::ios::binary); Input::Require(bool(file), "Clipboard image source fixture is missing");
    const std::string bytes((std::istreambuf_iterator<char>(file)), {});
    return {{"name", name}, {"sourceData", base64_encode(reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size())}};
}
json Source(UI& editor, SdlSimulator& simulator)
{
    editor.MenuAction("new"); editor.ApplyDocument(Fixture());
    auto* properties = Properties(); auto font = Serialization::LVFont::ToJSON(*LV_FONT_DEFAULT);
    const auto fontId = properties->Fonts().Add("Clipboard body", font); properties->Fonts().Apply(Object(2), fontId);
    font["lineHeight"] = font.at("lineHeight").get<int>() + 2; properties->Fonts().Add("Unused font", font);
    const auto imageId = properties->Images().Add("Clipboard picture", Image("sample.png")); properties->Images().Apply(Object(3), imageId);
    properties->Images().Add("Unused image", Image("sample.gif"));
    // Raw document installation queues the textarea's caret scroll. Let the
    // normal editor frames settle before establishing a saved clean baseline.
    Input::Drain(simulator);
    const auto directory = fs::absolute("clipboard-editor-tests"); fs::create_directories(directory);
    NativeProjectDialogTest::Picker picker; picker.Select(directory / "source.json"); editor.MenuAction("save-as"); picker.Check();
    const auto beforeSelection = editor.ProjectDocument();
    editor.SelectObjectIds({0, 1}); Input::Drain(simulator);
    if (editor.Dirty()) {
        json saved; { std::ifstream file(directory / "source.json"); if (file) file >> saved; }
        const auto actual = editor.ProjectDocument();
        std::cerr << "Clipboard source saved/current difference: " << json::diff(saved, actual).dump(2)
            << "\nClipboard source selection difference: " << json::diff(beforeSelection, actual).dump(2) << std::endl;
        { std::ofstream file(directory / "source-actual.json"); file << actual.dump(2); }
    }
    Input::Require(!editor.Dirty(), "Clipboard source fixture did not save cleanly"); return editor.ProjectDocument();
}
void Unique(const json& document)
{
    std::set<int> ids; std::set<std::string> names;
    for (const auto& object : document.at("obj"))
        Input::Require(ids.insert(object.at("oid").get<int>()).second && names.insert(object.at("base").at("name").get<std::string>()).second,
            "Clipboard paste reused an existing widget ID or name");
}
struct Children { int slider = -1, label = -1, image = -1; };
Children Clone(const json& document, int root)
{
    Input::Require(Record(document, root).at("par") == -1, "Pasted selection root remained tied to the source parent");
    Children children; size_t count = 0;
    for (const auto& child : document.at("obj")) if (child.value("par", -1) == root) {
        ++count; const auto id = child.at("oid").get<int>();
        if (child.contains("slider")) children.slider = id;
        if (child.contains("text")) children.label = id;
        if (child.contains("img")) children.image = id;
    }
    Input::Require(count == 3 && children.slider >= 0 && children.label >= 0 && children.image >= 0,
        "Pasting a selected parent/child duplicated or lost part of its subtree");
    Input::Require(Record(document, root).at("base").at("events")[0].at("targetOid") == children.label,
        "Pasted internal widget action was not remapped");
    Input::Require(Record(document, children.label).at("base").value("events", json::array()).empty(),
        "Pasted subtree retained an action targeting an unrelated source widget");
    Unique(document); return children;
}
int PastedRoot(UI& editor)
{
    const auto ids = editor.SelectedObjectIds(); Input::Require(ids.size() == 1, "Paste did not select the new root exactly once"); return ids[0];
}
void History(UI& editor, const json& before, const json& after)
{
    const bool undone = editor.Undo(); const auto restored = editor.ProjectDocument();
    if (restored != before) std::cerr << "Clipboard Undo difference: " << json::diff(before, restored).dump(2) << std::endl;
    Input::Require(after != before && undone && restored == before, "Clipboard edit did not Undo in one exact step");
    Input::Require(editor.Redo() && editor.ProjectDocument() == after, "Clipboard edit did not Redo exactly");
}
void CheckBindings(const json& document, const std::string& name, size_t screen, const Children& children)
{
    const auto& variable = FindClipboardVariable(document, name); bool slider = false, label = false;
    for (const auto& binding : variable.at("bindings")) if (binding.value("screen", size_t(0)) == screen) {
        slider |= binding.at("oid") == children.slider && binding.at("property") == "/slider/value";
        label |= binding.at("oid") == children.label && binding.at("property") == "/text";
    }
    Input::Require(slider && label, "Clipboard paste lost the shared variable's widget bindings");
    Input::Require(Record(document, children.slider).at("base").at("events")[0].at("variable") == name,
        "Pasted action retained a different variable name");
}
}

void CheckWidgetClipboard(UI& editor, SdlSimulator& simulator)
{
    ClipboardRestore restore;
    std::cout << "Clipboard: real Copy/Paste, subtree identities and history" << std::endl;
    auto source = Source(editor, simulator); const auto history = editor.HistoryLogicalBytes();
    Input::Require(editor.CanClipboardAction("copy") && editor.CanClipboardAction("cut"), "Selected canvas widgets cannot be copied or cut");
    Key(simulator, 'c'); const auto text = WidgetText();
    Input::Require(SDL_HasClipboardData(WidgetMime) && WidgetClipboard::CanDecode(text) && editor.ProjectDocument() == source && !editor.Dirty() && editor.HistoryLogicalBytes() == history,
        "Copy did not create a portable widget payload without editing the project");
    Input::Require(editor.CanClipboardAction("paste"), "Copied widget payload did not enable Paste");
    Key(simulator, 'v'); auto pasted = editor.ProjectDocument(); const int firstRoot = PastedRoot(editor);
    Input::Require(pasted.at("obj").size() == source.at("obj").size() + 4 && firstRoot >= int(source.at("obj").size()), "Paste did not allocate fresh widget IDs");
    auto children = Clone(pasted, firstRoot); CheckBindings(pasted, "level", 0, children);
    Input::Require(FindClipboardVariable(pasted, "level").at("bindings").size() == 5 && pasted.at("fonts") == source.at("fonts") && pasted.at("images") == source.at("images"),
        "Same-project paste duplicated catalogs or lost existing variable connections");
    History(editor, source, pasted);
    editor.SelectObjectIds({0}); Key(simulator, 'v'); auto repeated = editor.ProjectDocument();
    Input::Require(repeated.at("obj").size() == pasted.at("obj").size() + 4 && PastedRoot(editor) != firstRoot, "Repeated Paste reused existing widgets");
    Clone(repeated, PastedRoot(editor)); History(editor, pasted, repeated);

    editor.SelectObjectIds({2}); lv_obj_update_layout(Surface());
    lv_area_t childFrame{}, screenFrame{}; lv_obj_get_coords(Object(2), &childFrame); lv_obj_get_content_coords(Surface(), &screenFrame);
    const auto beforeChildPaste = editor.ProjectDocument(); Key(simulator, 'c'); Key(simulator, 'v');
    const auto childPaste = editor.ProjectDocument(); const auto& detached = Record(childPaste, PastedRoot(editor));
    Input::Require(childPaste.at("obj").size() == beforeChildPaste.at("obj").size() + 1 && detached.at("par") == -1 &&
        detached.at("base").at("coords").at("x") == childFrame.x1 - screenFrame.x1 + 16 &&
        detached.at("base").at("coords").at("y") == childFrame.y1 - screenFrame.y1 + 16,
        "Copying a nested widget alone retained its old parent or lost its screen-relative position");
    Unique(childPaste); History(editor, beforeChildPaste, childPaste);

    std::cout << "Clipboard: Cut write failures and source deletion" << std::endl;
    source = Source(editor, simulator); Key(simulator, 'c'); const auto complete = WidgetText();
    editor.SetClipboardWriterForTesting([](const std::string&) { SDL_SetError("Test clipboard write failure"); return false; });
    Key(simulator, 'x'); editor.SetClipboardWriterForTesting({});
    Input::Require(editor.ProjectDocument() == source && WidgetText() == complete && !editor.Dirty(), "Cut deleted widgets when clipboard writing failed");
    editor.MenuAction("dismiss"); editor.SelectObjectIds({0, 1}); bool copiedBeforeDelete = false;
    editor.SetClipboardWriterForTesting([&](const std::string& payload) {
        copiedBeforeDelete = editor.ProjectDocument() == source && WidgetClipboard::CanDecode(payload);
        return SDL_SetClipboardText(payload.c_str());
    });
    Key(simulator, 'x'); editor.SetClipboardWriterForTesting({}); const auto cut = editor.ProjectDocument();
    Input::Require(copiedBeforeDelete && cut.at("obj").size() == source.at("obj").size() - 4 && FindClipboardVariable(cut, "level").at("bindings").size() == 1,
        "Cut did not copy the complete subtree before removing its widgets and only their connections");
    History(editor, source, cut);
    for (const auto& invalid : {std::string("External plain text"), std::string("PanelForgeStudio.WidgetClipboard/1\n{broken"), std::string("{\"obj\":[]}")}) {
        ClipboardText(invalid); editor.SelectObjectIds({}); const auto before = editor.ProjectDocument();
        Input::Require(!editor.CanClipboardAction("paste"), "Malformed or plain external text enabled widget Paste");
        Key(simulator, 'v'); Input::Require(editor.ProjectDocument() == before, "Invalid clipboard text changed the authored screen");
    }

    std::cout << "Clipboard: inspector and canvas text selection retain normal editing" << std::endl;
    source = Source(editor, simulator); Key(simulator, 'c'); const auto widgetText = WidgetText();
    auto* search = Input::FindPlaceholder(Input::WindowFromTitle("Hierarchy"), "Search objects..."); Input::Require(search, "Hierarchy text clipboard fixture is missing");
    Input::Click(search, simulator); Key(simulator, 'v');
    Input::Require(std::string(lv_textarea_get_text(search)).empty() && editor.ProjectDocument() == source,
        "Native widget copy exposed serialized widget JSON to a text field");
    Input::Replace(search, u8"Clipboard café", simulator); Key(simulator, 'a'); Key(simulator, 'c');
    Input::Require(ClipboardText() == u8"Clipboard café" && editor.ProjectDocument() == source, "Ctrl+C in an inspector field copied widgets");
    Key(simulator, 'x'); Input::Require(std::string(lv_textarea_get_text(search)).empty() && editor.ProjectDocument() == source, "Ctrl+X in an inspector field cut widgets");
    Key(simulator, 'v'); Input::Require(std::string(lv_textarea_get_text(search)) == u8"Clipboard café" && editor.ProjectDocument() == source, "Ctrl+V in an inspector field pasted widgets");
    Input::Replace(search, "", simulator); editor.SelectObjectIds({6}); auto* entry = Object(6);
    Key(simulator, 'a'); ClipboardText(u8"café"); Key(simulator, 'v');
    Input::Require(std::string(lv_textarea_get_text(entry)) == u8"café" && editor.ProjectDocument().at("obj").size() == source.at("obj").size(), "Plain-text canvas Paste created widgets");
    Key(simulator, 'a'); Key(simulator, 'c'); Input::Require(ClipboardText() == u8"café", "Canvas text Copy ignored its selected text");
    Key(simulator, 'x'); Input::Require(std::string(lv_textarea_get_text(entry)).empty() && editor.ProjectDocument().at("obj").size() == source.at("obj").size(), "Canvas text Cut removed its widget");
    const auto textEdited = editor.ProjectDocument(); ClipboardText(widgetText); Key(simulator, 'v');
    Input::Require(editor.ProjectDocument().at("obj").size() == source.at("obj").size() + 4 &&
        std::string(lv_textarea_get_text(Object(6))).empty(), "Widget payload Paste into a focused canvas text field typed payload text");
    History(editor, textEdited, editor.ProjectDocument());

    editor.SelectObjectIds({0}); ClipboardText(widgetText);
    auto* fontChoice = Input::FindField(Properties()->ObjectPropWin()->GetWindow(), "Font", &lv_dropdown_class);
    Input::Require(fontChoice, "Clipboard inspector-control fixture has no Font dropdown");
    Input::Click(fontChoice, simulator); lv_dropdown_close(fontChoice); Input::Drain(simulator); Input::AssertFocused(fontChoice, simulator);
    const auto beforeInspector = editor.ProjectDocument();
    Input::Require(!editor.CanClipboardAction("cut") && !editor.CanClipboardAction("copy") && !editor.CanClipboardAction("paste"),
        "A focused inspector dropdown exposed canvas widget clipboard actions");
    Key(simulator, 'x'); Input::Require(editor.ProjectDocument() == beforeInspector, "Ctrl+X on an inspector dropdown cut selected canvas widgets");
    editor.SelectObjectIds({0}); editor.MenuAction("font-converter");
    auto* fontWindow = Input::WindowFromTitle("Add project font"); Input::Require(fontWindow, "Clipboard modal fixture did not open");
    FocusEditorControl(Properties()->GetKBGroup(), Object(0));
    editor.MenuAction("menu:Edit");
    for (const auto* caption : {"Cut", "Copy", "Paste"}) {
        auto* label = Input::FindLabel(lv_layer_top(), caption); auto* button = label ? Input::ParentButton(label) : nullptr;
        Input::Require(button && lv_obj_is_disabled(button), "Edit menu enabled widget clipboard actions behind a modal tool");
    }
    Key(simulator, 'x'); Input::Require(editor.ProjectDocument() == beforeInspector, "A modal Edit shortcut cut background widgets");
    editor.MenuAction("dismiss"); Input::Click(EditorWindow::CloseButton(fontWindow), simulator);

    std::cout << "Clipboard: cross-screen sharing and cross-project resource conflicts" << std::endl;
    source = Source(editor, simulator); Key(simulator, 'c'); const auto portable = WidgetText();
    const auto fontId = Record(source, 2).at("base").at("fontId").get<std::string>();
    const auto imageId = Record(source, 3).at("base").at("imageId").get<std::string>();
    const auto sourceFont = Asset(source, "fonts", fontId).at("font"), sourceImage = Asset(source, "images", imageId).at("image");
    const auto destinationScreen = editor.AddScreen("Paste destination"); editor.SelectObjectIds({});
    const auto beforeScreenPaste = editor.ProjectDocument(); Key(simulator, 'v'); auto acrossScreens = editor.ProjectDocument();
    children = Clone(acrossScreens, PastedRoot(editor)); CheckBindings(acrossScreens, "level", destinationScreen, children);
    Input::Require(acrossScreens.at("variables").size() == 1 && FindClipboardVariable(acrossScreens, "level").at("bindings").size() == 5,
        "Cross-screen paste cloned a global variable or discarded its source screen bindings");
    History(editor, beforeScreenPaste, acrossScreens);

    editor.MenuAction("new"); auto destination = Fixture(); destination["obj"] = json::array({destination["obj"][5], destination["obj"][3]});
    destination["obj"][0]["oid"] = 0; destination["obj"][0]["par"] = -1;
    destination["obj"][1]["oid"] = 1; destination["obj"][1]["par"] = -1;
    destination["variables"] = json::array({{{"var", {{"name", "level"}, {"dataType", 0}, {"default", "keep"}, {"history", 1},
        {"bindings", json::array({{{"screen", 0}, {"oid", 0}, {"property", "/text"}, {"direction", "to-widget"}}})}}}}});
    editor.ApplyDocument(destination); auto* properties = Properties(); auto otherFont = sourceFont;
    otherFont["lineHeight"] = sourceFont.at("lineHeight").get<int>() + 3;
    properties->Fonts().Apply(Object(0), properties->Fonts().Add("Destination font", otherFont));
    properties->Images().Apply(Object(1), properties->Images().Add("Destination image", Image("sample.gif")));
    editor.SelectObjectIds({}); const auto beforeProjectPaste = editor.ProjectDocument(); const auto existingVariable = FindClipboardVariable(beforeProjectPaste, "level");
    ClipboardText(portable); Key(simulator, 'v'); auto imported = editor.ProjectDocument(); children = Clone(imported, PastedRoot(editor));
    Input::Require(imported.at("fonts").size() == 2 && imported.at("images").size() == 2 && FindClipboardVariable(imported, "level") == existingVariable,
        "Cross-project Paste lost existing resources/variables or imported unused source assets");
    const auto copiedFont = Record(imported, children.label).at("base").at("fontId").get<std::string>();
    const auto copiedImage = Record(imported, children.image).at("base").at("imageId").get<std::string>();
    Input::Require(copiedFont != fontId && copiedImage != imageId && Asset(imported, "fonts", copiedFont).at("font") == sourceFont &&
        Asset(imported, "images", copiedImage).at("image") == sourceImage, "Cross-project Paste did not remap colliding asset IDs to the original embedded data");
    const auto copiedVariable = Record(imported, children.slider).at("base").at("events")[0].at("variable").get<std::string>();
    Input::Require(copiedVariable != "level" && FindClipboardVariable(imported, copiedVariable).at("dataType") == 1 && FindClipboardVariable(imported, copiedVariable).at("bindings").size() == 2,
        "Cross-project Paste reused an incompatible variable or retained unrelated source bindings");
    CheckBindings(imported, copiedVariable, 0, children); History(editor, beforeProjectPaste, imported);
    Key(simulator, 'v'); const auto importedAgain = editor.ProjectDocument(); Clone(importedAgain, PastedRoot(editor));
    Input::Require(importedAgain.at("fonts").size() == 2 && importedAgain.at("images").size() == 2,
        "Repeated cross-project Paste duplicated identical embedded resources");
    auto unicode = source; std::string longName; for (int i = 0; i < 41; ++i) longName += u8"中";
    unicode["obj"][0]["base"]["name"] = longName + "ABC";
    const auto unicodeResult = WidgetClipboard::Paste(unicode, WidgetClipboard::Pack(unicode, {0}, 0), 0);
    Input::Require(!unicodeResult.document.dump().empty(), "Clipboard name truncation split a UTF-8 character"); Unique(unicodeResult.document);
    Input::Require(Record(unicodeResult.document, unicodeResult.selected.at(0)).at("base").at("name").get<std::string>().size() <= 128,
        "Clipboard generated an overlong widget name");
    std::cout << "Clipboard: SDL shortcuts, subtree copy/cut safety, text editing, fresh identities/history, cross-screen bindings and cross-project assets passed\n";
}
