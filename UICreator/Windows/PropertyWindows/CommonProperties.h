#pragma once

#include "../PropertyWindow.h"
#include "../../Utils/EditorControls.h"
#include "../../Utils/EditorStyle.h"
#include <Serialization/NativeStyles.h>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <memory>
#include <set>
#include <sstream>

// Shared by whole widgets and compound-widget internal bases. Callbacks always
// read the current record; a field never reapplies an old inspector snapshot.
namespace CommonProperties {
using ReadBase = std::function<json()>;
using ApplyBase = std::function<void(const json&)>;

inline json Values(const json& base, uint32_t selector)
{
    json result=json::object();
    for(const auto& style:base.value("nativeStyles",json::array()))
        if(style.is_object()&&style.value("selector",0u)==selector&&style.contains("values")&&style["values"].is_object())
            for(const auto& property:style["values"].items())result[property.key()]=property.value();
    return result;
}

inline void SetStyle(json& base,uint32_t selector,const std::string& key,const json& value)
{
    auto& styles=base["nativeStyles"];if(!styles.is_array())styles=json::array();
    json merged=Values(base,selector);merged[key]=value;
    json next=json::array();for(const auto& style:styles)if(style.value("selector",0u)!=selector)next.push_back(style);
    next.push_back({{"selector",selector},{"values",std::move(merged)}});styles=std::move(next);
    // Legacy geometry and opacity are applied before native styles. Keep them
    // consistent, including snapshots consumed by older export paths.
    if(selector==0&&(key=="x"||key=="y"||key=="width"||key=="height"))base["coords"][key]=value;
    if(selector==0&&key=="opa"){base["opascale"]=value;base["opascaleen"]=value!=255;}
}

inline void EraseStyle(json& base,uint32_t selector,const std::string& key)
{
    json next=json::array();
    for(auto style:base.value("nativeStyles",json::array())) {
        if(style.value("selector",0u)==selector&&style.contains("values"))style["values"].erase(key);
        if(!style.value("values",json::object()).empty())next.push_back(std::move(style));
    }
    base["nativeStyles"]=std::move(next);
    if(selector==0) {
        if((key=="x"||key=="y"||key=="width"||key=="height")&&base.contains("coords"))base["coords"].erase(key);
        if(key=="opa"){base.erase("opascale");base.erase("opascaleen");}
        if(key=="text_font")base.erase("fontId");
    }
}

inline std::string Trim(std::string value)
{
    const auto first=value.find_first_not_of(" \r\n\t");if(first==std::string::npos)return {};
    return value.substr(first,value.find_last_not_of(" \r\n\t")-first+1);
}
inline int32_t Integer(const std::string& text)
{
    int32_t value=0;const auto parsed=std::from_chars(text.data(),text.data()+text.size(),value);
    if(text.empty()||parsed.ec!=std::errc{}||parsed.ptr!=text.data()+text.size())throw std::invalid_argument("Enter a whole number");
    return value;
}
inline bool Coordinate(const std::string& name)
{
    static const std::set<std::string> names={"width","height","min_width","max_width","min_height","max_height","x","y","translate_x","translate_y","pad_top","pad_bottom","pad_left","pad_right","pad_row","pad_column","margin_top","margin_bottom","margin_left","margin_right","transform_pivot_x","transform_pivot_y"};
    return names.count(name)!=0;
}
inline json Parse(const std::string& key,std::string input,bool color=false)
{
    input=Trim(std::move(input));if(input.empty()||input=="inherit")return nullptr;
    if(color) {
        if(input.front()=='#')input.erase(0,1);
        if(input.size()!=6)throw std::invalid_argument("Use #RRGGBB");
        uint32_t value=0;const auto parsed=std::from_chars(input.data(),input.data()+input.size(),value,16);
        if(parsed.ec!=std::errc{}||parsed.ptr!=input.data()+input.size())throw std::invalid_argument("Use #RRGGBB");
        return value;
    }
    if(Coordinate(key)) {
        if(input=="content") {
            if(key!="width"&&key!="height")throw std::invalid_argument("Content is available for width and height");
            return int32_t(LV_SIZE_CONTENT);
        }
        if(input.back()=='%') {
            input.pop_back();const auto value=Integer(Trim(input));
            if(value < -10000||value > 10000)throw std::invalid_argument("Percentage must be between -10000 and 10000");
            return int32_t(LV_PCT(value));
        }
        if(input.size()>2&&input.substr(input.size()-2)=="px")input=Trim(input.substr(0,input.size()-2));
    }
    const auto value=Integer(input);
    if((key.find("opa")!=std::string::npos||key=="bg_main_stop"||key=="bg_grad_stop")&&(value<0||value>255))throw std::invalid_argument("Use a value from 0 to 255");
    if((key=="flex_grow"||key.find("grid_cell_")==0)&&(value<0||value>255))throw std::invalid_argument("Use a value from 0 to 255");
    if((key=="grid_cell_column_span"||key=="grid_cell_row_span")&&value<1)throw std::invalid_argument("Span must be at least 1");
    if((key=="width"||key=="height"||key=="min_width"||key=="min_height"||key=="max_width"||key=="max_height")&&value<0)throw std::invalid_argument("A size cannot be negative");
    return value;
}
inline std::string Format(const std::string& key,const json& value,bool color=false)
{
    if(value.is_null())return {};
    if(color&&value.is_number_integer()){char out[8];std::snprintf(out,sizeof(out),"#%06x",value.get<uint32_t>()&0xffffffu);return out;}
    if(Coordinate(key)&&value.is_number_integer()) {
        const auto number=value.get<int32_t>();if(number==LV_SIZE_CONTENT)return "content";
        if(LV_COORD_IS_PCT(number))return std::to_string(lv_pct_to_px(number,100))+"%";
    }
    return value.is_string()?value.get<std::string>():value.dump();
}
inline std::string Title(std::string text)
{
    if(text=="bg_color")return "Background color";
    if(text=="bg_opa")return "Background opacity";
    std::replace(text.begin(),text.end(),'_',' ');
    if(!text.empty())text.front()=static_cast<char>(std::toupper(static_cast<unsigned char>(text.front())));
    return text;
}

struct Context {
    PropertyWindow* window=nullptr;lv_obj_t *owner=nullptr,*live=nullptr,*root=nullptr,*status=nullptr,*styleBody=nullptr;
    ReadBase read;ApplyBase apply;bool alive=true,stylesOnly=false;uint32_t selector=0;size_t category=0;
    std::weak_ptr<void> lifetime;
    lv_obj_t* stateChoice=nullptr;std::vector<uint32_t> stateChoices;
    std::vector<std::pair<lv_obj_t*,uint32_t>> stateFlags;
};
using ContextPtr=std::shared_ptr<Context>;
inline bool Active(const ContextPtr& context) { return context->alive&&!context->lifetime.expired(); }

inline lv_obj_t* Column(lv_obj_t* parent)
{
    auto* object=lv_obj_create(parent);lv_obj_set_size(object,LV_PCT(100),LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(object,LV_FLEX_FLOW_COLUMN);lv_obj_set_style_pad_all(object,4,0);
    lv_obj_set_style_pad_row(object,7,0);lv_obj_set_style_border_width(object,0,0);lv_obj_set_style_bg_opa(object,LV_OPA_TRANSP,0);lv_obj_set_scrollable(object,false);
    return object;
}
inline lv_obj_t* Group(const ContextPtr& context,lv_obj_t* parent,const char* title,bool expanded=false)
{
    auto* holder=Column(parent);auto* toggle=lv_checkbox_create(holder);lv_checkbox_set_text(toggle,title);
    lv_obj_set_state(toggle,LV_STATE_CHECKED,expanded);auto* body=Column(holder);lv_obj_set_hidden(body,!expanded);
    struct Data{ContextPtr context;lv_obj_t* body;};
    lv_obj_add_event_cb(toggle,[](lv_event_t* event){auto* data=static_cast<Data*>(lv_event_get_user_data(event));
        const auto code=lv_event_get_code(event);if(code==LV_EVENT_DELETE){delete data;return;}
        if(!Active(data->context))return;
        if(code==LV_EVENT_CLICKED)FocusEditorControl(data->context->window->GetKBGroup(),lv_event_get_target_obj(event));
        if(code==LV_EVENT_VALUE_CHANGED){lv_obj_set_hidden(data->body,!lv_obj_is_checked(lv_event_get_target_obj(event)));data->context->window->GetCWM()->Update();}
    },LV_EVENT_ALL,new Data{context,body});return body;
}
inline void Status(const ContextPtr& context,const char* text)
{
    if(Active(context)&&context->status&&lv_obj_is_valid(context->status))lv_label_set_text(context->status,text);
}
inline void Change(ContextPtr context,lv_obj_t* control,const std::function<void(json&)>& mutate)
{
    if(!Active(context)||context->window->Drawing()||context->window->GetSelectedObject()!=context->owner)return;
    try {
        auto base=context->read();const auto before=base;mutate(base);if(base==before)return;
        EditorEdit::Scope edit(control,lv_obj_get_class(control)==&lv_textarea_class);
        context->apply(base);
        if(Active(context)){Status(context,"Saved. Undo is available.");if(lv_obj_is_valid(control))lv_obj_set_style_border_color(control,lv_color_hex(EditorStyle::Border),0);}
    }catch(const std::exception& error){Status(context,error.what());if(Active(context)&&lv_obj_is_valid(control))lv_obj_set_style_border_color(control,lv_color_hex(EditorStyle::Error),0);}
}
inline lv_obj_t* Entry(const ContextPtr& context,lv_obj_t* parent,const std::string& title,const std::string& value,
                      std::function<void(json&,const std::string&)> apply,const char* hint="Blank = inherit")
{
    auto* row=Column(parent);auto* label=lv_label_create(row);lv_label_set_text(label,title.c_str());
    auto* field=lv_textarea_create(row);lv_textarea_set_one_line(field,true);lv_obj_set_size(field,LV_PCT(100),36);
    lv_textarea_set_text(field,value.c_str());lv_textarea_set_placeholder_text(field,hint);EditorStyle::Control(field);
    struct Data{ContextPtr context;std::function<void(json&,const std::string&)> apply;};
    lv_obj_add_event_cb(field,[](lv_event_t* event){auto* data=static_cast<Data*>(lv_event_get_user_data(event));const auto code=lv_event_get_code(event);
        if(code==LV_EVENT_DELETE){delete data;return;}auto* field=lv_event_get_target_obj(event);
        if(!Active(data->context))return;
        if(code==LV_EVENT_CLICKED)FocusEditorControl(data->context->window->GetKBGroup(),field);
        if(code==LV_EVENT_VALUE_CHANGED)Change(data->context,field,[&](json& base){data->apply(base,lv_textarea_get_text(field));});
    },LV_EVENT_ALL,new Data{context,std::move(apply)});return field;
}
inline lv_obj_t* Choice(const ContextPtr& context,lv_obj_t* parent,const char* title,const std::vector<std::string>& names,size_t selected,std::function<void(lv_obj_t*,size_t)> apply)
{
    auto* label=lv_label_create(parent);lv_label_set_text(label,title);auto* field=lv_dropdown_create(parent);std::string options;
    for(const auto& name:names){if(!options.empty())options+='\n';options+=name;}lv_dropdown_set_options(field,options.c_str());lv_dropdown_set_selected(field,static_cast<uint32_t>(selected));lv_obj_set_width(field,LV_PCT(100));EditorStyle::Control(field);
    struct Data{ContextPtr context;std::function<void(lv_obj_t*,size_t)> apply;};
    lv_obj_add_event_cb(field,[](lv_event_t* event){auto* data=static_cast<Data*>(lv_event_get_user_data(event));const auto code=lv_event_get_code(event);
        if(code==LV_EVENT_DELETE){delete data;return;}auto* field=lv_event_get_target_obj(event);
        if(!Active(data->context))return;
        if(code==LV_EVENT_CLICKED)FocusEditorControl(data->context->window->GetKBGroup(),field);
        if(code==LV_EVENT_VALUE_CHANGED&&!data->context->window->Drawing()) {auto apply=data->apply;apply(field,lv_dropdown_get_selected(field));}
    },LV_EVENT_ALL,new Data{context,std::move(apply)});return field;
}
inline void Toggle(const ContextPtr& context,lv_obj_t* parent,const std::string& title,bool checked,std::function<void(json&,bool)> apply)
{
    auto* field=lv_checkbox_create(parent);lv_checkbox_set_text(field,title.c_str());lv_obj_set_state(field,LV_STATE_CHECKED,checked);
    struct Data{ContextPtr context;std::function<void(json&,bool)> apply;};
    lv_obj_add_event_cb(field,[](lv_event_t* event){auto* data=static_cast<Data*>(lv_event_get_user_data(event));const auto code=lv_event_get_code(event);
        if(code==LV_EVENT_DELETE){delete data;return;}auto* field=lv_event_get_target_obj(event);
        if(!Active(data->context))return;
        if(code==LV_EVENT_CLICKED)FocusEditorControl(data->context->window->GetKBGroup(),field);
        if(code==LV_EVENT_VALUE_CHANGED)Change(data->context,field,[&](json& base){data->apply(base,lv_obj_is_checked(field));});
    },LV_EVENT_ALL,new Data{context,std::move(apply)});
}
inline void SetScroll(json& base,const std::string& key,const json& value)
{
    base["scroll"][key]=value;
    static const std::map<std::string,std::string> mirrors={{"enabled","scrollable"},{"elastic","scroll_elastic"},{"momentum","scroll_momentum"},{"chainHorizontal","scroll_chain_hor"},{"chainVertical","scroll_chain_ver"}};
    const auto found=mirrors.find(key);if(found!=mirrors.end())base["flags"][found->second]=value;
}
inline void SetFlag(json& base,const std::string& key,bool value)
{
    base["flags"][key]=value;
    static const std::map<std::string,std::string> aliases={{"hidden","hidden"},{"clickable","click"},{"event_bubble","parevent"},{"checked","checked"},{"disabled","disabled"}};
    const auto found=aliases.find(key);if(found!=aliases.end())base[found->second]=value;
    static const std::map<std::string,std::string> scroll={{"scrollable","enabled"},{"scroll_elastic","elastic"},{"scroll_momentum","momentum"},{"scroll_chain_hor","chainHorizontal"},{"scroll_chain_ver","chainVertical"}};
    const auto item=scroll.find(key);if(item!=scroll.end())base["scroll"][item->second]=value;
}
inline const std::vector<std::string>& Categories()
{
    static const std::vector<std::string> names={"Background and gradient","Border and outline","Shadow and effects","Text","Spacing","Transform","Layout and sizing","Image, line and arc","Other"};return names;
}
inline size_t Category(const std::string& key)
{
    if(key.rfind("bg_",0)==0)return 0;
    if(key.rfind("border_",0)==0||key.rfind("outline_",0)==0||key=="radius"||key=="clip_corner")return 1;
    if(key.find("shadow")!=std::string::npos||key.rfind("blur_",0)==0)return 2;
    if(key.rfind("text_",0)==0||key=="base_dir")return 3;
    if(key.rfind("pad_",0)==0||key.rfind("margin_",0)==0)return 4;
    if(key.rfind("transform_",0)==0||key.rfind("translate_",0)==0)return 5;
    if(key=="width"||key=="height"||key=="min_width"||key=="max_width"||key=="min_height"||key=="max_height"||key=="x"||key=="y"||key=="align"||key=="layout"||key=="length"||key.rfind("flex_",0)==0||key.rfind("grid_",0)==0)return 6;
    if(key.rfind("image_",0)==0||key.rfind("line_",0)==0||key.rfind("arc_",0)==0)return 7;
    return 8;
}
inline void Scalar(const ContextPtr& context,lv_obj_t* parent,uint32_t selector,const std::string& key,const json& initialValues,bool color=false)
{
    const auto value=initialValues.contains(key)?initialValues[key]:json();
    std::vector<std::pair<std::string,int>> options;
    if(key=="layout")options={{"Manual",LV_LAYOUT_NONE},{"Flex",LV_LAYOUT_FLEX},{"Grid",LV_LAYOUT_GRID}};
    if(key=="base_dir")options={{"Left to right",LV_BASE_DIR_LTR},{"Right to left",LV_BASE_DIR_RTL},{"Automatic",LV_BASE_DIR_AUTO}};
    if(key=="bg_grad_dir")options={{"None",LV_GRAD_DIR_NONE},{"Vertical",LV_GRAD_DIR_VER},{"Horizontal",LV_GRAD_DIR_HOR}};
    if(key=="text_align")options={{"Automatic",LV_TEXT_ALIGN_AUTO},{"Left",LV_TEXT_ALIGN_LEFT},{"Center",LV_TEXT_ALIGN_CENTER},{"Right",LV_TEXT_ALIGN_RIGHT}};
    if(key=="flex_flow")options={{"Row",LV_FLEX_FLOW_ROW},{"Column",LV_FLEX_FLOW_COLUMN},{"Row wrap",LV_FLEX_FLOW_ROW_WRAP},{"Column wrap",LV_FLEX_FLOW_COLUMN_WRAP},{"Row reverse",LV_FLEX_FLOW_ROW_REVERSE},{"Column reverse",LV_FLEX_FLOW_COLUMN_REVERSE},{"Row wrap reverse",LV_FLEX_FLOW_ROW_WRAP_REVERSE},{"Column wrap reverse",LV_FLEX_FLOW_COLUMN_WRAP_REVERSE}};
    if(key=="flex_main_place"||key=="flex_cross_place"||key=="flex_track_place")options={{"Start",LV_FLEX_ALIGN_START},{"Center",LV_FLEX_ALIGN_CENTER},{"End",LV_FLEX_ALIGN_END},{"Space evenly",LV_FLEX_ALIGN_SPACE_EVENLY},{"Space around",LV_FLEX_ALIGN_SPACE_AROUND},{"Space between",LV_FLEX_ALIGN_SPACE_BETWEEN}};
    if(key=="grid_cell_x_align"||key=="grid_cell_y_align"||key=="grid_column_align"||key=="grid_row_align")options={{"Start",LV_GRID_ALIGN_START},{"Center",LV_GRID_ALIGN_CENTER},{"End",LV_GRID_ALIGN_END},{"Stretch",LV_GRID_ALIGN_STRETCH},{"Space evenly",LV_GRID_ALIGN_SPACE_EVENLY},{"Space around",LV_GRID_ALIGN_SPACE_AROUND},{"Space between",LV_GRID_ALIGN_SPACE_BETWEEN}};
    if(key=="align")options={{"Default",LV_ALIGN_DEFAULT},{"Top left",LV_ALIGN_TOP_LEFT},{"Top center",LV_ALIGN_TOP_MID},{"Top right",LV_ALIGN_TOP_RIGHT},{"Bottom left",LV_ALIGN_BOTTOM_LEFT},{"Bottom center",LV_ALIGN_BOTTOM_MID},{"Bottom right",LV_ALIGN_BOTTOM_RIGHT},{"Left center",LV_ALIGN_LEFT_MID},{"Right center",LV_ALIGN_RIGHT_MID},{"Center",LV_ALIGN_CENTER}};
    if(key=="clip_corner"||key=="bg_image_tiled"||key=="border_post"||key=="line_rounded"||key=="arc_rounded"||key=="blur_backdrop")options={{"Off",0},{"On",1}};
    if(!options.empty()) {
        std::vector<std::string> names={"Inherit / theme"};std::vector<json> choices={json()};size_t selected=0;
        for(const auto& option:options){names.push_back(option.first);choices.push_back(option.second);if(value==option.second)selected=choices.size()-1;}
        if(!value.is_null()&&selected==0){names.push_back("Current: "+value.dump());choices.push_back(value);selected=choices.size()-1;}
        Choice(context,parent,Title(key).c_str(),names,selected,[context,selector,key,choices](lv_obj_t* field,size_t index){if(index>=choices.size())return;Change(context,field,[&](json& base){if(choices[index].is_null())EraseStyle(base,selector,key);else SetStyle(base,selector,key,choices[index]);});});return;
    }
    Entry(context,parent,Title(key),Format(key,value,color),[key,selector,color](json& base,const std::string& text){const auto parsed=Parse(key,text,color);if(parsed.is_null())EraseStyle(base,selector,key);else SetStyle(base,selector,key,parsed);},color?"#RRGGBB; blank = inherit":Coordinate(key)?"px, %, content, or blank = inherit":"Whole number; blank = inherit");
}
inline json Tracks(const std::string& text)
{
    if(Trim(text).empty()||Trim(text).back()==',')throw std::invalid_argument("Grid tracks cannot be empty");
    json values=json::array();std::istringstream stream(text);std::string item;
    while(std::getline(stream,item,',')) {
        item=Trim(item);if(values.size()>=16)throw std::invalid_argument("Use at most 16 grid tracks");
        if(item=="content")values.push_back(int32_t(LV_GRID_CONTENT));
        else if(item.size()>2&&item.substr(item.size()-2)=="fr"){const auto count=Integer(item.substr(0,item.size()-2));if(count<1||count>100)throw std::invalid_argument("Use fr weights from 1 to 100");values.push_back(int32_t(LV_GRID_FR(count)));}
        else {const auto value=Parse("width",item);if(value.is_null()||value==LV_SIZE_CONTENT)throw std::invalid_argument("Use px, %, content or positive fr weights");values.push_back(value);}
    }
    if(values.empty())throw std::invalid_argument("Enter at least one grid track");return values;
}
inline void RefreshStylesLater(const ContextPtr& context);
inline void SeedGradientGeometry(json& gradient,int direction)
{
    const auto previous=gradient.value("direction",0);gradient["direction"]=direction;
    if(previous==direction&&gradient.contains("points"))return;
    if(direction==LV_GRAD_DIR_LINEAR)gradient["points"]=json::array({json::array({0,0}),json::array({LV_PCT(100),LV_PCT(100)})});
    if(direction==LV_GRAD_DIR_RADIAL)gradient["points"]=json::array({json::array({LV_PCT(50),LV_PCT(50)}),json::array({LV_PCT(50),LV_PCT(50)}),json::array({LV_PCT(50),LV_PCT(50)}),json::array({LV_PCT(100),LV_PCT(50)})});
    if(direction==LV_GRAD_DIR_CONICAL){gradient["points"]=json::array({json::array({LV_PCT(50),LV_PCT(50)})});gradient["startAngle"]=0;gradient["endAngle"]=360;}
}
inline void ValidateGradientGeometry(const ContextPtr& context,const json& base,const json& gradient)
{
    const auto direction=gradient.value("direction",0);const size_t count=direction==LV_GRAD_DIR_LINEAR?2:direction==LV_GRAD_DIR_RADIAL?4:direction==LV_GRAD_DIR_CONICAL?1:0;
    if(!count)return;
    const auto points=gradient.value("points",json::array());if(!points.is_array()||points.size()!=count)throw std::invalid_argument("Gradient geometry needs all of its points");
    auto extent=[&](bool horizontal){
        if(context->live&&lv_obj_is_valid(context->live))return (std::max)(int32_t(1),horizontal?lv_obj_get_width(context->live):lv_obj_get_height(context->live));
        const auto size=base.value("coords",json::object()).value(horizontal?"width":"height",100);
        return size>0&&!LV_COORD_IS_SPEC(size)?size:100;
    };
    std::vector<lv_point_t> converted;
    for(const auto& point:points){if(!point.is_array()||point.size()!=2||!point[0].is_number_integer()||!point[1].is_number_integer())throw std::invalid_argument("Gradient points need two coordinates");lv_point_t result{};
        for(size_t axis=0;axis<2;++axis){const auto value=point[axis].get<int32_t>();if(value==LV_SIZE_CONTENT||(LV_COORD_IS_PCT(value)&&std::abs(LV_COORD_GET_PCT(value))>10000))throw std::invalid_argument("Invalid gradient coordinate");const auto pixels=lv_pct_to_px(value,extent(axis==0));if(pixels < -8192||pixels > 8192)throw std::invalid_argument("Gradient points must resolve within -8192 to 8192 px");if(axis==0)result.x=pixels;else result.y=pixels;}
        converted.push_back(result);
    }
    if(direction==LV_GRAD_DIR_RADIAL) {
        auto radius=[](const lv_point_t& center,const lv_point_t& edge){const int64_t x=int64_t(edge.x)-center.x,y=int64_t(edge.y)-center.y;return int32_t(lv_sqrt32(static_cast<uint32_t>(x*x+y*y)));};
        const auto start=radius(converted[0],converted[1]),end=radius(converted[2],converted[3]);
        if(!end)throw std::invalid_argument("The ending radial circle must have a nonzero radius");
        if(converted[0].x==converted[2].x&&converted[0].y==converted[2].y&&start==end)throw std::invalid_argument("Concentric radial circles must have different radii");
    }
    if(direction==LV_GRAD_DIR_CONICAL)for(const auto* key:{"startAngle","endAngle"}) {
        const auto angle=gradient.value(key,0);
        if(angle<(std::numeric_limits<int16_t>::min)()||angle>(std::numeric_limits<int16_t>::max)())throw std::invalid_argument("Gradient angles must fit a signed 16-bit degree value");
    }
}
inline void Gradient(const ContextPtr& context,lv_obj_t* parent,uint32_t selector,const json& initialValues)
{
    const auto current=initialValues.value("bg_grad",json::object());
    Choice(context,parent,"Gradient direction",{"Inherit / none","Vertical","Horizontal","Linear","Radial","Conical"},static_cast<size_t>(current.value("direction",0)),[context,selector](lv_obj_t* field,size_t index){Change(context,field,[&](json& base){if(!index){EraseStyle(base,selector,"bg_grad");return;}auto gradient=Values(base,selector).value("bg_grad",json::object());SeedGradientGeometry(gradient,static_cast<int>(index));if(!gradient.contains("stops"))gradient["stops"]=json::array({{{"color",0u},{"opacity",255},{"fraction",0}},{{"color",0xffffffu},{"opacity",255},{"fraction",255}}});ValidateGradientGeometry(context,base,gradient);SetStyle(base,selector,"bg_grad",gradient);});RefreshStylesLater(context);});
    std::string stops;for(const auto& stop:current.value("stops",json::array())){if(!stops.empty())stops+=", ";stops+=std::to_string(stop.value("fraction",0))+":"+Format("",stop.value("color",0u),true)+":"+std::to_string(stop.value("opacity",255));}
    Entry(context,parent,"Gradient stops",stops,[context,selector](json& base,const std::string& text){if(Trim(text).empty()){EraseStyle(base,selector,"bg_grad");return;}auto gradient=Values(base,selector).value("bg_grad",json::object());json stops=json::array();std::istringstream stream(text);std::string item;int previous=-1;
        while(std::getline(stream,item,',')){const auto first=item.find(':'),last=item.find(':',first==std::string::npos?item.size():first+1);if(first==std::string::npos)throw std::invalid_argument("Stops use position:#RRGGBB:opacity");const int fraction=Integer(Trim(item.substr(0,first)));const auto color=Parse("",item.substr(first+1,last==std::string::npos?last:last-first-1),true);const int opacity=last==std::string::npos?255:Integer(Trim(item.substr(last+1)));if(fraction<0||fraction>255||fraction<previous||opacity<0||opacity>255||color.is_null())throw std::invalid_argument("Stops must be ordered; position and opacity use 0-255");previous=fraction;stops.push_back({{"color",color},{"opacity",opacity},{"fraction",fraction}});}
        if(stops.size()<2||stops.size()>LV_GRADIENT_MAX_STOPS)throw std::invalid_argument("Use 2 to "+std::to_string(LV_GRADIENT_MAX_STOPS)+" gradient stops");gradient["stops"]=std::move(stops);if(!gradient.value("direction",0))gradient["direction"]=int(LV_GRAD_DIR_VER);ValidateGradientGeometry(context,base,gradient);SetStyle(base,selector,"bg_grad",gradient);
    },"0:#112233:255, 255:#aabbcc:255");
    const auto direction=current.value("direction",0);const size_t count=direction==LV_GRAD_DIR_LINEAR?2:direction==LV_GRAD_DIR_RADIAL?4:direction==LV_GRAD_DIR_CONICAL?1:0;
    for(size_t point=0;point<count;++point){std::string text="0,0";if(current.contains("points")&&point<current["points"].size())text=Format("x",current["points"][point][0])+","+Format("y",current["points"][point][1]);
        Entry(context,parent,"Gradient point "+std::to_string(point+1),text,[context,selector,point,count](json& base,const std::string& input){const auto comma=input.find(',');if(comma==std::string::npos)throw std::invalid_argument("Enter x,y in px or %");auto x=Parse("x",input.substr(0,comma)),y=Parse("y",input.substr(comma+1));if(x.is_null()||y.is_null())throw std::invalid_argument("Enter both point coordinates");auto gradient=Values(base,selector).value("bg_grad",json::object());auto& points=gradient["points"];if(!points.is_array())points=json::array();while(points.size()<count)points.push_back(json::array({0,0}));points[point]=json::array({x,y});ValidateGradientGeometry(context,base,gradient);SetStyle(base,selector,"bg_grad",gradient);},"x,y; px or %");}
    if(direction==LV_GRAD_DIR_CONICAL)for(const auto* name:{"startAngle","endAngle"})Entry(context,parent,std::string("Gradient ")+name,std::to_string(current.value(name,0)),[context,selector,key=std::string(name)](json& base,const std::string& text){auto gradient=Values(base,selector).value("bg_grad",json::object());gradient[key]=Integer(Trim(text));ValidateGradientGeometry(context,base,gradient);SetStyle(base,selector,"bg_grad",gradient);},"Angle in degrees");
}
inline void RenderStyles(const ContextPtr& context,const json& initialBase)
{
    if(!Active(context))return;lv_obj_clean(context->styleBody);
    const auto selector=context->selector;const auto initialValues=Values(initialBase,selector);
    for(const auto& property:Serialization::NativeStyles::PropertyCatalog()) {
        const auto key=property.at("name").get<std::string>();
        if(Category(key)==context->category)Scalar(context,context->styleBody,selector,key,initialValues,property.at("color").get<bool>());
    }
    if(!context->stylesOnly&&context->category==0)Gradient(context,context->styleBody,selector,initialValues);
    if(!context->stylesOnly&&context->category==6)for(const auto* key:{"grid_column_dsc_array","grid_row_dsc_array"}) {
        const auto tracks=initialValues.value(key,json::array());std::string text;
        for(const auto& track:tracks){if(!text.empty())text+=",";const auto value=track.get<int32_t>();text+=value==LV_GRID_CONTENT?"content":value>=LV_GRID_FR(0)&&value<LV_GRID_TEMPLATE_LAST?std::to_string(value-LV_GRID_FR(0))+"fr":Format("width",track);}
        Entry(context,context->styleBody,key==std::string("grid_column_dsc_array")?"Grid columns":"Grid rows",text,[selector,key=std::string(key)](json& base,const std::string& input){if(Trim(input).empty())EraseStyle(base,selector,key);else SetStyle(base,selector,key,Tracks(input));},"1fr, 2fr, 80px, content");
    }
    if(context->category==3) {
        std::vector<std::string> names={"Inherit / theme","Default LVGL font"};std::vector<json> values={json(),json("default")};
        const auto current=initialValues.value("text_font",json());size_t selected=current=="default"?1:0;
        for(const auto& font:context->window->Fonts().ToJSON()){names.push_back(font.at("name").get<std::string>());values.push_back(font.at("font"));if(values.back()==current)selected=values.size()-1;}
        if(!current.is_null()&&selected==0){names.push_back("Current imported font");values.push_back(current);selected=values.size()-1;}
        Choice(context,context->styleBody,"Part / state font",names,selected,[context,values,selector](lv_obj_t* field,size_t index){if(index>=values.size())return;Change(context,field,[&](json& base){if(values[index].is_null())EraseStyle(base,selector,"text_font");else {SetStyle(base,selector,"text_font",values[index]);if(selector==0)base.erase("fontId");}});});
    }
    if(!context->stylesOnly&&(context->category==0||context->category==7)) {
        const std::vector<std::string> keys=context->category==0?std::vector<std::string>{"bg_image_src"}:std::vector<std::string>{"arc_image_src","bitmap_mask_src"};
        for(const auto& key:keys){std::vector<std::string> names={"Inherit / none"};std::vector<json> values={json()};size_t selected=0;const auto current=initialValues.value(key,json());
            for(const auto& image:context->window->Images().ToJSON()){names.push_back(image.at("name").get<std::string>());values.push_back(json{{"asset",image.at("image")}});if(values.back()==current)selected=values.size()-1;}
            if(!current.is_null()&&selected==0){names.push_back("Current imported image");values.push_back(current);selected=values.size()-1;}
            Choice(context,context->styleBody,Title(key).c_str(),names,selected,[context,selector,key,values](lv_obj_t* field,size_t index){if(index>=values.size())return;Change(context,field,[&](json& base){if(values[index].is_null())EraseStyle(base,selector,key);else SetStyle(base,selector,key,values[index]);});});
        }
    }
    context->window->GetCWM()->Update();
}
inline void RenderStyles(const ContextPtr& context)
{
    if(!Active(context))return;const auto initialBase=context->read();RenderStyles(context,initialBase);
}
inline void RefreshStylesLater(const ContextPtr& context)
{
    auto* pending=new ContextPtr(context);
    if(lv_async_call([](void* pointer){std::unique_ptr<ContextPtr> pending(static_cast<ContextPtr*>(pointer));if(Active(*pending))RenderStyles(*pending);},pending)!=LV_RESULT_OK)delete pending;
}

inline std::vector<std::pair<std::string,uint32_t>> Parts(lv_obj_t* live,const json& base)
{
    std::vector<std::pair<std::string,uint32_t>> values={{"Main",LV_PART_MAIN},{"Scrollbar",LV_PART_SCROLLBAR}};
    auto add=[&](const char* name,uint32_t part){if(std::none_of(values.begin(),values.end(),[&](const auto& value){return value.second==part;}))values.emplace_back(name,part);};
    if(live) {
        const auto* type=lv_obj_get_class(live);
        if(lv_obj_has_class(live,&lv_arc_class)||type==&lv_bar_class||type==&lv_slider_class||type==&lv_switch_class||type==&lv_checkbox_class||type==&lv_dropdown_class||type==&lv_chart_class||type==&lv_scale_class)add("Indicator",LV_PART_INDICATOR);
        if(lv_obj_has_class(live,&lv_arc_class)||type==&lv_slider_class||type==&lv_switch_class)add("Knob",LV_PART_KNOB);
        if(type==&lv_roller_class||type==&lv_dropdownlist_class||type==&lv_label_class||lv_obj_has_class(live,&lv_textarea_class))add("Selected",LV_PART_SELECTED);
        if(type==&lv_chart_class||type==&lv_table_class||type==&lv_buttonmatrix_class||type==&lv_calendar_class||type==&lv_keyboard_class||type==&lv_scale_class)add("Items",LV_PART_ITEMS);
        if(lv_obj_has_class(live,&lv_textarea_class)||type==&lv_chart_class)add("Cursor",LV_PART_CURSOR);
    } else for(const auto& part:std::vector<std::pair<const char*,uint32_t>>{{"Indicator",LV_PART_INDICATOR},{"Knob",LV_PART_KNOB},{"Selected",LV_PART_SELECTED},{"Items",LV_PART_ITEMS},{"Cursor",LV_PART_CURSOR}})add(part.first,part.second);
    for(const auto& style:base.value("nativeStyles",json::array())){const auto part=style.value("selector",0u)&0x00ff0000u;const auto name="Imported part "+std::to_string(part>>16);add(name.c_str(),part);}
    return values;
}

inline void SyncStateControls(const ContextPtr& context)
{
    if(!Active(context))return;const auto mask=context->selector&0xffffu;
    for(const auto& item:context->stateFlags)lv_obj_set_state(item.first,LV_STATE_CHECKED,(mask&item.second)!=0);
    if(context->stateChoice) {
        const auto found=std::find(context->stateChoices.begin(),context->stateChoices.end(),mask);
        lv_dropdown_set_selected(context->stateChoice,static_cast<uint32_t>(found==context->stateChoices.end()?context->stateChoices.size()-1:std::distance(context->stateChoices.begin(),found)));
    }
}

inline lv_obj_t* Build(PropertyWindow* window,lv_obj_t* parent,ReadBase readBase,ApplyBase apply,lv_obj_t* liveObject=nullptr,bool stylesOnly=false)
{
    auto context=std::make_shared<Context>();context->window=window;context->owner=window->GetSelectedObject();context->live=liveObject;context->read=std::move(readBase);context->apply=std::move(apply);context->stylesOnly=stylesOnly;context->lifetime=window->InspectorLifetime();
    auto* root=Column(parent);context->root=root;
    lv_obj_add_event_cb(root,[](lv_event_t* event){auto* pointer=static_cast<ContextPtr*>(lv_event_get_user_data(event));(*pointer)->alive=false;delete pointer;},LV_EVENT_DELETE,new ContextPtr(context));
    context->status=EditorStyle::Help(root,"Blank style values inherit from the theme or parent. Changes are undoable.");
    const auto base=context->read();
    if(!stylesOnly) {
    const auto mainValues=Values(base,0);
    auto* geometry=Group(context,root,"Sizing and layout items");
    for(const auto* key:{"x","y","width","height","min_width","max_width","min_height","max_height","align","flex_grow","grid_cell_column_pos","grid_cell_row_pos","grid_cell_column_span","grid_cell_row_span","grid_cell_x_align","grid_cell_y_align"})Scalar(context,geometry,0,key,mainValues);
    EditorStyle::Help(geometry,"Use px or %; width/height also accept content. Edit container tracks with Layout designer. Grid alignment: 0 start, 1 center, 2 end, 3 stretch.");
    auto* scrolling=Group(context,root,"Scrolling");const auto scroll=base.value("scroll",json::object());
    for(const auto& setting:std::vector<std::pair<const char*,const char*>>{{"enabled","Scrollable"},{"elastic","Elastic scrolling"},{"momentum","Scroll momentum"},{"chainHorizontal","Chain horizontal scrolling"},{"chainVertical","Chain vertical scrolling"}})
        Toggle(context,scrolling,setting.second,scroll.value(setting.first,true),[key=std::string(setting.first)](json& value,bool checked){SetScroll(value,key,checked);});
    const std::vector<std::pair<std::string,int>> directions={{"None",LV_DIR_NONE},{"Horizontal",LV_DIR_HOR},{"Vertical",LV_DIR_VER},{"All",LV_DIR_ALL},{"Left",LV_DIR_LEFT},{"Right",LV_DIR_RIGHT},{"Up",LV_DIR_TOP},{"Down",LV_DIR_BOTTOM}};
    std::vector<std::string> directionNames;size_t directionIndex=0;for(size_t i=0;i<directions.size();++i){directionNames.push_back(directions[i].first);if(scroll.value("direction",int(LV_DIR_ALL))==directions[i].second)directionIndex=i;}
    Choice(context,scrolling,"Scroll direction",directionNames,directionIndex,[context,directions](lv_obj_t* field,size_t index){Change(context,field,[&](json& value){SetScroll(value,"direction",directions.at(index).second);});});
    for(const auto* key:{"scrollbar","snapX","snapY"}){const std::vector<std::string> names=std::string(key)=="scrollbar"?std::vector<std::string>{"Off","On","Active","Automatic"}:std::vector<std::string>{"None","Start","End","Center"};Choice(context,scrolling,Title(key).c_str(),names,static_cast<size_t>(scroll.value(key,std::string(key)=="scrollbar"?3:0)),[context,key=std::string(key)](lv_obj_t* field,size_t index){Change(context,field,[&](json& value){SetScroll(value,key,index);});});}
    for(const auto* key:{"x","y"})Entry(context,scrolling,std::string("Scroll ")+key,std::to_string(scroll.value(key,0)),[key=std::string(key)](json& value,const std::string& input){SetScroll(value,key,Integer(Trim(input)));},"Pixels");
    auto* flags=Group(context,root,"Behavior and initial states");const auto currentFlags=base.value("flags",json::object());
    for(const auto& entry:Serialization::NativeFlags::Names()){const auto key=entry.get<std::string>();Toggle(context,flags,Title(key),currentFlags.value(key,false),[key](json& value,bool checked){SetFlag(value,key,checked);});}
    }
    auto* styling=Group(context,root,"Styles by part and state",stylesOnly);const auto parts=Parts(liveObject,base);std::vector<std::string> names;for(const auto& part:parts)names.push_back(part.first);
    if(!stylesOnly) {
    Choice(context,styling,"Style part",names,0,[context,parts](lv_obj_t*,size_t index){context->selector=(context->selector&0xffffu)|parts.at(index).second;RenderStyles(context);});
    std::vector<std::pair<std::string,uint32_t>> states={{"Default",0},{"Pressed",LV_STATE_PRESSED},{"Focused",LV_STATE_FOCUSED},{"Hovered",LV_STATE_HOVERED},{"Checked",LV_STATE_CHECKED},{"Disabled",LV_STATE_DISABLED},{"Checked + pressed",LV_STATE_CHECKED|LV_STATE_PRESSED},{"Checked + disabled",LV_STATE_CHECKED|LV_STATE_DISABLED},{"Focus key",LV_STATE_FOCUS_KEY},{"Edited",LV_STATE_EDITED},{"Scrolled",LV_STATE_SCROLLED},{"Alternate",LV_STATE_ALT},{"User 1",LV_STATE_USER_1},{"User 2",LV_STATE_USER_2},{"User 3",LV_STATE_USER_3},{"User 4",LV_STATE_USER_4}};
    for(const auto& style:base.value("nativeStyles",json::array())){const auto state=style.value("selector",0u)&0xffffu;if(std::none_of(states.begin(),states.end(),[&](const auto& entry){return entry.second==state;}))states.emplace_back("Imported state "+std::to_string(state),state);}
    states.emplace_back("Custom combination",UINT32_MAX);
    names.clear();for(const auto& state:states){names.push_back(state.first);context->stateChoices.push_back(state.second);}
    context->stateChoice=Choice(context,styling,"Style state",names,0,[context,states](lv_obj_t*,size_t index){if(states.at(index).second==UINT32_MAX)return;context->selector=(context->selector&0xffff0000u)|states.at(index).second;SyncStateControls(context);RenderStyles(context);});
    auto* combined=Group(context,styling,"Combine states");
    EditorStyle::Help(combined,"Combine the states that must match. This selects a style target; it does not change the widget's initial state.");
    for(const auto& state:std::vector<std::pair<const char*,uint32_t>>{{"Pressed",LV_STATE_PRESSED},{"Checked",LV_STATE_CHECKED},{"Focused",LV_STATE_FOCUSED},{"Focus key",LV_STATE_FOCUS_KEY},{"Hovered",LV_STATE_HOVERED},{"Edited",LV_STATE_EDITED},{"Scrolled",LV_STATE_SCROLLED},{"Disabled",LV_STATE_DISABLED},{"Alternate",LV_STATE_ALT},{"User 1",LV_STATE_USER_1},{"User 2",LV_STATE_USER_2},{"User 3",LV_STATE_USER_3},{"User 4",LV_STATE_USER_4}}) {
        auto* field=lv_checkbox_create(combined);lv_checkbox_set_text(field,state.first);context->stateFlags.emplace_back(field,state.second);
        struct StateFlag{ContextPtr context;uint32_t flag;};
        lv_obj_add_event_cb(field,[](lv_event_t* event){auto* binding=static_cast<StateFlag*>(lv_event_get_user_data(event));const auto code=lv_event_get_code(event);
            if(code==LV_EVENT_DELETE){delete binding;return;}auto context=binding->context;if(!Active(context))return;auto* field=lv_event_get_target_obj(event);
            if(code==LV_EVENT_CLICKED)FocusEditorControl(context->window->GetKBGroup(),field);
            if(code==LV_EVENT_VALUE_CHANGED){if(lv_obj_is_checked(field))context->selector|=binding->flag;else context->selector&=~binding->flag;SyncStateControls(context);RenderStyles(context);}
        },LV_EVENT_ALL,new StateFlag{context,state.second});
    }
    }
    Choice(context,styling,"Style group",Categories(),0,[context](lv_obj_t*,size_t index){context->category=index;RenderStyles(context);});
    auto* reset=lv_button_create(styling);EditorStyle::Button(reset);auto* resetLabel=lv_label_create(reset);lv_label_set_text(resetLabel,"Reset this part and state");lv_obj_center(resetLabel);
    lv_obj_add_event_cb(reset,[](lv_event_t* event){auto* pointer=static_cast<ContextPtr*>(lv_event_get_user_data(event));if(lv_event_get_code(event)==LV_EVENT_DELETE){delete pointer;return;}if(lv_event_get_code(event)!=LV_EVENT_CLICKED)return;const auto context=*pointer;
        Change(context,lv_event_get_target_obj(event),[&](json& base){const auto values=Values(base,context->selector);for(const auto& value:values.items())EraseStyle(base,context->selector,value.key());});
        RenderStyles(context);
    },LV_EVENT_ALL,new ContextPtr(context));
    context->styleBody=Column(styling);RenderStyles(context,base);return root;
}
}
