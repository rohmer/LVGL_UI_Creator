#include "ui.h"
#include <lvgl.h>
#include <stdio.h>
#include <string.h>
#define CHECK(value) do {if(!(value)){fprintf(stderr,"Line %d: %s\n",__LINE__,#value);return 1;}}while(0)
static void flush(lv_display_t* display,const lv_area_t* area,uint8_t* pixels){(void)area;(void)pixels;lv_display_flush_ready(display);}
int main(void)
{
    lv_init();lv_display_t* display=lv_display_create(320,240);CHECK(display);
    static uint8_t pixels[320*16*4];lv_display_set_buffers(display,pixels,NULL,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display,flush);
    for(unsigned pass=0;pass<3;++pass) {
        CHECK(ui_init());lv_obj_t* label=ui_get_object(0,1);lv_obj_t* spin=ui_get_object(0,2);
        CHECK(label && lv_label_get_recolor(label));CHECK(!strcmp(lv_label_get_text(label),"Ready #ff0000 alarm#"));
        CHECK(spin && lv_spinbox_get_step(spin)==100);lv_spinbox_increment(spin);CHECK(lv_spinbox_get_value(spin)==12445);
        lv_refr_now(display);ui_deinit();CHECK(!ui_get_object(0,1));
    }
    lv_display_delete(display);lv_deinit();puts("Generated inline label colors and initial spinbox digit rendered and reinitialized successfully");return 0;
}
