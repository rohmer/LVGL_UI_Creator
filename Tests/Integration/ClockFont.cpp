#include <Serialization/ClockFont.h>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void Check(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
}
int main()
{
    try {
        const std::string characters=" -0123456789:AMP";
        const auto* font=ui_adv_clock_font();
        const auto& compact=*static_cast<const lv_font_fmt_txt_dsc_t*>(font->dsc);
        const auto& original=*static_cast<const lv_font_fmt_txt_dsc_t*>(lv_font_montserrat_14.dsc);
        Check(font->fallback==nullptr,"Compact clock font retained a full-font fallback");
        Check(font->line_height==lv_font_montserrat_14.line_height && font->base_line==lv_font_montserrat_14.base_line,
              "Compact clock font changed the baseline or line height");
        Check(compact.glyph_bitmap!=original.glyph_bitmap && compact.glyph_dsc!=original.glyph_dsc,
              "Compact font still references the full font's resource arrays");
        size_t bitmapBytes=0;
        for(size_t index=0;index<characters.size();++index) {
            const auto letter=static_cast<unsigned char>(characters[index]);
            const auto& selected=compact.glyph_dsc[index+1];
            const auto& source=original.glyph_dsc[letter-31];
            Check(selected.adv_w==source.adv_w && selected.box_w==source.box_w && selected.box_h==source.box_h &&
                  selected.ofs_x==source.ofs_x && selected.ofs_y==source.ofs_y,"Compact clock glyph metrics changed");
            const size_t bytes=(size_t(selected.box_w)*selected.box_h*4+7)/8;
            Check(std::memcmp(compact.glyph_bitmap+selected.bitmap_index,original.glyph_bitmap+source.bitmap_index,bytes)==0,
                  "Compact clock glyph pixels changed");
            bitmapBytes+=bytes;
            for(const auto next:characters) {
                lv_font_glyph_dsc_t subset{},full{};
                Check(font->get_glyph_dsc(font,&subset,letter,static_cast<unsigned char>(next)),"A Clock character is absent from the compact font");
                Check(lv_font_montserrat_14.get_glyph_dsc(&lv_font_montserrat_14,&full,letter,static_cast<unsigned char>(next)),"A source Clock character is absent");
                Check(subset.adv_w==full.adv_w && subset.box_w==full.box_w && subset.box_h==full.box_h &&
                      subset.ofs_x==full.ofs_x && subset.ofs_y==full.ofs_y,"Compact clock font changed pair kerning or metrics");
            }
        }
        lv_font_glyph_dsc_t unsupported{};
        Check(!font->get_glyph_dsc(font,&unsupported,'Z',0),"Compact font unexpectedly retained unused glyphs");
        const auto& kern=*static_cast<const lv_font_fmt_txt_kern_pair_t*>(compact.kern_dsc);
        const size_t bytes=sizeof(lv_font_t)+sizeof(lv_font_fmt_txt_dsc_t)+
            (characters.size()+1)*sizeof(lv_font_fmt_txt_glyph_dsc_t)+sizeof(lv_font_fmt_txt_cmap_t)+
            characters.size()*sizeof(uint16_t)+sizeof(lv_font_fmt_txt_kern_pair_t)+size_t(kern.pair_cnt)*3+bitmapBytes;
        Check(bytes<1500,"Compact clock font resource is larger than its budget");
        std::cout<<"PASS: "<<characters.size()<<" exact glyphs, all pair metrics, no full-font dependency; "<<bytes<<" native resource bytes\n";
        return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
