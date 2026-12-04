// Rebuild the optional MicroPython clock font with the existing binary writer.
// ClockFont.h remains the glyph/metric authority; this file contains no font data.
#include "../LVSerial/Serialization/ClockFont.h"
#include "../UICreator/Fonts/NativeFontData.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

static std::vector<uint8_t> Generate()
{
    const auto* font=ui_adv_clock_font();
    const auto& descriptor=*static_cast<const lv_font_fmt_txt_dsc_t*>(font->dsc);
    if(descriptor.cmap_num!=1 || descriptor.bpp!=4 || descriptor.bitmap_format!=0 || descriptor.kern_classes)
        throw std::runtime_error("Review the clock binary generator for the changed font layout");
    const auto& map=descriptor.cmaps[0];
    if(map.type!=LV_FONT_FMT_TXT_CMAP_SPARSE_TINY || map.list_length!=16 || map.glyph_id_start!=1)
        throw std::runtime_error("Review the clock binary generator for the changed character map");
    FontConversion::Native::FontData data;
    data.size=14;data.ascent=font->line_height-font->base_line;data.descent=-font->base_line;
    data.typoAscent=data.ascent;data.typoDescent=data.descent;
    data.capHeight=font->cap_height;data.xHeight=font->x_height;
    data.underlinePosition=font->underline_position;data.underlineThickness=font->underline_thickness;
    for(uint16_t index=0;index<map.list_length;++index) {
        const auto& source=descriptor.glyph_dsc[map.glyph_id_start+index];
        FontConversion::Native::Glyph glyph;
        glyph.code=map.range_start+map.unicode_list[index];
        glyph.advance16=source.adv_w;glyph.x=source.ofs_x;glyph.y=source.ofs_y;
        glyph.width=source.box_w;glyph.height=source.box_h;
        glyph.pixels.reserve(size_t(glyph.width)*glyph.height);
        for(size_t pixel=0;pixel<size_t(glyph.width)*glyph.height;++pixel) {
            const auto packed=descriptor.glyph_bitmap[source.bitmap_index+pixel/2];
            glyph.pixels.push_back(uint8_t(((packed>>(pixel%2?0:4))&15)*17));
        }
        data.glyphs.push_back(std::move(glyph));
    }
    if(descriptor.kern_dsc) {
        const auto& kern=*static_cast<const lv_font_fmt_txt_kern_pair_t*>(descriptor.kern_dsc);
        for(uint32_t index=0;index<kern.pair_cnt;++index) {
            const auto id=[&](size_t at)->uint16_t {
                return kern.glyph_ids_size?static_cast<const uint16_t*>(kern.glyph_ids)[at]:static_cast<const uint8_t*>(kern.glyph_ids)[at];
            };
            data.kerning.push_back({id(index*2),id(index*2+1),int32_t(kern.values[index])*descriptor.kern_scale/16});
        }
    }
    FontConversion::Options options;
    options.size=14;options.bpp=4;options.compress=false;options.prefilter=false;options.kerning=true;
    return FontConversion::Native::Binary(data,options);
}

static void Verify(std::vector<uint8_t>& bytes)
{
#if LV_USE_FS_MEMFS
    lv_init();
    auto* loaded=lv_binfont_create_from_buffer(bytes.data(),uint32_t(bytes.size()));
    if(!loaded)throw std::runtime_error("Generated clock binary could not be loaded by LVGL");
    const auto* original=ui_adv_clock_font();
    const auto& original_data=*static_cast<const lv_font_fmt_txt_dsc_t*>(original->dsc);
    const auto& loaded_data=*static_cast<const lv_font_fmt_txt_dsc_t*>(loaded->dsc);
    const auto& map=original_data.cmaps[0];
    if(loaded->line_height!=original->line_height || loaded->base_line!=original->base_line)
        throw std::runtime_error("Clock binary changed the font's vertical metrics");
    for(uint16_t left=0;left<map.list_length;++left)for(uint16_t right=0;right<map.list_length;++right) {
        const auto code=map.range_start+map.unicode_list[left],next=map.range_start+map.unicode_list[right];
        lv_font_glyph_dsc_t before{},after{};
        if(!lv_font_get_glyph_dsc(original,&before,code,next) || !lv_font_get_glyph_dsc(loaded,&after,code,next) ||
            before.adv_w!=after.adv_w || before.box_w!=after.box_w || before.box_h!=after.box_h ||
            before.ofs_x!=after.ofs_x || before.ofs_y!=after.ofs_y)
            throw std::runtime_error("Clock binary changed a glyph or kerning metric");
    }
    if(loaded_data.bpp!=4 || loaded_data.bitmap_format!=0)
        throw std::runtime_error("Clock binary changed its bitmap encoding");
    for(uint16_t index=1;index<=map.list_length;++index) {
        const auto& before=original_data.glyph_dsc[index];
        const auto& after=loaded_data.glyph_dsc[index];
        for(size_t pixel=0;pixel<size_t(before.box_w)*before.box_h;++pixel) {
            const auto shift=pixel%2?0:4;
            if(((original_data.glyph_bitmap[before.bitmap_index+pixel/2]>>shift)&15)!=
                ((loaded_data.glyph_bitmap[after.bitmap_index+pixel/2]>>shift)&15))
                throw std::runtime_error("Clock binary changed a glyph bitmap pixel");
        }
    }
    lv_binfont_destroy(loaded);lv_deinit();
#else
    (void)bytes;
#endif
}

int main(int argc,char** argv)
{
    try {
        if(argc!=3 || (std::string(argv[1])!="--write" && std::string(argv[1])!="--check"))
            throw std::runtime_error("Usage: ClockFontBinary --write|--check ClockFont.bin");
        auto bytes=Generate();const auto path=std::filesystem::u8path(argv[2]);
        if(std::string(argv[1])=="--check") {
            std::ifstream input(path,std::ios::binary);
            const std::vector<uint8_t> stored((std::istreambuf_iterator<char>(input)),{});
            if(!input || stored!=bytes)throw std::runtime_error("ClockFont.bin is stale; rebuild it with --write");
            Verify(bytes);
        } else {
            std::ofstream output(path,std::ios::binary|std::ios::trunc);
            if(!output.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size())))
                throw std::runtime_error("Could not write clock font binary");
        }
        std::cout<<"Clock font binary: "<<bytes.size()<<" bytes; 16 glyphs match ClockFont.h\n";
        return 0;
    } catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
