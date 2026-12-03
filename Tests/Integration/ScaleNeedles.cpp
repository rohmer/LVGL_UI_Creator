#include "CCodeGenerator.h"
#include "MicroPythonCodeGenerator.h"
#include <Serialization/Base64.h>
#include <Serialization/ExtendedWidgets.h>
#include <Serialization/ProjectScreens.h>
#include <Serialization/Protobuf.h>
#include <Serialization/Xml.h>
#include <lvgl_runtime.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#define CHECK(x) do {if(!(x))throw std::runtime_error(std::string("Line ")+std::to_string(__LINE__)+": " #x);}while(0)
using json=nlohmann::json;
namespace fs=std::filesystem;
namespace {
json Asset() {
    const auto root=fs::path(__FILE__).parent_path().parent_path().parent_path();
    std::ifstream stream(root/"Tests/Fixtures/Images/sample.png",std::ios::binary);
    CHECK(stream);const std::string png((std::istreambuf_iterator<char>(stream)),{});
    return {{"name","needle.png"},{"sourceData",base64_encode(reinterpret_cast<const unsigned char*>(png.data()),png.size())}};
}
json Settings() {
    return {{"mode",LV_SCALE_MODE_ROUND_INNER},{"min",0},{"max",100},{"ticks",11},{"majorEvery",5},
        {"rotation",30},{"angleRange",240},{"value",25},{"needleType","image"},
        {"needleImage",{{"asset",Asset()},{"imageId","needle"}}},{"needlePivot",{{"x",2},{"y",3}}}};
}
json Project() {
    return {{"canvas",{{"width",320},{"height",240}}},{"images",json::array({{{"id","needle"},{"name","Needle"},{"image",Asset()}}})},
        {"obj",json::array({{{"oid",1},{"par",-1},{"base",{{"coords",{{"width",160},{"height",160}}}}},{"scale",Settings()}}})}};
}
lv_obj_t* Needle(lv_obj_t* object) {
    CHECK(object);CHECK(lv_obj_get_child_count(object)==1);return lv_obj_get_child(object,0);
}
void Inspect(lv_obj_t* scale) {
    auto* needle=Needle(scale);CHECK(lv_obj_has_class(needle,&lv_image_class));
    CHECK(lv_image_get_src(needle));lv_point_t pivot{};lv_image_get_pivot(needle,&pivot);CHECK(pivot.x==2&&pivot.y==3);
    CHECK(lv_image_get_rotation(needle)==900);
    const auto saved=Serialization::ExtendedWidgets::ToJSON(scale).at("scale");
    CHECK(saved.at("needleType")=="image"&&saved.at("needleImage").at("imageId")=="needle");
    CHECK(saved.at("children").empty()); // The maintained needle must never become an authored child.
}
}
int main(int argc,char** argv) {
    try {
        CHECK(argc==2);const auto output=fs::u8path(argv[1]);fs::create_directories(output);
        lv_init();auto* display=lv_display_create(320,240);CHECK(display);
        static uint8_t pixels[320*16*4];lv_display_set_buffers(display,pixels,nullptr,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(display,[](lv_display_t* d,const lv_area_t*,uint8_t*){lv_display_flush_ready(d);});
        auto document=Project();auto* scale=Serialization::ExtendedWidgets::FromJSON(document.at("obj")[0]);Inspect(scale);
        auto settings=Settings();settings["value"]=100;Serialization::ExtendedWidgets::Apply(scale,settings);
        CHECK(lv_image_get_rotation(Needle(scale))==2700);
        settings["value"]=25;
        settings["needleImage"]=nullptr;Serialization::ExtendedWidgets::Apply(scale,settings);
        CHECK(lv_image_get_src(Needle(scale))==nullptr);
        settings["needleImage"]=Settings().at("needleImage");Serialization::ExtendedWidgets::Apply(scale,settings);Inspect(scale);
        for(unsigned pass=0;pass<10;++pass) {
            settings["needleType"]="line";Serialization::ExtendedWidgets::Apply(scale,settings);
            CHECK(lv_obj_has_class(Needle(scale),&lv_line_class));
            settings["needleType"]="none";Serialization::ExtendedWidgets::Apply(scale,settings);CHECK(lv_obj_get_child_count(scale)==0);
            settings["needleType"]="image";Serialization::ExtendedWidgets::Apply(scale,settings);Inspect(scale);
        }
        const auto record=Serialization::ExtendedWidgets::ToJSON(scale);lv_obj_delete(scale);
        auto* restored=Serialization::ExtendedWidgets::FromJSON(record);Inspect(restored);lv_obj_delete(restored);
        const auto binary=Serialization::Protobuf::Encode(Serialization::EntityKind::Project,"project",document);
        const auto xml=Serialization::Xml::Encode(Serialization::EntityKind::Project,"project",document);
        for(bool asXml:{false,true}) {
            auto bytes=asXml?std::vector<uint8_t>(xml.begin(),xml.end()):binary;lvgl_runtime_t* loaded=nullptr;char error[512]{};
            CHECK(lvgl_runtime_load_memory(bytes.data(),bytes.size(),nullptr,&loaded,error,sizeof error));
            std::unique_ptr<lvgl_runtime_t,decltype(&lvgl_runtime_destroy)> runtime(loaded,lvgl_runtime_destroy);
            bytes.clear();bytes.shrink_to_fit();Inspect(lvgl_runtime_object(runtime.get(),0,1));
        }
        auto dormant=document;dormant["obj"][0]["scale"]["needleType"]="none";
        const auto optimized=Serialization::ProjectScreens::Device(dormant);
        CHECK(optimized.at("obj")[0].at("scale").at("needleImage").is_null());CHECK(optimized.at("images").empty());
        CHECK(!dormant.at("obj")[0].at("scale").at("needleImage").is_null());
        for(const auto* version:{"9.6","9.5","9.3","9.2","9.1"}) {
            CCodeGenerator generator;generator.SetTargetVersion(version);CHECK(generator.LoadProject(document));
            json summary;CHECK(generator.Preflight(summary));
        }
        CCodeGenerator generator;CHECK(generator.LoadProject(document));CHECK(generator.ExportProject((output/"c").u8string()));
        generator.SetTargetVersion("8.3");json summary;CHECK(!generator.Preflight(summary));CHECK(generator.GetLastError().find("image scale needle")!=std::string::npos);
        MicroPythonCodeGenerator python;CHECK(python.LoadProject(document));CHECK(python.ExportProject((output/"micropython").u8string()));
        lv_deinit();std::cout<<"Scale image/line/none needles, resource lifetime, PB/XML, target preflight and MicroPython export passed\n";return 0;
    } catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
