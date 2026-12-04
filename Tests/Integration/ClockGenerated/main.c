#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(value) do { if (!(value)) { fprintf(stderr,"Clock C export line %d: %s\n",__LINE__,#value); return 1; } } while (0)
#ifndef CLOCK_EXPECT_COMPACT
#define CLOCK_EXPECT_COMPACT 0
#endif
extern bool clock_cpp_api(lv_obj_t *clock);
typedef struct { struct tm local; unsigned calls; bool available; } clock_source_t;
static bool source(void *context, struct tm *output)
{
    clock_source_t *clock = (clock_source_t *)context;
    ++clock->calls;
    *output=clock->local;
    return clock->available;
}
static void flush(lv_display_t *display,const lv_area_t *area,uint8_t *pixels)
{ (void)area; (void)pixels; lv_display_flush_ready(display); }

int main(void)
{
    lv_display_t *display;
    void *pixels;
    unsigned lifetime;
    lv_init();
    display=lv_display_create(320,240);CHECK(display);
    pixels=malloc(320*20*4);CHECK(pixels);
    lv_display_set_buffers(display,pixels,NULL,320*20*4,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display,flush);
    for(lifetime=0;lifetime<3;++lifetime) {
        lv_obj_t *clock;
        unsigned calls;
        clock_source_t value;
        memset(&value,0,sizeof value);
        value.available=true;value.local.tm_year=128;value.local.tm_mon=1;value.local.tm_mday=29;value.local.tm_hour=0;value.local.tm_min=5;
        CHECK(ui_init());CHECK(ui_init());
        clock=ui_get_object(0,7);CHECK(clock);
        CHECK(ui_advanced_part(clock,"Display")==ui_advanced_part(clock,"Label"));
        {
            lv_obj_t *label=ui_advanced_part(clock,"Label");
            const lv_font_t *current=lv_obj_get_style_text_font(clock,LV_PART_MAIN);
#if CLOCK_EXPECT_COMPACT
            const char *symbols=" -0123456789:AMP";
            const lv_font_t *small=lv_obj_get_style_text_font(label,LV_PART_MAIN);
            lv_font_glyph_dsc_t glyph;
            CHECK(small!=current && small->line_height==16);
            for(;*symbols;++symbols)CHECK(lv_font_get_glyph_dsc(small,&glyph,(uint32_t)(unsigned char)*symbols,0));
            CHECK(!lv_font_get_glyph_dsc(small,&glyph,'Z',0));
            CHECK(ui_clock_set_compact_font(clock,false));
            CHECK(lv_obj_get_style_text_font(label,LV_PART_MAIN)==current);
            CHECK(ui_clock_set_compact_font(clock,true));
            CHECK(lv_obj_get_style_text_font(label,LV_PART_MAIN)==small);
#else
            CHECK(lv_obj_get_style_text_font(label,LV_PART_MAIN)==current);
            CHECK(!ui_clock_set_compact_font(clock,true));
            CHECK(lv_obj_get_style_text_font(label,LV_PART_MAIN)==current);
#endif
        }
        CHECK(ui_clock_set_time_source(clock,source,&value));
        CHECK(strcmp(ui_clock_get_text(clock),"12:05 AM")==0);
        CHECK(clock_cpp_api(clock));
        CHECK(ui_clock_set_format(clock,true,false));
        CHECK(strcmp(ui_clock_get_text(clock),"00:05")==0);
        CHECK(ui_clock_set_format(clock,false,true));
        CHECK(strcmp(ui_clock_get_text(clock),"12:05 AM\n2028-02-29")==0);
        value.local.tm_hour=12;CHECK(ui_clock_refresh(clock));
        CHECK(strcmp(ui_clock_get_text(clock),"12:05 PM\n2028-02-29")==0);
        value.local.tm_hour=23;value.local.tm_min=59;CHECK(ui_clock_set_format(clock,true,true));
        CHECK(strcmp(ui_clock_get_text(clock),"23:59\n2028-02-29")==0);
        calls=value.calls;
        value.local.tm_mon=2;value.local.tm_mday=1;value.local.tm_hour=0;value.local.tm_min=0;
        lv_tick_inc(29999);lv_timer_handler();
        CHECK(value.calls==calls);
        lv_tick_inc(1);lv_timer_handler();
        CHECK(value.calls==calls+1);
        CHECK(strcmp(ui_clock_get_text(clock),"00:00\n2028-03-01")==0);
        value.available=false;(void)ui_clock_refresh(clock);
        CHECK(strncmp(ui_clock_get_text(clock),"--:--",5)==0);
        value.available=true;value.local.tm_year=127;value.local.tm_mon=1;value.local.tm_mday=29;
        (void)ui_clock_refresh(clock);CHECK(strncmp(ui_clock_get_text(clock),"--:--",5)==0);
        value.local.tm_year=128;CHECK(ui_clock_refresh(clock));
        CHECK(!ui_clock_set_format(ui_get_screen(0),false,false));
        if(lifetime==1) {
            calls=value.calls;lv_obj_delete(clock);
            lv_tick_inc(30000);lv_timer_handler();CHECK(value.calls==calls);
            CHECK(ui_get_object(0,7)==NULL);
        }
        calls=value.calls;
        ui_deinit();ui_deinit();
        lv_tick_inc(30000);lv_timer_handler();CHECK(value.calls==calls);
    }
    CHECK(!ui_clock_refresh(NULL));CHECK(ui_clock_get_text(NULL)==NULL);
    lv_display_delete(display);lv_deinit();free(pixels);
    puts("Clock C/C++ export: formats, 30-second refresh, midnight/leap date, RTC failure and timer lifetime passed");
    return 0;
}
