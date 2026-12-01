#include "BarProperties.h"
#include "../../Utils/EditorControls.h"
lv_obj_t *BarProperties::rngStart,
         *BarProperties::rngEnd,
         *BarProperties::sym,
         *BarProperties::animTime,
         *BarProperties::value,
         *BarProperties::bg,
         *BarProperties::ind;
lv_obj_t *BarProperties::mode, *BarProperties::startValue, *BarProperties::orientation;
#if LVGL_VERSION_MAJOR >= 9
namespace {
lv_obj_t* BarChoice(PropertyWindow* window,lv_obj_t* parent,const char* title,const char* options,const char* path) {
    auto* field=lv_cont_create(parent,nullptr);lv_obj_set_size(field,LV_PCT(100),LV_SIZE_CONTENT);lv_obj_set_flex_flow(field,LV_FLEX_FLOW_COLUMN);
    auto* label=lv_label_create(field);lv_label_set_text(label,title);
    auto* control=lv_dropdown_create(field);lv_dropdown_set_options(control,options);lv_obj_set_width(control,LV_PCT(100));
    struct Binding {PropertyWindow* window;std::string path;};
    lv_obj_add_event_cb(control,[](lv_event_t* event){
        auto* binding=static_cast<Binding*>(lv_event_get_user_data(event));
        if(lv_event_get_code(event)==LV_EVENT_DELETE){delete binding;return;}
        auto* control=lv_event_get_target_obj(event);auto* window=binding->window;
        if(lv_event_get_code(event)==LV_EVENT_CLICKED)FocusEditorControl(window->GetKBGroup(),control);
        if(lv_event_get_code(event)!=LV_EVENT_VALUE_CHANGED||window->Drawing())return;
        if(auto* object=window->GetSelectedObject()) {
            EditorEdit::Scope edit;
            Serialization::LVBar::SetValue(object,binding->path,static_cast<int>(lv_dropdown_get_selected(control)));
            if(auto* data=static_cast<ObjectUserData*>(lv_obj_get_user_data(object)))data->objectJson=Serialization::ObjectSerializer::SerializeObject(object);
            window->RefreshSelectedObjectAsync(object);
        }
    },LV_EVENT_ALL,new Binding{window,path});
    return control;
}
}
#endif

void BarProperties::CreateBarProperties(PropertyWindow* pw)
{
    pw->ObjectPropWin()->UpdateHeight(450);
    lv_obj_t* cont = lv_cont_create(pw->ObjectPropWin()->GetWindow(), nullptr);
    lv_cont_set_layout(cont, LV_LAYOUT_PRETTY);
    lv_cont_set_fit(cont, LV_FIT_FILL);
    pw->ObjectPropWin()->AddObjectToWindow(cont);
#if LVGL_VERSION_MAJOR >= 9
    lv_obj_set_size(cont,LV_PCT(100),LV_SIZE_CONTENT);lv_obj_set_flex_flow(cont,LV_FLEX_FLOW_COLUMN);
#endif
    lv_obj_t* props1 = lv_cont_create(cont, nullptr);
    lv_cont_set_layout(props1, LV_LAYOUT_PRETTY);
    lv_obj_set_size(props1, 370, 50);

    rngStart = PropertyControls::createNumericEntry(pw, props1, "Range Min", "/bar/range/min");
    value = PropertyControls::createNumericEntry(pw, props1, "Value", "/bar/value");
    rngEnd = PropertyControls::createNumericEntry(pw, props1, "Range Max", "/bar/range/max");
    lv_obj_t* props2 = lv_cont_create(cont, nullptr);
    lv_cont_set_layout(props2, LV_LAYOUT_PRETTY);
    lv_obj_set_size(props2, 370, 50);
#if LVGL_VERSION_MAJOR >= 9
    lv_obj_set_size(props2,LV_PCT(100),LV_SIZE_CONTENT);lv_obj_set_flex_flow(props2,LV_FLEX_FLOW_COLUMN);
    mode=BarChoice(pw,props2,"Mode","Normal\nSymmetrical\nRange","/bar/mode");
    startValue=PropertyControls::createNumericEntry(pw,props2,"Range start value","/bar/startValue");
    orientation=BarChoice(pw,props2,"Orientation","Automatic\nHorizontal\nVertical","/bar/orientation");
#else
    sym = PropertyControls::createCBEntry(pw, props2, "Bar Symmetrical", "/bar/sym");
#endif
    animTime = PropertyControls::createNumericEntry(pw, props2, "Animation Time", "/bar/animT");
    lv_obj_t* props3 = lv_cont_create(cont, nullptr);
    lv_cont_set_layout(props3, LV_LAYOUT_PRETTY);
    lv_obj_set_size(props3, 370, 450);
#if LVGL_VERSION_MAJOR >= 9
    lv_obj_set_size(props3,LV_PCT(100),LV_SIZE_CONTENT);lv_obj_set_flex_flow(props3,LV_FLEX_FLOW_COLUMN);
#endif
    bg = PropertyControls::createStyleEntry(pw, props3, "Style BG", "/bar/styleBG");
    ind = PropertyControls::createStyleEntry(pw, props3, "Style Indic", "/bar/styleInd");
}

void BarProperties::UpdateBarProperties(PropertyWindow* pw, json j)
{
    pw->Drawing(true);
    if (pw->CurrentlyLoadedProp != PropertyWindow::eObjType::BAR)
    {
        pw->ObjectPropWin()->DeleteChildren();
        CreateBarProperties(pw);
        pw->CurrentlyLoadedProp = PropertyWindow::eObjType::BAR;
    }

    json bp = j["bar"];
    std::stringstream minS, maxS, valueS;
    minS << j["bar"]["range"]["min"].get<int>();
    maxS << j["bar"]["range"]["max"].get<int>();
    valueS << j["bar"]["value"].get<int>();
    lv_ta_set_text(rngStart, minS.str().c_str());
    lv_ta_set_text(rngEnd, maxS.str().c_str());
    lv_ta_set_text(value, valueS.str().c_str());
    std::stringstream animT;
    animT << j["bar"]["animT"].get<unsigned>();
    lv_ta_set_text(animTime, animT.str().c_str());
#if LVGL_VERSION_MAJOR >= 9
    lv_dropdown_set_selected(mode,static_cast<uint32_t>(bp.value("mode",0)));
    lv_textarea_set_text(startValue,std::to_string(bp.value("startValue",0)).c_str());
    lv_obj_set_state(startValue,LV_STATE_DISABLED,bp.value("mode",0)!=LV_BAR_MODE_RANGE);
    lv_dropdown_set_selected(orientation,static_cast<uint32_t>(bp.value("orientation",0)));
#else
    lv_cb_set_checked(sym,bp.value("sym",false));
#endif

    std::string bgSty = j["bar"].value("styleBG",json::object()).value("name",std::string{});
    int ctr = -1;
    std::string bgOpts = lv_ddlist_get_options(bg);
    std::vector<std::string> opts = ObjectTools::Split(bgOpts, '\n');

    for (int i = 0; i < opts.size(); i++)
    {
        if (opts[i] == bgSty)
        {
            ctr = i;
            break;
        }
    }
    if (ctr != -1)
    {
        lv_ddlist_set_selected(bg, ctr);
    }

    std::string indSty = j["bar"].value("styleInd",json::object()).value("name",std::string{});
    ctr = -1;
    std::string indOpts = lv_ddlist_get_options(ind);
    opts = ObjectTools::Split(indOpts, '\n');

    for (int i = 0; i < opts.size(); i++)
    {
        if (opts[i] == indSty)
        {
            ctr = i;
            break;
        }
    }
    if (ctr != -1)
    {
        lv_ddlist_set_selected(ind, ctr);
    }
    pw->Drawing(false);
}
