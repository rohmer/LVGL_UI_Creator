#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern int test_native_pressed_calls(void);
extern int test_native_deleted_calls(void);
extern int test_native_child_calls(void);
extern int test_native_bubbled_child_calls(void);
extern int test_native_custom_ready_calls(void);
extern int test_native_custom_changed_calls(void);
static void count_entry_changes(lv_event_t *event) { ++*(int *)lv_event_get_user_data(event); }
#define CHECK(value) do {if(!(value)){fprintf(stderr,"Interaction check failed at %d: %s (%s)\n",__LINE__,#value,ui_last_action_error());return 1;}}while(0)
int main(void) {
    lv_obj_t *source,*entry,*panel,*navigate,*return_button,*code_button,*shared_button,*code_slider,*child;
    lv_init();
#if LVGL_VERSION_MAJOR >= 9
    CHECK(lv_display_create(320,240));
#else
    lv_disp_drv_t driver;lv_disp_drv_init(&driver);driver.hor_res=320;driver.ver_res=240;CHECK(lv_disp_drv_register(&driver));
#endif
    CHECK(ui_init());source=ui_get_object(0,7);entry=ui_get_object(0,9);panel=ui_get_object(0,10);navigate=ui_get_object(0,11);return_button=ui_get_object(1,20);
    CHECK(source&&entry&&panel&&navigate&&return_button);
    lv_obj_set_clickable(panel,true);
    lv_obj_send_event(source,LV_EVENT_CLICKED,NULL);
    CHECK(ui_variables.v_count==0);CHECK(lv_obj_has_state(entry,LV_STATE_USER_4));CHECK(!lv_obj_is_hidden(panel));CHECK(lv_obj_is_clickable(panel));
    lv_textarea_set_text(entry,"17");lv_obj_send_event(source,LV_EVENT_CLICKED,NULL);
    CHECK(ui_variables.v_count==2);CHECK(!lv_obj_has_state(entry,LV_STATE_USER_4));CHECK(lv_obj_is_hidden(panel));CHECK(lv_obj_is_clickable(panel));CHECK(!strcmp(ui_variables.v_caption,"After"));CHECK(ui_variables.v_temperature==0.75);
    lv_obj_send_event(source,LV_EVENT_READY,NULL);CHECK(!lv_obj_is_hidden(panel));CHECK(lv_obj_is_clickable(panel));
    lv_obj_send_event(source,LV_EVENT_READY,NULL);CHECK(lv_obj_is_hidden(panel));CHECK(lv_obj_is_clickable(panel));
    lv_obj_send_event(source,LV_EVENT_VALUE_CHANGED,NULL);CHECK(!strcmp(ui_variables.v_caption,"Compared"));
    CHECK(ui_set_v_enabled(false));lv_obj_send_event(source,LV_EVENT_CLICKED,NULL);CHECK(ui_variables.v_count==2);
    lv_obj_send_event(navigate,LV_EVENT_READY,NULL);CHECK(lv_screen_active()==ui_get_screen(1));lv_obj_send_event(return_button,LV_EVENT_CLICKED,NULL);CHECK(lv_screen_active()==ui_get_screen(0));CHECK(!lv_obj_is_hidden(panel));CHECK(lv_obj_is_clickable(panel));
    code_button=ui_get_object(0,30);shared_button=ui_get_object(0,31);code_slider=ui_get_object(0,32);
    CHECK(code_button&&shared_button&&code_slider);CHECK(test_native_pressed_calls()==0);CHECK(test_native_child_calls()==0);
    lv_obj_send_event(code_button,LV_EVENT_PRESSED,NULL);lv_obj_send_event(shared_button,LV_EVENT_PRESSED,NULL);
    CHECK(test_native_pressed_calls()==2);CHECK(lv_obj_get_style_border_width(code_button,LV_PART_MAIN)==3);
    lv_obj_send_event(code_button,LV_EVENT_CLICKED,NULL);CHECK(!strcmp(ui_variables.v_caption,"Native C"));
    lv_obj_send_event(code_button,LV_EVENT_READY,NULL);CHECK(!strcmp(ui_variables.v_caption,"Native C"));
    lv_obj_send_event(code_slider,LV_EVENT_VALUE_CHANGED,NULL);CHECK(ui_variables.v_count==9);
    lv_obj_send_event(code_button,LV_EVENT_LONG_PRESSED,NULL);CHECK(ui_variables.v_count==16);
    child=lv_obj_create(ui_get_object(0,35));CHECK(child);CHECK(test_native_child_calls()>0);CHECK(lv_obj_create(child));CHECK(test_native_bubbled_child_calls()>0);lv_obj_delete(child);
    {lv_obj_t *custom=ui_get_object(0,36),*input=lv_obj_get_child(custom,1);int changed=test_native_custom_changed_calls(),entry_changes=0;CHECK(custom&&input);lv_obj_send_event(input,LV_EVENT_READY,NULL);CHECK(test_native_custom_ready_calls()==1);CHECK(lv_obj_is_hidden(custom));lv_obj_add_event_cb(input,count_entry_changes,LV_EVENT_VALUE_CHANGED,&entry_changes);lv_textarea_set_text(input,"custom edit");lv_obj_remove_event_cb_with_user_data(input,count_entry_changes,&entry_changes);CHECK(entry_changes>0);CHECK(test_native_custom_changed_calls()==changed+entry_changes);}
    {lv_obj_t *custom=ui_get_object(0,37),*input=lv_obj_get_child(custom,1);CHECK(custom&&input);CHECK(ui_set_v_caption("Before entry deletion"));lv_obj_send_event(input,LV_EVENT_READY,NULL);CHECK(ui_get_object(0,37)==custom);CHECK(lv_obj_get_child_count(custom)==3);CHECK(!strcmp(ui_variables.v_caption,"Before entry deletion"));}
    lv_obj_send_event(ui_get_object(0,33),LV_EVENT_CLICKED,NULL);CHECK(!ui_get_object(0,33));CHECK(test_native_deleted_calls()==1);
    CHECK(!strcmp(ui_variables.v_caption,"Deleted live source"));
    lv_obj_send_event(ui_get_object(0,34),LV_EVENT_CLICKED,NULL);CHECK(ui_variables.v_count==0);CHECK(!strcmp(ui_variables.v_caption,"Before"));
    CHECK(test_native_deleted_calls()==1);source=ui_get_object(0,7);panel=ui_get_object(0,10);entry=ui_get_object(0,9);CHECK(source&&panel&&entry);lv_textarea_set_text(entry,"17");
    lv_obj_delete(panel);CHECK(ui_get_object(0,10)==NULL);lv_obj_send_event(source,LV_EVENT_CLICKED,NULL);CHECK(*ui_last_action_error());
    ui_deinit();CHECK(test_native_deleted_calls()==1);CHECK(ui_init());CHECK(ui_variables.v_count==0);ui_deinit();CHECK(test_native_deleted_calls()==1);
#if LVGL_VERSION_MAJOR >= 9
    lv_deinit();
#endif
    puts("Generated interaction callbacks passed");return 0;
}
