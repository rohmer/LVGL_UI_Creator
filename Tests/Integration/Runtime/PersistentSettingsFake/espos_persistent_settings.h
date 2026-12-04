#pragma once
// Test double for the audited ESP-OS public C++20 API. No device dependency.
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
namespace grasp {
enum class Placement { PreferExternal };
inline std::string makeString(Placement){return {};}
}
namespace espos::persistent_settings {
using String=std::string;
enum class Result {Ok,NotFound,TypeMismatch,NotReady,IoError,InvalidValue,InvalidArgument};
enum class WriteMode {Durable,Deferred};
struct Date {int year{};unsigned month{},day{};};
struct TimeOfDay {unsigned hour{},minute{},second{};};
struct Timestamp {int64_t milliseconds{};};
struct Duration {int64_t milliseconds{};};
struct Store {
    using Value=std::variant<int64_t,uint64_t,double,bool,String,Date,TimeOfDay,Timestamp,Duration>;
    Value value=int64_t(0);
    Result readResult=Result::Ok,writeResult=Result::Ok,commitResult=Result::Ok;
    unsigned reads=0,writes=0,commits=0;
    WriteMode lastMode=WriteMode::Durable;
    template<class T> Result get(std::string_view key,T& output) {
        ++reads;if(key=="missing")return Result::NotFound;
        if(readResult!=Result::Ok)return readResult;
        const auto* found=std::get_if<T>(&value);
        if(!found)return Result::TypeMismatch;
        output=*found;return Result::Ok;
    }
    template<class T> Result set(std::string_view,T input,WriteMode mode=WriteMode::Durable) {
        ++writes;lastMode=mode;
        if(writeResult!=Result::Ok)return writeResult;
        if constexpr(std::is_same_v<T,std::string_view>)value=String(input);
        else if constexpr(std::is_same_v<T,TimeOfDay>) {
            if(input.hour>23||input.minute>59||input.second>59)return Result::InvalidValue;
            value=input;
        }else if constexpr(std::is_same_v<T,Date>) {
            if(input.year<1||input.year>9999||input.month<1||input.month>12||input.day<1||input.day>31)return Result::InvalidValue;
            value=input;
        }else value=input;
        return Result::Ok;
    }
    Result commit(){++commits;return commitResult;}
};
namespace configured {
inline Store nvsStore,fatStore;
inline bool available=true,nvsEnabled=true,fatEnabled=true;
inline Store* nvs(){return available&&nvsEnabled?&nvsStore:nullptr;}
inline Store* fat(){return available&&fatEnabled?&fatStore:nullptr;}
inline Store* defaults(){return nvsEnabled?nvs():fat();}
inline bool ready(){return available;}
}
}
