#include "EditorDocking.h"
#include "../Widgets/TreeView.h"
#include <Serialization/CustomWidgets.h>
#include <Serialization/ExtendedWidgets.h>
#include <Serialization/ObjectSerializer.h>
#include <algorithm>
#include <string>

#if LVGL_VERSION_MAJOR >= 9
namespace EditorDocking {
namespace {
bool Within(lv_obj_t* child,lv_obj_t* ancestor) {
    for(auto* current=child;current;current=lv_obj_get_parent(current))if(current==ancestor)return true;
    return false;
}
bool Contains(lv_obj_t* object,lv_point_t point) {
    lv_obj_transform_point(object,&point,LV_OBJ_POINT_TRANSFORM_FLAG_INVERSE_RECURSIVE);
    lv_area_t area{};lv_obj_get_coords(object,&area);
    return point.x>=area.x1&&point.x<=area.x2&&point.y>=area.y1&&point.y<=area.y2;
}
bool VisibleAt(lv_obj_t* object,lv_point_t point) {
    if(!lv_obj_is_visible(object)||!Contains(object,point))return false;
    for(auto* ancestor=lv_obj_get_parent(object);ancestor;ancestor=lv_obj_get_parent(ancestor))
        if(!lv_obj_is_overflow_visible(ancestor)&&!Contains(ancestor,point))return false;
    return true;
}
lv_obj_t* Content(lv_obj_t* object) {
    return Serialization::ExtendedWidgets::ContentParent(Serialization::CustomWidgets::ContentParent(object));
}
bool Container(lv_obj_t* object) {
    const std::string type=Serialization::ObjectSerializer::TypeName(object);
    return type=="object"||type=="page"||type=="window"||type=="tabview"||type=="tileview"||
        type=="messagebox"||type=="layerView"||type=="canvas";
}
std::vector<int> PaintOrder(lv_obj_t* object,lv_obj_t* screen) {
    std::vector<int> path;
    for(auto* current=object;current&&current!=screen;current=lv_obj_get_parent(current))path.push_back(lv_obj_get_index(current));
    std::reverse(path.begin(),path.end());return path;
}
}
bool Movable(lv_obj_t* object) {
    if(!object||!lv_obj_is_valid(object))return false;
    const auto* data=static_cast<const ObjectUserData*>(lv_obj_get_user_data(object));
    return !data||data->objectJson.value("base",nlohmann::json::object()).value("drag",true);
}
lv_obj_t* Parent(TreeView* tree,lv_obj_t* screen,lv_obj_t* object) {
    if(!tree||!screen||!object||!lv_obj_is_valid(object)||!Within(object,screen))return nullptr;
    for(auto* current=lv_obj_get_parent(object);current;current=lv_obj_get_parent(current)) {
        if(current==screen)return screen;
        if(tree->GetNodeByObject(current))return current;
    }
    return nullptr;
}
lv_obj_t* Target(TreeView* tree,lv_obj_t* screen,const std::vector<lv_obj_t*>& moving,lv_point_t point) {
    if(!tree||!screen||!VisibleAt(screen,point))return nullptr;
    lv_obj_t* target=nullptr;std::vector<int> order;
    for(auto* candidate:tree->GetObjects()) {
        if(!Movable(candidate)||lv_obj_has_state(candidate,LV_STATE_DISABLED)||!Within(candidate,screen))continue;
        bool excluded=false;for(auto* root:moving)if(Within(candidate,root)){excluded=true;break;}
        if(excluded||!Container(candidate))continue;
        auto* content=Content(candidate);
        if(!content||!VisibleAt(content,point))continue;
        const auto path=PaintOrder(content,screen);
        if(!target||order<path){target=candidate;order=path;}
    }
    return target;
}
bool Reparent(TreeView* tree,lv_obj_t* screen,lv_obj_t* object,lv_obj_t* owner) {
    if(!tree||!screen||!Movable(object)||!owner||object==screen||object==owner||!Within(object,screen)||
        !Within(owner,screen)||Within(owner,object)||!tree->GetNodeByObject(object)||!tree->GetNodeByObject(owner)||
        (owner!=screen&&!Container(owner)))return false;
    auto* destination=owner==screen?screen:Content(owner);
    auto* previous=lv_obj_get_parent(object);
    if(!destination||destination==previous||Within(destination,object))return false;
    lv_obj_update_layout(screen);
    lv_area_t area{},origin{};lv_obj_get_coords(object,&area);lv_obj_get_content_coords(destination,&origin);
    lv_point_t anchor{area.x1,area.y1};
    lv_obj_transform_point(previous,&anchor,LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE);
    lv_obj_transform_point(destination,&anchor,LV_OBJ_POINT_TRANSFORM_FLAG_INVERSE_RECURSIVE);
    const auto width=lv_obj_get_style_width(object,LV_PART_MAIN),height=lv_obj_get_style_height(object,LV_PART_MAIN);
    const auto pixelWidth=lv_obj_get_width(object),pixelHeight=lv_obj_get_height(object);
    auto translateX=lv_obj_get_style_translate_x(object,LV_PART_MAIN),translateY=lv_obj_get_style_translate_y(object,LV_PART_MAIN);
    if(LV_COORD_IS_PCT(translateX))translateX=pixelWidth*LV_COORD_GET_PCT(translateX)/100;
    if(LV_COORD_IS_PCT(translateY))translateY=pixelHeight*LV_COORD_GET_PCT(translateY)/100;
    const bool floating=lv_obj_is_floating(object);
    const int x=anchor.x-origin.x1+(floating?0:lv_obj_get_scroll_x(destination))-translateX;
    const int y=anchor.y-origin.y1+(floating?0:lv_obj_get_scroll_y(destination))-translateY;
    // LVGL mirrors logical left/right alignment inside an RTL parent. Choose
    // the logical corner that still places these coordinates from visual left.
    const auto align=lv_obj_get_style_base_dir(destination,LV_PART_MAIN)==LV_BASE_DIR_RTL?LV_ALIGN_TOP_RIGHT:LV_ALIGN_TOP_LEFT;
    lv_obj_set_parent(object,destination);
    if(lv_obj_get_parent(object)!=destination)return false;
    if(!tree->ReparentObject(object,owner)) {lv_obj_set_parent(object,previous);return false;}
    // Manual reparenting preserves the placed frame. Content-sized labels
    // remain content-sized so subsequent text edits can still grow naturally.
    lv_obj_set_style_align(object,align,LV_PART_MAIN);
    if(LV_COORD_IS_PCT(width))lv_obj_set_width(object,pixelWidth);
    if(LV_COORD_IS_PCT(height))lv_obj_set_height(object,pixelHeight);
    lv_obj_set_pos(object,x,y);
    return true;
}
}
#else
namespace EditorDocking {
bool Movable(lv_obj_t*){return false;}
lv_obj_t* Parent(TreeView*,lv_obj_t*,lv_obj_t*){return nullptr;}
lv_obj_t* Target(TreeView*,lv_obj_t*,const std::vector<lv_obj_t*>&,lv_point_t){return nullptr;}
bool Reparent(TreeView*,lv_obj_t*,lv_obj_t*,lv_obj_t*){return false;}
}
#endif
