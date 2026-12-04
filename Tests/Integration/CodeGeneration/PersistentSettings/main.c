#include "ui.h"
#include "ui_requirements.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#define CHECK(value) do { if (!(value)) { fprintf(stderr,"Settings check %d failed: %s (%s)\n",__LINE__,#value,ui_settings_error()); return 1; } } while(0)
static unsigned reads,writes,commits;
static bool fail_read,fail_write,fail_commit,wrong_type,large_unsigned,bad_date,bad_double;
static bool reentry_succeeded;
static int64_t saved_level=20,staged_level;
static bool saved_enabled=true;
static lvgl_settings_type_t written_type;
static char saved_name[64]="",staged_name[64]="";
static lvgl_settings_result_t read_setting(void *context,const char *store,const char *key,lvgl_settings_type_t type,lvgl_settings_value_t *value)
{
    (void)context;(void)store;++reads;memset(value,0,sizeof *value);value->type=type;
    if(ui_set_v_level(91) || ui_show_screen(0) || ui_init())reentry_succeeded=true;
    ui_deinit(); /* A forbidden provider reentry cannot tear down its caller. */
    if (!strcmp(key,"level")) {if(fail_read)return LVGL_SETTINGS_ERROR;value->integer_value=saved_level;if(wrong_type)value->type=LVGL_SETTINGS_BOOL;}
    else if (!strcmp(key,"name")) {if(!saved_name[0])return LVGL_SETTINGS_MISSING;value->string_value=saved_name;}
    else if (!strcmp(key,"enabled")) value->boolean_value=saved_enabled;
    else if (!strcmp(key,"manual")) value->integer_value=100;
    else if (!strcmp(key,"delayed")) value->integer_value=5;
    else if (!strcmp(key,"unsigned")) value->unsigned_value=large_unsigned?UINT64_MAX:42;
    else if (!strcmp(key,"date")) value->string_value=bad_date?"2026-02-30":"2026-12-03";
    else if (!strcmp(key,"time")) value->string_value="12:34:56";
    else if (!strcmp(key,"fraction")) value->real_value=bad_double?NAN:0.75;
    else if (!strcmp(key,"timestamp")) value->integer_value=1796299200123LL;
    else if (!strcmp(key,"duration")) value->integer_value=2000;
    else if (!strcmp(key,"readonly")) value->integer_value=99;
    else return LVGL_SETTINGS_MISSING;
    return LVGL_SETTINGS_OK;
}
static lvgl_settings_result_t write_setting(void *context,const char *store,const char *key,const lvgl_settings_value_t *value)
{
    (void)context;(void)store;++writes;written_type=value->type;
    if(ui_set_v_level(91) || ui_refresh_settings() || ui_commit_settings())reentry_succeeded=true;
    ui_deinit();
    if(fail_write)return LVGL_SETTINGS_ERROR;
    if (!strcmp(key,"level")) staged_level=value->integer_value;
    if (!strcmp(key,"name")) snprintf(staged_name,sizeof staged_name,"%s",value->string_value);
    if (!strcmp(key,"enabled")) saved_enabled=value->boolean_value;
    return LVGL_SETTINGS_OK;
}
static lvgl_settings_result_t commit_setting(void *context,const char *store)
{
    (void)context;(void)store;++commits;
    if(fail_commit)return LVGL_SETTINGS_ERROR;
    saved_level=staged_level;
    if(staged_name[0])snprintf(saved_name,sizeof saved_name,"%s",staged_name);
    return LVGL_SETTINGS_OK;
}
static const lvgl_settings_provider_t provider={read_setting,write_setting,commit_setting};
#if LVGL_VERSION_MAJOR >= 9
static void flush(lv_display_t *display,const lv_area_t *area,uint8_t *pixels) { (void)area;(void)pixels;lv_display_flush_ready(display); }
#else
static void flush(lv_disp_drv_t *display,const lv_area_t *area,lv_color_t *pixels) { (void)area;(void)pixels;lv_disp_flush_ready(display); }
#endif
static void send(lv_obj_t *object,lv_event_code_t code) { lv_obj_send_event(object,code,NULL); }
int main(void)
{
    unsigned before,commit_before;
    setvbuf(stdout,NULL,_IONBF,0);puts("settings: initialize");
    lv_init();
#if LVGL_VERSION_MAJOR >= 9
    static uint8_t pixels[320*16*4];lv_display_t *display=lv_display_create(320,240);CHECK(display);
    lv_display_set_buffers(display,pixels,NULL,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);lv_display_set_flush_cb(display,flush);
#else
    static lv_color_t pixels[320*16];static lv_disp_draw_buf_t draw;static lv_disp_drv_t driver;
    lv_disp_draw_buf_init(&draw,pixels,NULL,320*16);lv_disp_drv_init(&driver);driver.hor_res=320;driver.ver_res=240;driver.draw_buf=&draw;driver.flush_cb=flush;
    CHECK(lv_disp_drv_register(&driver));
#endif
    puts("settings: create UI");CHECK(ui_init());CHECK(ui_settings_pending_count()==0);CHECK(reads==0 && writes==0);
    CHECK(ui_set_settings_provider(&provider,NULL));CHECK(reads==12 && writes==0 && commits==0);
    CHECK(!reentry_succeeded && ui_get_object(0,1));
    CHECK(ui_variables.v_level==20 && lv_slider_get_value(ui_get_object(0,1))==20);
    CHECK(lv_slider_get_value(ui_get_object(0,14))==7); /* Input-only is never loaded. */
    CHECK(!strcmp(lv_label_get_text(ui_get_object(0,2)),"20"));
    CHECK(!strcmp(ui_variables.v_name,"Default"));CHECK(ui_variables.v_enabled);
    CHECK(ui_variables.v_unsigned==42 && ui_variables.v_fraction==0.75);
    CHECK(!strcmp(ui_variables.v_date,"2026-12-03") && !strcmp(ui_variables.v_time,"12:34:56"));
    CHECK(ui_variables.v_timestamp==1796299200123LL && ui_variables.v_duration==2000);
    CHECK(ui_settings_pending_count()==0);

    puts("settings: interactive saves");
    /* Shared peers update per drag, while durable writes wait for release. */
    lv_slider_set_value(ui_get_object(0,1),30,LV_ANIM_OFF);send(ui_get_object(0,1),LV_EVENT_VALUE_CHANGED);
    CHECK(ui_variables.v_level==30 && writes==0 && ui_settings_pending_count()==1);
    CHECK(!strcmp(lv_label_get_text(ui_get_object(0,2)),"30"));
    send(ui_get_object(0,1),LV_EVENT_RELEASED);CHECK(writes==1 && commits==1 && saved_level==30);
    before=writes;CHECK(ui_set_v_level(30));CHECK(ui_commit_settings());CHECK(writes==before);
    CHECK(lv_slider_get_value(ui_get_object(0,14))==7);

    /* No save per character; Enter/defocus flushes once. */
    lv_textarea_set_text(ui_get_object(0,3),"Edited");send(ui_get_object(0,3),LV_EVENT_VALUE_CHANGED);
    CHECK(writes==before && ui_settings_pending_count()==1);
    send(ui_get_object(0,3),LV_EVENT_READY);CHECK(writes==before+1 && !strcmp(saved_name,"Edited"));
    send(ui_get_object(0,3),LV_EVENT_DEFOCUSED);CHECK(writes==before+1);
    before=writes;lv_obj_remove_state(ui_get_object(0,4),LV_STATE_CHECKED);send(ui_get_object(0,4),LV_EVENT_VALUE_CHANGED);
    CHECK(writes==before+1 && !saved_enabled && written_type==LVGL_SETTINGS_BOOL);

    /* Manual policy and read-only directions. */
    before=writes;CHECK(ui_set_v_manual(101));send(ui_get_object(0,5),LV_EVENT_RELEASED);
    CHECK(writes==before && ui_settings_pending_count()==1);
    CHECK(ui_refresh_settings());CHECK(ui_variables.v_manual==101 && ui_settings_pending_count()==1 && writes==before);
    CHECK(ui_commit_settings());CHECK(writes==before+1 && ui_settings_pending_count()==0);
    before=writes;CHECK(ui_set_v_readonly(55));CHECK(ui_set_v_fraction(0.9));CHECK(ui_commit_settings());
    CHECK(writes==before && ui_settings_pending_count()==0);
    CHECK(ui_variables.v_saveonly==7 && lv_spinbox_get_value(ui_get_object(0,15))==7);
    before=writes;lv_spinbox_set_value(ui_get_object(0,15),88);send(ui_get_object(0,15),LV_EVENT_VALUE_CHANGED);
    CHECK(ui_variables.v_saveonly==88 && ui_settings_pending_count()==1 && writes==before);
    CHECK(ui_commit_settings());CHECK(writes==before+1);

    puts("settings: debounce");
    /* Quiet-period debounce resets on each new edit. */
    before=writes;CHECK(ui_set_v_delayed(6));lv_tick_inc(300);lv_timer_handler();CHECK(writes==before);
    CHECK(ui_set_v_delayed(7));lv_tick_inc(300);lv_timer_handler();CHECK(writes==before);
    lv_tick_inc(250);lv_timer_handler();CHECK(writes==before+1 && ui_settings_pending_count()==0);

    puts("settings: provider faults");
    /* Stage and durability failures remain pending and can be retried. */
    fail_write=true;CHECK(ui_set_v_level(40));before=writes;CHECK(!ui_commit_settings());
    CHECK(writes==before+1 && ui_settings_pending_count()==1 && saved_level==30 && ui_settings_error()[0]);
    fail_write=false;fail_commit=true;CHECK(!ui_commit_settings());CHECK(ui_settings_pending_count()==1 && saved_level==30);
    fail_commit=false;CHECK(ui_commit_settings());CHECK(saved_level==40 && ui_settings_pending_count()==0);
    CHECK(!ui_settings_error()[0]);

    /* A read error or wrong type cannot be converted to an absent key or overwritten. */
    fail_read=true;CHECK(!ui_refresh_settings());CHECK(ui_set_v_level(41));before=writes;CHECK(!ui_commit_settings());
    CHECK(writes==before && ui_settings_pending_count()==1);fail_read=false;CHECK(ui_refresh_settings());
    CHECK(ui_variables.v_level==41 && ui_settings_pending_count()==1);CHECK(ui_commit_settings());CHECK(saved_level==41);
    before=writes;
    wrong_type=true;CHECK(!ui_refresh_settings());CHECK(ui_set_v_level(42));CHECK(!ui_commit_settings());CHECK(writes==before);
    wrong_type=false;CHECK(ui_refresh_settings());CHECK(ui_variables.v_level==42 && ui_settings_pending_count()==1);CHECK(ui_commit_settings());
    large_unsigned=true;CHECK(!ui_refresh_settings());CHECK(ui_variables.v_unsigned==42);large_unsigned=false;CHECK(ui_refresh_settings());
    bad_date=true;CHECK(!ui_refresh_settings());CHECK(!strcmp(ui_variables.v_date,"2026-12-03"));bad_date=false;CHECK(ui_refresh_settings());
    bad_double=true;CHECK(!ui_refresh_settings());CHECK(ui_variables.v_fraction==0.75);bad_double=false;CHECK(ui_refresh_settings());

    /* Partial dates remain editable; only a valid completed ISO date is staged. */
    before=writes;CHECK(ui_set_v_date("2026-"));CHECK(!ui_commit_settings());CHECK(writes==before && ui_settings_pending_count()==1);
    CHECK(ui_set_v_date("2026-02-30"));CHECK(!ui_commit_settings());CHECK(writes==before);
    CHECK(ui_set_v_date("2028-02-29"));CHECK(ui_commit_settings());CHECK(written_type==LVGL_SETTINGS_DATE);
    CHECK(ui_set_v_time("24:00:00"));CHECK(!ui_commit_settings());CHECK(ui_set_v_time("23:59:59"));CHECK(ui_commit_settings());CHECK(written_type==LVGL_SETTINGS_TIME);
    CHECK(!ui_set_v_unsigned(-1));CHECK(ui_set_v_unsigned(43));CHECK(ui_commit_settings());CHECK(written_type==LVGL_SETTINGS_UINT64);
    CHECK(ui_set_v_duration(2500));CHECK(ui_commit_settings());CHECK(written_type==LVGL_SETTINGS_DURATION);

    /* Several writes to one store have one durability barrier. */
    CHECK(ui_set_v_level(50));CHECK(ui_set_v_manual(102));commit_before=commits;
    CHECK(ui_commit_settings());CHECK(commits==commit_before+1 && ui_settings_pending_count()==0);
    CHECK(ui_set_v_manual(103));CHECK(!ui_set_settings_provider(NULL,NULL));
    CHECK(ui_commit_settings());CHECK(ui_set_settings_provider(NULL,NULL));
    CHECK(ui_set_v_delayed(8));before=writes;ui_deinit();lv_tick_inc(1000);lv_timer_handler();CHECK(writes==before);
    CHECK(ui_init());CHECK(ui_settings_pending_count()==0 && ui_variables.v_level==10);ui_deinit();
    puts("Generated persistent-settings contracts passed");return 0;
}
