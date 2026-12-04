#pragma once
#include <filesystem>
class UI;
class SdlSimulator;
void CheckCanvasContextMenu(UI& editor, SdlSimulator& simulator, const std::filesystem::path& capture = {});
