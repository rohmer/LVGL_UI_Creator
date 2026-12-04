#include "PropertyWindow.h"
#include "../Utils/EditorControls.h"
#include "../Utils/EditorDrag.h"
#include "../Utils/EditorWindow.h"
#include "../Utils/EditorEvents.h"
#include "../Utils/EditorStyle.h"
#include "../Utils/EditorIcons.h"
#include "ToolBar.h"
#include "ToolTray.h"
#include "Themes.h"
#include "PropertyWindows/BasicProperties.h"
#include "PropertyWindows/AdvancedProperties.h"
#include "PropertyWindows/ProjectKeyboardProperties.h"
#include "PropertyWindows/CustomProperties.h"
#include "PropertyWindows/ImageProperties.h"
#include "PropertyWindows/CommonProperties.h"
#include "PropertyWindows/PersistentSettingsProperties.h"
#include "../Fonts/BuiltinFonts.h"
#include "../Fonts/FontConverterWindow.h"
#include <Serialization/InteractionActions.h>

lv_theme_t* PropertyWindow::activeTheme;
std::vector<lv_theme_t*> PropertyWindow::themes;
namespace {
void StylePropertyControls(lv_obj_t* parent)
{
    const auto* type=lv_obj_get_class(parent);
    if(type==&lv_textarea_class || type==&lv_dropdown_class) EditorStyle::Control(parent);
    for(uint32_t i=0;i<lv_obj_get_child_count(parent);++i) StylePropertyControls(lv_obj_get_child(parent,i));
}
#if LVGL_VERSION_MAJOR >= 9
void RefreshMirroredWidgetProperties(PropertyWindow* window, const json& record)
{
    auto* object = window->GetSelectedObject();
    if (CustomProperties::Supports(object)) CustomProperties::Update(window, record);
    else if (AdvancedProperties::Supports(object)) AdvancedProperties::Update(window, record);
    else if (record.contains("arc")) ArcProperties::UpdateArcProperties(window, record);
    else if (record.contains("bar")) BarProperties::UpdateBarProperties(window, record);
    else if (record.contains("button")) BtnProperties::UpdateBtnProperties(window, record);
    else if (lv_obj_get_class(object) == &lv_image_class) ImageProperties::Update(window, record);
    else BasicProperties::Update(window, record);
    window->AddFontSelector();
    auto* panel = window->ObjectPropWin();
    FitEditorPropertyRows(panel->GetWindow()); StylePropertyControls(panel->GetWindow());
    panel->UpdateHeight(LV_SIZE_CONTENT); window->GetCWM()->Update();
}
#endif
}
bool PropertyWindow::drawing = false;
lv_group_t* PropertyWindow::kbGroup;

PropertyWindow::PropertyWindow(lv_indev_t* kb_indev,
                               SimWindow* simWindow,
                               int screenWidth,
                               int screenHeight) :
    kbIndev(kb_indev),
    simWindow(simWindow),
    screenX(screenWidth),
    screenY(screenHeight)
{
    refreshState = std::make_shared<RefreshState>(RefreshState{this});
    kbGroup = lv_group_create();
    lv_indev_set_group(GetKBInDev(), kbGroup);
    simWindow->SetKeyboardGroup(kbGroup);
    initializeThemes(120);
    initStyles();
    createPropertyWin();
    lv_obj_add_event_cb(propertyWin, [](lv_event_t* event) {
        auto* lifetime = static_cast<std::weak_ptr<RefreshState>*>(lv_event_get_user_data(event));
        if (auto state = lifetime->lock()) state->window = nullptr;
        delete lifetime;
    }, LV_EVENT_DELETE, new std::weak_ptr<RefreshState>(refreshState));
}

PropertyWindow::~PropertyWindow()
{
    inspectorLifetime.reset();
    if(refreshState)refreshState->window = nullptr;
}

void PropertyWindow::RefreshSelectedObjectAsync(lv_obj_t* object)
{
    struct Request { std::weak_ptr<RefreshState> state; lv_obj_t* object; size_t generation; bool project; };
    auto* request = new Request{refreshState, object, refreshState->generation, object == nullptr && ShowingProjectProperties()};
    if(lv_async_call([](void* data) {
        std::unique_ptr<Request> pending(static_cast<Request*>(data));
        const auto state = pending->state.lock();
        if(!state || !state->window || state->generation != pending->generation)return;
        auto* window = state->window;
        if(pending->project) {
            if(window->ShowingProjectProperties() && window->projectKeyboardSettings && window->applyProjectKeyboardSettings)window->ShowProjectProperties();
            return;
        }
        if(window->GetSelectedObject() == pending->object && lv_obj_is_valid(pending->object))
            window->SetSelectedObject(pending->object);
    }, request) != LV_RESULT_OK)delete request;
}

void PropertyWindow::RefreshPersistentSettings()
{
    if(persistentSettings)persistentSettings->Update();
}

void PropertyWindow::RefreshProjectPropertiesAsync()
{
    if(ShowingProjectProperties())RefreshSelectedObjectAsync(nullptr);
}

void PropertyWindow::ShowProjectProperties()
{
#if LVGL_VERSION_MAJOR >= 9
    ++refreshState->generation;
    for(auto* previous : selectedObjects)if(previous && lv_obj_is_valid(previous))HighlightEditorObject(previous, false);
    selectedObjects.clear();
    selectedObject = nullptr;
    if(!projectPropertiesVisible) {
        projectHiddenPanels.clear();
        for(auto* panel : cwm->Windows())if(panel != objProps) {
            projectHiddenPanels.emplace_back(panel, panel->IsVisible());
            panel->SetVisible(false);
        }
    }
    projectPropertiesVisible = true;
    treeView->ShowSelection({}, nullptr);
    lv_group_remove_all_objs(kbGroup);
    ProjectKeyboardProperties::Update(this);
    FitEditorPropertyRows(objProps->GetWindow());
    StylePropertyControls(objProps->GetWindow());
    objProps->UpdateHeight(LV_SIZE_CONTENT);
    GetCWM()->Update();
    lv_obj_scroll_to_y(propertyWin, 0, LV_ANIM_OFF);
    if(onSelectionChanged)onSelectionChanged();
#endif
}

TreeView* PropertyWindow::GetObjectTree()
{
    return treeView;
}

lv_obj_t* PropertyWindow::GetSelectedObject()
{
    return selectedObject;
}

bool PropertyWindow::RenameSelected(const std::string& name)
{
    return treeView && selectedObject && treeView->RenameObject(selectedObject, name);
}

void PropertyWindow::createPropertyWin()
{
    minWin = new MinimizableWindow("Properties", screenX - 400, 0, 400, screenY, nullptr, false, screenX / 2 + 40, 10);
    auto* window = minWin->GetWindowObj();
    propertyWin = EditorWindow::Content(window);
#if LVGL_VERSION_MAJOR >= 9
    EditorDrag::Attach(EditorWindow::Header(window), window);
#else
    lv_obj_set_drag(propertyWin, true);
    lv_obj_set_drag_dir(propertyWin, LV_DRAG_DIR_ALL);
    lv_obj_set_protect(propertyWin, LV_PROTECT_NONE);
#endif
    cwm = new CollapsableWindowManager(propertyWin, 10, 5, 10, true);
    createGlobalProps();
#if LVGL_VERSION_MAJOR >= 9
    createObjProps();
    createDockingProps();
    createEventProps();
    persistentSettings=std::make_unique<PersistentSettingsProperties>(this);
    BaseProperties::CreateBaseObjProps(this);
#else
    BaseProperties::CreateBaseObjProps(this);
    createObjProps();
#endif
    // TreeView is the last property
    createTreeView();
    commonProps = new CollapsableWindow(propertyWin, "Shared properties", false, 10, 0, 375, 0);
    cwm->AddWindow(commonProps);
    cwm->Update();
}

void PropertyWindow::DeleteSelectedObject()
{
    EditorEdit::Scope edit;
    auto roots = SelectionRoots();
    if(roots.empty() && selectedObject && selectedObject != simWindow->GetDrawSurface())roots.push_back(selectedObject);
    if(roots.empty())return;
    selectedObject = nullptr;selectedObjects.clear();
    for(auto* object : roots)treeView->DeleteObject(object);
    objProps->DeleteChildren();objProps->UpdateHeight(0);CurrentlyLoadedProp = NONE;cwm->Update();
    SetSelectedObject(simWindow->GetDrawSurface());
}

void PropertyWindow::SetSelectedObject(lv_obj_t* object, bool synchronizeTree, bool preserveSelection)
{
    if (!object)
        return;
    ++refreshState->generation;
    if(projectPropertiesVisible) {
        projectPropertiesVisible = false;
        for(const auto& panel : projectHiddenPanels)panel.first->SetVisible(panel.second);
        projectHiddenPanels.clear();
    }
    if(!preserveSelection) {
        for(auto* previous : selectedObjects)if(previous && lv_obj_is_valid(previous))HighlightEditorObject(previous, false);
        selectedObjects.clear();
        if(object != simWindow->GetDrawSurface())selectedObjects.push_back(object);
    }
    selectedObject = object;
    RefreshEventSummary();
    RefreshDockingSummary();
    if(onSelectionChanged)onSelectionChanged();
    objProps->SetVisible(true);
    if (synchronizeTree) treeView->ShowSelection(selectedObjects, object);
#if LVGL_VERSION_MAJOR >= 9
    lv_group_remove_all_objs(kbGroup);
    lv_group_add_obj(kbGroup, object);
    lv_group_focus_obj(object);
    lv_group_set_editing(kbGroup, true);
    if(const auto* kind=Serialization::CustomWidgets::Type(object)) {
        if(std::string(kind)=="textBox")if(auto* entry=Serialization::CustomWidgets::Part(object,"Entry")) {
            lv_group_add_obj(kbGroup,entry);lv_group_focus_obj(entry);
        }
    }
#endif
    json j = Serialization::ObjectSerializer::SerializeObject(object);
    ObjectUserData* objectData = (ObjectUserData*)lv_obj_get_user_data(object);
    if (!objectData)
    {
        Serialization::LVObject::FromJSON(j["base"], object);
        objectData = static_cast<ObjectUserData*>(lv_obj_get_user_data(object));
    }
    objectData->objectJson = j;
    lv_obj_set_user_data(object, objectData);
    BaseProperties::UpdateGlobalProps(this, j);
    updateCommonProperties();
    RefreshPersistentSettings();
#if LVGL_VERSION_MAJOR >= 9
    if (CustomProperties::Supports(object) || AdvancedProperties::Supports(object))
    {
        if (CustomProperties::Supports(object)) CustomProperties::Update(this, j);
        else AdvancedProperties::Update(this, j);
        AddFontSelector();
        FitEditorPropertyRows(objProps->GetWindow());
        StylePropertyControls(objProps->GetWindow());
        objProps->UpdateHeight(LV_SIZE_CONTENT);
        GetCWM()->Update();
        return;
    }
#endif
    if (j["arc"].is_object())
    {
        ArcProperties::UpdateArcProperties(this, j);
    }
    if (j["bar"].is_object())
    {
        BarProperties::UpdateBarProperties(this, j);
    }
    if(j["button"].is_object())
    {
        BtnProperties::UpdateBtnProperties(this, j);
    }
    if (j["btnm"].is_object())
    {
        BtnmProperties::UpdateBtnmProperties(this, j);
    }
#if LVGL_VERSION_MAJOR >= 9
    if (!j["arc"].is_object() && !j["bar"].is_object() && !j["button"].is_object() && !j["btnm"].is_object())
    {
        if (lv_obj_get_class(object) == &lv_image_class) ImageProperties::Update(this, j);
        else BasicProperties::Update(this, j);
    }
    AddFontSelector();
    FitEditorPropertyRows(objProps->GetWindow());
    StylePropertyControls(objProps->GetWindow());
    objProps->UpdateHeight(LV_SIZE_CONTENT);
#endif
    GetCWM()->Update();
}

void PropertyWindow::AddFontSelector()
{
    if(!GetSelectedObject())return;
    if(fontSelectorRow)lv_obj_delete(fontSelectorRow);
    // Basic objects may have no widget-specific fields, but the common Font
    // selector still makes their Object panel useful.
    objProps->SetVisible(true);
    auto* content=lv_obj_get_child(objProps->GetWindow(),0);
    auto* row=lv_obj_create(content);lv_obj_set_size(row,LV_PCT(100),LV_SIZE_CONTENT);lv_obj_set_style_pad_all(row,4,0);lv_obj_set_style_border_width(row,0,0);lv_obj_set_flex_flow(row,LV_FLEX_FLOW_ROW);lv_obj_set_scrollable(row,false);
    fontSelectorRow=row;lv_obj_add_event_cb(row,[](lv_event_t* e){static_cast<PropertyWindow*>(lv_event_get_user_data(e))->fontSelectorRow=nullptr;},LV_EVENT_DELETE,this);
    auto* label=lv_label_create(row);lv_label_set_text(label,"Font");lv_obj_set_width(label,115);
    auto* dropdown=lv_dropdown_create(row);lv_obj_set_flex_grow(dropdown,1);EditorStyle::Control(dropdown);
    bool appliedFont=false;
    auto* object=GetSelectedObject();
    for(uint32_t i=0;i<object->style_cnt;++i) {
        const auto& style=object->styles[i];lv_style_value_t value{};
        if(style.selector!=LV_PART_MAIN||style.is_local||style.is_theme||style.is_disabled||style.is_trans||Serialization::NativeStyles::IsTransientStyle(style.style))continue;
        if(lv_style_get_prop(style.style,LV_STYLE_TEXT_FONT,&value)==LV_STYLE_RES_FOUND&&value.ptr){appliedFont=true;break;}
    }
    std::string options=appliedFont?"Default / applied style font":"Default / theme font";uint32_t selected=0,index=1;
    const auto id=FontLibrary::Selection(GetSelectedObject());
    for(const auto& font:fonts.ToJSON()){options+='\n';options+=font.at("name").get<std::string>();if(font.at("id")==id)selected=index;++index;}
    // The screen or a shared theme can supply a non-default font. It is still
    // inherited; only a local main-font override needs a custom-style entry.
    lv_style_value_t localFont{};
    if(id.empty()&&lv_obj_get_local_style_prop(GetSelectedObject(),LV_STYLE_TEXT_FONT,&localFont,LV_PART_MAIN)==LV_STYLE_RES_FOUND){options+="\nCustom style font";selected=index++;}
    const auto builtinStart=index;
    for(const auto& builtin:BuiltinFonts::Catalog()){options+="\nBuilt-in: ";options+=builtin.name;options+="...";}
    lv_dropdown_set_options(dropdown,options.c_str());lv_dropdown_set_selected(dropdown,selected);
    lv_obj_move_to_index(row,0);
    lv_obj_add_event_cb(dropdown,[](lv_event_t* e){auto* pw=static_cast<PropertyWindow*>(lv_event_get_user_data(e));FocusEditorControl(pw->GetKBGroup(),lv_event_get_target_obj(e));},LV_EVENT_CLICKED,this);
    struct FontChoices {PropertyWindow* properties;uint32_t builtinStart,selected;};
    lv_obj_add_event_cb(dropdown,[](lv_event_t* e){
        auto* choices=static_cast<FontChoices*>(lv_event_get_user_data(e));
        if(lv_event_get_code(e)==LV_EVENT_DELETE){delete choices;return;}
        if(lv_event_get_code(e)!=LV_EVENT_VALUE_CHANGED)return;
        auto* pw=choices->properties;auto* dropdown=lv_event_get_target_obj(e);const auto index=lv_dropdown_get_selected(dropdown);
        if(index>=choices->builtinStart){
            lv_dropdown_set_selected(dropdown,choices->selected);const auto& catalog=BuiltinFonts::Catalog();const auto builtin=index-choices->builtinStart;
            if(builtin<catalog.size())FontConverterWindow::OpenBuiltin(pw,catalog[builtin].id);
        }else if(index<=pw->Fonts().ToJSON().size()){
            choices->selected=index;pw->Fonts().Apply(pw->GetSelectedObject(),index?pw->Fonts().ToJSON()[index-1].at("id").get<std::string>():std::string{});
        }
    },LV_EVENT_ALL,new FontChoices{this,builtinStart,selected});
}

void PropertyWindow::updateCommonProperties()
{
#if LVGL_VERSION_MAJOR >= 9
    if(!commonProps||!selectedObject)return;
    commonProps->DeleteChildren();
    auto* object=selectedObject;
    auto read=[this,object] {
        if(selectedObject!=object||!lv_obj_is_valid(object))throw std::runtime_error("The selected widget changed");
        return Serialization::ObjectSerializer::SerializeObject(object).at("base");
    };
    auto apply=[this,object](const json& base) {
        if(selectedObject!=object||!lv_obj_is_valid(object))throw std::runtime_error("The selected widget changed");
        auto before=Serialization::ObjectSerializer::SerializeObject(object);before.erase("base");
        Serialization::LVObject::FromJSON(base,object);
        auto snapshot=Serialization::ObjectSerializer::SerializeObject(object);
        if(auto* data=static_cast<ObjectUserData*>(lv_obj_get_user_data(object)))data->objectJson=snapshot;
        BaseProperties::UpdateGlobalProps(this,snapshot);
        auto after=snapshot;after.erase("base");
        // Keep duplicate widget controls current without rebuilding the shared
        // field the user is typing into. Most style edits need no panel rebuild.
        if(before!=after)RefreshMirroredWidgetProperties(this,snapshot);
    };
    auto* content=CommonProperties::Build(this,commonProps->GetWindow(),std::move(read),std::move(apply),object);
    commonProps->AddObjectToWindow(content);commonProps->UpdateHeight(LV_SIZE_CONTENT);
#endif
}

void PropertyWindow::createObjProps()
{
    objProps = new CollapsableWindow(propertyWin, "Object", false, 10, 0, 375, 0);
#if LVGL_VERSION_MAJOR >= 9
    objProps->UpdateHeight(0);
#endif
    cwm->AddWindow(objProps);
}

void PropertyWindow::createDockingProps()
{
#if LVGL_VERSION_MAJOR >= 9
    dockingProps = new CollapsableWindow(propertyWin, "Docking", false, 10, 0, 375, 0);
    auto* content = lv_cont_create(dockingProps->GetWindow(), nullptr);
    lv_obj_set_size(content, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(content, 0, 0);
    lv_obj_set_style_pad_row(content, 8, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_bg_opa(content, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollable(content, false);
    dockingSummary = lv_label_create(content);
    lv_obj_set_width(dockingSummary, LV_PCT(100));
    lv_label_set_long_mode(dockingSummary, LV_LABEL_LONG_MODE_WRAP);
    lv_label_set_text(dockingSummary, "Container: Screen");
    undockButton = lv_button_create(content);
    lv_obj_set_size(undockButton, LV_PCT(100), EditorStyle::ControlHeight);
    lv_obj_set_click_focusable(undockButton, false);
    EditorStyle::Button(undockButton);
    auto* label = lv_label_create(undockButton);
    lv_label_set_text(label, "Undock to screen");
    EditorIcons::Set(undockButton, "undock", false, 20);
    lv_obj_add_event_cb(undockButton, [](lv_event_t* event) {
        auto* properties = static_cast<PropertyWindow*>(lv_event_get_user_data(event));
        if(properties->canUndockSelection && properties->canUndockSelection() && properties->undockSelection)
            properties->undockSelection();
    }, LV_EVENT_CLICKED, this);
    EditorStyle::Help(content, "Drop widgets onto a container to move them together. Undock keeps their screen position.");
    dockingProps->AddObjectToWindow(content);
    dockingProps->UpdateHeight(LV_SIZE_CONTENT);
    cwm->AddWindow(dockingProps);
    RefreshDockingSummary();
#endif
}

void PropertyWindow::RefreshDockingSummary()
{
#if LVGL_VERSION_MAJOR >= 9
    if(!dockingProps || !dockingSummary || !undockButton)return;
    const bool authored = !ShowingProjectProperties() && selectedObject &&
        selectedObject != simWindow->GetDrawSurface() && lv_obj_is_valid(selectedObject);
    dockingProps->SetVisible(authored);
    const bool canUndock = authored && canUndockSelection && canUndockSelection() && undockSelection;
    lv_obj_set_disabled(undockButton, !canUndock);
    if(!authored)return;
    std::string caption = selectionParentCaption ? selectionParentCaption() : std::string{};
    if(caption.empty())caption = "Screen";
    lv_label_set_text_fmt(dockingSummary, "Container: %s", caption.c_str());
    dockingProps->UpdateHeight(LV_SIZE_CONTENT);
#endif
}

void PropertyWindow::createEventProps()
{
#if LVGL_VERSION_MAJOR >= 9
    eventsProps=new CollapsableWindow(propertyWin,"Events",false,10,0,375,0);
    auto* content=lv_cont_create(eventsProps->GetWindow(),nullptr);
    lv_obj_set_size(content,LV_PCT(100),LV_SIZE_CONTENT);lv_obj_set_flex_flow(content,LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(content,8,0);lv_obj_set_style_bg_opa(content,LV_OPA_TRANSP,0);
    eventsSummary=EditorStyle::Help(content,"Select a widget to configure its events.");
    eventsButton=lv_button_create(content);lv_obj_set_size(eventsButton,LV_PCT(100),36);EditorStyle::Button(eventsButton);
    auto* label=lv_label_create(eventsButton);lv_label_set_text(label,"Edit events and code...");lv_obj_center(label);
    lv_obj_add_event_cb(eventsButton,[](lv_event_t* event){auto* properties=static_cast<PropertyWindow*>(lv_event_get_user_data(event));if(properties->editWidgetEvents)properties->editWidgetEvents();},LV_EVENT_CLICKED,this);
    eventsProps->AddObjectToWindow(content);eventsProps->UpdateHeight(LV_SIZE_CONTENT);cwm->AddWindow(eventsProps);
    RefreshEventSummary();
#endif
}

void PropertyWindow::RefreshEventSummary()
{
#if LVGL_VERSION_MAJOR >= 9
    if(!eventsSummary||!eventsButton)return;
    const bool authored=selectedObject&&selectedObject!=simWindow->GetDrawSurface()&&lv_obj_is_valid(selectedObject);
    lv_obj_set_state(eventsButton,LV_STATE_DISABLED,!authored||!editWidgetEvents);
    if(!authored){lv_label_set_text(eventsSummary,"Select a widget to add click, value, focus and other event handlers.");return;}
    try {
        const auto record=Serialization::ObjectSerializer::SerializeObject(selectedObject);
        const auto events=Serialization::InteractionActions::Normalize(record.value("base",json::object()).value("events",json::array()));
        size_t code=0;for(const auto& event:events)if(event.value("action",std::string{})=="code")++code;
        if(events.empty())lv_label_set_text(eventsSummary,"No event bindings. Connect this widget to your application code or add an action.");
        else lv_label_set_text_fmt(eventsSummary,"%zu event binding%s | %zu code handler%s",events.size(),events.size()==1?"":"s",code,code==1?"":"s");
    } catch(const std::exception& error){lv_label_set_text(eventsSummary,error.what());}
#endif
}

void PropertyWindow::createGlobalProps()
{
    globalProps = new CollapsableWindow(propertyWin, "Global", false, 10, 0, 380, 75);
    lv_obj_t* win = globalProps->GetWindow();
    lv_obj_t* th_roller = lv_roller_create(win, NULL);
#if LVGL_VERSION_MAJOR >= 9
    lv_roller_set_options(th_roller, "Default", LV_ROLLER_MODE_NORMAL);
#else
    lv_roller_set_options(th_roller, th_options, true);
#endif
    SetEditorEventCallback<theme_select_event_handler>(th_roller);

    lv_obj_t* hue_roller = lv_roller_create(win, NULL);
    lv_roller_set_options(hue_roller, "0\n30\n60\n90\n120\n150\n180\n210\n240\n270\n300\n330", true);
    SetEditorEventCallback<hue_select_event_cb>(hue_roller);
#if LVGL_VERSION_MAJOR >= 9
    for (auto* control : {th_roller, hue_roller})
        lv_obj_add_event_cb(control, [](lv_event_t* event) {
            auto* properties = static_cast<PropertyWindow*>(lv_event_get_user_data(event));
            FocusEditorControl(properties->GetKBGroup(), lv_event_get_target_obj(event));
        }, LV_EVENT_CLICKED, this);
#endif

    lv_obj_t* themeLabel = lv_label_create(win, nullptr);
    lv_obj_t* hueLabel = lv_label_create(win, nullptr);
    lv_label_set_text(themeLabel, "Theme:");
    lv_label_set_text(hueLabel, "Hue:");
    lv_obj_set_pos(themeLabel, 45, 20);
    lv_obj_set_pos(hueLabel, 250, 20);

    lv_obj_set_pos(th_roller, 100, 0);
    lv_obj_set_pos(hue_roller, 280, 0);
#if LVGL_VERSION_MAJOR >= 9
    lv_obj_set_size(win, 370, 62);
    lv_roller_set_visible_row_count(th_roller, 1);
    lv_roller_set_visible_row_count(hue_roller, 1);
    lv_obj_set_size(th_roller, 160, 36);
    lv_obj_set_size(hue_roller, 78, 36);
    lv_obj_set_pos(themeLabel, 0, 0);
    lv_obj_set_pos(hueLabel, 180, 0);
    lv_obj_set_pos(th_roller, 0, 22);
    lv_obj_set_pos(hue_roller, 180, 22);
    lv_roller_set_selected(hue_roller, 4, LV_ANIM_OFF);
#endif
    globalProps->AddObjectToWindow(themeLabel);
    globalProps->AddObjectToWindow(hueLabel);
    globalProps->AddObjectToWindow(th_roller);
    globalProps->AddObjectToWindow(hue_roller);
    cwm->AddWindow(globalProps);
#if LVGL_VERSION_MAJOR >= 9
    globalProps->ToggleCollapsed();
    cwm->Update();
#endif
}

void PropertyWindow::theme_select_event_handler(lv_obj_t* roller, EditorEventCode event)
{
    if (event == LV_EVENT_VALUE_CHANGED)
    {
        // lv_coord_t hres = lv_disp_get_hor_res(NULL);
        // lv_coord_t vres = lv_disp_get_ver_res(NULL);

        uint16_t opt = lv_roller_get_selected(roller);
        if (opt >= themes.size())
            return;
        activeTheme = themes[opt];
#if LVGL_VERSION_MAJOR >= 9
        lv_display_set_theme(lv_display_get_default(), activeTheme);
#else
        lv_theme_set_current(activeTheme);
#endif
    }
}

void PropertyWindow::initStyles()
{
    using namespace Serialization;
    Styles.emplace("lv_style_scr", Style::ToJSON(lv_style_scr, "lv_style_scr"));
    Styles.emplace("lv_style_transp", Style::ToJSON(lv_style_transp, "lv_style_transp"));
    Styles.emplace("lv_style_transp_tight", Style::ToJSON(lv_style_transp_tight, "lv_style_transp_tight"));
    Styles.emplace("lv_style_transp_fit", Style::ToJSON(lv_style_transp_fit, "lv_style_transp_fit"));
    Styles.emplace("lv_style_plain", Style::ToJSON(lv_style_plain, "lv_style_plain"));
    Styles.emplace("lv_style_plain_color", Style::ToJSON(lv_style_plain_color, "lv_style_plain_color"));
    Styles.emplace("lv_style_pretty", Style::ToJSON(lv_style_pretty, "lv_style_pretty"));
    Styles.emplace("lv_style_pretty_color", Style::ToJSON(lv_style_pretty_color, "lv_style_pretty_color"));
    Styles.emplace("lv_style_btn_rel", Style::ToJSON(lv_style_btn_rel, "lv_style_btn_rel"));
    Styles.emplace("lv_style_btn_pr", Style::ToJSON(lv_style_btn_pr, "lv_style_btn_pr"));
    Styles.emplace("lv_style_btn_tgl_rel", Style::ToJSON(lv_style_btn_tgl_rel, "lv_style_btn_tgl_rel"));
    Styles.emplace("lv_style_btn_tgl_pr", Style::ToJSON(lv_style_btn_tgl_pr, "lv_style_btn_tgl_pr"));
    Styles.emplace("lv_style_btn_ina", Style::ToJSON(lv_style_btn_ina, "lv_style_btn_ina"));

    StylePtrs.emplace("lv_style_scr", &lv_style_scr);
    StylePtrs.emplace("lv_style_transp", &lv_style_transp);
    StylePtrs.emplace("lv_style_transp_tight", &lv_style_transp_tight);
    StylePtrs.emplace("lv_style_transp_fit", &lv_style_transp_fit);
    StylePtrs.emplace("lv_style_plain", &lv_style_plain);
    StylePtrs.emplace("lv_style_plain_color", &lv_style_plain_color);
    StylePtrs.emplace("lv_style_pretty", &lv_style_pretty);
    StylePtrs.emplace("lv_style_pretty_color", &lv_style_pretty_color);
    StylePtrs.emplace("lv_style_btn_rel", &lv_style_btn_rel);
    StylePtrs.emplace("lv_style_btn_pr", &lv_style_btn_pr);
    StylePtrs.emplace("lv_style_btn_tgl_rel", &lv_style_btn_tgl_rel);
    StylePtrs.emplace("lv_style_btn_tgl_pr", &lv_style_btn_tgl_pr);
    StylePtrs.emplace("lv_style_btn_ina", &lv_style_btn_ina);
}

void PropertyWindow::hue_select_event_cb(lv_obj_t* roller, EditorEventCode event)
{
    if (event == LV_EVENT_VALUE_CHANGED)
    {
        uint16_t hue = lv_roller_get_selected(roller) * 30;

        initializeThemes(hue);

#if LVGL_VERSION_MAJOR >= 9
        lv_display_set_theme(lv_display_get_default(), themes.front());
#else
        lv_theme_set_current(activeTheme);
#endif
    }
}

void PropertyWindow::createTreeView()
{
#if LVGL_VERSION_MAJOR >= 9
    treeView = new TreeView(304, 36, 220, screenY - 36, "Hierarchy", true, false);
    treeView->AddNode("Screen", simWindow->GetDrawSurface(), 0, true);
    treeView->AddSelectCallback(objSelectCB);
    return;
#endif
    treeWin = new CollapsableWindow(propertyWin, "UI Objects", false, 10, 10, 390, 250);

    treeView = new TreeView(0, 0, 385, 250, "UI Objects", false, false);
    treeView->AddNode("Screen", simWindow->GetDrawSurface(), 0, true);
    treeView->AddSelectCallback(objSelectCB);
    treeView->AddDeleteCallback(deleteCB);

    treeWin->AddObjectToWindow(treeView->GetTreeViewUI());
    cwm->AddWindow(treeWin);
}

/**
 * \brief Called when a node is selected or deselected from the node tree view
 * \param node - The node that is changing state
 */
void PropertyWindow::objSelectCB(TreeNode* node)
{
#if LVGL_VERSION_MAJOR >= 9
    if (node && node->GetLVObject() && lv_obj_get_parent(node->GetLVObject()))
    {
        HighlightEditorObject(node->GetLVObject(), node->IsSelected());
        auto* data = static_cast<ObjectUserData*>(lv_obj_get_user_data(node->GetLVObject()));
        if (node->IsSelected() && data && data->toolTray)
            data->toolTray->GetPropertyWindow()->SetSelectedObject(node->GetLVObject());
    }
#else
    if (node->IsSelected())
    {
        // Set the node data to the node objects current style
        uiObjData* uidata = nullptr;
        try
        {
            uidata = std::any_cast<uiObjData *>(node->GetNodeData());
        }
        catch (std::bad_any_cast)
        {
        }
        if (uidata == nullptr)
        {
            uidata = new uiObjData();
        }
        uidata->style = node->GetLVObject()->style_p;
        node->SetNodeData(uidata);
        lv_obj_set_style(node->GetLVObject(), &lv_style_plain);
    }
    else
    {
        // We are returning the node to its original style
        uiObjData* uidata = std::any_cast<uiObjData *>(node->GetNodeData());
        if (uidata == nullptr)
        {
            uidata = new uiObjData();
            return;
        }

        lv_obj_set_style(node->GetLVObject(), uidata->style);
    }
#endif
}


/**
 * \brief Deletes the user data from the object (If any) to clean up memory
 * \param node 
 */
void PropertyWindow::deleteCB(TreeNode* node)
{
    if (node == nullptr)
    {
        // This really should never happen
        return;
    }
    uiObjData* uiData = (uiObjData*)lv_obj_get_user_data(node->GetLVObject());
    if (uiData == nullptr)
    {
        return;
    }
}

#pragma region ThemeInit
void PropertyWindow::initializeThemes(uint16_t hue)
{
    themes.clear();
#if LVGL_VERSION_MAJOR >= 9
    themes.push_back(lv_theme_default_init(lv_display_get_default(), lv_color_hex(0x3589bd),
                                           lv_palette_main(LV_PALETTE_BLUE_GREY), true, LV_FONT_DEFAULT));
#else
#if LV_USE_THEME_NIGHT
    themes.push_back(lv_theme_night_init(hue, NULL));
#endif

#if LV_USE_THEME_MATERIAL
    themes.push_back(lv_theme_material_init(hue, NULL));
#endif

#if LV_USE_THEME_ALIEN
    themes.push_back(lv_theme_alien_init(hue, NULL));
#endif

#if LV_USE_THEME_ZEN
    themes.push_back(lv_theme_zen_init(hue, NULL));
#endif

#if LV_USE_THEME_NEMO
    themes.push_back(lv_theme_nemo_init(hue, NULL));
#endif

#if LV_USE_THEME_MONO
    themes.push_back(lv_theme_mono_init(hue, NULL));
#endif

#if LV_USE_THEME_DEFAULT
    themes.push_back(lv_theme_default_init(hue, NULL));
#endif
#endif
}
#pragma endregion

void PropertyWindow::SetSelection(const std::vector<lv_obj_t*>& objects)
{
    const auto available = treeView->GetObjects();
    std::vector<lv_obj_t*> valid;
    for(auto* object : objects)
        if(std::find(available.begin(), available.end(), object) != available.end() && std::find(valid.begin(), valid.end(), object) == valid.end())valid.push_back(object);
    for(auto* object : selectedObjects)if(object && lv_obj_is_valid(object))HighlightEditorObject(object, false);
    selectedObjects = std::move(valid);
    auto* primary = selectedObjects.empty() ? simWindow->GetDrawSurface() : selectedObjects.back();
    SetSelectedObject(primary, false, true);
    treeView->ShowSelection(selectedObjects, primary);
}
std::vector<lv_obj_t*> PropertyWindow::SelectionRoots() const
{
    std::vector<lv_obj_t*> roots;
    for(auto* object : selectedObjects) {
        bool nested = false;
        for(auto* parent = lv_obj_get_parent(object); parent; parent = lv_obj_get_parent(parent))
            if(std::find(selectedObjects.begin(), selectedObjects.end(), parent) != selectedObjects.end()) {nested = true;break;}
        if(!nested)roots.push_back(object);
    }
    return roots;
}
