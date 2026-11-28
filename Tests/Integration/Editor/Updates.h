#pragma once
#include <filesystem>
class UI;
class SdlSimulator;
void CheckUpdatesEditor(UI& editor, SdlSimulator& simulator, const std::filesystem::path& output);
