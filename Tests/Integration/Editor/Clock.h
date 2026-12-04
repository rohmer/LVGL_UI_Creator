#pragma once
#include <filesystem>
class UI;
class SdlSimulator;
void CheckClockEditor(UI& editor,SdlSimulator& simulator,const std::filesystem::path& outputDirectory);
