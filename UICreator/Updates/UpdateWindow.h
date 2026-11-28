#pragma once
#include "UpdateService.h"
#include <lvgl/lvgl.h>

namespace AppUpdateWindow {
// Optional service overrides keep the dialog testable without network access.
struct Services {
    std::function<UpdateService::CheckResult(const std::atomic<bool>*)> check;
    std::function<std::filesystem::path(const UpdateService::Release&, const std::filesystem::path&,
        const std::atomic<bool>*, std::function<void(uint64_t, uint64_t)>)> download;
    std::function<std::filesystem::path(const std::filesystem::path&)> chooseFolder;
    std::function<bool(const std::filesystem::path&)> openFolder;
};
void Open(lv_group_t* keyboardGroup, Services services = {});
// Silent background check; opens the dialog only when a newer release exists.
void CheckOnStartup(lv_group_t* keyboardGroup, Services services = {});
void CancelStartupCheck();
bool StartupCheckPending();
void Close();
lv_obj_t* ActiveWindow();
bool HandleKey(int key);
}
