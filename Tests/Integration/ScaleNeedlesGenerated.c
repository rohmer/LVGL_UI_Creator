#include "ui.h"
#include <stdio.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"Line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static void flush(lv_display_t *display,const lv_area_t *area,uint8_t *data){(void)area;(void)data;lv_display_flush_ready(display);}
int main(void) {
    lv_init();lv_display_t *display=lv_display_create(320,240);CHECK(display);
    static uint8_t pixels[320*16*4];lv_display_set_buffers(display,pixels,NULL,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);lv_display_set_flush_cb(display,flush);
    for(unsigned pass=0;pass<3;++pass) {
        CHECK(ui_init());lv_obj_t *scale=ui_get_object(0,1);CHECK(scale&&lv_obj_get_child_count(scale)==1);
        lv_obj_t *needle=lv_obj_get_child(scale,0);CHECK(lv_obj_has_class(needle,&lv_image_class)&&lv_image_get_src(needle));
        lv_point_t pivot;lv_image_get_pivot(needle,&pivot);CHECK(pivot.x==2&&pivot.y==3&&lv_image_get_rotation(needle)==900);
        lv_obj_update_layout(scale);lv_refr_now(display);ui_deinit();CHECK(ui_get_object(0,1)==NULL);
    }
    lv_deinit();puts("Generated scale image needle compiles, owns static assets and reinitializes cleanly");return 0;
}
