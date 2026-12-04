#pragma once
// Optional ESP-OS integration. Add espos_persistent_settings to the consuming
// IDF component's REQUIRES and compile this adapter's caller as C++20.
// Register after persistent.settings.ready. No startup, formatting, or backend
// ownership is performed here. Keep this object alive until it is detached.
#include <lvgl_persistent_settings.h>
#include <espos_persistent_settings.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <string_view>

namespace lvgl::persistent_settings {
class EspOsProvider {
    using Store = espos::persistent_settings::Store;
    using Result = espos::persistent_settings::Result;
    espos::persistent_settings::String text_ = grasp::makeString(grasp::Placement::PreferExternal);
    char calendar_[32]{};
    std::atomic_flag busy_ = ATOMIC_FLAG_INIT;
    struct Guard {
        EspOsProvider& owner;
        bool acquired;
        explicit Guard(EspOsProvider& value) noexcept:owner(value),acquired(!owner.busy_.test_and_set(std::memory_order_acquire)){}
        ~Guard(){if(acquired)owner.busy_.clear(std::memory_order_release);}
    };
    static Store* store(const char* name) noexcept {
        if(!name)return nullptr;
        const std::string_view selected(name);
        namespace configured = espos::persistent_settings::configured;
        if(selected=="default")return configured::defaults();
        if(selected=="nvs")return configured::nvs();
        if(selected=="fat")return configured::fat();
        return nullptr;
    }
    static lvgl_settings_result_t result(Result value) noexcept {
        return value==Result::Ok?LVGL_SETTINGS_OK:value==Result::NotFound?LVGL_SETTINGS_MISSING:LVGL_SETTINGS_ERROR;
    }
    static bool digits(std::string_view value,size_t offset,size_t count,unsigned& output) noexcept {
        if(offset+count>value.size())return false;
        unsigned parsed=0;
        for(size_t index=offset;index<offset+count;++index) {
            if(value[index]<'0'||value[index]>'9')return false;
            parsed=parsed*10+unsigned(value[index]-'0');
        }
        output=parsed;return true;
    }
    static lvgl_settings_result_t read(void* context,const char* selected,const char* key,
        lvgl_settings_type_t type,lvgl_settings_value_t* output) noexcept {
        if(!context||!key||!output)return LVGL_SETTINGS_ERROR;
        auto& owner=*static_cast<EspOsProvider*>(context);Guard guard(owner);
        auto* settings=guard.acquired?store(selected):nullptr;
        if(!settings)return LVGL_SETTINGS_ERROR;
        lvgl_settings_value_t value{};value.type=type;Result status=Result::InvalidArgument;
        switch(type) {
        case LVGL_SETTINGS_STRING:
            status=settings->get(key,owner.text_);value.string_value=owner.text_.c_str();break;
        case LVGL_SETTINGS_INT64:status=settings->get(key,value.integer_value);break;
        case LVGL_SETTINGS_UINT64:status=settings->get(key,value.unsigned_value);break;
        case LVGL_SETTINGS_DOUBLE:status=settings->get(key,value.real_value);break;
        case LVGL_SETTINGS_BOOL:status=settings->get(key,value.boolean_value);break;
        case LVGL_SETTINGS_DATE: {
            espos::persistent_settings::Date date{};status=settings->get(key,date);
            if(status==Result::Ok)std::snprintf(owner.calendar_,sizeof owner.calendar_,"%04d-%02u-%02u",date.year,date.month,date.day);
            value.string_value=owner.calendar_;break;
        }
        case LVGL_SETTINGS_TIME: {
            espos::persistent_settings::TimeOfDay time{};status=settings->get(key,time);
            if(status==Result::Ok)std::snprintf(owner.calendar_,sizeof owner.calendar_,"%02u:%02u:%02u",time.hour,time.minute,time.second);
            value.string_value=owner.calendar_;break;
        }
        case LVGL_SETTINGS_TIMESTAMP: {
            espos::persistent_settings::Timestamp timestamp{};status=settings->get(key,timestamp);
            value.integer_value=timestamp.milliseconds;break;
        }
        case LVGL_SETTINGS_DURATION: {
            espos::persistent_settings::Duration duration{};status=settings->get(key,duration);
            value.integer_value=duration.milliseconds;break;
        }
        default:return LVGL_SETTINGS_ERROR;
        }
        if(status==Result::Ok)*output=value;
        return result(status);
    }
    static lvgl_settings_result_t write(void* context,const char* selected,const char* key,
        const lvgl_settings_value_t* value) noexcept {
        if(!context||!key||!value)return LVGL_SETTINGS_ERROR;
        auto& owner=*static_cast<EspOsProvider*>(context);Guard guard(owner);
        auto* settings=guard.acquired?store(selected):nullptr;
        if(!settings)return LVGL_SETTINGS_ERROR;
        constexpr auto deferred=espos::persistent_settings::WriteMode::Deferred;
        Result status=Result::InvalidArgument;
        switch(value->type) {
        case LVGL_SETTINGS_STRING:
            if(!value->string_value)return LVGL_SETTINGS_ERROR;
            status=settings->set(key,std::string_view(value->string_value),deferred);break;
        case LVGL_SETTINGS_INT64:status=settings->set(key,value->integer_value,deferred);break;
        case LVGL_SETTINGS_UINT64:status=settings->set(key,value->unsigned_value,deferred);break;
        case LVGL_SETTINGS_DOUBLE:
            if(!std::isfinite(value->real_value))return LVGL_SETTINGS_ERROR;
            status=settings->set(key,value->real_value,deferred);break;
        case LVGL_SETTINGS_BOOL:status=settings->set(key,value->boolean_value,deferred);break;
        case LVGL_SETTINGS_DATE: {
            if(!value->string_value)return LVGL_SETTINGS_ERROR;
            const std::string_view text(value->string_value);unsigned year=0,month=0,day=0;
            if(text.size()!=10||text[4]!='-'||text[7]!='-'||!digits(text,0,4,year)||!digits(text,5,2,month)||!digits(text,8,2,day))
                return LVGL_SETTINGS_ERROR;
            // Store performs Gregorian range and leap-year validation.
            status=settings->set(key,espos::persistent_settings::Date{int(year),month,day},deferred);break;
        }
        case LVGL_SETTINGS_TIME: {
            if(!value->string_value)return LVGL_SETTINGS_ERROR;
            const std::string_view text(value->string_value);unsigned hour=0,minute=0,second=0;
            if(text.size()!=8||text[2]!=':'||text[5]!=':'||!digits(text,0,2,hour)||!digits(text,3,2,minute)||!digits(text,6,2,second))
                return LVGL_SETTINGS_ERROR;
            status=settings->set(key,espos::persistent_settings::TimeOfDay{hour,minute,second},deferred);break;
        }
        case LVGL_SETTINGS_TIMESTAMP:
            status=settings->set(key,espos::persistent_settings::Timestamp{value->integer_value},deferred);break;
        case LVGL_SETTINGS_DURATION:
            status=settings->set(key,espos::persistent_settings::Duration{value->integer_value},deferred);break;
        default:return LVGL_SETTINGS_ERROR;
        }
        return result(status);
    }
    static lvgl_settings_result_t commit(void* context,const char* selected) noexcept {
        if(!context)return LVGL_SETTINGS_ERROR;
        auto& owner=*static_cast<EspOsProvider*>(context);Guard guard(owner);
        auto* settings=guard.acquired?store(selected):nullptr;
        return settings?result(settings->commit()):LVGL_SETTINGS_ERROR;
    }
public:
    EspOsProvider() = default;
    EspOsProvider(const EspOsProvider&) = delete;
    EspOsProvider& operator=(const EspOsProvider&) = delete;
    static const lvgl_settings_provider_t* provider() noexcept {
        static const lvgl_settings_provider_t callbacks{read,write,commit};
        return &callbacks;
    }
};
} // namespace lvgl::persistent_settings
