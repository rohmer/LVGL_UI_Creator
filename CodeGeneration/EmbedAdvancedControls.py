"""Embed the maintained native advanced controls for offline C exports."""
from pathlib import Path
import sys

source, destination = map(Path, sys.argv[1:])
lines = ["#pragma once", "#include <string>", "namespace CGeneration {"]
for name, resource in (("AdvancedControlsSource", source),
                       ("ClockFontSource", source.with_name("ClockFont.h"))):
    content = resource.read_text(encoding="utf-8-sig")
    lines += ["inline std::string " + name + "() {", "std::string result;"]
    while content:
        end = min(len(content), 8000)
        if end < len(content):
            boundary = content.rfind("\n", 0, end)
            if boundary > 0:
                end = boundary + 1
        piece, content = content[:end], content[end:]
        assert ')UIADV_RESOURCE"' not in piece
        lines.append('result += R"UIADV_RESOURCE(' + piece + ')UIADV_RESOURCE";')
    lines += ["return result;", "}"]
binary = source.with_name("ClockFont.bin").read_bytes()
lines += ["inline std::string ClockFontBinarySource() {", "static const unsigned char bytes[] = {"]
for offset in range(0, len(binary), 24):
    lines.append(",".join("0x%02x" % byte for byte in binary[offset:offset + 24]) + ",")
lines += ["};", "return std::string(reinterpret_cast<const char*>(bytes), sizeof bytes);", "}", "}"]
result = "\n".join(lines) + "\n"
destination.parent.mkdir(parents=True, exist_ok=True)
if not destination.exists() or destination.read_text(encoding="utf-8") != result:
    destination.write_text(result, encoding="utf-8", newline="\n")
