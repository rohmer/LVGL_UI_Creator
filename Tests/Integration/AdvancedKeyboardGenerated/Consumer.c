#include "ui.h"
#include "lv_advanced_keyboard.h"
#include "lv_advanced_keyboard_prediction.h"
#include "../AdvancedKeyboardLanguageKey.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(value) do { if(!(value)){fprintf(stderr,"Advanced Keyboard C consumer line %d: %s\n",__LINE__,#value);return 1;} } while(0)
static void Flush(lv_display_t* display,const lv_area_t* area,uint8_t* data) {(void)area;(void)data;lv_display_flush_ready(display);}
int main(void) {
    unsigned pass;lv_init();
    lv_display_t* display=lv_display_create(640,400);CHECK(display);
    void* pixels=malloc(640*20*4);CHECK(pixels);
    lv_display_set_buffers(display,pixels,NULL,640*20*4,LV_DISPLAY_RENDER_MODE_PARTIAL);lv_display_set_flush_cb(display,Flush);
    lv_obj_t* original=lv_screen_active();
    for(pass=0;pass<3;++pass) {
        CHECK(ui_init());CHECK(ui_init());
        lv_obj_t* keyboard=ui_get_object(0,7);CHECK(keyboard && lv_advanced_keyboard_is_instance(keyboard));
        CHECK(strcmp(lv_advanced_keyboard_get_language(keyboard),"fr-FR")==0);
        CHECK(lv_advanced_keyboard_get_spellcheck(keyboard));
        CHECK(lv_advanced_keyboard_get_autocorrect_threshold(keyboard)==0.9);
        CHECK(lv_advanced_keyboard_get_language_profile_count(keyboard)==2);
        CHECK(lv_advanced_keyboard_get_language_button(keyboard) && !lv_obj_is_hidden(lv_advanced_keyboard_get_language_button(keyboard)));
        CHECK(lv_advanced_keyboard_predictor_contains_folded(lv_advanced_keyboard_get_predictor(keyboard),"b",1));
        CHECK(!lv_advanced_keyboard_predictor_contains_folded(lv_advanced_keyboard_get_predictor(keyboard),"a",1));
        lv_obj_t* keys=lv_advanced_keyboard_get_keyboard(keyboard);CHECK(keys);
        CHECK(strcmp(lv_label_get_text(lv_obj_get_child(lv_obj_get_child(keys,0),0)),"a")==0);
        CHECK(strcmp(lv_label_get_text(lv_obj_get_child(lv_obj_get_child(keys,1),0)),"z")==0);
        lv_obj_t* entry=ui_get_object(0,8);CHECK(entry && lv_obj_has_class(entry,&lv_textarea_class));
        CHECK(lv_obj_get_child_count(keyboard)==2);
        lv_obj_send_event(entry,LV_EVENT_FOCUSED,NULL);CHECK(lv_advanced_keyboard_get_textarea(keyboard)==entry);
        CHECK(!lv_obj_is_hidden(keyboard));
        CHECK(advanced_keyboard_language_key_layout(keyboard,"espace",false));
        CHECK(strcmp(lv_advanced_keyboard_get_text(keyboard),"Hello")==0);
        CHECK(lv_textarea_get_max_length(entry)==64);
        CHECK(strcmp(lv_textarea_get_placeholder_text(entry),"Type a message")==0);
        CHECK(ui_set_v_message("C export"));CHECK(strcmp(lv_advanced_keyboard_get_text(keyboard),"C export")==0);
        lv_textarea_set_text(lv_advanced_keyboard_get_textarea(keyboard),"Typed");
        CHECK(strcmp(ui_variables.v_message,"Typed")==0);
        lv_textarea_set_cursor_pos(entry,2);
        {
            unsigned switch_index;
            for(switch_index=0;switch_index<40;++switch_index) {
                int french=(switch_index%2)!=0;
                CHECK(lv_advanced_keyboard_set_language(keyboard,french?"fr-FR":"en-US"));
                CHECK(strcmp(lv_label_get_text(lv_obj_get_child(lv_obj_get_child(keys,0),0)),french?"a":"q")==0);
                CHECK(lv_advanced_keyboard_predictor_contains_folded(lv_advanced_keyboard_get_predictor(keyboard),french?"b":"a",1));
                CHECK(!lv_advanced_keyboard_predictor_contains_folded(lv_advanced_keyboard_get_predictor(keyboard),french?"a":"b",1));
                CHECK(lv_advanced_keyboard_get_textarea(keyboard)==entry && lv_textarea_get_cursor_pos(entry)==2);
                CHECK(strcmp(lv_textarea_get_text(entry),"Typed")==0 && strcmp(ui_variables.v_message,"Typed")==0);
                CHECK(advanced_keyboard_language_key_layout(keyboard,french?"espace":"space",false));
            }
        }
        lv_obj_t* language_icon=lv_advanced_keyboard_get_language_button(keyboard);
        lv_textarea_set_text(entry,"1.2");
        lv_advanced_keyboard_set_textarea_input_mode(entry,LV_ADVANCED_KEYBOARD_INPUT_NUMERIC);
        lv_textarea_set_cursor_pos(entry,2);
        CHECK(advanced_keyboard_language_key_layout(keyboard,NULL,true));
        CHECK(lv_advanced_keyboard_set_language(keyboard,"en-US"));
        CHECK(lv_advanced_keyboard_predictor_contains_folded(lv_advanced_keyboard_get_predictor(keyboard),"a",1));
        CHECK(!lv_advanced_keyboard_predictor_contains_folded(lv_advanced_keyboard_get_predictor(keyboard),"b",1));
        CHECK(advanced_keyboard_language_key_layout(keyboard,NULL,true));
        CHECK(lv_advanced_keyboard_get_textarea(keyboard)==entry && lv_textarea_get_cursor_pos(entry)==2);
        CHECK(strcmp(lv_textarea_get_text(entry),"1.2")==0 && strcmp(ui_variables.v_message,"1.2")==0);
        {
            uint32_t overlays=lv_obj_get_child_count(lv_layer_top());
            lv_obj_send_event(language_icon,LV_EVENT_CLICKED,NULL);
            CHECK(lv_obj_get_child_count(lv_layer_top())==overlays);
        }
        {
            const lv_advanced_keyboard_input_mode_t modes[]={LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC,
                LV_ADVANCED_KEYBOARD_INPUT_UPPERCASE,LV_ADVANCED_KEYBOARD_INPUT_LOWERCASE};
            unsigned index;
            for(index=0;index<3;++index) {
                lv_advanced_keyboard_set_textarea_input_mode(entry,modes[index]);lv_textarea_set_cursor_pos(entry,2);
                CHECK(lv_advanced_keyboard_get_language_button(keyboard)==language_icon);
                CHECK(advanced_keyboard_language_key_layout(keyboard,"space",false));
                CHECK(lv_advanced_keyboard_get_textarea(keyboard)==entry && lv_textarea_get_cursor_pos(entry)==2);
                CHECK(strcmp(lv_textarea_get_text(entry),"1.2")==0 && strcmp(ui_variables.v_message,"1.2")==0);
            }
        }
        lv_refr_now(display);ui_deinit();CHECK(lv_screen_active()==original);ui_deinit();
    }
    lv_display_delete(display);lv_deinit();free(pixels);
    puts("Standalone C11 keyboard repeatedly switched language/model pairs without changing target, text, cursor or bindings across three lifetimes");return 0;
}
