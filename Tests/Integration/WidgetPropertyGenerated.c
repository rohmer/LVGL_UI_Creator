#include "ui.h"
#include <src/widgets/scale/lv_scale_private.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"Line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static void flush(lv_display_t *display,const lv_area_t *area,uint8_t *data) {(void)area;(void)data;lv_display_flush_ready(display);}
int main(void) {
    static uint8_t pixels[320*16*4];
    lv_init();lv_display_t *display=lv_display_create(320,240);CHECK(display);
    lv_display_set_buffers(display,pixels,NULL,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);lv_display_set_flush_cb(display,flush);
    for(unsigned pass=0;pass<3;++pass) {
        CHECK(ui_init());
        CHECK(lv_label_get_max_lines(ui_get_object(0,1))==2);
        lv_obj_t *label=ui_get_object(0,1);
        CHECK(lv_obj_get_style_width(label,LV_PART_MAIN)==LV_PCT(50) && lv_obj_get_style_min_width(label,LV_PART_MAIN)==40 && lv_obj_get_style_max_width(label,LV_PART_MAIN)==250);
        CHECK(lv_obj_get_style_pad_left(label,LV_PART_MAIN)==7 && (lv_color_to_u32(lv_obj_get_style_bg_color(label,LV_PART_MAIN))&0xffffffu)==0x123456u);
        CHECK(lv_obj_is_clickable(label) && lv_obj_is_scrollable(label) && lv_obj_get_scroll_dir(label)==LV_DIR_VER && !lv_obj_is_scroll_elastic(label));
        CHECK(lv_switch_get_orientation(ui_get_object(0,2))==LV_SWITCH_ORIENTATION_VERTICAL);
        lv_scale_t *scale=(lv_scale_t *)ui_get_object(0,3);CHECK(scale && scale->post_draw && scale->draw_ticks_on_top);
        CHECK(scale->custom_label_cnt==3 && !strcmp(scale->txt_src[0],"Low") && !strcmp(scale->txt_src[2],"High") && !scale->txt_src[3]);
        CHECK(lv_ll_get_len(&scale->section_ll)==2);
        unsigned found=0;
        for(lv_scale_section_t *section=lv_ll_get_head(&scale->section_ll);section;section=lv_ll_get_next(&scale->section_ll,section)) {
            if(section->range_min!=0)continue;
            lv_style_value_t value;
            CHECK(section->main_style && section->indicator_style && section->range_max==49);
            CHECK(lv_style_get_prop(section->main_style,LV_STYLE_ARC_WIDTH,&value)==LV_STYLE_RES_FOUND && value.num==6);
            CHECK(lv_style_get_prop(section->indicator_style,LV_STYLE_TEXT_FONT,&value)==LV_STYLE_RES_FOUND && value.ptr==LV_FONT_DEFAULT);found=1;
        }
        CHECK(found);
        lv_obj_t *calendar=ui_get_object(0,4),*header=NULL;
        for(uint32_t index=0;index<lv_obj_get_child_count(calendar);++index)if(lv_obj_get_class(lv_obj_get_child(calendar,index))==&lv_calendar_header_dropdown_class)header=lv_obj_get_child(calendar,index);
        CHECK(header && !strcmp(lv_dropdown_get_options(lv_obj_get_child(header,0)),"2028\n2027\n2026"));
        lv_dropdown_set_selected(lv_obj_get_child(header,0),1);lv_obj_send_event(lv_obj_get_child(header,0),LV_EVENT_VALUE_CHANGED,NULL);
        CHECK(lv_calendar_get_showed_date(calendar)->year==2027);
        lv_obj_t *window=ui_get_object(0,5),*header_part=lv_obj_get_child(window,0),*content=lv_obj_get_child(window,1);
        CHECK(lv_obj_get_style_height(header_part,LV_PART_MAIN)==57 && lv_obj_get_style_flex_flow(header_part,LV_PART_MAIN)==LV_FLEX_FLOW_COLUMN && lv_obj_get_style_flex_grow(content,LV_PART_MAIN)==2);
        lv_obj_t *arc=ui_get_object(0,6);CHECK(lv_arc_get_min_value(arc)==0 && lv_arc_get_max_value(arc)==100 && lv_arc_get_value(arc)==40 && lv_arc_get_mode(arc)==LV_ARC_MODE_REVERSE);
        CHECK(lv_arc_get_rotation(arc)==90 && lv_arc_get_knob_offset(arc)==15 && lv_arc_get_change_rate(arc)==360 && lv_arc_get_angle_start(arc)==40 && lv_arc_get_angle_end(arc)==200);
        lv_obj_t *bar=ui_get_object(0,7);CHECK(lv_bar_get_min_value(bar)==10 && lv_bar_get_max_value(bar)==90 && lv_bar_get_value(bar)==70 && lv_bar_get_start_value(bar)==25 && lv_bar_get_mode(bar)==LV_BAR_MODE_RANGE && lv_bar_get_orientation(bar)==LV_BAR_ORIENTATION_VERTICAL);
        CHECK(lv_obj_is_checkable(ui_get_object(0,8)) && lv_obj_is_checked(ui_get_object(0,8)));
        CHECK(lv_led_get_brightness(ui_get_object(0,9))==LV_LED_BRIGHT_MIN);
        CHECK(lv_led_get_brightness(ui_get_object(0,10))==LV_LED_BRIGHT_MAX);
        lv_refr_now(display);ui_deinit();CHECK(!ui_get_object(0,3));
    }
    lv_display_delete(display);lv_deinit();puts("Generated widget properties rendered, reset and reinitialized successfully");return 0;
}
