#include "SquareLineFontAssets.h"
#include "../UICreator/Fonts/FontConverter.h"
#include <Serialization/FontData.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

namespace SquareLineImport {
namespace {
using json = nlohmann::json;
constexpr size_t MaxConfigBytes=256u*1024, MaxFontBytes=16u*1024*1024;
constexpr size_t MaxCharacters=1024, MaxRasterPixels=16u*1024*1024;
void CheckCancel(const std::atomic_bool* cancel) {
    if(cancel&&cancel->load())throw std::runtime_error("SquareLine import cancelled");
}
std::string String(const json& value,const char* key,const std::string& fallback={}) {
    const auto i=value.find(key);if(i==value.end())return fallback;
    if(!i->is_string())throw std::invalid_argument(std::string("SquareLine font ")+key+" must be text");
    const auto text=i->get<std::string>();
    if(text.find('\0')!=std::string::npos)throw std::invalid_argument("SquareLine font text contains NUL");
    return text;
}
int Number(const json& value,const char* key,int fallback) {
    const auto i=value.find(key);if(i==value.end())return fallback;
    if(!i->is_number_integer()||(i->is_number_unsigned()&&i->get<uint64_t>()>INT32_MAX))
        throw std::invalid_argument(std::string("SquareLine font ")+key+" must be a bounded integer");
    const auto number=i->get<int64_t>();
    if(number<INT32_MIN||number>INT32_MAX)throw std::invalid_argument("SquareLine font integer is out of range");
    return static_cast<int>(number);
}
bool Identifier(const std::string& value) {
    auto letter=[](unsigned char c){return(c>='A'&&c<='Z')||(c>='a'&&c<='z')||c=='_';};
    if(value.empty()||value.size()>120||!letter(static_cast<unsigned char>(value[0])))return false;
    for(unsigned char c:value)if(!letter(c)&&!(c>='0'&&c<='9'))return false;
    return true;
}
std::string Lower(std::string value) {
    for(auto& c:value)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}
std::filesystem::path Inside(const std::filesystem::path& root,const std::filesystem::path& candidate) {
    const auto canonicalRoot=std::filesystem::weakly_canonical(root);
    const auto resolved=std::filesystem::weakly_canonical(candidate);
    auto a=canonicalRoot.begin(),b=resolved.begin();
    for(;a!=canonicalRoot.end();++a,++b)if(b==resolved.end()||*a!=*b)
        throw std::invalid_argument("SquareLine font asset resolves outside the project");
    return resolved;
}
std::filesystem::path FontPath(const std::filesystem::path& root,const std::filesystem::path& config,std::string text) {
    if(text.empty()||text.find('\0')!=std::string::npos||text.find(':')!=std::string::npos)
        throw std::invalid_argument("SquareLine font source must be a local project asset");
    std::replace(text.begin(),text.end(),'\\','/');
    // SquareLine uses a leading separator for its own logical asset root.
    // Only that documented prefix is rebased, never arbitrary absolute paths.
    if(Lower(text).rfind("/assets/",0)==0)text.erase(0,1);
    const auto path=std::filesystem::u8path(text);
    if(path.is_absolute()||path.has_root_name())throw std::invalid_argument("SquareLine font source must stay inside its project");
    for(const auto& part:path)if(part=="..")throw std::invalid_argument("SquareLine font path traversal is not allowed");
    const auto extension=Lower(path.extension().u8string());
    if(extension!=".ttf"&&extension!=".otf")throw std::invalid_argument("SquareLine font source must be TTF or OTF");
    return Inside(root,(path.has_parent_path()?root:config.parent_path())/path);
}
json ReadConfig(const std::filesystem::path& path,const std::atomic_bool* cancel) {
    CheckCancel(cancel);std::error_code error;
    const auto size=std::filesystem::file_size(path,error);
    if(error||!size||size>MaxConfigBytes)throw std::invalid_argument("SquareLine font configuration is unreadable or exceeds 256 KiB");
    std::ifstream stream(path,std::ios::binary);
    if(!stream)throw std::invalid_argument("Cannot read SquareLine font configuration");
    std::string bytes(static_cast<size_t>(size),'\0');
    if(!stream.read(&bytes[0],static_cast<std::streamsize>(size)))throw std::invalid_argument("Truncated SquareLine font configuration");
    auto result=json::parse(bytes,[cancel](int depth,json::parse_event_t,json&){CheckCancel(cancel);if(depth>16)throw std::invalid_argument("SquareLine font configuration exceeds 16 levels");return true;});
    if(!result.is_object())throw std::invalid_argument("SquareLine font configuration must be an object");
    return result;
}
std::string Trim(const std::string& text) {
    const auto begin=text.find_first_not_of(" \t"),end=text.find_last_not_of(" \t");
    return begin==std::string::npos?std::string{}:text.substr(begin,end-begin+1);
}
uint32_t CodePoint(const std::string& value) {
    const auto token=Trim(value);const bool hex=token.size()>2&&token[0]=='0'&&(token[1]=='x'||token[1]=='X');
    const auto digits=hex?token.substr(2):token;
    if(digits.empty()||digits.size()>8||digits.find_first_not_of(hex?"0123456789abcdefABCDEF":"0123456789")!=std::string::npos)
        throw std::invalid_argument("Invalid SquareLine font Unicode range");
    unsigned long number;
    try{number=std::stoul(digits,nullptr,hex?16:10);}catch(...){throw std::invalid_argument("Invalid SquareLine font Unicode range");}
    if(number>0x10ffff)throw std::invalid_argument("SquareLine font range exceeds Unicode");
    return static_cast<uint32_t>(number);
}
void AddCharacter(std::set<uint32_t>& selected,uint32_t point) {
    if(point>=0xd800&&point<=0xdfff)throw std::invalid_argument("SquareLine font range contains a Unicode surrogate");
    selected.insert(point);
    if(selected.size()>MaxCharacters)throw std::invalid_argument("SquareLine font selects more than 1024 characters; reduce its ranges");
}
void AddRanges(const std::string& ranges,std::set<uint32_t>& selected) {
    if(ranges.size()>16384)throw std::invalid_argument("SquareLine font ranges exceed the import budget");
    if(ranges.empty())return;
    size_t start=0,count=0;
    do{
        if(++count>256)throw std::invalid_argument("SquareLine font has too many Unicode ranges");
        const auto comma=ranges.find(',',start);const auto token=ranges.substr(start,comma-start);
        const auto arrow=token.find("=>");const auto range=token.substr(0,arrow);const auto dash=range.find('-');
        const auto first=CodePoint(range.substr(0,dash));const auto last=dash==std::string::npos?first:CodePoint(range.substr(dash+1));
        const auto mapped=arrow==std::string::npos?first:CodePoint(token.substr(arrow+2));
        if(last<first||last-first>=MaxCharacters||uint64_t(mapped)+last-first>0x10ffff)
            throw std::invalid_argument("SquareLine font range exceeds its character budget");
        for(uint32_t i=0;i<=last-first;++i){if(first+i>=0xd800&&first+i<=0xdfff)throw std::invalid_argument("SquareLine font range contains a Unicode surrogate");AddCharacter(selected,mapped+i);}
        if(comma==std::string::npos)break;start=comma+1;
    }while(start<=ranges.size());
}
void AddSymbols(const std::string& symbols,std::set<uint32_t>& selected) {
    if(symbols.size()>16384)throw std::invalid_argument("SquareLine font symbols exceed the import budget");
    for(size_t at=0;at<symbols.size();){
        const auto byte=static_cast<unsigned char>(symbols[at++]);uint32_t point=byte;unsigned continuation=0;uint32_t minimum=0;
        if(byte<0x80){}
        else if(byte>=0xc2&&byte<=0xdf){point=byte&31;continuation=1;minimum=0x80;}
        else if(byte>=0xe0&&byte<=0xef){point=byte&15;continuation=2;minimum=0x800;}
        else if(byte>=0xf0&&byte<=0xf4){point=byte&7;continuation=3;minimum=0x10000;}
        else throw std::invalid_argument("SquareLine font symbols contain invalid UTF-8");
        for(unsigned i=0;i<continuation;++i){if(at==symbols.size()||(static_cast<unsigned char>(symbols[at])&0xc0)!=0x80)throw std::invalid_argument("SquareLine font symbols contain invalid UTF-8");point=(point<<6)|(static_cast<unsigned char>(symbols[at++])&63);}
        if(point<minimum||point>0x10ffff)throw std::invalid_argument("SquareLine font symbols contain invalid UTF-8");
        AddCharacter(selected,point);
    }
}
}
FontAsset LoadFontAsset(const std::filesystem::path& projectRoot,const std::string& requested,const std::atomic_bool* cancel) {
    CheckCancel(cancel);FontAsset result;
    if(!Identifier(requested))return result;
    auto alias=requested;if(alias.rfind("ui_font_",0)==0)alias.erase(0,8);
    if(!Identifier(alias))return result;
    const auto root=std::filesystem::absolute(projectRoot);
    const auto config=Inside(root,root/"assets"/"fonts"/std::filesystem::u8path("ui_font_"+alias+".fcfg"));
    std::error_code error;if(!std::filesystem::is_regular_file(config,error))return result;
    const auto settings=ReadConfig(config,cancel);
    const auto codename=String(settings,"codename",alias);
    if(codename!=alias&&codename!="ui_font_"+alias)throw std::invalid_argument("SquareLine font codename does not match its alias");
    FontConversion::Options options;
    options.name="ui_font_"+alias;options.size=Number(settings,"size",0);options.bpp=Number(settings,"bpp",4);
    if(options.size<1||options.size>256)throw std::invalid_argument("SquareLine font size must be between 1 and 256 pixels");
    if(options.bpp!=1&&options.bpp!=2&&options.bpp!=4&&options.bpp!=8)throw std::invalid_argument("SquareLine imported font bit depth must be 1, 2, 4, or 8");
    // Emit a portable uncompressed bitmap compatible with the importer/runtime
    // validators. No optional command can change paths, output, or code.
    options.compress=false;options.prefilter=false;
    FontConversion::Source source;source.path=FontPath(root,config,String(settings,"ttf_path"));source.ranges.clear();source.symbols=String(settings,"symbols");
    const auto ranges=settings.find("ranges");
    if(ranges!=settings.end()){
        if(ranges->is_string())source.ranges=String(settings,"ranges");
        else if(ranges->is_array()){
            if(ranges->size()>256)throw std::invalid_argument("SquareLine font has too many range entries");
            for(const auto& range:*ranges){if(!range.is_string())throw std::invalid_argument("SquareLine font ranges must contain text");if(!source.ranges.empty())source.ranges+=',';source.ranges+=range.get<std::string>();}
        }else throw std::invalid_argument("SquareLine font ranges must be text or a text array");
    }
    std::set<uint32_t> selected;AddRanges(source.ranges,selected);AddSymbols(source.symbols,selected);
    if(selected.empty())throw std::invalid_argument("SquareLine font selects no characters");
    if(uint64_t(options.size)*options.size*selected.size()>MaxRasterPixels)throw std::invalid_argument("SquareLine font exceeds the 16 Mi-pixel raster budget");
    if(!std::filesystem::is_regular_file(source.path,error)){
        result.warnings.push_back("SquareLine font '"+alias+"' source asset is missing or unavailable; the built-in fallback will be used.");
        return result;
    }
    const auto bytes=std::filesystem::file_size(source.path,error);
    if(error||!bytes||bytes>MaxFontBytes)throw std::invalid_argument("SquareLine source font is empty or exceeds 16 MiB");
    const auto custom=String(settings,"customparams");std::istringstream tokens(custom);std::string token;std::set<std::string> unknown;
    while(tokens>>token){
        if(token=="--no-compress"||token=="--no-prefilter")continue;
        if(token=="--no-kerning")options.kerning=false;
        else if(token=="--force-fast-kern-format")options.fastKerning=true;
        else unknown.insert(token);
    }
    for(const auto& option:unknown)result.warnings.push_back("SquareLine font '"+alias+"' custom option '"+option+"' was ignored; imported options are never executed.");
    const std::set<std::string> known={"codename","ttf_path","bin_path","c_path","cfg_path","size","bpp","letters","ranges","symbols","customparams","uploaded"};
    for(const auto& entry:settings.items())if(!known.count(entry.key()))result.warnings.push_back("SquareLine font '"+alias+"' setting '"+entry.key()+"' is unsupported and was ignored.");
    if(Number(settings,"letters",0)!=0)result.warnings.push_back("SquareLine font '"+alias+"' letter presets are not interpreted; explicit ranges and symbols were retained.");
    options.sources.push_back(std::move(source));CheckCancel(cancel);
    auto prepared=FontConversion::Prepare(options,cancel);CheckCancel(cancel);
    if(!prepared.success)throw std::invalid_argument("Cannot prepare SquareLine font '"+alias+"': "+prepared.message);
    if(prepared.preview.size()>MaxFontBytes||!Serialization::FontData::Matches(prepared.font)||prepared.font.dump().size()>MaxFontBytes)
        throw std::invalid_argument("Prepared SquareLine font exceeds the portable asset budget");
    result.font=std::move(prepared.font);return result;
}
}
