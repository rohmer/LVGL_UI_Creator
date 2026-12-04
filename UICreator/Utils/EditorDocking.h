#pragma once
#include <lvgl/lvgl.h>
#include <vector>
class TreeView;

namespace EditorDocking {
bool Movable(lv_obj_t* object);
lv_obj_t* Parent(TreeView* tree,lv_obj_t* screen,lv_obj_t* object);
lv_obj_t* Target(TreeView* tree,lv_obj_t* screen,const std::vector<lv_obj_t*>& moving,lv_point_t point);
bool Reparent(TreeView* tree,lv_obj_t* screen,lv_obj_t* object,lv_obj_t* owner);
}
