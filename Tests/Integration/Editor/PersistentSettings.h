#pragma once
#include <filesystem>
class UI;
class SdlSimulator;
void CheckPersistentSettingsEditor(UI& editor,SdlSimulator& simulator,const std::filesystem::path& outputDirectory);
