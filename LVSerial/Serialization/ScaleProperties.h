#pragma once
#include "WidgetPropertySettings.h"
#include <array>
#include <memory>

namespace Serialization {
class ScaleProperties {
#if LVGL_VERSION_MAJOR >= 9 && (!LVSERIAL_MINIMAL_RUNTIME || LV_USE_SCALE)
    struct Section {
        lv_scale_section_t* native=nullptr;
        std::array<lv_style_t,3> styles{};
        Section() {for(auto& style:styles)lv_style_init(&style);}
        ~Section() {for(auto& style:styles)lv_style_reset(&style);}
    };
    struct State {
        std::vector<std::string> labels;
        std::vector<const char*> pointers;
        std::vector<std::unique_ptr<Section>> sections;
        std::map<std::string,const lv_font_t*> fonts;
    };
    static void Range(lv_obj_t* object,lv_scale_section_t* section,int32_t min,int32_t max) {
#if LV_VERSION_CHECK(9,3,0)
        lv_scale_set_section_range(object,section,min,max);
#else
        lv_scale_section_set_range(section,min,max);lv_obj_invalidate(object);
#endif
    }
    static void Style(lv_obj_t* object,lv_scale_section_t* section,size_t part,lv_style_t* style) {
#if LV_VERSION_CHECK(9,3,0)
        if(part==0)lv_scale_set_section_style_main(object,section,style);
        else if(part==1)lv_scale_set_section_style_indicator(object,section,style);
        else lv_scale_set_section_style_items(object,section,style);
#else
        lv_scale_section_set_style(section,part==0?LV_PART_MAIN:part==1?LV_PART_INDICATOR:LV_PART_ITEMS,style);lv_obj_invalidate(object);
#endif
    }
#endif
public:
    static void Apply(lv_obj_t* object,const json& input) {
        const auto data=WidgetPropertySettings::Scale(input);
#if LVGL_VERSION_MAJOR >= 9 && (!LVSERIAL_MINIMAL_RUNTIME || LV_USE_SCALE)
        auto& state=WidgetData<State>(object);
        state.labels=data.at("labels").get<std::vector<std::string>>();state.pointers.clear();
        for(const auto& label:state.labels)state.pointers.push_back(label.c_str());
        state.pointers.push_back(nullptr);
        lv_scale_set_text_src(object,state.labels.empty()?nullptr:state.pointers.data());
        lv_scale_set_post_draw(object,data.at("postDraw").get<bool>());
#if LV_VERSION_CHECK(9,2,0)
        lv_scale_set_draw_ticks_on_top(object,data.at("ticksOnTop").get<bool>());
#else
        if(data.at("ticksOnTop").get<bool>())throw std::invalid_argument("Scale ticksOnTop requires LVGL 9.2 or later");
#endif
        const auto& records=data.at("sections");
        // LVGL has no public section-removal API. Reuse at most 64 native
        // slots; removed entries are disabled instead of leaking on each edit.
        while(state.sections.size()<records.size()) {
            auto section=std::make_unique<Section>();section->native=lv_scale_add_section(object);
            if(!section->native)throw std::bad_alloc();
            state.sections.push_back(std::move(section));
        }
        for(size_t index=0;index<state.sections.size();++index) {
            auto& section=*state.sections[index];
            for(size_t part=0;part<3;++part) {
                Style(object,section.native,part,nullptr);
                lv_style_reset(&section.styles[part]);
            }
            if(index>=records.size()){Range(object,section.native,1,0);continue;}
            const auto& record=records[index];
            Range(object,section.native,record.at("min").get<int32_t>(),record.at("max").get<int32_t>());
            const char* names[]={"Main","Indicator","Items"};
            for(size_t part=0;part<3;++part) {
                const auto& values=record.at("styles").at(names[part]);
                for(const auto& value:values.items()) {
                    lv_style_value_t native{};lv_style_prop_t id;
                    if(value.key()=="text_font") {
                        id=LV_STYLE_TEXT_FONT;
                        if(value.value()=="default")native.ptr=LV_FONT_DEFAULT;
                        else {
                            const auto key=value.value().dump();auto found=state.fonts.find(key);
                            if(found==state.fonts.end()) {
                                if(state.fonts.size()>=256)throw std::invalid_argument("Scale section font cache exceeds 256 distinct fonts");
                                found=state.fonts.emplace(key,&LVFont::FromJSON(value.value())).first;
                            }
                            native.ptr=found->second;
                        }
                    }
                    else {
                        uint32_t property=0;bool color=false;
                        if(!NativeStyles::FindScalarProperty(value.key(),property,color))throw std::invalid_argument("Unknown scale section style property");
                        id=static_cast<lv_style_prop_t>(property);
                        if(color)native.color=lv_color_hex(value.value().get<uint32_t>());
                        else native.num=value.value().get<int32_t>();
                    }
                    lv_style_set_prop(&section.styles[part],id,native);
                }
                if(!values.empty())Style(object,section.native,part,&section.styles[part]);
            }
        }
#else
        (void)object;
        if(!data.at("labels").empty() || !data.at("sections").empty() || data.at("postDraw").get<bool>() || data.at("ticksOnTop").get<bool>())
            throw std::invalid_argument("Custom scale labels, sections and draw order require LVGL 9.1 or later");
#endif
    }
};
}
