#include <lvgl_pb_esp32.h>
#include <lv_advanced_keyboard.h>
#include <lv_advanced_keyboard_prediction.h>
#include "../../AdvancedKeyboardLanguageKey.h"
#include <Serialization/ObjectSerializer.h>
#include <Serialization/Protobuf.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

#if !LVSERIAL_USE_ADVANCED_KEYBOARD || !LV_USE_BUTTON || !LV_USE_LABEL || !LV_USE_TEXTAREA
#error Advanced Keyboard requires its implementation, button, label and textarea
#endif
#if LV_USE_KEYBOARD || LV_USE_BUTTONMATRIX || LV_USE_DROPDOWN || LV_USE_FLEX || LV_USE_CHART || LV_USE_CANVAS || LV_USE_IMAGE
#error Unrelated widgets and layouts must remain excluded from this profile
#endif

namespace {
void Require(bool value, const char* message) { if(!value) throw std::runtime_error(message); }
size_t flushes=0, changes=0;
void Flush(lv_display_t* display, const lv_area_t*, uint8_t*) { ++flushes;lv_display_flush_ready(display); }
void Changed(lv_event_t*) { ++changes; }
}

int main()
{
    try {
        const auto types=Serialization::ObjectSerializer::SupportedTypes();
        Require(std::find(types.begin(),types.end(),"advancedKeyboard")!=types.end(),"Advanced Keyboard missing from the minimal registry");
        Require(std::find(types.begin(),types.end(),"keyboard")==types.end(),"Built-in keyboard entered the minimal registry");
        Require(lvgl_pb_embedded_project_count==1,"Expected one keyboard fixture");
        const auto& input=lvgl_pb_embedded_projects[0];
        lv_init();
        auto* display=lv_display_create(640,400);Require(display,"Cannot create display");
        lv_display_set_color_format(display,LV_COLOR_FORMAT_RGB565);
        const size_t bufferBytes=640u*16u*2u;
        auto* pixels=std::malloc(bufferBytes);Require(pixels,"Cannot allocate display buffer");
        lv_display_set_buffers(display,pixels,nullptr,static_cast<uint32_t>(bufferBytes),LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(display,Flush);
        auto* previous=lv_screen_active();
        const auto unsupported=Serialization::Protobuf::Encode(Serialization::EntityKind::Project,"project",
            {{"obj",{{{"oid",0},{"par",-1},{"base",nlohmann::json::object()},{"chart",nlohmann::json::object()}}}}});
        for(int cycle=0;cycle<3;++cycle) {
            char error[512]{};lvgl_runtime_t* runtime=nullptr;
            Require(lvgl_runtime_load_memory(input.data,input.size,nullptr,&runtime,error,sizeof error),error);
            auto* keyboard=lvgl_runtime_object(runtime,0,7);
            Require(keyboard && lv_advanced_keyboard_is_instance(keyboard),"Runtime did not create the native typing view");
            Require(lv_advanced_keyboard_get_spellcheck(keyboard) && lv_advanced_keyboard_get_autocorrect_threshold(keyboard)==0.9,
                    "Minimal Protobuf runtime lost spelling/confidence settings");
            auto* textarea=lvgl_runtime_object(runtime,0,8);
            Require(textarea && lv_obj_get_class(textarea)==&lv_textarea_class,"External textarea missing");
            Require(lv_advanced_keyboard_bound_textarea_count(keyboard)==1,"External textarea was not registered");
            Require(!lv_advanced_keyboard_get_textarea(keyboard) && lv_obj_is_hidden(keyboard),"Keyboard appeared before a textarea received focus");
            lv_obj_add_state(textarea,LV_STATE_FOCUSED);lv_obj_send_event(textarea,LV_EVENT_FOCUSED,nullptr);
            Require(lv_advanced_keyboard_get_textarea(keyboard)==textarea && !lv_obj_is_hidden(keyboard),"Focus did not activate the keyboard popup");
            Require(lv_advanced_keyboard_get_keyboard(keyboard),"Native keys missing");
            Require(lv_advanced_keyboard_get_language_profile_count(keyboard)==2 &&
                    lv_advanced_keyboard_get_language_button(keyboard) &&
                    !lv_obj_is_hidden(lv_advanced_keyboard_get_language_button(keyboard)),
                    "Minimal keyboard omitted its language selector");
            Require(advanced_keyboard_language_key_layout(keyboard,"space",false),"Minimal language selection is not integrated into the key grid");
            auto* predictor=lv_advanced_keyboard_get_predictor(keyboard);
#if LVSERIAL_USE_ADVANCED_KEYBOARD_PREDICTION
            Require(predictor && lv_advanced_keyboard_predictor_node_count(predictor)>0,"Built-in trie predictor missing");
            lv_advanced_keyboard_suggestion_t suggestions[3]{};
            Require(lv_advanced_keyboard_predictor_suggest_folded(predictor,"th",2,nullptr,0,nullptr,0,suggestions,3)>0,"Embedded trie did not provide real suggestions");
#else
            Require(!predictor,"A predictor entered the no-model profile");
#endif
            Require(std::strcmp(lv_advanced_keyboard_get_text(keyboard),"Hello")==0,"Initial variable did not reach the editor");
            Require(std::strcmp(lv_textarea_get_placeholder_text(textarea),"Type a message")==0,"Placeholder was not restored");
            Require(lv_textarea_get_max_length(textarea)==64,"Maximum length was not restored");
            lvgl_runtime_value_t value{};value.type=LVGL_RUNTIME_STRING;value.string_value="Bound text";
            Require(lvgl_runtime_set_variable(runtime,"message",&value),"Cannot set the bound text variable");
            Require(std::strcmp(lv_advanced_keyboard_get_text(keyboard),"Bound text")==0,"Variable setter missed the typing view");
            changes=0;lv_obj_add_event_cb(keyboard,Changed,LV_EVENT_VALUE_CHANGED,nullptr);
            lv_textarea_set_text(textarea,"Typed text");
            Require(changes>0,"Editor changes were not propagated to the widget root");
            Require(lvgl_runtime_get_variable(runtime,"message",&value) && value.type==LVGL_RUNTIME_STRING &&
                    std::strcmp(value.string_value,"Typed text")==0,"Editor changes did not update the bound variable");
            lv_textarea_set_cursor_pos(textarea,3);
            for(unsigned pass=0;pass<24;++pass) {
                const bool french=(pass%2)==0;
                Require(lv_advanced_keyboard_set_language(keyboard,french?"fr-FR":"en-US"),
                        "Minimal keyboard could not switch its configured language");
                Require(std::strcmp(lv_advanced_keyboard_get_language(keyboard),french?"fr-FR":"en-US")==0 &&
                        lv_advanced_keyboard_get_textarea(keyboard)==textarea && lv_textarea_get_cursor_pos(textarea)==3 &&
                        std::strcmp(lv_textarea_get_text(textarea),"Typed text")==0,
                        "Minimal language switching changed the language, target, cursor or text");
                auto* activePredictor=lv_advanced_keyboard_get_predictor(keyboard);
#if LVSERIAL_USE_ADVANCED_KEYBOARD_PREDICTION
                if(french)
                    Require(activePredictor && lv_advanced_keyboard_predictor_node_count(activePredictor)==4 &&
                            lv_advanced_keyboard_predictor_contains_folded(activePredictor,"b",1) &&
                            !lv_advanced_keyboard_predictor_contains_folded(activePredictor,"a",1),
                            "Minimal French profile did not load its distinct custom model");
                else {
                    lv_advanced_keyboard_suggestion_t words[3]{};
                    Require(activePredictor && lv_advanced_keyboard_predictor_suggest_folded(activePredictor,
                            "th",2,nullptr,0,nullptr,0,words,3)>0,"Minimal English profile did not restore its model");
                }
#else
                Require(!activePredictor,"Language switching created a predictor in the no-model profile");
#endif
                Require(lvgl_runtime_get_variable(runtime,"message",&value) &&
                        std::strcmp(value.string_value,"Typed text")==0,"Language switching changed the bound variable");
                Require(advanced_keyboard_language_key_layout(keyboard,french?"espace":"space",false),
                        "Minimal language switching lost key placement or styling");
            }
            Require(lv_advanced_keyboard_set_language(keyboard,"fr-FR"),"Cannot select a transient language before saving");
            const auto saved=Serialization::ObjectSerializer::SerializeObject(keyboard);
            Require(saved.contains("advancedKeyboard") && !saved["advancedKeyboard"].contains("text") &&
                    saved["advancedKeyboard"]["targetOid"]==8,"External textarea association serialization changed");
            Require(saved["advancedKeyboard"]["spellcheck"]==true && saved["advancedKeyboard"]["autocorrectThreshold"]==0.9,
                    "Minimal serializer lost spelling/confidence settings");
            Require(saved["advancedKeyboard"]["multiLanguage"]==true && saved["advancedKeyboard"]["language"]=="en-US" &&
                    saved["advancedKeyboard"]["languages"].size()==2,"Minimal serializer overwrote the authored startup language");
            auto* languageIcon=lv_advanced_keyboard_get_language_button(keyboard);
            lv_textarea_set_text(textarea,"1.2");
            lv_advanced_keyboard_set_textarea_input_mode(textarea,LV_ADVANCED_KEYBOARD_INPUT_NUMERIC);
            lv_textarea_set_cursor_pos(textarea,2);
            Require(advanced_keyboard_language_key_layout(keyboard,nullptr,true),"Minimal numeric layout did not hide its language icon and restore twelve keys");
            const auto overlays=lv_obj_get_child_count(lv_layer_top());
            lv_obj_send_event(lv_advanced_keyboard_get_language_button(keyboard),LV_EVENT_CLICKED,nullptr);
            Require(lv_obj_get_child_count(lv_layer_top())==overlays,"The hidden numeric language icon opened a menu");
            Require(lv_advanced_keyboard_set_language(keyboard,"en-US") &&
                    lv_obj_get_child_count(lv_layer_top())==overlays,"Programmatic numeric language selection opened a menu");
            Require(advanced_keyboard_language_key_layout(keyboard,nullptr,true) &&
                    lv_advanced_keyboard_get_textarea(keyboard)==textarea && lv_textarea_get_cursor_pos(textarea)==2 &&
                    std::strcmp(lv_textarea_get_text(textarea),"1.2")==0,"Numeric language switching changed the target input");
            for(const auto mode:{LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC,LV_ADVANCED_KEYBOARD_INPUT_UPPERCASE,LV_ADVANCED_KEYBOARD_INPUT_LOWERCASE}) {
                lv_advanced_keyboard_set_textarea_input_mode(textarea,mode);lv_textarea_set_cursor_pos(textarea,2);
                Require(lv_advanced_keyboard_get_language_button(keyboard)==languageIcon &&
                        advanced_keyboard_language_key_layout(keyboard,"space",false),"Text/case mode did not restore the same square language icon");
                Require(lv_advanced_keyboard_get_textarea(keyboard)==textarea && lv_textarea_get_cursor_pos(textarea)==2 &&
                        std::strcmp(lv_textarea_get_text(textarea),"1.2")==0,"Restoring the language icon changed its target input");
            }
            auto* root=lvgl_runtime_screen(runtime,0);Require(root,"Loaded screen missing");
            lv_obj_update_layout(root);const auto previousFlushes=flushes;
            lv_obj_invalidate(root);lv_tick_inc(160);lv_timer_handler();lv_refr_now(display);
            Require(flushes>previousFlushes,"Advanced Keyboard did not render to the display");
            lvgl_runtime_t* rejected=reinterpret_cast<lvgl_runtime_t*>(1);
            Require(!lvgl_runtime_load_memory(unsupported.data(),unsupported.size(),nullptr,&rejected,error,sizeof error) && !rejected,"Disabled chart was accepted");
            Require(lv_screen_active()==root,"Rejected data changed the active keyboard screen");
            lvgl_runtime_destroy(runtime);
            Require(lv_screen_active()==previous,"Destroy did not restore the previous screen");
        }
        lv_display_delete(display);lv_deinit();std::free(pixels);
        std::puts("Minimal Advanced Keyboard link/render, Protobuf settings, two-way text binding, root events and lifetimes passed");
        return 0;
    }catch(const std::exception& error){std::fprintf(stderr,"%s\n",error.what());return 1;}
}
