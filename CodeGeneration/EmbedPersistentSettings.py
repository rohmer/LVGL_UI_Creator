"""Bundle the portable settings ABI and optional ESP-OS bridge for offline exports."""
from pathlib import Path
import sys

root, destination = map(Path, sys.argv[1:])
files = {
    "lvgl_persistent_settings.h": root / "include/lvgl_persistent_settings.h",
    "lvgl_persistent_settings_espos.hpp": root / "esp32/include/lvgl_persistent_settings_espos.hpp",
}
lines = ["#pragma once", "#include <map>", "#include <string>", "namespace CGeneration {",
         "inline std::map<std::string,std::string> PersistentSettingsSources() {",
         "std::map<std::string,std::string> result;"]
for name, path in files.items():
    content = path.read_text(encoding="utf-8-sig")
    lines.append('result["' + name + '"] = "";')
    while content:
        end = min(len(content), 8000)
        if end < len(content):
            boundary = content.rfind("\n", 0, end)
            if boundary > 0:
                end = boundary + 1
        piece, content = content[:end], content[end:]
        assert ')UISET_RESOURCE"' not in piece
        lines.append('result["' + name + '"] += R"UISET_RESOURCE(' + piece + ')UISET_RESOURCE";')
lines += ["return result;", "}", "}"]
result = "\n".join(lines) + "\n"
destination.parent.mkdir(parents=True, exist_ok=True)
if not destination.exists() or destination.read_text(encoding="utf-8") != result:
    destination.write_text(result, encoding="utf-8", newline="\n")
