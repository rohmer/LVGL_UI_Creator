"""Exercise a compact Clock export on the real upstream LVGL MicroPython binding.

The binding must expose its public binary-font loader and enable FS_MEMFS; see
the exported clock_font_binding.h and README. Run with the generated compact
clock directory as argv[1]. No board or SDL window is needed.
"""
import gc
import json
import sys
import lvgl as lv

root = sys.argv[1].rstrip("/")
sys.path.insert(0, root)
import uicreator_lvgl

initialize = getattr(lv, "init", None)
if initialize:
    initialize()
assert hasattr(lv, "binfont_create_from_buffer"), "Expose clock_font_binding.h when generating the binding"
assert hasattr(lv, "binfont_destroy")
display = lv.display_create(320, 240)
display.set_color_format(lv.COLOR_FORMAT.RGB565)
pixels = bytearray(320 * 8 * 2)
display.set_buffers(pixels, None, len(pixels), lv.DISPLAY_RENDER_MODE.PARTIAL)
flushes = [0]

def flush(current, area, data):
    flushes[0] += 1
    current.flush_ready()

display.set_flush_cb(flush)
def has_glyph(font, code):
    # The binding exposes this font-struct callback without binding its first
    # C argument; use the explicit font pointer as required by that callback.
    return font.get_glyph_dsc(font, lv.font_glyph_dsc_t(), ord(code), 0)

for lifetime in range(3):
    ui = uicreator_lvgl.UI(root + "/ui.json", root + "/assets").load()
    clock = ui.get_object(0, 7)
    label = ui.get_advanced_part(clock, "Label")
    compact = label.get_style_text_font(0)
    for code in " -0123456789:AMP":
        assert has_glyph(compact, code)
    assert not has_glyph(compact, "Z")
    for use_24_hour, show_date in ((False, False), (True, False), (False, True), (True, True)):
        ui.set_clock_format(clock, use_24_hour, show_date)
        text = ui.get_advanced_value(clock)
        assert bool("\n" in text) == show_date
        assert bool("AM" in text or "PM" in text) != use_24_hour
        gc.collect()
        lv.refr_now(display)
    ui.set_clock_compact_font(clock, False)
    assert has_glyph(label.get_style_text_font(0), "Z")
    ui.set_clock_compact_font(clock, True)
    assert not has_glyph(label.get_style_text_font(0), "Z")
    gc.collect()
    lv.refr_now(display)
    if lifetime == 1:
        clock.delete()
        assert not ui._timers
    ui.deinit()
    assert ui._clock_font is None
    ui.deinit()
    gc.collect()
display.delete()
assert flushes[0] > 0
print(json.dumps({"status": "passed", "hardware": False, "clockGlyphs": 16,
                  "lifetimes": 3, "displayFlushes": flushes[0]}))
