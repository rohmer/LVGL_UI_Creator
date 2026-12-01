#include <SquareLineFontAssets.h>
#include <Serialization/FontData.h>
#include <Serialization/LVFont.h>
#include <Serialization/ResourceArena.h>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace fs=std::filesystem;
using json=nlohmann::json;
void Require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
struct Temporary {
    fs::path parent=fs::weakly_canonical(fs::temp_directory_path());
    fs::path path=parent/("uicreator-squareline-font-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Temporary(){Require(fs::create_directory(path),"Cannot create font test directory");}
    ~Temporary(){if(path.parent_path()==parent&&path.filename().u8string().rfind("uicreator-squareline-font-",0)==0){std::error_code error;fs::remove_all(path,error);}}
};
void Write(const fs::path& path,const std::string& text){fs::create_directories(path.parent_path());std::ofstream file(path,std::ios::binary);file.write(text.data(),static_cast<std::streamsize>(text.size()));Require(bool(file),"Cannot write font test data");}
std::string Read(const fs::path& path){std::ifstream file(path,std::ios::binary);Require(bool(file),"Cannot read font test data");return {std::istreambuf_iterator<char>(file),{}};}
template<class Function>void Reject(Function function){bool failed=false;try{function();}catch(const std::exception&){failed=true;}Require(failed,"Unsafe/malformed font configuration was accepted");}
}
void SquareLineFontAssetRegression(const std::filesystem::path& sourceRoot){
    Temporary temporary;const auto root=temporary.path/"project",directory=root/"assets/fonts";
    fs::create_directories(directory);
    const auto fixture=sourceRoot/"3rdParty/LVGL/lvgl/src/libs/freetype/LiberationSans-Regular.ttf";
    const auto source=directory/"Local.otf";fs::copy_file(fixture,source);
    const auto original=Read(source);
    auto config=[&](const std::string& alias,int size,const std::string& font){return json{{"codename",alias},{"ttf_path",font},{"size",size},{"bpp",4},{"letters",0},{"ranges",json::array({"0x20-0x7f"})},{"symbols","ABC123"},{"customparams","--no-compress --no-prefilter"}};};
    int previousHeight=0;
    for(const auto& entry:std::vector<std::pair<std::string,int>>{{"Subtitle",25},{"Title",32},{"H1",60}}){
        const auto settings=config(entry.first,entry.second,entry.first=="H1"?"\\assets\\fonts\\Local.otf":"/assets/fonts/Local.otf");
        const auto path=directory/("ui_font_"+entry.first+".fcfg");const auto bytes=settings.dump();Write(path,bytes);
        const auto asset=SquareLineImport::LoadFontAsset(root,entry.first);
        Require(asset.warnings.empty(),"Known safe SquareLine font settings produced warnings");
        Require(Serialization::FontData::Matches(asset.font),"Aliased font did not produce portable font data");
        Require(asset.font.at("dsc").at("bpp")==4&&asset.font.at("dsc").at("bitmapFmt")==0,"Font bit depth/uncompressed layout was lost");
        const auto height=asset.font.at("lineHeight").get<int>();Require(height>previousHeight&&height>=entry.second/2,"Configured font size was not preserved");previousHeight=height;
        Serialization::ResourceArena arena;Serialization::ResourceScope scope(arena);
        auto& font=Serialization::LVFont::FromJSON(asset.font);lv_font_glyph_dsc_t glyph{};
        Require(lv_font_get_glyph_dsc(&font,&glyph,'A',0)&&glyph.box_h>0&&glyph.box_w>0,"Imported aliased font could not render an authored glyph");
        Require(Read(source)==original&&Read(path)==bytes,"Font import modified source data");
    }
    Require(SquareLineImport::LoadFontAsset(root,"Missing").font.is_null(),"An unknown alias did not defer to the normal fallback");
    const auto path=directory/"ui_font_Test.fcfg";auto settings=config("Test",32,"assets/fonts/Local.otf");
    auto load=[&](){Write(path,settings.dump());return SquareLineImport::LoadFontAsset(root,"Test");};
    settings["ttf_path"]="assets/fonts/missing.ttf";const auto missing=load();Require(missing.font.is_null()&&!missing.warnings.empty(),"Missing local source must return a warning and defer to fallback");
    for(const auto* unsafe:{"../outside.ttf","assets/../../outside.ttf","/etc/outside.ttf","C:/outside.ttf","\\\\server\\share\\outside.ttf","https://example.invalid/font.ttf"}){settings=config("Test",32,unsafe);Reject(load);}
    settings=config("Test",32,"assets/fonts/Local.otf");settings["ranges"]=json::array({"0-1114111"});Reject(load);
    settings=config("Test",4096,"assets/fonts/Local.otf");Reject(load);
    settings=config("Test",256,"assets/fonts/Local.otf");settings["ranges"]=json::array({"0x20-0x41f"});Reject(load);
    settings=config("Test",32,"assets/fonts/Local.otf");settings["bpp"]=16;Reject(load);
    settings=config("Test",32,"assets/fonts/Local.otf");settings["ranges"]=json::array({"0xd800-0xd810"});Reject(load);
    settings=config("Test",32,"assets/fonts/Local.otf");settings["customparams"]="--no-compress --output must-not-exist.c ; custom_command";
    const auto ignored=load();Require(!ignored.font.is_null()&&!ignored.warnings.empty(),"Unknown custom option was not reported");Require(!fs::exists(root/"must-not-exist.c")&&!fs::exists(directory/"must-not-exist.c"),"An imported custom command produced an output file");
    Write(path,"[]");Reject([&](){SquareLineImport::LoadFontAsset(root,"Test");});
    Write(path,std::string(256u*1024+1,' '));Reject([&](){SquareLineImport::LoadFontAsset(root,"Test");});
    settings=config("Test",32,"assets/fonts/Local.otf");Write(path,settings.dump());std::atomic_bool cancel{true};Reject([&](){SquareLineImport::LoadFontAsset(root,"Test",&cancel);});
    const auto outside=temporary.path/"outside.otf";fs::copy_file(source,outside);
    const auto link=directory/"linked.otf";std::error_code error;fs::create_symlink(outside,link,error);
    if(!error){settings=config("Test",32,"assets/fonts/linked.otf");Reject(load);}
    const auto oversized=directory/"large.ttf";Write(oversized,"font");fs::resize_file(oversized,16u*1024*1024+1);settings=config("Test",32,"assets/fonts/large.ttf");Reject(load);
    Require(Read(source)==original,"Font safety checks changed the source font");
}
