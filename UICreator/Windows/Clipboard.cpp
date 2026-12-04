#include "UI.h"
#include "ProductWindows.h"
#include "../Utils/WidgetClipboard.h"
#include "../Utils/EditorFocus.h"
#include "../Utils/EditorTextInput.h"
#include "../Utils/EditorSpinbox.h"
#include <Serialization/Project.h>
#include <Serialization/ProjectScreens.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <memory>

#if LVGL_VERSION_MAJOR >= 9
namespace {
constexpr const char* Mime = "application/x-panelforge-widgets+json";
std::string ReadWidgets()
{
    if (SDL_HasClipboardData(Mime)) {
        size_t size = 0;
        std::unique_ptr<void, decltype(&SDL_free)> data(SDL_GetClipboardData(Mime, &size), SDL_free);
        if (data) return {static_cast<const char*>(data.get()), size};
    }
    std::unique_ptr<char, decltype(&SDL_free)> text(SDL_GetClipboardText(), SDL_free);
    return text ? std::string(text.get()) : std::string{};
}
const void* SDLCALL ProvideWidgets(void* userdata, const char* mime, size_t* size)
{
    if (!size) return nullptr;
    if (!mime || std::strcmp(mime, Mime)) { *size = 0; return nullptr; }
    const auto& text = *static_cast<std::string*>(userdata);
    *size = text.size(); return text.data();
}
void SDLCALL ReleaseWidgets(void* userdata) { delete static_cast<std::string*>(userdata); }
bool WriteWidgets(const std::string& text)
{
    if (!SDL_WasInit(SDL_INIT_VIDEO)) return false;
    const char* types[] = {Mime};
    // SDL retains the callback data even on a platform-write failure. Clear it
    // in that case; its cleanup callback also covers allocation failures.
    if (SDL_SetClipboardData(ProvideWidgets, ReleaseWidgets, new std::string(text), types, 1)) return true;
    SDL_ClearClipboardData(); return false;
}
bool Within(lv_obj_t* object, lv_obj_t* parent)
{
    for (; object; object = lv_obj_get_parent(object)) if (object == parent) return true;
    return false;
}
lv_obj_t* ClipboardModal(lv_obj_t* menu)
{
    auto* layer = lv_layer_top();
    for (int32_t index = static_cast<int32_t>(lv_obj_get_child_count(layer)) - 1; index >= 0; --index) {
        auto* child = lv_obj_get_child(layer, index);
        if (child != menu && !lv_obj_is_hidden(child)) return child;
    }
    return nullptr;
}
bool TextSelected(lv_obj_t* field)
{
    auto* label = lv_textarea_get_label(field);
    const auto start = lv_label_get_text_selection_start(label), end = lv_label_get_text_selection_end(label);
    return start != LV_LABEL_TEXT_SELECTION_OFF && end != LV_LABEL_TEXT_SELECTION_OFF && start != end;
}
}

void UI::RenewClipboardIdentity()
{
    clipboardProjectToken = std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) +
        ":" + std::to_string(reinterpret_cast<uintptr_t>(this));
}
lv_obj_t* UI::ClipboardTextTarget(const std::string& action) const
{
    auto* group = EditorKeyboardGroup();
    auto* field = group ? lv_group_get_focused(group) : nullptr;
    if (!field || !lv_obj_has_class(field, &lv_textarea_class) || !IsEditorControlAvailable(field)) return nullptr;
    if (auto* modal = ClipboardModal(menuPopup); modal && !Within(field, modal)) return nullptr;
    if (!Within(field, simWindow->GetDrawSurface())) return field;
    if ((action == "copy" || action == "cut") && TextSelected(field)) return field;
    if (action == "paste" && SDL_HasClipboardText() && !WidgetClipboard::CanDecode(ReadWidgets())) return field;
    return nullptr;
}
bool UI::CanClipboardAction(const std::string& action) const
{
    if (action != "cut" && action != "copy" && action != "paste") return false;
    if (Running() || nativeProjectDialogOpen || restoringHistory || editDepth) return false;
    if (auto* field = ClipboardTextTarget(action)) {
        if (action == "paste") return SDL_HasClipboardText();
        return !lv_textarea_get_password_mode(field) && TextSelected(field);
    }
    auto* group = EditorKeyboardGroup();
    auto* focused = group ? lv_group_get_focused(group) : nullptr;
    if (focused && IsEditorInputControl(focused) && IsEditorControlAvailable(focused) &&
        !Within(focused, simWindow->GetDrawSurface())) return false;
    if (fileDialog || ClipboardModal(menuPopup) || canvasPanning ||
        groupActive || marqueeActive || selectionClick || resizeGesture.object || linePointGesture.object) return false;
    if (action == "paste") return WidgetClipboard::CanDecode(ReadWidgets());
    return !propertyWindow->SelectionRoots().empty();
}
void UI::ClipboardAction(const std::string& action)
{
    if (!CanClipboardAction(action)) return;
    if (auto* field = ClipboardTextTarget(action)) {
        auto* group = lv_obj_get_group(field);
        const int key = action == "copy" ? 'c' : action == "cut" ? 'x' : 'v';
        if (lv_obj_has_class(field, &lv_spinbox_class)) {
            SDL_Event event{}; event.type = SDL_EVENT_KEY_DOWN; event.key.key = key; event.key.mod = SDL_KMOD_CTRL;
            EditorSpinbox::HandleEvent(event, group);
        } else HandleEditorTextShortcut(group, key);
        return;
    }
    try {
        FinishSelectionGesture();
        toolBar->CommitVariableTargets();
        if (action == "paste") {
            const auto payload = WidgetClipboard::Decode(ReadWidgets());
            const bool sameProject = !clipboardProjectToken.empty() &&
                payload.value("sourceDocumentToken", std::string{}) == clipboardProjectToken;
            const int offset = canvasGrid.snapping ? canvasGrid.spacing : 16;
            auto pasted = WidgetClipboard::Paste(ProjectDocument(), payload, editingScreen, offset, offset, sameProject);
            auto loaded = Serialization::Project::FromJSON(pasted.document);
            const auto& records = pasted.document.at("obj");
            std::vector<lv_obj_t*> selected;
            for (int id : pasted.selected)
                for (size_t index = 0; index < records.size(); ++index)
                    if (records[index].value("oid", -1) == id) { selected.push_back(loaded.objects.at(index)); break; }
            EditorEdit::Scope edit(this);
            InstallProject(std::move(loaded));
            propertyWindow->SetSelection(selected);
            return;
        }
        if (clipboardProjectToken.empty()) RenewClipboardIdentity();
        const auto document = ProjectDocument();
        const auto objects = propertyWindow->GetObjectTree()->GetObjects();
        auto* screen = simWindow->GetDrawSurface();
        lv_obj_update_layout(screen);
        lv_area_t origin{}; lv_obj_get_content_coords(screen, &origin);
        std::vector<int> roots; json geometry = json::object();
        for (auto* object : propertyWindow->SelectionRoots()) {
            const auto found = std::find(objects.begin(), objects.end(), object);
            if (found == objects.end()) continue;
            const auto index = static_cast<size_t>(found - objects.begin());
            const int id = document.at("obj").at(index).at("oid"); roots.push_back(id);
            lv_area_t area{}; lv_obj_get_coords(object, &area); lv_point_t anchor{area.x1, area.y1};
            lv_obj_transform_point(lv_obj_get_parent(object), &anchor, LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE);
            lv_obj_transform_point(screen, &anchor, LV_OBJ_POINT_TRANSFORM_FLAG_INVERSE_RECURSIVE);
            auto tx = lv_obj_get_style_translate_x(object, LV_PART_MAIN), ty = lv_obj_get_style_translate_y(object, LV_PART_MAIN);
            if (LV_COORD_IS_PCT(tx)) tx = lv_obj_get_width(object) * LV_COORD_GET_PCT(tx) / 100;
            if (LV_COORD_IS_PCT(ty)) ty = lv_obj_get_height(object) * LV_COORD_GET_PCT(ty) / 100;
            const bool floating = lv_obj_is_floating(object);
            auto& frame = geometry[std::to_string(id)];
            frame = {{"x", anchor.x - origin.x1 + (floating ? 0 : lv_obj_get_scroll_x(screen)) - tx},
                {"y", anchor.y - origin.y1 + (floating ? 0 : lv_obj_get_scroll_y(screen)) - ty}};
            if (LV_COORD_IS_PCT(lv_obj_get_style_width(object, LV_PART_MAIN))) frame["width"] = lv_obj_get_width(object);
            if (LV_COORD_IS_PCT(lv_obj_get_style_height(object, LV_PART_MAIN))) frame["height"] = lv_obj_get_height(object);
        }
        auto payload = WidgetClipboard::Pack(document, roots, editingScreen, geometry);
        payload["sourceDocumentToken"] = clipboardProjectToken;
        const auto text = WidgetClipboard::Encode(payload);
        SDL_ClearError();
        if (!(clipboardWriter ? clipboardWriter(text) : WriteWidgets(text)))
            throw std::runtime_error("Could not copy the selected widgets to the clipboard.");
        if (action == "cut") {
            EditorEdit::Scope edit(this);
            propertyWindow->DeleteSelectedObject();
        }
    } catch (const std::exception& error) {
        ProductWindows::Message(action == "paste" ? "Paste failed" : "Copy failed", error.what());
    }
}
#endif
