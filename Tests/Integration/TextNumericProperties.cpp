#include "CCodeGenerator.h"
#include "MicroPythonCodeGenerator.h"
#include <Serialization/BasicWidgets.h>
#include <Serialization/LVLabel.h>
#include <Serialization/Protobuf.h>
#include <Serialization/Xml.h>
#include <lvgl_runtime.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using json=nlohmann::json;
namespace fs=std::filesystem;
void Check(bool value,const std::string& message){if(!value)throw std::runtime_error(message);}
json Project()
{
    return {{"formatVersion",2},{"lvglVersion","9.6.0"},{"canvas",{{"width",320},{"height",240}}},
        {"variables",json::array()},{"obj",json::array({
            {{"oid",1},{"par",-1},{"base",{{"coords",{{"x",8},{"y",8},{"width",240},{"height",40}}}}},
                {"text","Ready #ff0000 alarm#"},{"longmode",1},{"recolor",true}},
            {{"oid",2},{"par",-1},{"base",{{"coords",{{"x",8},{"y",65},{"width",160},{"height",40}}}}},
                {"spinbox",{{"min",-99999},{"max",99999},{"digits",5},{"decimalPlaces",2},{"step",100},{"value",12345},{"rollover",true}}}}
        })}};
}
std::string Read(const fs::path& path){std::ifstream stream(path,std::ios::binary);Check(bool(stream),"Generated file is missing: "+path.u8string());return {std::istreambuf_iterator<char>(stream),{}};}
void Inspect(lvgl_runtime_t* runtime)
{
    auto* label=lvgl_runtime_object(runtime,0,1);auto* spin=lvgl_runtime_object(runtime,0,2);
    Check(label && lv_label_get_recolor(label),"Label inline colors were not restored by the runtime");
    Check(std::string(lv_label_get_text(label))=="Ready #ff0000 alarm#","Label markup was changed");
    Check(spin && lv_spinbox_get_step(spin)==100,"Initial spinbox digit/step was not restored");
    lv_spinbox_increment(spin);Check(lv_spinbox_get_value(spin)==12445,"Spinbox did not edit the selected digit");
}
}

int main(int argc,char** argv)
{
    try {
        Check(argc==2,"Expected an output directory");const auto output=fs::u8path(argv[1]);fs::create_directories(output);
        lv_init();auto* display=lv_display_create(320,240);Check(display,"Cannot create test display");
        static uint8_t pixels[320*16*4];lv_display_set_buffers(display,pixels,nullptr,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(display,[](lv_display_t* d,const lv_area_t*,uint8_t*){lv_display_flush_ready(d);});
        auto project=Project();
        auto* label=Serialization::LVLabel::FromJSON(project["obj"][0]);
        Check(lv_label_get_recolor(label),"Label inline colors were not applied");
        const auto saved=Serialization::LVLabel::ToJSON(label);
        Check(saved.at("recolor")==true,"Label inline colors were not saved");
        auto plain=saved;plain["recolor"]=false;auto* uncolored=Serialization::LVLabel::FromJSON(plain);
        Check(!lv_label_get_recolor(uncolored),"Disabling inline colors did not reset the label");
        auto* spin=Serialization::BasicWidgets::FromJSON(project["obj"][1]);
        lv_spinbox_set_cursor_pos(spin,3);
        const auto spinSaved=Serialization::BasicWidgets::ToJSON(spin);
        Check(spinSaved.at("spinbox").at("step")==1000,"Selecting the initial digit did not persist its native step");
        auto* spinRestored=Serialization::BasicWidgets::FromJSON(spinSaved);
        Check(lv_spinbox_get_step(spinRestored)==1000 && lv_textarea_get_cursor_pos(spinRestored)==lv_textarea_get_cursor_pos(spin),"Spinbox selected digit changed on reload");
        lv_spinbox_set_step(spin,25);auto custom=Serialization::BasicWidgets::ToJSON(spin);
        auto* customRestored=Serialization::BasicWidgets::FromJSON(custom);
        Check(lv_spinbox_get_step(customRestored)==25,"A custom increment step was changed by digit persistence");
        const auto binary=Serialization::Protobuf::Encode(Serialization::EntityKind::Project,"project",project);
        Check(Serialization::Protobuf::Decode(binary).data==project,"Text/numeric properties failed Protobuf roundtrip");
        const auto xml=Serialization::Xml::Encode(Serialization::EntityKind::Project,"project",project);
        Check(Serialization::Xml::Decode(xml).data==project,"Text/numeric properties failed XML roundtrip");
        for(bool useXml:{false,true}) {
            lvgl_runtime_t* runtime=nullptr;char error[1024]{};
            const void* bytes=useXml?static_cast<const void*>(xml.data()):static_cast<const void*>(binary.data());
            const auto size=useXml?xml.size():binary.size();
            Check(lvgl_runtime_load_memory(bytes,size,nullptr,&runtime,error,sizeof error),error);
            Inspect(runtime);lvgl_runtime_destroy(runtime);
        }
        for(const auto* version:{"9.6","9.5","9.3","8.3"}) {
            CCodeGenerator generator;Check(generator.LoadProject(project),generator.GetLastError());generator.SetTargetVersion(version);
            const auto directory=output/(std::string(version)=="9.6"?"c":std::string("c-")+version);
            Check(generator.ExportProject(directory.u8string()),generator.GetLastError());
            const auto source=Read(directory/"ui.c");
            Check(source.find("lv_label_set_recolor(")!=std::string::npos,"Supported C export omitted label inline colors");
            Check(source.find("lv_spinbox_set_step(")!=std::string::npos,"C export omitted the initial spinbox digit");
        }
        for(const auto* version:{"9.2","9.1"}) {
            CCodeGenerator generator;Check(generator.LoadProject(project),generator.GetLastError());generator.SetTargetVersion(version);
            json summary;Check(!generator.Preflight(summary) && generator.GetLastError().find("inline colors")!=std::string::npos,"Unsupported LVGL target silently accepted inline colors");
            auto compatible=project;compatible["obj"][0]["recolor"]=false;
            Check(generator.LoadProject(compatible),generator.GetLastError());
            Check(generator.ExportProject((output/(std::string("c-")+version)).u8string()),generator.GetLastError());
        }
        MicroPythonCodeGenerator python;Check(python.LoadProject(project),python.GetLastError());
        Check(python.ExportProject((output/"micropython").u8string()),python.GetLastError());
        const auto payload=json::parse(Read(output/"micropython/ui.json"));
        Check(payload.dump().find("Ready #ff0000 alarm#")!=std::string::npos,"MicroPython export changed the label markup");
        auto invalid=project;invalid["obj"][0]["recolor"]="yes";
        CCodeGenerator rejected;json summary;
        Check(!rejected.LoadProject(invalid) || !rejected.Preflight(summary),"Nonboolean inline color setting was accepted");
        lv_display_delete(display);lv_deinit();
        std::cout<<"Text inline colors and initial numeric digit: serialization, PB/XML runtime, supported exports, compatibility gates and custom steps passed\n";
        return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
