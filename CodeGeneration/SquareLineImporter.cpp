#include "SquareLineImporter.h"
#include "SquareLineFontAssets.h"
#include <Serialization/Base64.h>
#include <Serialization/ImageAsset.h>
#include <Serialization/LVFont.h>
#include <Serialization/FontData.h>
#include <Serialization/ProjectFonts.h>
#include <Serialization/ProjectScreens.h>
#include <Serialization/ResourceArena.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace SquareLineImport {
namespace {
constexpr size_t MaxFile = 64u * 1024 * 1024, MaxImage = 16u * 1024 * 1024;
constexpr size_t MaxObjects = 50000, MaxDepth = 64, MaxWarnings = 500;
const json& Empty() { static const json value = json::object(); return value; }
const json& Field(const json& value, const char* name) {
    if (!value.is_object()) return Empty();
    const auto found = value.find(name); return found == value.end() ? Empty() : *found;
}
void Cancel(const std::atomic_bool* flag) {
    if (flag && flag->load()) throw std::runtime_error("SquareLine import cancelled");
}
std::string Text(const json& value, const char* name, const std::string& fallback = {}) {
    const auto& field = Field(value, name); if (field.is_object() && field.empty()) return fallback;
    if (!field.is_string()) throw std::invalid_argument(std::string("SquareLine ") + name + " must be text");
    auto text = field.get<std::string>();
    if (text.find('\0') != std::string::npos) throw std::invalid_argument("SquareLine text contains a NUL character");
    return text;
}
int Integer(const json& value, const char* name, int fallback = 0) {
    const auto& field = Field(value, name); if (field.is_object() && field.empty()) return fallback;
    if (!field.is_number_integer()) throw std::invalid_argument(std::string("SquareLine ") + name + " must be an integer");
    if (field.is_number_unsigned() && field.get<uint64_t>() > static_cast<uint64_t>(INT32_MAX))
        throw std::invalid_argument("SquareLine integer is out of range");
    const auto number = field.get<int64_t>();
    if (number < INT32_MIN || number > INT32_MAX) throw std::invalid_argument("SquareLine integer is out of range");
    return static_cast<int>(number);
}
bool Boolean(const json& value, const char* name, bool fallback = false) {
    const auto& field = Field(value, name); if (field.is_object() && field.empty()) return fallback;
    if (field.is_boolean()) return field.get<bool>();
    throw std::invalid_argument(std::string("SquareLine ") + name + " must be true or false");
}
std::string Lower(std::string value) { for (auto& c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return value; }
std::string Tail(const std::string& value) { const auto slash = value.find('/'); return slash == std::string::npos ? value : value.substr(slash + 1); }
std::string Name(std::string value, const std::string& fallback) {
    for (auto& c : value) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    if (value.empty()) value = fallback;
    if (value.size() > 120) { size_t end = 120; while (end && (static_cast<unsigned char>(value[end]) & 0xc0) == 0x80) --end; value.resize(end); }
    return value;
}
std::string WidgetText(const std::string& source) {
    std::string value;value.reserve(source.size());
    for(size_t i=0;i<source.size();++i) {
        if(source[i]=='\\'&&i+1<source.size()) {
            const auto next=source[i+1];
            if(next=='n'||next=='r'||next=='t'||next=='\\') {
                value.push_back(next=='n'?'\n':next=='r'?'\r':next=='t'?'\t':'\\');++i;continue;
            }
        }
        value.push_back(source[i]);
    }
    return value;
}
void ValidateJson(const json& value, const std::atomic_bool* cancel) {
    size_t items = 0, bytes = 0;
    auto visit = [&](const auto& self, const json& node, size_t depth) -> void {
        Cancel(cancel);
        if (depth > 128 || ++items > 2000000) throw std::invalid_argument("SquareLine JSON is too large or deeply nested");
        if (node.is_string()) {
            const auto& s = node.get_ref<const std::string&>();
            if (s.find('\0') != std::string::npos || s.size() > MaxFile - bytes)
                throw std::invalid_argument("SquareLine text is too large or contains NUL");
            bytes += s.size();
        } else if (node.is_structured()) for (const auto& child : node) self(self, child, depth + 1);
    };
    visit(visit, value, 0);
}
std::string ReadFile(const std::filesystem::path& path, size_t maximum, const std::atomic_bool* cancel) {
    Cancel(cancel); std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > maximum) throw std::invalid_argument("Cannot read SquareLine file, or file exceeds size limit: " + path.filename().u8string());
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("Cannot open SquareLine file: " + path.filename().u8string());
    std::string bytes(static_cast<size_t>(size), '\0');
    if (size && !stream.read(&bytes[0], static_cast<std::streamsize>(size))) throw std::runtime_error("Cannot read SquareLine file");
    Cancel(cancel); return bytes;
}
json ReadJson(const std::filesystem::path& path, const std::atomic_bool* cancel) {
    const auto data = ReadFile(path, MaxFile, cancel);
    return json::parse(data, [cancel](int depth, json::parse_event_t, json&) {
        Cancel(cancel); if (depth > 128) throw std::invalid_argument("SquareLine JSON exceeds 128 levels"); return true;
    });
}
std::filesystem::path AssetPath(std::string name) {
    std::replace(name.begin(), name.end(), '\\', '/');
    const auto path = std::filesystem::u8path(name);
    if (name.empty() || name.find(':') != std::string::npos || path.is_absolute() || path.has_root_name())
        throw std::invalid_argument("SquareLine assets must use relative paths inside the project");
    for (const auto& part : path) if (part == "..") throw std::invalid_argument("SquareLine asset traversal is not allowed");
    return path;
}
std::filesystem::path RelativeAsset(const std::filesystem::path& root, const std::string& name) {
    const auto path = AssetPath(name);
    const auto canonicalRoot = std::filesystem::weakly_canonical(root);
    const auto resolved = std::filesystem::weakly_canonical(canonicalRoot / path);
    auto a = canonicalRoot.begin(), b = resolved.begin();
    for (; a != canonicalRoot.end(); ++a, ++b)
        if (b == resolved.end() || *a != *b) throw std::invalid_argument("SquareLine asset resolves outside the project");
    return resolved;
}
void ValidateGifBudget(const std::string& bytes) {
    if(bytes.size()<13||(bytes.compare(0,6,"GIF87a")!=0&&bytes.compare(0,6,"GIF89a")!=0))throw std::invalid_argument("Invalid SquareLine GIF header");
    auto byte=[&](size_t n){return static_cast<unsigned char>(bytes.at(n));};
    const size_t width=byte(6)|(byte(7)<<8),height=byte(8)|(byte(9)<<8);
    if(!width||!height||width*height>16u*1024*1024)throw std::invalid_argument("SquareLine GIF dimensions exceed the import budget");
    size_t offset=13,frames=0;
    auto skip=[&](size_t count){if(count>bytes.size()-offset)throw std::invalid_argument("Truncated SquareLine GIF");offset+=count;};
    auto blocks=[&](){while(offset<bytes.size()){const auto count=byte(offset++);if(!count)return;skip(count);}throw std::invalid_argument("Truncated SquareLine GIF blocks");};
    if(byte(10)&0x80)skip(3u<<(1+(byte(10)&7)));
    while(offset<bytes.size()){
        const auto tag=byte(offset++);if(tag==0x3b){if(!frames)throw std::invalid_argument("SquareLine GIF contains no frames");return;}
        if(tag==0x21){skip(1);blocks();}
        else if(tag==0x2c){if(bytes.size()-offset<9)throw std::invalid_argument("Truncated SquareLine GIF frame");
            const auto packed=byte(offset+8);skip(9);if(packed&0x80)skip(3u<<(1+(packed&7)));skip(1);blocks();
            if(++frames>256||width*height>16u*1024*1024/frames)throw std::invalid_argument("SquareLine GIF frames exceed the decoded-pixel budget");
        }else throw std::invalid_argument("Invalid SquareLine GIF block");
    }
    throw std::invalid_argument("SquareLine GIF has no trailer");
}
struct Props {
    const json& node;
    explicit Props(const json& value) : node(value) {}
    const json* Find(const std::string& key) const {
        const auto& properties = Field(node, "properties");
        if (!properties.is_array()) return nullptr;
        for (const auto& property : properties)
            if (!Boolean(property, "disabled") && Text(property, "strtype") == key) return &property;
        return nullptr;
    }
    const json* Any(const std::string& key) const {
        if (const auto* p = Find("OBJECT/" + key)) return p;
        return Find("TABPAGE/" + key);
    }
    std::string String(const std::string& key, const std::string& fallback = {}) const {
        const auto* p = Find(key); return p ? Text(*p, "strval", fallback) : fallback;
    }
    std::string Universal(const std::string& key, const std::string& fallback = {}) const {
        const auto* p = Any(key); return p ? Text(*p, "strval", fallback) : fallback;
    }
    int Number(const std::string& key, int fallback = 0) const {
        const auto* p = Find(key); if (!p) return fallback;
        if (p->contains("integer")) return Integer(*p, "integer");
        const auto s = Text(*p, "strval"); if (s.empty()) return fallback;
        size_t end = 0; long long result;
        try { result = std::stoll(s, &end); } catch (...) { throw std::invalid_argument("Invalid SquareLine number: " + key); }
        if (end != s.size() || result < INT32_MIN || result > INT32_MAX) throw std::invalid_argument("Invalid SquareLine number: " + key);
        return static_cast<int>(result);
    }
    bool Bool(const std::string& key, bool fallback = false) const {
        const auto* p = Find(key); if (!p) return fallback;
        if (p->contains("strval")) {
            const auto s = Lower(Text(*p, "strval"));
            if (s == "true") return true; if (s == "false") return false;
            throw std::invalid_argument("Invalid SquareLine boolean: " + key);
        }
        return fallback;
    }
    bool Flag(const std::string& key, bool fallback = false) const {
        return Find("OBJECT/" + key) ? Bool("OBJECT/" + key, fallback) : Bool("TABPAGE/" + key, fallback);
    }
    std::vector<int> Array(const std::string& key, size_t minimum, const std::vector<int>& fallback = {}) const {
        const auto* p = Find(key); if (!p) return fallback;
        const auto& array = Field(*p, "intarray");
        if (!array.is_array() || array.size() < minimum || array.size() > 16) throw std::invalid_argument("Invalid SquareLine array: " + key);
        std::vector<int> result;
        for (const auto& v : array) result.push_back(Integer(json{{"n", v}}, "n"));
        return result;
    }
};
struct Ref { size_t screen; int oid; bool nested; std::string type; };
void ValidateFont(const json& font) {
    if(!Serialization::FontData::Matches(font))throw std::invalid_argument("Unsupported SquareLine portable font schema");
    const auto& d=font.at("dsc");const auto& glyphs=d.at("GlyphDsc");const auto& cmaps=d.at("cmaps");
    const auto bitmap=base64_decode(d.at("bitmap").get<std::string>());
    const int bpp=Integer(d,"bpp"),stride=Integer(d,"stride");
    if(Integer(font,"lineHeight")<1||Integer(font,"lineHeight")>32767||glyphs.empty()||glyphs.size()>65535||cmaps.empty()||
       bitmap.size()>MaxImage||(bpp!=1&&bpp!=2&&bpp!=4&&bpp!=8)||stride<0||stride>255||Integer(d,"bitmapFmt")!=0)
        throw std::invalid_argument("Portable SquareLine font requires bounded, uncompressed bitmap tables");
    if(Integer(font,"baseLine")<-32768||Integer(font,"baseLine")>32767||Integer(font,"subpx")<0||Integer(font,"subpx")>3||Integer(font,"kerning")<0||Integer(font,"kerning")>1)
        throw std::invalid_argument("Portable SquareLine font metrics are out of range");
    for(const auto& g:glyphs){
        const int index=Integer(g,"bitmapIdx"),w=Integer(g,"box_w"),h=Integer(g,"box_h"),advance=Integer(g,"adv_w"),x=Integer(g,"ofs_x"),y=Integer(g,"ofs_y");
        if(index<0||w<0||h<0||w>255||h>255||advance<0||advance>4095||x<-128||x>127||y<-128||y>127)
            throw std::invalid_argument("Portable SquareLine font glyph metric is out of range");
        const auto bytes=stride?((static_cast<size_t>(w)*bpp+7)/8+stride-1)/stride*stride*h:(static_cast<size_t>(w)*h*bpp+7)/8;
        if(static_cast<size_t>(index)>bitmap.size()||bytes>bitmap.size()-static_cast<size_t>(index))
            throw std::invalid_argument("Portable SquareLine font glyph exceeds its bitmap");
    }
    for(const auto& map:cmaps){
        const int start=Integer(map,"glyphIDstart"),length=Integer(map,"rangeLength"),unicodeStart=Integer(map,"rangeStart"),version=Integer(map,"formatVersion",6);
        int type=Integer(map,"type");const auto& unicode=map.at("unicodeList");const auto& offsets=map.at("glyphIDOffsetList");
        if(start<0||start>65535||length<1||length>65535||unicodeStart<0||unicodeStart>0x10ffff||length>0x110000-unicodeStart||
           (version!=6&&version!=9)||type<0||type>3||unicode.size()>65535||offsets.size()>65535)
            throw std::invalid_argument("Portable SquareLine font character map is out of range");
        if(version==6){static constexpr int legacy[]={2,0,3,1};type=legacy[type];}
        const bool sparse=type==1||type==3,full=type==0||type==1;
        const size_t count=sparse?unicode.size():static_cast<size_t>(length);
        if((sparse&&unicode.empty())||(!sparse&&!unicode.empty())||(full&&offsets.size()!=count)||(!full&&!offsets.empty()))
            throw std::invalid_argument("Portable SquareLine font character map has incomplete lookup tables");
        int previous=-1;for(const auto& value:unicode){const int u=Integer(json{{"n",value}},"n");if(u<=previous||u>=length)throw std::invalid_argument("Portable SquareLine Unicode map is invalid");previous=u;}
        for(size_t i=0;i<count;++i){int delta=static_cast<int>(i);if(full){delta=Integer(json{{"n",offsets[i]}},"n");if(delta<0||delta>(sparse?65535:255))throw std::invalid_argument("Portable SquareLine glyph offset is invalid");}
            if(static_cast<size_t>(start)+delta>=glyphs.size())throw std::invalid_argument("Portable SquareLine character map references a missing glyph");}
    }
    const auto& kern=Field(d,"Kern");
    if(!kern.empty()){
        const auto& values=kern.at("Values");const int classes=Integer(d,"kernClasses");
        if(classes!=0&&classes!=1)throw std::invalid_argument("Portable SquareLine kerning type is invalid");
        if(classes){const int left=Integer(kern,"leftCount"),right=Integer(kern,"rightCount");
            if(left<1||left>255||right<1||right>255||values.size()<static_cast<size_t>(left)*right||kern.at("leftClasses").size()<glyphs.size()||kern.at("rightClasses").size()<glyphs.size())throw std::invalid_argument("Portable SquareLine kerning tables are incomplete");
            for(const auto& spec:std::map<std::string,int>{{"leftClasses",left},{"rightClasses",right}})for(const auto& v:kern.at(spec.first)){const int n=Integer(json{{"n",v}},"n");if(n<0||n>spec.second)throw std::invalid_argument("Portable SquareLine kerning class is invalid");}
        }else {const int wide=Integer(kern,"glyphIDSize");const auto& ids=kern.at("GlyphIDs");if((wide!=0&&wide!=1)||values.size()>65535||ids.size()!=values.size()*2)throw std::invalid_argument("Portable SquareLine kerning pairs are incomplete");
            for(const auto& v:ids){const int n=Integer(json{{"n",v}},"n");if(n<0||n>(wide?65535:255)||static_cast<size_t>(n)>=glyphs.size())throw std::invalid_argument("Portable SquareLine kerning pair references a missing glyph");}}
    }
}
struct Converter {
    const json& source; Options options; const std::atomic_bool* cancel; const std::filesystem::path* directory;
    Result result; std::set<std::string> warned, guids; std::map<std::string, Ref> refs;
    std::map<std::string, const json*> nodes, parents;
    std::map<std::string, json> fonts, images; size_t assetBytes = 0, pixels = 0, nodeCount = 0;
    std::vector<const json*> screens; std::vector<int> nextOid;
    std::map<std::pair<std::string, std::string>, std::string> variables;
    Converter(const json& input, const Options& settings, const std::atomic_bool* stop, const std::filesystem::path* root)
        : source(input), options(settings), cancel(stop), directory(root) {}
    void Warn(const std::string& message) {
        if (warned.insert(message).second && result.warnings.size() < MaxWarnings) {
            result.warnings.push_back(result.warnings.size()+1==MaxWarnings ? "Additional SquareLine import warnings were truncated; review unsupported source features before exporting." : message);
        }
    }
    int Enum(const std::string& value, const std::map<std::string, int>& map, int fallback, const std::string& context) {
        const auto found = map.find(value); if (found != map.end()) return found->second;
        Warn("Unsupported " + context + " '" + value + "'; using the default."); return fallback;
    }
    std::string Type(const json& node) const {
        auto type = Text(node, "saved_objtypeKey"); if (!type.empty()) return type;
        const auto& properties = Field(node, "properties");
        if (properties.is_array()) for (const auto& p : properties) {
            const auto key = Text(p, "strtype"); const auto slash = key.find('/');
            const auto prefix = key.substr(0, slash);
            if (slash != std::string::npos && prefix != "OBJECT" && !prefix.empty() && prefix[0] != '_') return prefix;
        }
        if (Boolean(node, "isPage")) return "SCREEN";
        return "PANEL";
    }
    void UnknownProperties(const json& node) {
        static const std::set<std::string> universal={"Name","Layout","Layout_type","Transform","Position","Size","Align","Extend_click_area", "Flags", "Clickable",
            "Scrolling","Scrollable","Scroll_on_focus","Scrollbar_mode","Scroll_direction","Scroll_snap_x","Scroll_snap_y","States","Hidden","Adv_hittest","Press_lock",
            "Click_focusable","Checkable","Checked","Disabled","Focused","Pressed","Floating","Snappable","Event_bubble","Gesture_bubble","Scroll_elastic","Scroll_momentum",
            "Scroll_one","Scroll_chain","Scroll_with_arrow","Ignore_layout","Overflow_visible","Flex_in_new_track","User_1","User_2","User_3","User_4"};
        static const std::set<std::string> widgets={"SCREEN/Temporary","CONTAINER/Edited","IMGBUTTON/Button_state","IMGBUTTON/Image_released","IMGBUTTON/Image_pressed",
            "IMGBUTTON/Image_disabled","IMGBUTTON/Image_checked_released","IMGBUTTON/Image_checked_pressed","IMGBUTTON/Image_checked_disabled","LABEL/Text","LABEL/Long_mode","LABEL/Recolor",
            "IMAGE/Asset","IMAGE/Pivot","IMAGE/Rotation","IMAGE/Scale","IMAGE/Inner_align","ARC/Value","ARC/Range","ARC/Bg_angles","ARC/Rotation","ARC/Mode","SLIDER/Value","SLIDER/Value_left","SLIDER/Range","SLIDER/Mode",
            "BAR/Value","BAR/Value_start","BAR/Range","BAR/Mode","CHECKBOX/Title","DROPDOWN/Options","DROPDOWN/Base_text","DROPDOWN/Show_selected","DROPDOWN/List_align",
            "ROLLER/Options","ROLLER/Selected","ROLLER/Mode","TEXTAREA/Text","TEXTAREA/Placeholder","TEXTAREA/Accepted_characters","TEXTAREA/Max_text_length","TEXTAREA/One_line_mode",
            "TEXTAREA/Password_mode","KEYBOARD/Mode","KEYBOARD/Target_textarea","SPINBOX/Value","SPINBOX/Range","SPINBOX/Digit_format","CALENDAR/Date","CHART/Chart_type",
            "CHART/Number_of_points","CHART/Division_lines","CHART/Primary_Y_range","CHART/Secondary_Y_range","CHART/ChartData","TABVIEW/Tab_position","TABVIEW/Tab_size","TABVIEW/Children","TABPAGE/Title"};
        for(const auto& property:Field(node,"properties")){
            if(Boolean(property,"disabled"))continue;
            const auto key=Text(property,"strtype"),name=Tail(key);const int it=Integer(property,"InheritedType");
            if(it==1||key=="_event/EventHandler"||name.rfind("Style_",0)==0||widgets.count(key))continue;
            if((key.rfind("OBJECT/",0)==0||key.rfind("TABPAGE/",0)==0)&&universal.count(name))continue;
            Warn("Unsupported SquareLine property '"+key+"' was omitted.");
        }
        Props p(node);if(p.Bool("SCREEN/Temporary"))Warn("SquareLine temporary-screen lifecycle is unsupported; the screen is imported as a normal screen.");
    }
    void ValidateNode(const json& node, size_t depth, size_t screen, bool nested, const json* parent = nullptr) {
        Cancel(cancel);
        if (!node.is_object() || depth > MaxDepth || ++nodeCount > MaxObjects) throw std::invalid_argument("SquareLine supports at most 50000 objects and 64 widget levels");
        const auto id = Text(node, "guid");
        if (id.empty() || id.size() > 256 || !guids.insert(id).second) throw std::invalid_argument("SquareLine widgets need unique, nonempty GUIDs");
        const auto& properties = Field(node, "properties");
        if (!properties.is_array()) throw std::invalid_argument("SquareLine widget properties must be an array");
        if (properties.size() > 4096) throw std::invalid_argument("Too many SquareLine widget properties");
        std::set<std::string> names;
        for (const auto& p : properties) {
            if (!p.is_object()) throw std::invalid_argument("SquareLine properties must be objects");
            const auto name = Text(p, "strtype");
            if (name.empty()) throw std::invalid_argument("SquareLine properties need strtype");
            if (name != "_event/EventHandler" && !names.insert(name).second) throw std::invalid_argument("Duplicate SquareLine property: " + name);
        }
        const auto type = Type(node);
        UnknownProperties(node);
        refs.emplace(id, Ref{screen, nextOid[screen]++, nested, type});
        nodes.emplace(id, &node);
        parents.emplace(id, parent);
        const auto& children = Field(node, "children");
        if (!children.empty() && !children.is_array()) throw std::invalid_argument("SquareLine children must be an array");
        if (children.is_array()) for (const auto& child : children) ValidateNode(child, depth + 1, screen, nested || type == "TABVIEW", &node);
    }
    json Font(const std::string& name) {
        auto found = fonts.find(name); if (found != fonts.end()) return found->second;
        Serialization::ResourceArena arena;Serialization::ResourceScope scope(arena);
        std::map<std::string, const lv_font_t*> builtins;
#define SLS_FONT(n) builtins["montserrat_" #n] = &lv_font_montserrat_##n
#if LV_FONT_MONTSERRAT_8
        SLS_FONT(8);
#endif
#if LV_FONT_MONTSERRAT_10
        SLS_FONT(10);
#endif
#if LV_FONT_MONTSERRAT_12
        SLS_FONT(12);
#endif
#if LV_FONT_MONTSERRAT_14
        SLS_FONT(14);
#endif
#if LV_FONT_MONTSERRAT_16
        SLS_FONT(16);
#endif
#if LV_FONT_MONTSERRAT_18
        SLS_FONT(18);
#endif
#if LV_FONT_MONTSERRAT_20
        SLS_FONT(20);
#endif
#if LV_FONT_MONTSERRAT_22
        SLS_FONT(22);
#endif
#if LV_FONT_MONTSERRAT_24
        SLS_FONT(24);
#endif
#if LV_FONT_MONTSERRAT_26
        SLS_FONT(26);
#endif
#if LV_FONT_MONTSERRAT_28
        SLS_FONT(28);
#endif
#if LV_FONT_MONTSERRAT_30
        SLS_FONT(30);
#endif
#if LV_FONT_MONTSERRAT_32
        SLS_FONT(32);
#endif
#if LV_FONT_MONTSERRAT_34
        SLS_FONT(34);
#endif
#if LV_FONT_MONTSERRAT_36
        SLS_FONT(36);
#endif
#if LV_FONT_MONTSERRAT_38
        SLS_FONT(38);
#endif
#if LV_FONT_MONTSERRAT_40
        SLS_FONT(40);
#endif
#if LV_FONT_MONTSERRAT_42
        SLS_FONT(42);
#endif
#if LV_FONT_MONTSERRAT_44
        SLS_FONT(44);
#endif
#if LV_FONT_MONTSERRAT_46
        SLS_FONT(46);
#endif
#if LV_FONT_MONTSERRAT_48
        SLS_FONT(48);
#endif
#undef SLS_FONT
        auto key = name; if (key.rfind("lv_font_", 0) == 0) key.erase(0, 8);
        json font;
        auto native = builtins.find(key);
        if (native != builtins.end()) font = Serialization::LVFont::ToJSON(*native->second);
        else if (directory) {
            if(Lower(std::filesystem::u8path(name).extension().u8string())==".json") {
                const auto path = RelativeAsset(*directory, name);
                std::error_code error;
                if (std::filesystem::is_regular_file(path, error)) {
                    font = ReadJson(path, cancel);
                    if (font.contains("font")) font = font.at("font");
                    Serialization::ProjectFonts::Normalize(json::array({{{"id","test"},{"name","test"},{"font",font}}}));
                    ValidateFont(font);
                }
            } else {
                auto asset=LoadFontAsset(*directory,key,cancel);
                for(const auto& warning:asset.warnings)Warn(warning);
                font=std::move(asset.font);
                if(!font.empty())ValidateFont(font);
            }
        }
        if (font.empty()) {
            Warn("Font '" + name + "' is unavailable; using the built-in default. Custom font C/Python is never executed; convert the font in Creator to restore it.");
            font = Serialization::LVFont::ToJSON(*LV_FONT_DEFAULT);
        }
        for(const auto& existing:result.project["fonts"])if(existing.at("font")==font)return fonts[name]=json{{"projectFont",existing.at("id")}};
        const auto bytes=font.dump().size();if(bytes>MaxFile-assetBytes||result.project["fonts"].size()>=128)throw std::invalid_argument("SquareLine font assets exceed the import budget");assetBytes+=bytes;
        const auto id = "squareline-font-" + std::to_string(fonts.size() + 1);
        result.project["fonts"].push_back({{"id",id},{"name",ResourceName("SquareLine " + name,"fonts")},{"font",font}});
        return fonts[name] = json{{"projectFont", id}};
    }
    json Image(const std::string& name) {
        if (name.empty() || name == "-" || name == "None") return nullptr;
        const auto previous = images.find(name); if (previous != images.end()) return previous->second;
        // Validate paths even during pure conversion; a later file load must not
        // turn an apparently safe review into an arbitrary local-file access.
        AssetPath(name);
        if (!directory) { Warn("Image '" + name + "' needs its project assets folder; load the .spj file to embed it."); return images[name] = nullptr; }
        const auto checked = RelativeAsset(*directory, name);
        const auto extension = Lower(checked.extension().u8string());
        if (extension != ".png" && extension != ".jpg" && extension != ".jpeg" && extension != ".gif") {
            Warn("Image '" + name + "' has an unsupported format; convert it to PNG/JPEG/GIF in Creator. Source code assets are never executed."); return images[name] = nullptr;
        }
        std::error_code error;
        if (!std::filesystem::is_regular_file(checked, error)) { Warn("Missing image asset: " + name); return images[name] = nullptr; }
        const auto bytes = ReadFile(checked, MaxImage, cancel);
        if(extension==".gif")ValidateGifBudget(bytes);
        const auto encodedSize=(bytes.size()+2)/3*4;
        if (encodedSize > MaxFile - assetBytes || images.size() >= 1024) throw std::invalid_argument("SquareLine assets exceed the import budget");
        json image = {{"name",checked.filename().u8string()},{"sourceData",base64_encode(reinterpret_cast<const unsigned char*>(bytes.data()),bytes.size())}};
        // Existing decoder validates supported file headers and bounds decoded
        // pixels before allocating. No source code or external process runs.
        const auto decoded = Serialization::ImageAsset::Decode(image);
        // Match ImageAsset::Restore's record so editor snapshots compact the
        // restored image back to its catalog entry without duplicating bytes.
        image["width"]=decoded.width;
        image["height"]=decoded.height;
        image["frames"]=decoded.delays.size();
        const auto count = static_cast<size_t>(decoded.width) * decoded.height;
        if (count > 64u * 1024 * 1024 - pixels) throw std::invalid_argument("SquareLine images exceed the decoded-pixel budget");
        pixels += count; assetBytes += encodedSize;
        const auto id = "squareline-image-" + std::to_string(images.size() + 1);
        result.project["images"].push_back({{"id",id},{"name",ResourceName(name,"images")},{"image",std::move(image)}});
        return images[name] = json{{"projectImage",id}};
    }
    std::string ResourceName(const std::string& requested,const char* catalog) const {
        const auto base=Name(requested,"SquareLine resource");auto name=base;size_t suffix=2;
        auto used=[&](){for(const auto& entry:result.project.at(catalog))if(entry.at("name")==name)return true;return false;};
        while(used()){const auto ending=" ("+std::to_string(suffix++)+")";size_t end=std::min(base.size(),120-ending.size());while(end<base.size()&&end&&(static_cast<unsigned char>(base[end])&0xc0)==0x80)--end;name=base.substr(0,end)+ending;}
        return name;
    }
    uint32_t State(const std::string& names) {
        static const std::map<std::string, int> states = {{"DEFAULT",LV_STATE_DEFAULT},{"CHECKED",LV_STATE_CHECKED},{"FOCUSED",LV_STATE_FOCUSED},
            {"FOCUS_KEY",LV_STATE_FOCUS_KEY},{"EDITED",LV_STATE_EDITED},{"HOVERED",LV_STATE_HOVERED},{"PRESSED",LV_STATE_PRESSED},
            {"SCROLLED",LV_STATE_SCROLLED},{"DISABLED",LV_STATE_DISABLED},{"USER_1",LV_STATE_USER_1},{"USER_2",LV_STATE_USER_2},{"USER_3",LV_STATE_USER_3},{"USER_4",LV_STATE_USER_4}};
        uint32_t value = 0; size_t start = 0;
        do { const auto end = names.find('|', start); const auto token = names.substr(start, end - start);
            auto i = states.find(token); if (i == states.end()) throw std::invalid_argument("Unsupported SquareLine style state: " + token);
            value |= i->second; if (end == std::string::npos) break; start = end + 1;
        } while (start <= names.size()); return value;
    }
    void StyleValues(const json& properties, json& values) {
        if (!properties.is_array()) throw std::invalid_argument("SquareLine style properties must be an array");
        for (const auto& property : properties) {
            if (Boolean(property,"disabled")) continue;
            const auto key = Tail(Text(property,"strtype"));
            auto number = [&]() { json object = {{"properties",json::array({property})}}; return Props(object).Number(Text(property,"strtype")); };
            auto boolean = [&]() { json object = {{"properties",json::array({property})}}; return Props(object).Bool(Text(property,"strtype")); };
            auto array = [&](size_t count) { json object = {{"properties",json::array({property})}}; return Props(object).Array(Text(property,"strtype"),count); };
            auto color = [&](const char* colorKey, const char* opaKey) {
                auto bytes = array(3); for (auto c : bytes) if (c < 0 || c > 255) throw std::invalid_argument("SquareLine color byte outside 0..255");
                values[colorKey] = (bytes[0]<<16)|(bytes[1]<<8)|bytes[2]; if (opaKey && bytes.size() >= 4) values[opaKey] = bytes[3];
            };
            if (key == "Bg_Color") color("bg_color","bg_opa");
            else if (key == "Bg_gradiens_Color") color("bg_grad_color",nullptr);
            else if (key == "Border_Color") color("border_color","border_opa");
            else if (key == "Outline_Color") color("outline_color","outline_opa");
            else if (key == "Shadow_Color") color("shadow_color","shadow_opa");
            else if (key == "Text_Color") color("text_color","text_opa");
            else if (key == "Bg_Image_Recolor") color("bg_image_recolor","bg_image_recolor_opa");
            else if (key == "Text_Font") values["text_font"] = Font(Text(property,"strval","montserrat_14"));
            else if (key == "Bg_Image" || key == "Arc_Image") { auto image = Image(Text(property,"strval")); if (!image.is_null()) values[key == "Bg_Image" ? "bg_image_src" : "arc_image_src"] = {{"asset",image}}; }
            else if (key == "Bg_Radius") values["radius"] = number();
            else if (key == "Border width") values["border_width"] = number();
            else if (key == "Blend_opacity") values["opa"] = number();
            else if (key == "Bg_Image_opa") values["bg_image_opa"] = number();
            else if (key == "Arc_Width") values["arc_width"] = number();
            else if (key == "Clip_corner") values["clip_corner"] = boolean() ? 1 : 0;
            else if (key == "Bg_Image_Tiled") values["bg_image_tiled"] = boolean() ? 1 : 0;
            else if (key == "Arc_Rounded") values["arc_rounded"] = boolean() ? 1 : 0;
            else if (key == "Padding") { auto x = array(4); values["pad_top"]=x[0]; values["pad_bottom"]=x[1]; values["pad_left"]=x[2]; values["pad_right"]=x[3]; }
            else if (key == "Padding_RowCol") { auto x=array(2); values["pad_row"]=x[0]; values["pad_column"]=x[1]; }
            else if (key == "Outline_params") { auto x=array(2); values["outline_width"]=x[0]; values["outline_pad"]=x[1]; }
            else if (key == "Shadow_params") { auto x=array(2); values["shadow_width"]=x[0]; values["shadow_spread"]=x[1]; }
            else if (key == "Shadow_offset") { auto x=array(2); values["shadow_offset_x"]=x[0]; values["shadow_offset_y"]=x[1]; }
            else if (key == "Text_Spacing") { auto x=array(2); values["text_letter_space"]=x[0]; values["text_line_space"]=x[1]; }
            else if (key == "Transform_pivot") { auto x=array(2); values["transform_pivot_x"]=x[0]; values["transform_pivot_y"]=x[1]; }
            else if (key == "Transform_scale") { values["transform_scale_x"]=number(); values["transform_scale_y"]=number(); }
            else if (key == "Transform_rotation") values["transform_rotation"]=number();
            else if (key == "Transform_width" || key == "Transform_height") { auto x=array(2); values[key == "Transform_width" ? "transform_width" : "transform_height"]=x[0]; if (x[1]) Warn("SquareLine transform maximum values have no equivalent and were omitted."); }
            else if (key == "Bg_gradient_params") { auto x=array(2); values["bg_main_opa"]=x[0]; values["bg_grad_opa"]=x[1]; }
            else if (key == "Gradient direction") values["bg_grad_dir"]=Enum(Text(property,"strval"),{{"NONE",0},{"VER",1},{"HOR",2}},0,"gradient direction");
            else if (key == "Text_Align") values["text_align"]=Enum(Text(property,"strval"),{{"AUTO",0},{"LEFT",1},{"CENTER",2},{"RIGHT",3}},0,"text alignment");
            else if (key == "Text_Decor") values["text_decor"]=Enum(Text(property,"strval"),{{"NONE",0},{"UNDERLINE",1},{"STRIKETHROUGH",2}},0,"text decoration");
            else if (key == "Blend mode") values["blend_mode"]=Enum(Text(property,"strval"),{{"NORMAL",0},{"ADDITIVE",1},{"SUBTRACTIVE",2},{"MULTIPLY",3}},0,"blend mode");
            else if (key == "Border side") values["border_side"]=Enum(Text(property,"strval"),{{"NONE",0},{"BOTTOM",1},{"TOP",2},{"LEFT",4},{"RIGHT",8},{"FULL",15},{"INTERNAL",16}},15,"border side");
            else Warn("Unsupported SquareLine style property '" + key + "' was omitted.");
        }
    }
    json Styles(const json& node) {
        json records = json::array();
        const auto& props = Field(node,"properties");
        for (const auto& property : props) {
            if (Boolean(property,"disabled")) continue;
            const auto part = Tail(Text(property,"strtype")); if (part.rfind("Style_",0) != 0) continue;
            const auto& states=Field(property,"childs"); if (states.empty()) continue;
            if (!states.is_array()) throw std::invalid_argument("SquareLine style states must be an array");
            static const std::map<std::string,int> parts={{"Style_main",LV_PART_MAIN},{"Style_bg",LV_PART_MAIN},{"Style_scrollbar",LV_PART_SCROLLBAR},
                {"Style_indicator",LV_PART_INDICATOR},{"Style_bullet",LV_PART_INDICATOR},{"Style_knob",LV_PART_KNOB},{"Style_selected",LV_PART_SELECTED},
                {"Style_items",LV_PART_ITEMS},{"Style_cursor",LV_PART_CURSOR},{"Style_placeholder",LV_PART_TEXTAREA_PLACEHOLDER}};
            auto found = parts.find(part);
            if (found == parts.end()) { Warn("SquareLine style part '"+part+"' needs internal-widget styling and was omitted."); continue; }
            for (const auto& state:states) {
                if (Boolean(state,"disabled")) continue;
                if (Text(state,"strtype")!="_style/StyleState") { Warn("Unsupported SquareLine style record was omitted."); continue; }
                // SquareLine omits childs for inherited states with no local
                // overrides. They need no native style; explicit malformed
                // values still go through the normal array validation.
                const auto properties=state.find("childs");
                if(properties==state.end())continue;
                json values=json::object(); StyleValues(*properties,values);
                records.push_back({{"selector",static_cast<uint32_t>(found->second)|State(Text(state,"strval","DEFAULT"))},{"values",std::move(values)}});
            }
        }
        return records;
    }
    json& MainStyle(json& base) {
        for(auto& style:base["nativeStyles"]) if(style.value("selector",0u)==0) return style["values"];
        base["nativeStyles"].push_back({{"selector",0},{"values",json::object()}}); return base["nativeStyles"].back()["values"];
    }
    json Base(const json& node) {
        const Props p(node); const auto type=Type(node); const auto id=Text(node,"guid");
        const auto pos=p.Array(p.Find("OBJECT/Position")?"OBJECT/Position":"TABPAGE/Position",2,{0,0});
        const auto size=p.Array(p.Find("OBJECT/Size")?"OBJECT/Size":"TABPAGE/Size",2,{100,50});
        if(size[0]<0||size[1]<0||size[0]>32767||size[1]>32767||std::abs(static_cast<int64_t>(pos[0]))>1000000||std::abs(static_cast<int64_t>(pos[1]))>1000000)
            throw std::invalid_argument("SquareLine widget geometry is out of range");
        json base={{"name",Name(p.Universal("Name",type),type)},{"coords",{{"x",pos[0]},{"y",pos[1]},{"width",size[0]},{"height",size[1]}}},
            {"nativeStyles",Styles(node)},{"squareLine",{{"guid",id},{"type",type}}}};
        if(type=="TABPAGE"&&!p.Any("Size")){base["coords"].erase("width");base["coords"].erase("height");}
        auto& style=MainStyle(base);
        const bool group=type=="PANEL"||type=="CONTAINER";
        const bool simplified=Boolean(Field(Field(result.project,"squareLine"),"metadata"),"theme_simplified",true);
        if(group&&simplified) {
            // SquareLine groups are transparent layout containers unless
            // authored styles say otherwise; the editor theme must not add
            // opaque backgrounds, rounded borders or padding to them.
            for(const auto* zero:{"bg_opa","border_width","radius","shadow_width","pad_top","pad_bottom","pad_left","pad_right","pad_row","pad_column"})
                if(!style.contains(zero))style[zero]=0;
        } else if(group)Warn("SquareLine non-simplified container theme defaults may differ; review the imported theme styling.");
        if(const auto* property=p.Any("Size")) {
            const auto flags=Integer(*property,"flags",17);
            // Each axis occupies a nibble: pixels=1, percent=2, content=3,
            // flex grow=6. Upper bits carry unrelated editor flags.
            for(int axis=0;axis<2;++axis) {
                const auto unit=(flags>>(axis*4))&15;const char* key=axis?"height":"width";
                if(unit==2)style[key]=LV_PCT(size[axis]);
                else if(unit==3)style[key]=static_cast<int>(LV_SIZE_CONTENT);
                else if(unit==6) {
                    if(size[axis]>255)throw std::invalid_argument("SquareLine flex grow must be between 0 and 255");
                    const auto* parent=parents.at(id);const auto* layout=parent?Props(*parent).Any("Layout_type"):nullptr;
                    if(layout&&Integer(*layout,"LayoutType")==1&&Integer(*layout,"Flow")==axis) {
                        style[key]=0;style["flex_grow"]=size[axis];
                    } else Warn("SquareLine flex grow on '"+Text(base,"name")+"' has no matching parent flex axis; using its authored size.");
                } else if(unit!=0&&unit!=1)Warn("Unsupported SquareLine size unit on '"+Text(base,"name")+"'; using its authored size.");
            }
        }
        if(const auto* property=p.Any("Position")) {
            const auto flags=Integer(*property,"flags",17);
            for(int axis=0;axis<2;++axis)if(((flags>>(axis*4))&15)==2)style[axis?"y":"x"]=LV_PCT(pos[axis]);
        }
        style["align"]=Enum(p.Universal("Align","TOP_LEFT"),{{"DEFAULT",LV_ALIGN_DEFAULT},{"TOP_LEFT",LV_ALIGN_TOP_LEFT},{"TOP_MID",LV_ALIGN_TOP_MID},
            {"TOP_RIGHT",LV_ALIGN_TOP_RIGHT},{"BOTTOM_LEFT",LV_ALIGN_BOTTOM_LEFT},{"BOTTOM_MID",LV_ALIGN_BOTTOM_MID},{"BOTTOM_RIGHT",LV_ALIGN_BOTTOM_RIGHT},
            {"LEFT_MID",LV_ALIGN_LEFT_MID},{"RIGHT_MID",LV_ALIGN_RIGHT_MID},{"CENTER",LV_ALIGN_CENTER}},LV_ALIGN_TOP_LEFT,"alignment");
        static const std::map<std::string,std::string> flags={{"Clickable","clickable"},{"Click_focusable","click_focusable"},{"Checkable","checkable"},
            {"Hidden","hidden"},{"Floating","floating"},{"Adv_hittest","adv_hittest"},{"Press_lock","press_lock"},{"Snappable","snappable"},
            {"Event_bubble","event_bubble"},{"Gesture_bubble","gesture_bubble"},{"Scroll_elastic","scroll_elastic"},{"Scroll_momentum","scroll_momentum"},
            {"Scroll_one","scroll_one"},{"Scroll_on_focus","scroll_on_focus"},{"Scroll_with_arrow","scroll_with_arrow"},{"Ignore_layout","ignore_layout"},
            {"Overflow_visible","overflow_visible"},{"Flex_in_new_track","flex_in_new_track"},
            {"Checked","checked"},{"Disabled","disabled"},{"Scrollable","scrollable"}};
        base["flags"]=json::object();
        for(const auto& flag:flags) if(p.Any(flag.first)) base["flags"][flag.second]=p.Flag(flag.first);
        for(const auto& flag:std::map<std::string,std::string>{{"Hidden","hidden"},{"Clickable","click"},{"Event_bubble","parevent"},{"Checked","checked"},{"Disabled","disabled"}})
            if(p.Any(flag.first))base[flag.second]=p.Flag(flag.first);
        for(const auto* state:{"Focused","Pressed"})if(p.Any(state)&&p.Flag(state)){base["squareLine"]["states"][state]=true;Warn("Transient SquareLine state '"+std::string(state)+"' is preserved as provenance but is not forced when loading.");}
        for(const auto* flag:{"User_1","User_2","User_3","User_4"})if(p.Any(flag)&&p.Flag(flag)){base["squareLine"]["flags"][flag]=true;Warn("SquareLine custom object flag '"+std::string(flag)+"' has no Creator serializer equivalent and is preserved as provenance only.");}
        base["scroll"]={{"enabled",p.Flag("Scrollable",type=="PANEL"||type=="CONTAINER")},
            {"direction",Enum(p.Universal("Scroll_direction","ALL"),{{"ALL",15},{"HOR",3},{"VER",12},{"NONE",0},{"LEFT",1},{"RIGHT",2},{"TOP",4},{"BOTTOM",8}},15,"scroll direction")},
            {"scrollbar",Enum(p.Universal("Scrollbar_mode","AUTO"),{{"OFF",0},{"ON",1},{"ACTIVE",2},{"AUTO",3}},3,"scrollbar mode")},
            {"snapX",Enum(p.Universal("Scroll_snap_x","NONE"),{{"NONE",0},{"START",1},{"END",2},{"CENTER",3}},0,"scroll snap")},
            {"snapY",Enum(p.Universal("Scroll_snap_y","NONE"),{{"NONE",0},{"START",1},{"END",2},{"CENTER",3}},0,"scroll snap")}};
        if(p.Any("Scroll_chain")) {base["scroll"]["chainHorizontal"]=p.Flag("Scroll_chain");base["scroll"]["chainVertical"]=p.Flag("Scroll_chain");}
        if(p.Any("Extend_click_area"))Warn("SquareLine extended click area has no serializable Creator equivalent and was omitted.");
        if(const auto* layout=p.Any("Layout_type")) {
            const int kind=Integer(*layout,"LayoutType",0);
            if(kind==1) {
                style["layout"]=static_cast<int>(LV_LAYOUT_FLEX);
                const int flow=Integer(*layout,"Flow");if(flow<0||flow>1)throw std::invalid_argument("SquareLine flex flow is invalid");
                style["flex_flow"]=flow|(Boolean(*layout,"Wrap")?4:0)|(Boolean(*layout,"Reversed")?8:0);
                for(const auto& key:std::map<std::string,std::string>{{"MainAlignment","flex_main_place"},{"CrossAlignment","flex_cross_place"},{"TrackAlignment","flex_track_place"}}) {
                    const auto value=Integer(*layout,key.first.c_str());if(value<0||value>5)throw std::invalid_argument("SquareLine flex alignment is invalid");
                    static constexpr int alignments[]={LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_END,LV_FLEX_ALIGN_SPACE_EVENLY,LV_FLEX_ALIGN_SPACE_AROUND,LV_FLEX_ALIGN_SPACE_BETWEEN};style[key.second]=alignments[value];
                }
            } else if(kind==2) {style["layout"]=0;Warn("SquareLine grid descriptor format is undocumented; grid containers retain their authored geometry without grid layout.");}
            else if(kind!=0)Warn("Unsupported SquareLine layout was omitted.");
            else style["layout"]=0;
        }
        return base;
    }
    std::string BoundVariable(const std::string& guid,const std::string& property,const json& initial) {
        const auto key=std::make_pair(guid,property);const auto existing=variables.find(key);if(existing!=variables.end())return existing->second;
        const auto& ref=refs.at(guid);if(ref.nested) {Warn("Events targeting tab-page internals cannot be represented by Creator's top-level variable bindings and were omitted.");return {};}
        const auto name="squareline_value_"+std::to_string(variables.size()+1);variables[key]=name;
        result.project["variables"].push_back({{"var",{{"name",name},{"dataType",initial.is_string()?0:initial.is_boolean()?2:1},{"default",initial},{"history",0},
            {"oid",ref.oid},{"property",property},{"screen",ref.screen},{"bindings",json::array({{{"screen",ref.screen},{"oid",ref.oid},{"property",property},{"direction",initial.is_string()?"to-widget":"two-way"}}})}}}});
        return name;
    }
    json Events(const json& node) {
        json actions=json::array();
        for(const auto& event:Field(node,"properties")) {
            if(Text(event,"strtype")!="_event/EventHandler"||Boolean(event,"disabled"))continue;
            const auto trigger=Text(event,"strval");const auto eventName=trigger=="CLICKED"?"clicked":trigger=="VALUE_CHANGED"?"value_changed":trigger=="READY"?"ready":"";
            if(std::string(eventName).empty()){Warn("SquareLine event trigger '"+trigger+"' is unsupported and its actions were omitted.");continue;}
            const auto& children=Field(event,"childs");if(!children.is_array())throw std::invalid_argument("SquareLine event actions must be an array");
            bool condition=false;for(const auto& c:children)if((Text(c,"strtype")=="_custom/condition_C"||Text(c,"strtype")=="_custom/condition_P")&&!Text(c,"strval").empty())condition=true;
            if(condition){Warn("SquareLine event code conditions are not executed; the complete conditional event was omitted.");continue;}
            for(const auto& action:children) {
                if(Text(action,"strtype")!="_event/action"||Boolean(action,"disabled"))continue;
                const auto kind=Text(action,"strval");const auto& params=Field(action,"childs");
                if(!params.is_array())throw std::invalid_argument("SquareLine action parameters must be an array");
                json wrapper={{"properties",params}};Props p(wrapper);const auto prefix=kind+"/";
                json out={{"event",eventName}};
                if(kind=="CHANGE SCREEN") {
                    const auto target=p.String(prefix+"Screen_to");const auto found=refs.find(target);
                    if(found==refs.end()||found->second.type!="SCREEN"){Warn("SquareLine navigation references a missing screen and was omitted.");continue;}
                    int delay=0,speed=0;
                    try{delay=p.Number(prefix+"Delay");speed=p.Number(prefix+"Speed");}catch(const std::invalid_argument&){Warn("SquareLine navigation with expression-valued timing was omitted; imported expressions are never executed.");continue;}
                    if(delay<0||speed<0){Warn("SquareLine navigation with negative timing was omitted.");continue;}
                    if(delay!=0)Warn("Delayed SquareLine navigation was imported as immediate navigation; the original delay needs manual review.");
                    out["action"]="navigate";out["screen"]=found->second.screen;
                    if(p.String(prefix+"Fade_mode","NONE")!="NONE"||speed!=0)Warn("SquareLine per-event screen transitions use Creator's destination screen transition instead.");
                } else if(kind=="MODIFY FLAG"&&p.String(prefix+"Flag")=="HIDDEN") {
                    const auto target=p.String(prefix+"Object");auto found=refs.find(target);
                    if(found==refs.end()||found->second.nested){Warn("SquareLine visibility action references a missing or internal widget and was omitted.");continue;}
                    const auto op=p.String(prefix+"Action");if(op!="ADD"&&op!="REMOVE"&&op!="TOGGLE"){Warn("Unsupported SquareLine flag action was omitted.");continue;}
                    out["action"]=op=="ADD"?"hide":op=="REMOVE"?"show":"toggle";
                    out["targetOid"]=found->second.oid;out["targetScreen"]=found->second.screen;
                } else if(kind=="LABEL_PROPERTY"&&p.String(prefix+"Property")=="Text") {
                    const auto target=p.String(prefix+"Target");auto found=refs.find(target);
                    if(found==refs.end()||found->second.type!="LABEL"){Warn("SquareLine text action references a missing label and was omitted.");continue;}
                    const auto name=BoundVariable(target,"/text",Initial(target,"LABEL/Text",json("")));if(name.empty())continue;
                    out["action"]="set_variable";out["variable"]=name;out["value"]=WidgetText(p.String(prefix+"Value"));
                } else if(kind=="SLIDER_PROPERTY"||kind=="BAR_PROPERTY"||kind=="ROLLER_PROPERTY"||kind=="DROPDOWN_PROPERTY"||kind=="INCREMENT ARC"||kind=="INCREMENT BAR"||kind=="INCREMENT SLIDER") {
                    const bool increment=kind.rfind("INCREMENT ",0)==0;const auto target=p.String(prefix+"Target");auto found=refs.find(target);
                    if(found==refs.end()){Warn("SquareLine value action references a missing widget and was omitted.");continue;}
                    const auto expected=kind=="INCREMENT ARC"?"ARC":kind=="BAR_PROPERTY"||kind=="INCREMENT BAR"?"BAR":kind=="SLIDER_PROPERTY"||kind=="INCREMENT SLIDER"?"SLIDER":kind=="ROLLER_PROPERTY"?"ROLLER":"DROPDOWN";
                    const auto property=p.String(prefix+"Property",increment?"Value":"");
                    if(found->second.type!=expected||(property!="Value"&&property!="Value_with_anim"&&property!="Selected")){Warn("Unsupported SquareLine value property/action was omitted.");continue;}
                    const auto leaf=std::string(expected)=="ROLLER"||std::string(expected)=="DROPDOWN"?"selected":"value";
                    const auto path="/"+Lower(expected)+"/"+leaf;
                    int value=0;try{value=p.Number(prefix+"Value");}catch(const std::invalid_argument&){Warn("SquareLine action '"+kind+"' has an expression-valued numeric parameter and was omitted; imported expressions are never executed.");continue;}
                    const auto name=BoundVariable(target,path,Initial(target,std::string(expected)+"/"+(std::string(leaf)=="selected"?"Selected":"Value"),0));if(name.empty())continue;
                    out["action"]=increment?"increment_variable":"set_variable";out["variable"]=name;out["value"]=value;
                    if(property=="Value_with_anim"||p.String(prefix+"Animate","OFF")=="ON")Warn("SquareLine value animations use Creator's widget animation settings.");
                } else {Warn("SquareLine action '"+kind+"' is unsupported and was omitted; custom C/Python code is never executed.");continue;}
                if(actions.size()>=256)throw std::invalid_argument("SquareLine widget exceeds 256 imported actions");
                actions.push_back(std::move(out));
            }
        }
        return actions;
    }
    json Initial(const std::string& guid,const std::string& property,const json& fallback) {
        const auto found=nodes.find(guid);if(found==nodes.end())return fallback;
        Props p(*found->second);return fallback.is_string()?json(WidgetText(p.String(property,fallback.get<std::string>()))):json(p.Number(property,fallback.get<int>()));
    }
    json Object(const json& node,int parent) {
        Cancel(cancel);const auto id=Text(node,"guid");const auto type=Type(node);const auto& ref=refs.at(id);Props p(node);
        json object={{"oid",ref.oid},{"par",parent},{"base",Base(node)}};
        auto events=Events(node);if(!events.empty())object["base"]["events"]=std::move(events);
        if(type=="BUTTON")object["button"]={{"toggle",p.Flag("Checkable")}};
        else if(type=="LABEL") {object["text"]=WidgetText(p.String("LABEL/Text"));object["longmode"]=Enum(p.String("LABEL/Long_mode","WRAP"),{{"WRAP",1},{"DOT",2},{"SCROLL",3},{"SCROLL_CIRCULAR",4},{"CLIP",5}},1,"label long mode");object["recolor"]=p.Bool("LABEL/Recolor");}
        else if(type=="CHECKBOX")object["cb"]={{"text",WidgetText(p.String("CHECKBOX/Title"))},{"checked",p.Flag("Checked")},{"inact",p.Flag("Disabled")}};
        else if(type=="ARC"||type=="SLIDER"||type=="BAR") {
            const auto range=p.Array(type+"/Range",2,{0,100});if(range[0]>=range[1])throw std::invalid_argument("SquareLine value range must be increasing");
            auto& widget=object[Lower(type)];widget={{"value",p.Number(type+"/Value",range[0])},{"mode",Enum(p.String(type+"/Mode","NORMAL"),type=="ARC"?std::map<std::string,int>{{"NORMAL",0},{"SYMMETRICAL",1},{"REVERSE",2}}:std::map<std::string,int>{{"NORMAL",0},{"SYMMETRICAL",1},{"RANGE",2}},0,"value mode")}};
            if(type=="BAR") {widget["range"]={{"min",range[0]},{"max",range[1]}};widget["startValue"]=p.Number("BAR/Value_start",range[0]);}
            else {widget["min"]=range[0];widget["max"]=range[1];}
            if(type=="SLIDER")widget["leftValue"]=p.Number("SLIDER/Value_left",range[0]);
            if(type=="ARC"){const auto angles=p.Array("ARC/Bg_angles",2,{135,45});widget["angle"]={{"start",angles[0]},{"end",angles[1]}};widget["rotation"]=p.Number("ARC/Rotation");}
        } else if(type=="SWITCH")object["switch"]={{"checked",p.Flag("Checked")}};
        else if(type=="DROPDOWN"||type=="ROLLER") {
            auto& widget=object[Lower(type)];widget={{"options",WidgetText(p.String(type+"/Options"))},{"selected",p.Number(type+"/Selected")}};
            if(type=="DROPDOWN"){widget["direction"]=Enum(p.String("DROPDOWN/List_align","BOTTOM"),{{"BOTTOM",8},{"TOP",4},{"LEFT",1},{"RIGHT",2}},8,"dropdown direction");const auto text=WidgetText(p.String("DROPDOWN/Base_text"));if(!text.empty())widget["text"]=text;if(p.Find("DROPDOWN/Show_selected")&&!p.Bool("DROPDOWN/Show_selected",true))Warn("SquareLine dropdown Show_selected=false has no exact equivalent; static text is preserved when supplied.");}
            else {widget["mode"]=Enum(p.String("ROLLER/Mode","NORMAL"),{{"NORMAL",0},{"INFINITE",1}},0,"roller mode");widget["visibleRows"]=3;}
        } else if(type=="TEXTAREA") {
            const auto maximum=p.Number("TEXTAREA/Max_text_length",0);if(maximum<0)throw std::invalid_argument("Negative SquareLine text length");
            object["textarea"]={{"text",WidgetText(p.String("TEXTAREA/Text"))},{"placeholder",WidgetText(p.String("TEXTAREA/Placeholder"))},{"oneLine",p.Bool("TEXTAREA/One_line_mode")},
                {"password",p.Bool("TEXTAREA/Password_mode")},{"maxLength",maximum==98989898?0:maximum}};
            const auto accepted=WidgetText(p.String("TEXTAREA/Accepted_characters"));if(!accepted.empty())object["textarea"]["accepted"]=accepted;
        } else if(type=="KEYBOARD") {
            object["keyboard"]={{"mode",Enum(p.String("KEYBOARD/Mode","TEXT_LOWER"),{{"TEXT_LOWER",0},{"TEXT_UPPER",1},{"SPECIAL",2},{"NUMBER",3}},0,"keyboard mode")}};
            const auto target=p.String("KEYBOARD/Target_textarea","-");
            if(target!="-"&&!target.empty()) {
                const auto found=refs.find(target);
                if(found!=refs.end()&&found->second.type=="TEXTAREA"&&!found->second.nested){
                    if(found->second.screen==ref.screen){
                        object["keyboard"]["targetOid"]=found->second.oid;object["keyboard"]["targetScreen"]=found->second.screen;
                        Warn("SquareLine keyboard target is preserved as metadata. Native preview/runtime and C export do not yet wire ordinary keyboard targets; connect it manually in application code. MicroPython supports same-screen targets.");
                    }else{
                        object["base"]["squareLine"]["keyboardTarget"]={{"guid",target},{"screen",found->second.screen},{"oid",found->second.oid}};
                        Warn("SquareLine cross-screen keyboard target is preserved as provenance only; ordinary keyboards require a same-screen target in MicroPython. No automatic target was assigned.");
                    }
                }else Warn("SquareLine keyboard references a missing or internal textarea; no target was assigned.");
            }
        } else if(type=="SPINBOX") {
            const auto range=p.Array("SPINBOX/Range",3,{0,9999,1}),digits=p.Array("SPINBOX/Digit_format",2,{4,0});
            if(range[0]>=range[1]||range[2]<1||digits[0]<1||digits[0]>10||digits[1]<0||digits[1]>digits[0])throw std::invalid_argument("Invalid SquareLine spinbox range or digits");
            object["spinbox"]={{"min",range[0]},{"max",range[1]},{"step",range[2]},{"value",p.Number("SPINBOX/Value")},{"digits",digits[0]},{"decimalPlaces",digits[1]}};
        } else if(type=="SPINNER")object["spinner"]={{"duration",1000},{"sweep",60}};
        else if(type=="CALENDAR") {const auto date=p.Array("CALENDAR/Date",3,{1,1,2026});if(date[0]<1||date[0]>31||date[1]<1||date[1]>12||date[2]<1||date[2]>65535)throw std::invalid_argument("Invalid SquareLine calendar date");object["cal"]={{"today",{{"day",date[0]},{"month",date[1]},{"year",date[2]}}},{"shown",{{"month",date[1]},{"year",date[2]}}}};}
        else if(type=="IMAGE") {
            const auto asset=p.String("IMAGE/Asset");object["base"]["squareLine"]["asset"]=asset;auto image=Image(asset);
            object["img"]={{"rotation",p.Number("IMAGE/Rotation")},{"scaleX",p.Number("IMAGE/Scale",256)},{"scaleY",p.Number("IMAGE/Scale",256)},{"antialias",true}};
            object["img"]["innerAlign"]=Enum(p.String("IMAGE/Inner_align","CENTER"),
                {{"DEFAULT",LV_IMAGE_ALIGN_DEFAULT},{"TOP_LEFT",LV_IMAGE_ALIGN_TOP_LEFT},{"TOP_MID",LV_IMAGE_ALIGN_TOP_MID},{"TOP_RIGHT",LV_IMAGE_ALIGN_TOP_RIGHT},
                 {"BOTTOM_LEFT",LV_IMAGE_ALIGN_BOTTOM_LEFT},{"BOTTOM_MID",LV_IMAGE_ALIGN_BOTTOM_MID},{"BOTTOM_RIGHT",LV_IMAGE_ALIGN_BOTTOM_RIGHT},
                 {"LEFT_MID",LV_IMAGE_ALIGN_LEFT_MID},{"RIGHT_MID",LV_IMAGE_ALIGN_RIGHT_MID},{"CENTER",LV_IMAGE_ALIGN_CENTER},
                 {"STRETCH",LV_IMAGE_ALIGN_STRETCH},{"TILE",LV_IMAGE_ALIGN_TILE},{"CONTAIN",LV_IMAGE_ALIGN_CONTAIN},{"COVER",LV_IMAGE_ALIGN_COVER}},
                LV_IMAGE_ALIGN_CENTER,"image inner alignment");
            if(!image.is_null()){object["img"]["asset"]=image;object["base"]["imageId"]=image.at("projectImage");}
            const auto pivot=p.Array("IMAGE/Pivot",2);if(!pivot.empty())object["img"]["pivot"]={{"x",pivot[0]},{"y",pivot[1]}};
        } else if(type=="IMGBUTTON") {
            auto& button=object["imagebutton"];button["states"]=json::array();
            for(const auto* state:{"released","pressed","disabled","checked_released","checked_pressed","checked_disabled"}) {auto image=Image(p.String(std::string("IMGBUTTON/Image_")+state));button["states"].push_back(json::array({nullptr,image.is_null()?json(nullptr):json{{"asset",image}},nullptr}));}
            const auto state=p.String("IMGBUTTON/Button_state","RELEASED");if(state!="RELEASED")Warn("SquareLine image button transient state '"+state+"' is not forced on load.");
        } else if(type=="CHART") {
            const int count=p.Number("CHART/Number_of_points",10);if(count<1||count>65535)throw std::invalid_argument("Invalid SquareLine chart point count");
            const auto divisions=p.Array("CHART/Division_lines",2,{3,5});auto& chart=object["chart"];
            const auto importedType=Enum(p.String("CHART/Chart_type","LINE"),{{"LINE",LV_CHART_TYPE_LINE},{"BAR",LV_CHART_TYPE_BAR},{"SCATTER",LV_CHART_TYPE_SCATTER}},LV_CHART_TYPE_LINE,"chart type");
            chart={{"type",importedType},{"chartType",Serialization::ChartSettings::Name(importedType,true)},{"pointCount",count},{"horizontalDivisions",divisions[0]},{"verticalDivisions",divisions[1]},{"axes",json::array()},{"series",json::array()}};
            for(const auto& axis:std::map<std::string,int>{{"Primary_Y_range",0},{"Secondary_Y_range",1}}){const auto range=p.Array("CHART/"+axis.first,2,{0,100});chart["axes"].push_back({{"axis",axis.second},{"min",range[0]},{"max",range[1]}});}
            const auto data=p.String("CHART/ChartData");if(!data.empty()){
                if(data.size()>4u*1024*1024)throw std::invalid_argument("SquareLine chart data exceeds 4 MiB");
                const auto series=json::parse(data,[this](int depth,json::parse_event_t,json&){Cancel(cancel);if(depth>16)throw std::invalid_argument("SquareLine chart data is too deeply nested");return true;});
                ValidateJson(series,cancel);if(!series.is_array()||series.size()>256)throw std::invalid_argument("Invalid SquareLine chart series");
                for(const auto& entry:series){const auto& color=Field(entry,"Color");const auto& values=Field(entry,"Series");
                    if(!color.is_array()||color.size()<3||color.size()>4||!values.is_array()||values.size()>65535)throw std::invalid_argument("Invalid SquareLine chart data");
                    unsigned rgb=0;for(size_t channel=0;channel<3;++channel){const int byte=Integer(json{{"n",color[channel]}},"n");if(byte<0||byte>255)throw std::invalid_argument("SquareLine chart color must contain 0..255 integers");rgb=(rgb<<8)|static_cast<unsigned>(byte);}
                    const int axis=Integer(entry,"Axis");if(axis<0||axis>3)throw std::invalid_argument("Invalid SquareLine chart axis");
                    json y=json::array();for(const auto& v:values)y.push_back(Integer(json{{"n",v}},"n"));chart["series"].push_back({{"axis",axis},{"color",rgb},{"y",std::move(y)}});
                }
            }
            for(const auto& property:Field(node,"properties")){const auto key=Text(property,"strtype");if(key.find("Major")!=std::string::npos||key.find("Minor")!=std::string::npos||key.find("Labels_on_")!=std::string::npos||key=="CHART/Zoom")Warn("SquareLine chart axis labels/ticks and zoom have no equivalent in current LVGL 9 charts and were omitted.");}
        } else if(type=="TABVIEW")object["tabview"]={{"position",Enum(p.String("TABVIEW/Tab_position","TOP"),{{"TOP",4},{"BOTTOM",8},{"LEFT",1},{"RIGHT",2}},4,"tab position")},{"barSize",p.Number("TABVIEW/Tab_size",40)},{"tabs",json::array()}};
        else if(type!="PANEL"&&type!="CONTAINER"&&type!="SCREEN"&&type!="TABPAGE")Warn("SquareLine widget '"+type+"' has no native equivalent; its bounds, styles and children are imported as a container.");
        ++result.objects;return object;
    }
    void Nodes(const json& node,json& list,int parent) {
        const auto type=Type(node);auto object=Object(node,parent);const int oid=object["oid"];
        const auto& children=Field(node,"children");
        if(type=="TABVIEW"&&children.is_array()) {
            for(const auto& tab:children) {
                if(Type(tab)!="TABPAGE"){Warn("Non-tab child of a SquareLine Tabview was omitted.");continue;}
                auto panel=Object(tab,-1);Props p(tab);json inner=json::array();
                const auto& descendants=Field(tab,"children");if(descendants.is_array())for(const auto& child:descendants)Nodes(child,inner,-1);
                if(panel["base"].contains("events")){Warn("Events attached directly to SquareLine tab pages are unsupported and were omitted.");panel["base"].erase("events");}
                object["tabview"]["tabs"].push_back({{"id",panel["oid"]},{"name",WidgetText(p.String("TABPAGE/Title",p.String("TABPAGE/Name","Tab")))},{"base",panel["base"]},{"children",std::move(inner)}});
            }
            list.push_back(std::move(object));return;
        }
        list.push_back(std::move(object));if(children.is_array())for(const auto& child:children)Nodes(child,list,oid);
    }
    Result Run() {
        if(!source.is_object()||!Field(source,"root").is_object())throw std::invalid_argument("Choose a SquareLine .spj JSON project");
        ValidateJson(source,cancel);ValidateJson(options.metadata,cancel);ValidateJson(options.themes,cancel);
        if(!options.metadata.is_object()||!options.themes.is_object())throw std::invalid_argument("SquareLine metadata and themes must be objects");
        json metadata=Field(source,"info");if(metadata.empty())metadata=json::object();if(!metadata.is_object())throw std::invalid_argument("SquareLine info must be an object");
        metadata.update(options.metadata);const int width=Integer(metadata,"width",320),height=Integer(metadata,"height",240);
        if(width<1||height<1||width>32767||height>32767)throw std::invalid_argument("SquareLine display dimensions must be between 1 and 32767");
        if(!metadata.contains("width")||!metadata.contains("height"))Warn("SquareLine project has no display resolution; using 320 x 240 defaults where missing.");
        result.project={{"formatVersion",2},{"lvglVersion","9.6.0"},{"activeScreen",0},{"editorScreen",0},{"screens",json::array()},
            {"variables",json::array()},{"fonts",json::array()},{"images",json::array()},{"tries",json::array()},
            {"squareLine",{{"metadata",metadata},{"themes",options.themes},{"sourceLvglVersion",Text(metadata,"lvgl_version")}}}};
        if(Text(metadata,"shape","RECTANGLE")=="CIRCLE")Warn("SquareLine circular-display metadata is preserved; Creator's canvas remains rectangular.");
        if(!options.themes.empty()&&((Field(options.themes,"themes").is_array()&&!Field(options.themes,"themes").empty())||!Field(Field(options.themes,"deftheme"),"properties").empty()))Warn("SquareLine theme definitions are preserved as import metadata; widget-local styles are imported, but theme switching/token overrides need manual review.");
        const auto& root=Field(source,"root");const auto& children=Field(root,"children");if(!children.is_array())throw std::invalid_argument("SquareLine root needs a children array");
        for(const auto& child:children) {
            const auto type=Type(child);if(type=="SCREEN"||Boolean(child,"isPage"))screens.push_back(&child);
            else Warn("SquareLine root object '"+type+"' is not a screen and was omitted (animations/components/startup code are not executed).");
        }
        if(screens.empty()||screens.size()>256)throw std::invalid_argument("SquareLine project must have between 1 and 256 screens");
        nextOid.resize(screens.size());for(size_t i=0;i<screens.size();++i)ValidateNode(*screens[i],0,i,false);
        if(!Field(source,"animations").empty())Warn("SquareLine animations are not imported; animated properties retain their initial widget values.");
        if(!Field(source,"components").empty())Warn("SquareLine component definitions are not imported; only saved instance widget trees are retained.");
        for(size_t i=0;i<screens.size();++i) {
            const auto& node=*screens[i];json objects=json::array();Nodes(node,objects,-1);
            // The source screen is represented as a root container, matching
            // other importers, so root GUID references remain real widget IDs.
            auto& screenObject=objects[0];screenObject["base"]["coords"]={{"x",0},{"y",0},{"width",width},{"height",height}};
            auto& screenStyle=MainStyle(screenObject["base"]);
            screenStyle["align"]=static_cast<int>(LV_ALIGN_TOP_LEFT);
            for(const auto* zero:{"pad_left","pad_right","pad_top","pad_bottom","border_width","radius","shadow_width"})if(!screenStyle.contains(zero))screenStyle[zero]=0;
            if(Boolean(metadata,"theme_simplified",true))for(const auto* gap:{"pad_row","pad_column"})if(!screenStyle.contains(gap))screenStyle[gap]=0;
            json canvas={{"width",width},{"height",height},{"base",{{"nativeStyles",json::array({{{"selector",0},{"values",{{"pad_left",0},{"pad_right",0},{"pad_top",0},{"pad_bottom",0},{"border_width",0},{"bg_opa",255}}}}})},{"scroll",{{"enabled",false}}}}}};
            result.project["screens"].push_back({{"id",Text(node,"guid")},{"name",Name(Props(node).Universal("Name"),"Screen "+std::to_string(i+1))},{"canvas",std::move(canvas)},{"obj",std::move(objects)}});
        }
        const auto selected=Text(source,"selected_screen");auto found=refs.find(selected);if(found!=refs.end()&&found->second.type=="SCREEN"){result.project["activeScreen"]=found->second.screen;result.project["editorScreen"]=found->second.screen;}
        if(!Field(root,"properties").empty())for(const auto& property:Field(root,"properties"))if(Text(property,"strtype")=="_event/EventHandler")Warn("SquareLine startup events are not executed and were omitted.");
        Serialization::ProjectScreens::Select(result.project,result.project["editorScreen"].get<size_t>());
        return std::move(result);
    }
};
}
Result Convert(const json& source,const Options& options,const std::atomic_bool* cancel) { return Converter(source,options,cancel,nullptr).Run(); }
Result Load(const std::filesystem::path& source,const Options& options,const std::atomic_bool* cancel) {
    Cancel(cancel);auto selected=std::filesystem::absolute(source);Options settings=options;std::error_code error;
    if(std::filesystem::is_directory(selected,error)){
        std::vector<std::filesystem::path> projects;size_t entries=0;
        for(const auto& entry:std::filesystem::directory_iterator(selected)){
            Cancel(cancel);if(++entries>10000)throw std::invalid_argument("SquareLine project folder has too many entries");
            if(entry.is_regular_file()&&Lower(entry.path().extension().u8string())==".spj")projects.push_back(entry.path());
        }
        if(projects.size()!=1)throw std::invalid_argument("Choose a specific .spj file: the SquareLine folder must contain exactly one project");
        selected=RelativeAsset(selected,projects.front().filename().u8string());
    }
    auto extension=Lower(selected.extension().u8string());
    if(extension==".sll"){
        auto sidecar=ReadJson(selected,cancel);if(!sidecar.is_object())throw std::invalid_argument("SquareLine .sll metadata must be an object");
        const auto declaredProject=Text(sidecar,"name");if(!declaredProject.empty())AssetPath(declaredProject);
        sidecar.update(settings.metadata);settings.metadata=std::move(sidecar);
        auto project=selected;project.replace_extension(".spj");
        if(!std::filesystem::is_regular_file(project,error)){
            const auto name=Text(settings.metadata,"name");if(name.empty())throw std::invalid_argument("The SquareLine .sll has no matching .spj project");
            project=RelativeAsset(selected.parent_path(),name);
            if(Lower(project.extension().u8string())!=".spj")throw std::invalid_argument("SquareLine metadata must reference a .spj project");
        }else project=RelativeAsset(selected.parent_path(),project.filename().u8string());
        selected=project;extension=".spj";
    }
    if(extension!=".spj"&&extension!=".json")throw std::invalid_argument("Choose a SquareLine .spj, .sll, JSON export, or project folder");
    const auto project=ReadJson(selected,cancel);auto metadata=selected;metadata.replace_extension(".sll");
    if(std::filesystem::is_regular_file(metadata,error)){
        metadata=RelativeAsset(selected.parent_path(),metadata.filename().u8string());auto sidecar=ReadJson(metadata,cancel);
        if(!sidecar.is_object())throw std::invalid_argument("SquareLine .sll metadata must be an object");sidecar.update(settings.metadata);settings.metadata=std::move(sidecar);
    }
    auto themes=selected.parent_path()/"Themes.slt";if(settings.themes.empty()&&std::filesystem::is_regular_file(themes,error)){
        themes=RelativeAsset(selected.parent_path(),"Themes.slt");settings.themes=ReadJson(themes,cancel);
    }
    const auto directory=selected.parent_path();return Converter(project,settings,cancel,&directory).Run();
}
Result Append(const json& current,const Result& imported) {
    ValidateJson(current,nullptr);ValidateJson(imported.project,nullptr);
    Result output;output.objects=imported.objects;output.warnings=imported.warnings;output.project=current;
    Serialization::ProjectScreens::EnsureMulti(output.project);Serialization::ProjectScreens::SyncAlias(output.project);
    if(!imported.project.contains("screens")||!imported.project["screens"].is_array())throw std::invalid_argument("Imported project has no screens");
    const auto offset=output.project["screens"].size();
    if(offset+imported.project["screens"].size()>256)throw std::invalid_argument("Appending SquareLine screens exceeds the 256 screen limit");
    json addition=imported.project;std::map<std::string,std::string> fontIds,imageIds,trieIds,varNames;
    auto catalog=[&](const char* key,std::map<std::string,std::string>& ids) {
        if(!output.project.contains(key))output.project[key]=json::array();
        if(!output.project[key].is_array()||!Field(addition,key).is_array())throw std::invalid_argument("Project resource catalogs must be arrays");
        std::set<std::string> used,names;for(const auto& value:output.project[key]){used.insert(Text(value,"id"));names.insert(Text(value,"name"));}
        for(auto& value:addition[key]) {
            const auto old=Text(value,"id");if(old.empty())throw std::invalid_argument("Imported resource has no ID");
            auto content=value;content.erase("id");content.erase("name");
            bool reused=false;
            for(const auto& existing:output.project[key]){auto candidate=existing;candidate.erase("id");candidate.erase("name");
                if(content==candidate){ids[old]=Text(existing,"id");value["id"]=ids[old];reused=true;break;}}
            if(reused)continue;
            auto id=old;size_t suffix=2;while(used.count(id))id=old+"-"+std::to_string(suffix++);used.insert(id);ids[old]=id;value["id"]=id;
            const auto base=Text(value,"name",old);auto name=base;suffix=2;while(names.count(name))name=base+" ("+std::to_string(suffix++)+")";names.insert(name);value["name"]=name;
            output.project[key].push_back(value);
        }
    };
    for(const auto* key:{"fonts","images","tries"})if(!addition.contains(key))addition[key]=json::array();
    catalog("fonts",fontIds);catalog("images",imageIds);catalog("tries",trieIds);
    std::set<std::string> variableNames;
    if(!output.project.contains("variables"))output.project["variables"]=json::array();
    for(const auto& variable:output.project["variables"])variableNames.insert(Text(Field(variable,"var"),"name"));
    if(!addition.contains("variables"))addition["variables"]=json::array();
    for(auto& item:addition["variables"]) {auto& variable=item.at("var");const auto old=Text(variable,"name");auto name=old;size_t suffix=2;while(variableNames.count(name))name=old+"_"+std::to_string(suffix++);variableNames.insert(name);varNames[old]=name;variable["name"]=name;
        for(const auto* key:{"codeSymbol","symbol"})if(variable.contains(key)&&variable[key]==old)variable[key]=name;
    }
    auto rewrite=[&](const auto& self,json& value)->void {
        if(value.is_array()){for(auto& child:value)self(self,child);return;}if(!value.is_object())return;
        for(auto& field:value.items()) {
            if((field.key()=="projectFont"||field.key()=="fontId")&&field.value().is_string()){auto i=fontIds.find(field.value().get<std::string>());if(i!=fontIds.end())field.value()=i->second;}
            else if((field.key()=="projectImage"||field.key()=="imageId")&&field.value().is_string()){auto i=imageIds.find(field.value().get<std::string>());if(i!=imageIds.end())field.value()=i->second;}
            else if((field.key()=="projectTrie"||field.key()=="trieId")&&field.value().is_string()){auto i=trieIds.find(field.value().get<std::string>());if(i!=trieIds.end())field.value()=i->second;}
            else if(field.key()=="variable"&&field.value().is_string()){auto i=varNames.find(field.value().get<std::string>());if(i!=varNames.end())field.value()=i->second;}
            else self(self,field.value());
        }
    };
    rewrite(rewrite,addition);
    Serialization::ProjectScreens::ForEachVariableBinding(addition,[&](json& binding){if(binding.value("oid",-1)>=0)binding["screen"]=binding.value("screen",size_t(0))+offset;});
    Serialization::ProjectScreens::SyncVariableBindingAliases(addition);
    for(auto& variable:addition["variables"])output.project["variables"].push_back(std::move(variable));
    std::set<std::string> screenIds;for(const auto& screen:output.project["screens"])screenIds.insert(Text(screen,"id"));
    for(auto& screen:addition["screens"]) {
        const auto old=Text(screen,"id");auto id=old;size_t suffix=2;while(screenIds.count(id))id=old+"-"+std::to_string(suffix++);screenIds.insert(id);screen["id"]=id;
        auto references=[&](const auto& self,json& node)->void {
            if(node.is_array()){for(auto& c:node)self(self,c);return;}if(!node.is_object())return;
            if(node.contains("action")&&node["action"]=="navigate"&&node.contains("screen"))node["screen"]=node.at("screen").get<size_t>()+offset;
            if(node.contains("targetScreen"))node["targetScreen"]=node.at("targetScreen").get<size_t>()+offset;
            for(auto& child:node.items())if(child.key()!="squareLine")self(self,child.value());
        };references(references,screen);output.project["screens"].push_back(std::move(screen));
    }
    const auto index=offset+imported.project.value("editorScreen",size_t(0));
    Serialization::ProjectScreens::Select(output.project,index);
    return output;
}
}
