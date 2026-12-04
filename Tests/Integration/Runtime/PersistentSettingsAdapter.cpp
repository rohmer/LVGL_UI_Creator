#include <lvgl_persistent_settings_espos.hpp>
#include <cstring>
#include <iostream>
#include <limits>
#define CHECK(condition) do { if(!(condition)){std::cerr<<"Check failed at "<<__LINE__<<": "<<#condition<<'\n';return 1;} }while(false)
int main() {
    namespace ps=espos::persistent_settings;
    namespace configured=ps::configured;
    lvgl::persistent_settings::EspOsProvider adapter;
    const auto* api=adapter.provider();lvgl_settings_value_t value{},output{};
    for(int kind=LVGL_SETTINGS_STRING;kind<=LVGL_SETTINGS_DURATION;++kind) {
        value={};value.type=static_cast<lvgl_settings_type_t>(kind);
        value.integer_value=INT64_MIN;value.unsigned_value=UINT64_MAX;value.real_value=123.5;value.boolean_value=true;
        value.string_value=kind==LVGL_SETTINGS_DATE?"2024-02-29":kind==LVGL_SETTINGS_TIME?"23:59:59":"Caf\xc3\xa9";
        CHECK(api->write(&adapter,"default","display value",&value)==LVGL_SETTINGS_OK);
        CHECK(configured::nvsStore.lastMode==ps::WriteMode::Deferred);
        CHECK(configured::nvsStore.commits==unsigned(kind));
        CHECK(api->read(&adapter,"default","display value",value.type,&output)==LVGL_SETTINGS_OK);
        CHECK(output.type==value.type);
        if(kind==LVGL_SETTINGS_STRING||kind==LVGL_SETTINGS_DATE||kind==LVGL_SETTINGS_TIME)CHECK(std::strcmp(output.string_value,value.string_value)==0);
        else if(kind==LVGL_SETTINGS_UINT64)CHECK(output.unsigned_value==UINT64_MAX);
        else if(kind==LVGL_SETTINGS_INT64||kind==LVGL_SETTINGS_TIMESTAMP||kind==LVGL_SETTINGS_DURATION)CHECK(output.integer_value==INT64_MIN);
        else if(kind==LVGL_SETTINGS_DOUBLE)CHECK(output.real_value==123.5);
        else CHECK(output.boolean_value);
        CHECK(api->commit(&adapter,"default")==LVGL_SETTINGS_OK);
    }
    output={};output.integer_value=77;
    CHECK(api->read(&adapter,"default","missing",LVGL_SETTINGS_INT64,&output)==LVGL_SETTINGS_MISSING);
    CHECK(output.integer_value==77);
    CHECK(api->read(&adapter,"default","existing",LVGL_SETTINGS_BOOL,&output)==LVGL_SETTINGS_ERROR);
    CHECK(output.integer_value==77);
    configured::nvsStore.writeResult=ps::Result::IoError;
    CHECK(api->write(&adapter,"nvs","existing",&value)==LVGL_SETTINGS_ERROR);
    configured::nvsStore.commitResult=ps::Result::IoError;
    CHECK(api->commit(&adapter,"nvs")==LVGL_SETTINGS_ERROR);
    CHECK(api->commit(&adapter,"fat")==LVGL_SETTINGS_OK);CHECK(configured::fatStore.commits==1);
    configured::available=false;
    CHECK(api->read(&adapter,"default","existing",LVGL_SETTINGS_INT64,&output)==LVGL_SETTINGS_ERROR);
    CHECK(api->write(&adapter,"fat","existing",&value)==LVGL_SETTINGS_ERROR);
    CHECK(api->commit(&adapter,"default")==LVGL_SETTINGS_ERROR);
    configured::available=true;configured::nvsEnabled=false;
    CHECK(api->write(&adapter,"default","existing",&value)==LVGL_SETTINGS_OK);
    CHECK(configured::fatStore.writes==1);CHECK(api->commit(&adapter,"nvs")==LVGL_SETTINGS_ERROR);
    CHECK(api->commit(nullptr,"default")==LVGL_SETTINGS_ERROR);
    CHECK(api->read(&adapter,"unknown","existing",LVGL_SETTINGS_INT64,&output)==LVGL_SETTINGS_ERROR);
    value.type=LVGL_SETTINGS_DATE;value.string_value="2024-2-29";
    CHECK(api->write(&adapter,"fat","existing",&value)==LVGL_SETTINGS_ERROR);
    value.string_value="2024-13-01";CHECK(api->write(&adapter,"fat","existing",&value)==LVGL_SETTINGS_ERROR);
    value.type=LVGL_SETTINGS_TIME;value.string_value="24:00:00";CHECK(api->write(&adapter,"fat","existing",&value)==LVGL_SETTINGS_ERROR);
    value.type=LVGL_SETTINGS_DOUBLE;value.real_value=std::numeric_limits<double>::infinity();
    CHECK(api->write(&adapter,"fat","existing",&value)==LVGL_SETTINGS_ERROR);
    std::cout<<"ESP-OS persistent settings adapter: all nine native types, deferred writes, errors and lifecycle passed\n";
}
