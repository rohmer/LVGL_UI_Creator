#pragma once
#include "../../Utils/EditorStyle.h"
#include "../PropertyWindow.h"
#include "../../Utils/EditorControls.h"
#include "TextInputModeControl.h"
#include "LinePointsProperties.h"
#include <Serialization/BasicWidgets.h>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

#if LVGL_VERSION_MAJOR >= 9
class BasicProperties
{
    struct Binding
    {
        PropertyWindow* window;
        std::string section;
        std::string key;
        json original;
        std::vector<int> choices;
        lv_obj_t* enabled = nullptr;
        lv_obj_t* optionalText = nullptr;
        bool optionalToggle = false;
        lv_obj_t* ledOn = nullptr;
        lv_obj_t* spinDigit = nullptr;
    };

    static bool Optional(const std::string& section,const std::string& key)
    {
        return (section=="textarea"&&key=="accepted") || (section=="dropdown"&&(key=="text"||key=="symbol"));
    }

    static void Change(lv_event_t* event)
    {
        auto* binding = static_cast<Binding*>(lv_event_get_user_data(event));
        auto* control = lv_event_get_target_obj(event);
        if (lv_event_get_code(event) == LV_EVENT_DELETE) { delete binding; return; }
        auto* object = binding->window->GetSelectedObject();
        if (!object || binding->window->Drawing()) return;
        if (lv_event_get_code(event) == LV_EVENT_CLICKED)
        {
            auto* group = binding->window->GetKBGroup();
            FocusEditorControl(group, control);
            return;
        }
        if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
        json value;
        EditorEdit::Scope edit(lv_event_get_target_obj(event),lv_obj_get_class(lv_event_get_target_obj(event))==&lv_textarea_class);
        try
        {
            if(binding->optionalToggle)
            {
                const bool enabled=lv_obj_has_state(control,LV_STATE_CHECKED);
                value=enabled?json(lv_textarea_get_text(binding->optionalText)):json(nullptr);
                lv_obj_set_state(binding->optionalText,LV_STATE_DISABLED,!enabled);
            }
            else if(binding->enabled&&!lv_obj_has_state(binding->enabled,LV_STATE_CHECKED)) return;
            else if (binding->section == "textarea" && binding->key == "inputMode")
                value = Serialization::TextInputMode::Name(static_cast<lv_advanced_keyboard_input_mode_t>(lv_dropdown_get_selected(control)));
            else if (!binding->choices.empty()) value = binding->choices.at(lv_dropdown_get_selected(control));
            else if (binding->original.is_boolean()) value = lv_obj_has_state(control, LV_STATE_CHECKED);
            else if (binding->original.is_string()) value = lv_textarea_get_text(control);
            else if (binding->key == "color")
            {
                const std::string text = lv_textarea_get_text(control);
                uint32_t color = 0;
                if (text.size() != 7 || text[0] != '#') return;
                const auto parsed = std::from_chars(text.data() + 1, text.data() + text.size(), color, 16);
                if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) return;
                value = color;
            }
            else value = json::parse(lv_textarea_get_text(control));
            if (binding->original.is_number() && !value.is_number()) return;
            if(binding->key=="maxLines" && (!value.is_number_integer()||value.get<int64_t>()<0||value.get<int64_t>()>65535))
                throw std::invalid_argument("Maximum lines must be between 0 and 65535");
            auto record = Serialization::ObjectSerializer::SerializeObject(object);
            const auto path = binding->section.empty() ? "/" + binding->key : "/" + binding->section + "/" + binding->key;
            const bool ledOn = binding->section == "led" && binding->key == "on";
            if (!ledOn) record[json::json_pointer(path)] = value;
            if(binding->section=="spinbox" && (binding->key=="min" || binding->key=="max")) {
                const auto& minimum=record.at("spinbox").at("min");
                const auto& maximum=record.at("spinbox").at("max");
                auto valid=[](const json& number){return number.is_number_unsigned()?number.get<uint64_t>()<=INT32_MAX:
                    number.is_number_integer() && number.get<int64_t>()>=INT32_MIN && number.get<int64_t>()<=INT32_MAX;};
                if(!valid(minimum) || !valid(maximum) || minimum.get<int64_t>()>maximum.get<int64_t>())
                    throw std::invalid_argument("Spinbox minimum must not exceed maximum; use whole numbers in the 32-bit range");
            }
            if (ledOn)
            {
                if (value.get<bool>()) lv_led_on(object);
                else lv_led_off(object);
            }
            else if (Serialization::BasicWidgets::Type(object))
                Serialization::BasicWidgets::Apply(object, record[binding->section]);
            else if (lv_obj_get_class(object) == &lv_label_class)
            {
                if(binding->key=="text")lv_label_set_text(object,value.get<std::string>().c_str());
                else if(binding->key=="textalign") {
                    constexpr lv_text_align_t alignments[]={LV_TEXT_ALIGN_LEFT,LV_TEXT_ALIGN_CENTER,LV_TEXT_ALIGN_RIGHT};
                    lv_obj_set_style_text_align(object,alignments[std::clamp(value.get<int>(),0,2)],LV_PART_MAIN);
                }
                else if(binding->key=="longmode") {
                    constexpr lv_label_long_mode_t modes[] = {LV_LABEL_LONG_MODE_WRAP, LV_LABEL_LONG_MODE_WRAP,
                        LV_LABEL_LONG_MODE_DOTS, LV_LABEL_LONG_MODE_SCROLL, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR, LV_LABEL_LONG_MODE_CLIP};
                    const auto selected=std::clamp(value.get<int>(),0,5);
                    lv_label_set_long_mode(object,modes[selected]);
                    if(selected==0)lv_obj_set_size(object,LV_SIZE_CONTENT,LV_SIZE_CONTENT);
                }
                else if(binding->key=="drawback")lv_obj_set_style_bg_opa(object,value.get<bool>()?LV_OPA_COVER:LV_OPA_TRANSP,LV_PART_MAIN);
                else if(binding->key=="maxLines")lv_label_set_max_lines(object,value.get<int32_t>());
                else if(binding->key=="recolor")lv_label_set_recolor(object,value.get<bool>());
            }
            else if (lv_obj_get_class(object) == &lv_checkbox_class)
            {
                const auto& data = record["cb"];
                lv_checkbox_set_text(object, data.value("text", std::string{}).c_str());
                lv_obj_set_state(object, LV_STATE_CHECKED, data.value("checked", false));
                lv_obj_set_state(object, LV_STATE_DISABLED, data.value("inact", false));
            }
            else if (lv_obj_get_class(object) == &lv_image_class)
            {
                if (value.is_boolean()) Serialization::LVImage::SetValue(object, "/img/" + binding->key, value.get<bool>() ? 1 : 0);
                else if (value.is_number_integer()) Serialization::LVImage::SetValue(object, "/img/" + binding->key, value.get<int>());
                else if (binding->key == "sym" || binding->key == "fileName") lv_image_set_src(object, value.get<std::string>().c_str());
            }
            auto* data = static_cast<ObjectUserData*>(lv_obj_get_user_data(object));
            if(data)data->objectJson = Serialization::ObjectSerializer::SerializeObject(object);
            if (binding->ledOn) lv_obj_set_state(binding->ledOn, LV_STATE_CHECKED, lv_led_get_brightness(object) > LV_LED_BRIGHT_MIN);
            if (binding->spinDigit) UpdateSpinboxDigit(binding->spinDigit,object);
            lv_obj_set_style_border_color(control, lv_color_hex(EditorStyle::Border), LV_PART_MAIN);
            if (ledOn || binding->key == "inputMode" || (binding->section=="textarea" && (binding->key=="oneLine"||binding->key=="password")))
                binding->window->RefreshSelectedObjectAsync(object);
        }
        catch (const std::exception&)
        {
            lv_obj_set_style_border_color(control, lv_color_hex(EditorStyle::Error), LV_PART_MAIN);
        }
    }

    static uint32_t SpinboxDigit(int32_t step)
    {
        uint32_t digit=0;
        while(step>=10 && digit<9){step/=10;++digit;}
        return digit;
    }

    static void UpdateSpinboxDigit(lv_obj_t* choice,lv_obj_t* object)
    {
        const int64_t minimum=lv_spinbox_get_min_value(object),maximum=lv_spinbox_get_max_value(object);
        const int64_t limit=(std::max)(std::abs(minimum),std::abs(maximum));
        std::string options="Rightmost digit";
        int64_t step=1;const auto digits=lv_spinbox_get_digit_count(object);
        for(uint32_t digit=1;digit<digits && digit<10 && step<=limit/10;++digit){step*=10;options+='\n';options+=std::to_string(digit+1)+(digit==1?"nd":digit==2?"rd":"th")+" from right";}
        lv_dropdown_set_options(choice,options.c_str());lv_dropdown_set_selected(choice,SpinboxDigit(lv_spinbox_get_step(object)));
    }

    static lv_obj_t* SpinboxDigitField(PropertyWindow* window,lv_obj_t* parent)
    {
        auto* object=window->GetSelectedObject();
        auto* row=lv_obj_create(parent);lv_obj_set_size(row,LV_PCT(100),LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(row,LV_FLEX_FLOW_COLUMN);lv_obj_set_style_bg_opa(row,LV_OPA_TRANSP,0);
        auto* label=lv_label_create(row);lv_label_set_text(label,"Initially selected digit");
        auto* choice=lv_dropdown_create(row);lv_obj_set_width(choice,LV_PCT(100));
        UpdateSpinboxDigit(choice,object);
        EditorStyle::Help(row,"Digits count from the right, including decimal places. Choosing a digit sets the increment step to 1, 10, 100, and so on.");
        lv_obj_add_event_cb(choice,[](lv_event_t* event){
            auto* window=static_cast<PropertyWindow*>(lv_event_get_user_data(event));auto* control=lv_event_get_target_obj(event);
            if(lv_event_get_code(event)==LV_EVENT_CLICKED)FocusEditorControl(window->GetKBGroup(),control);
            if(lv_event_get_code(event)!=LV_EVENT_VALUE_CHANGED || window->Drawing())return;
            auto* object=window->GetSelectedObject();if(!object || !lv_obj_has_class(object,&lv_spinbox_class))return;
            const auto digit=lv_dropdown_get_selected(control);
            if(digit>=lv_dropdown_get_option_count(control) || digit>9)return;
            EditorEdit::Scope edit(control,false);
            uint32_t step=1;for(uint32_t index=0;index<digit;++index)step*=10;
            lv_spinbox_set_step(object,step);
            if(auto* data=static_cast<ObjectUserData*>(lv_obj_get_user_data(object)))data->objectJson=Serialization::ObjectSerializer::SerializeObject(object);
            window->RefreshSelectedObjectAsync(object);
        },LV_EVENT_ALL,window);
        return choice;
    }

    static lv_obj_t* Field(PropertyWindow* window, lv_obj_t* parent, const std::string& section,
                      const std::string& key, const json& value, lv_obj_t* ledOn = nullptr)
    {
        if (value.is_object())
        {
            if (section == "img" && key == "pivot")
                for (const auto& coordinate : value.items()) Field(window, parent, section, key + "/" + coordinate.key(), coordinate.value());
            return nullptr;
        }
        const bool optional=Optional(section,key);
        if ((value.is_null()&&!optional) || key == "formatVersion" || key == "rawData" || key == "data" || key == "style" || (section == "img" && key == "imageFit") ||
            (section == "img" && (key == "srcType" || key == "cf" || key == "w" || key == "h" || key == "stride"))) return nullptr;
        std::string name;
        for (char character : key)
        {
            if (std::isupper(static_cast<unsigned char>(character))) name += ' ';
            name += character == '/' ? ' ' : character;
        }
        if (!name.empty()) name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        if (key == "inputMode") name = "Input mode";
        if(section=="textarea"&&key=="accepted")name="Accepted characters";
        if(section=="dropdown"&&key=="text")name="Fixed caption";
        if(key=="maxLines")name="Maximum lines (0 = unlimited)";
        if(section=="img"&&key=="innerAlign")name="Image fit";
        if(section=="img"&&key=="blendMode")name="Blend mode";
        if(section.empty()&&key=="recolor")name="Inline text colors";
        lv_obj_t* control;
        lv_obj_t* enabled=nullptr;
        std::vector<int> choices;
        const char* options = nullptr;
        if (section == "img" && key == "innerAlign") {
            options = "Default\nTop left\nTop center\nTop right\nBottom left\nBottom center\nBottom right\nLeft center\nRight center\nCenter\nStretch\nTile\nContain\nContain (downscale only)\nCover";
            choices = {LV_IMAGE_ALIGN_DEFAULT, LV_IMAGE_ALIGN_TOP_LEFT, LV_IMAGE_ALIGN_TOP_MID, LV_IMAGE_ALIGN_TOP_RIGHT,
                LV_IMAGE_ALIGN_BOTTOM_LEFT, LV_IMAGE_ALIGN_BOTTOM_MID, LV_IMAGE_ALIGN_BOTTOM_RIGHT, LV_IMAGE_ALIGN_LEFT_MID,
                LV_IMAGE_ALIGN_RIGHT_MID, LV_IMAGE_ALIGN_CENTER, LV_IMAGE_ALIGN_STRETCH, LV_IMAGE_ALIGN_TILE,
                LV_IMAGE_ALIGN_CONTAIN, LV_IMAGE_ALIGN_CONTAIN_DOWNSCALE, LV_IMAGE_ALIGN_COVER};
        }
        else if (section == "img" && key == "blendMode") {
            options = "Normal\nAdditive\nSubtractive\nMultiply\nDifference";
            choices = {LV_BLEND_MODE_NORMAL, LV_BLEND_MODE_ADDITIVE, LV_BLEND_MODE_SUBTRACTIVE, LV_BLEND_MODE_MULTIPLY, LV_BLEND_MODE_DIFFERENCE};
        }
        else if (section == "textarea" && key == "inputMode") options = TextInputModeControl::Options;
        else if (section == "slider" && key == "mode") { options = "Normal\nSymmetrical\nRange"; choices = {0, 1, 2}; }
        else if ((section == "slider" || section == "switch") && key == "orientation") { options = "Automatic\nHorizontal\nVertical"; choices = {0, 1, 2}; }
        else if (section == "roller" && key == "mode") { options = "Normal\nInfinite"; choices = {0, 1}; }
        else if (section == "dropdown" && key == "direction") { options = "Bottom\nTop\nLeft\nRight"; choices = {LV_DIR_BOTTOM, LV_DIR_TOP, LV_DIR_LEFT, LV_DIR_RIGHT}; }
        else if (section == "spinbox" && key == "stepDirection") { options = "Left\nRight"; choices = {LV_DIR_LEFT, LV_DIR_RIGHT}; }
        else if (section.empty() && key == "textalign") { options = "Left\nCenter\nRight"; choices = {0, 1, 2}; }
        else if (section.empty() && key == "longmode") { options = "Expand\nWrap\nEllipsis\nScroll\nCircular scroll\nClip"; choices = {0, 1, 2, 3, 4, 5}; }
        if (value.is_boolean())
        {
            control = lv_checkbox_create(parent);
            lv_checkbox_set_text(control, name.c_str());
            lv_obj_set_state(control, LV_STATE_CHECKED, value.get<bool>());
        }
        else
        {
            auto* field = lv_cont_create(parent, nullptr);
            lv_obj_set_size(field, LV_PCT(100), LV_SIZE_CONTENT);
            lv_obj_set_flex_flow(field, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_style_bg_opa(field, LV_OPA_TRANSP, LV_PART_MAIN);
            auto* label = lv_label_create(field);
            lv_label_set_text(label, name.c_str());
            if (key == "inputMode") TextInputModeControl::AddHint(label);
            if(optional) {
                enabled=lv_checkbox_create(field);
                lv_checkbox_set_text(enabled,section=="textarea"?"Use accepted characters":key=="text"?"Use fixed caption":"Show symbol");
                lv_obj_set_state(enabled,LV_STATE_CHECKED,!value.is_null());
            }
            if (options)
            {
                control = lv_dropdown_create(field);
                lv_dropdown_set_options(control, options);
                if (key == "inputMode") lv_dropdown_set_selected(control, Serialization::TextInputMode::Parse(value.get<std::string>()));
                else
                {
                    const auto selected = std::find(choices.begin(), choices.end(), value.get<int>());
                    if (selected != choices.end()) lv_dropdown_set_selected(control, static_cast<uint32_t>(selected - choices.begin()));
                }
            }
            else control = lv_textarea_create(field);
            lv_obj_set_width(control, LV_PCT(100));
            bool multiline = value.is_array() || (value.is_string() && value.get<std::string>().find('\n') != std::string::npos) || key=="text" || key=="options";
            if(section=="textarea"&&key=="text")multiline=!lv_textarea_get_one_line(window->GetSelectedObject())&&!lv_textarea_get_password_mode(window->GetSelectedObject());
            if (!options) lv_textarea_set_one_line(control, !multiline);
            lv_obj_set_height(control, multiline ? 90 : 36);
            lv_obj_set_style_pad_all(control, 8, LV_PART_MAIN);
            lv_obj_set_style_bg_color(control, lv_color_hex(EditorStyle::Input), LV_PART_MAIN);
            lv_obj_set_style_border_color(control, lv_color_hex(EditorStyle::Border), LV_PART_MAIN);
            auto text = optional&&value.is_null()?std::string{}:value.is_string()?value.get<std::string>():value.dump();
            if (key == "color" && value.is_number_unsigned())
            {
                char color[8];
                std::snprintf(color, sizeof(color), "#%06x", value.get<uint32_t>() & 0xffffff);
                text = color;
            }
            if (!options) lv_textarea_set_text(control, text.c_str());
            if (value.is_number() && !options) lv_textarea_set_accepted_chars(control, key == "color" ? "#0123456789abcdefABCDEF" : "-0123456789.");
            if(optional) {
                lv_obj_set_state(control,LV_STATE_DISABLED,value.is_null());
                EditorStyle::Help(field,section=="textarea"?"Turn off to allow any characters. An enabled empty list accepts no characters.":key=="text"?"Turn off to display the selected option. An enabled empty caption stays blank.":"Turn off for no symbol. Enter a text symbol or an LVGL file path.");
            }
        }
        auto* binding = new Binding{window, section, key, optional?json(""):value, std::move(choices),enabled,nullptr,false,ledOn};
        lv_obj_add_event_cb(control, Change, LV_EVENT_ALL, binding);
        if(optional)lv_obj_add_event_cb(enabled,Change,LV_EVENT_ALL,new Binding{window,section,key,"",{},enabled,control,true});
        return control;
    }

public:
    static void Update(PropertyWindow* window, const json& record)
    {
        window->Drawing(true);
        auto* panel = window->ObjectPropWin();
        panel->DeleteChildren();
        panel->UpdateHeight(LV_SIZE_CONTENT);
        auto* content = lv_cont_create(panel->GetWindow(), nullptr);
        lv_obj_set_size(content, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_bg_opa(content, LV_OPA_TRANSP, LV_PART_MAIN);
        panel->AddObjectToWindow(content);
        for (auto entry = record.begin(); entry != record.end(); ++entry)
        {
            if (entry.key() == "base") continue;
            if (entry.value().is_object())
            {
                auto* spinDigit = entry.key()=="spinbox" ? SpinboxDigitField(window,content) : nullptr;
                auto* ledOn = entry.key() == "led" ? Field(window, content, "led", "on", entry.value().value("brightness", LV_LED_BRIGHT_MAX) > LV_LED_BRIGHT_MIN) : nullptr;
                if (entry.key() == "textarea" && !entry.value().contains("inputMode"))
                    Field(window, content, "textarea", "inputMode", "alphanumeric");
                if(entry.key()=="switch"&&!entry.value().contains("orientation"))Field(window,content,"switch","orientation",0);
                if(entry.key()=="textarea"&&!entry.value().contains("accepted"))Field(window,content,"textarea","accepted",nullptr);
                if(entry.key()=="dropdown")for(const auto* key:{"text","symbol"})if(!entry.value().contains(key))Field(window,content,"dropdown",key,nullptr);
                for (auto field = entry.value().begin(); field != entry.value().end(); ++field) {
                    if (entry.key() == "line" && field.key() == "points") continue;
                    auto* control=Field(window, content, entry.key(), field.key(), field.value(), field.key() == "brightness" ? ledOn : nullptr);
                    if(spinDigit && control)for(uint32_t index=0;index<lv_obj_get_event_count(control);++index) {
                        auto* descriptor=lv_obj_get_event_dsc(control,index);
                        if(lv_event_dsc_get_cb(descriptor)==Change)static_cast<Binding*>(lv_event_dsc_get_user_data(descriptor))->spinDigit=spinDigit;
                    }
                }
                if (entry.key() == "line") LinePointsProperties::Build(window, content, entry.value().value("points", json::array()));
            }
            else Field(window, content, "", entry.key(), entry.value());
        }
        if(lv_obj_get_class(window->GetSelectedObject())==&lv_label_class&&!record.contains("maxLines"))Field(window,content,"","maxLines",0);
        if(lv_obj_get_class(window->GetSelectedObject())==&lv_label_class&&!record.contains("recolor"))Field(window,content,"","recolor",false);
        window->CurrentlyLoadedProp = PropertyWindow::NONE;
        panel->SetVisible(lv_obj_get_child_count(content) != 0);
        window->Drawing(false);
    }
};
#endif
