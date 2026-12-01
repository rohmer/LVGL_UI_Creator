#include "ArcProperties.h"
#include "../../Utils/EditorControls.h"
#include "../../Utils/EditorEvents.h"
lv_obj_t *ArcProperties::arcStartTA, *ArcProperties::arcEndTA, *ArcProperties::arcLineWidth, *ArcProperties::
         arcLineRound;
ColorPicker* ArcProperties::cp;
lv_obj_t *ArcProperties::minimum, *ArcProperties::maximum, *ArcProperties::valueEntry, *ArcProperties::mode,
    *ArcProperties::rotation, *ArcProperties::knobOffset, *ArcProperties::changeRate,
    *ArcProperties::indicatorStart, *ArcProperties::indicatorEnd, *ArcProperties::lineOpacity;
#if LVGL_VERSION_MAJOR >= 9
namespace {
lv_obj_t* ArcMode(PropertyWindow* window, lv_obj_t* parent) {
    auto* field=lv_cont_create(parent,nullptr);lv_obj_set_size(field,LV_PCT(100),LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(field,LV_FLEX_FLOW_COLUMN);
    auto* label=lv_label_create(field);lv_label_set_text(label,"Mode");
    auto* control=lv_dropdown_create(field);lv_dropdown_set_options(control,"Normal\nSymmetrical\nReverse");
    lv_obj_set_width(control,LV_PCT(100));
    lv_obj_add_event_cb(control,[](lv_event_t* event){
        auto* window=static_cast<PropertyWindow*>(lv_event_get_user_data(event));auto* control=lv_event_get_target_obj(event);
        if(lv_event_get_code(event)==LV_EVENT_CLICKED)FocusEditorControl(window->GetKBGroup(),control);
        if(lv_event_get_code(event)!=LV_EVENT_VALUE_CHANGED||window->Drawing())return;
        if(auto* object=window->GetSelectedObject()) {
            EditorEdit::Scope edit;
            Serialization::LVArc::SetValue(object,"/arc/mode",static_cast<int>(lv_dropdown_get_selected(control)));
            if(auto* data=static_cast<ObjectUserData*>(lv_obj_get_user_data(object)))data->objectJson=Serialization::ObjectSerializer::SerializeObject(object);
            window->RefreshSelectedObjectAsync(object);
        }
    },LV_EVENT_ALL,window);
    return control;
}
}
#endif

void ArcProperties::CreateArcProperties(PropertyWindow* pw)
{
    pw->ObjectPropWin()->UpdateHeight(300);
    lv_obj_t* cont = lv_cont_create(pw->ObjectPropWin()->GetWindow(), nullptr);
    lv_cont_set_layout(cont, LV_LAYOUT_PRETTY);
    lv_cont_set_fit(cont, LV_FIT_FILL);
    pw->ObjectPropWin()->AddObjectToWindow(cont);
#if LVGL_VERSION_MAJOR >= 9
    lv_obj_set_size(cont,LV_PCT(100),LV_SIZE_CONTENT);lv_obj_set_flex_flow(cont,LV_FLEX_FLOW_COLUMN);
    minimum=PropertyControls::createNumericEntry(pw,cont,"Minimum","/arc/min");
    maximum=PropertyControls::createNumericEntry(pw,cont,"Maximum","/arc/max");
    valueEntry=PropertyControls::createNumericEntry(pw,cont,"Value","/arc/value");
    mode=ArcMode(pw,cont);
    rotation=PropertyControls::createNumericEntry(pw,cont,"Rotation","/arc/rotation");
    knobOffset=PropertyControls::createNumericEntry(pw,cont,"Knob offset","/arc/knobOffset");
    changeRate=PropertyControls::createNumericEntry(pw,cont,"Change rate (degrees/sec)","/arc/changeRate");
    indicatorStart=PropertyControls::createNumericEntry(pw,cont,"Indicator start","/arc/indicatorStart");
    indicatorEnd=PropertyControls::createNumericEntry(pw,cont,"Indicator end","/arc/indicatorEnd");
#endif

    arcStartTA = PropertyControls::createNumericEntry(pw, cont, "Arc Start", "/arc/angle/start");
    arcEndTA = PropertyControls::createNumericEntry(pw, cont, "Arc End", "/arc/angle/end");

    lv_obj_t* lineProps = lv_cont_create(cont, nullptr);
    lv_cont_set_layout(lineProps, LV_LAYOUT_PRETTY);
    lv_obj_set_size(lineProps, 370, 300);
#if LVGL_VERSION_MAJOR >= 9
    lv_obj_set_size(lineProps,LV_PCT(100),LV_SIZE_CONTENT);lv_obj_set_flex_flow(lineProps,LV_FLEX_FLOW_COLUMN);
#endif
    lv_obj_t* lineLab = lv_label_create(lineProps, nullptr);
    lv_label_set_text(lineLab, "Line Properties:");
    lv_label_set_align(lineLab, LV_LABEL_ALIGN_LEFT);
    cp = new ColorPicker(0, 0, 375, 150, 0x51F542, lineProps);
    PropertyWindow::sOData odata;
    odata.pw = pw;
    odata.objName = "ArcColor";
    cp->SetCallback(PropertyControls::assignColor, odata);
    arcLineWidth = PropertyControls::createNumericEntry(pw, lineProps, "Line Width", "/arc/style/line.width");
#if LVGL_VERSION_MAJOR >= 9
    lineOpacity=PropertyControls::createNumericEntry(pw,lineProps,"Line opacity (0-255)","/arc/style/line.opa");
#endif
    arcLineRound = lv_cb_create(lineProps, nullptr);
    lv_cb_set_text(arcLineRound, "Arc Line Rounded");
    sPropChange* objData = new sPropChange();
    objData->pw = pw;
    objData->propertyPath = "/arc/style/line.rounded";
    lv_obj_set_user_data(arcLineRound, static_cast<lv_obj_user_data_t>(objData));
    SetEditorEventCallback<PropertyControls::checkBoxCB>(arcLineRound);
#if LVGL_VERSION_MAJOR >= 9
    lv_obj_add_event_cb(arcLineRound, [](lv_event_t* event) {
        delete static_cast<sPropChange*>(lv_event_get_user_data(event));
    }, LV_EVENT_DELETE, objData);
#endif
}

void ArcProperties::UpdateArcProperties(PropertyWindow* pw, json j)
{
    pw->Drawing(true);
    if (pw->CurrentlyLoadedProp != PropertyWindow::ARC)
    {
        pw->ObjectPropWin()->DeleteChildren();
        CreateArcProperties(pw);
        pw->CurrentlyLoadedProp = PropertyWindow::ARC;
    }

    json ap = j["arc"];
#if LVGL_VERSION_MAJOR >= 9
    for(const auto& entry:std::vector<std::pair<lv_obj_t*,const char*>>{{minimum,"min"},{maximum,"max"},{valueEntry,"value"},
        {rotation,"rotation"},{knobOffset,"knobOffset"},{changeRate,"changeRate"},{indicatorStart,"indicatorStart"},{indicatorEnd,"indicatorEnd"}})
        lv_textarea_set_text(entry.first,std::to_string(ap.value(entry.second,0)).c_str());
    lv_dropdown_set_selected(mode,static_cast<uint32_t>(ap.value("mode",0)));
    lv_textarea_set_text(lineOpacity,std::to_string(ap.value("style",json::object()).value("line.opa",255)).c_str());
    cp->SetColor(ap.value("style",json::object()).value("line.color",uint32_t(0)));
#endif
    std::stringstream as, ae, lw;
    as << ap["angle"]["start"];
    ae << ap["angle"]["end"];
    lw << ap["style"]["line.width"];
    lv_ta_set_text(arcStartTA, as.str().c_str());
    lv_ta_set_text(arcEndTA, ae.str().c_str());
    lv_ta_set_text(arcLineWidth, lw.str().c_str());
    const auto rounded=ap["style"]["line.rounded"];
    if (!(rounded.is_boolean()?rounded.get<bool>():rounded.is_number_integer()&&rounded.get<int>()!=0))
        lv_cb_set_checked(arcLineRound, false);
    else
        lv_cb_set_checked(arcLineRound, true);
    pw->Drawing(false);
}
