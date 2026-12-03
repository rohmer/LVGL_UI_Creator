# ESPOS Advanced Keyboard

The portable keyboard, prediction engine, layouts, models, tools and legacy
typing-view adapter come from the pinned AdvancedKeyboard dependency at
`third_party/AdvancedKeyboard`. The `AdvancedKeyboard/` component is a thin build
wrapper; the parent `Keyboard` component owns board display/touch startup.
Initialize the dependency from the ESPOS project root before configuring:

```powershell
python tools/setup_advanced_keyboard.py --project-root . --kind espos --init
```

`advanced-keyboard.lock.json` pins the source revision. Configuration never
downloads or changes the dependency. Make portable fixes in the AdvancedKeyboard
repository, then deliberately update the lock for both consuming projects.

## Build and model selection

Enable `lvgl.enabled: true` in `espos.yaml` for the on-device UI. A headless
configuration still builds `ngram_trie` without LVGL or the UI fonts. The
14 layouts are en-US, es-ES, fr-FR, de-DE, it-IT, pt-PT, el-GR, zh-CN, ar-SA,
hi-IN, bn-BD, id-ID, ur-PK, and ru-RU.

The language dropdown chooses the layout and a compiled matching prediction
model. The adjacent trie dropdown lists the sizes actually included in this
firmware and a None option. Arabic and Urdu enable RTL by default; the checkbox
can override this. Enter commits and dismisses the keyboard; X dismisses it.
Selecting a bound textarea reopens the keyboard and keeps that field visible.

Creator projects can enable **Support multiple languages** under the project
Advanced Keyboard settings, select the supported languages and choose a trie
for each. When at least two are enabled, a square globe key beside the space bar opens
their list. Selecting a language changes its layout, prediction trie and text
direction while preserving the active text field, text and cursor. Switching
does not change the project's authored default language. Exported C and the
protobuf/XML runtimes include all selected models; only the active model's
prediction workspace is allocated. Numeric mode hides the language key and
keeps its original twelve keys; returning to a text field restores the globe.

Direct integrations can pass `lv_advanced_keyboard_language_profile_t` entries
to `lv_advanced_keyboard_set_language_profiles`. Profile descriptors are copied;
custom model/index bytes must remain alive until the profiles are replaced or
the keyboard is deleted. A single profile omits the language key. See the pinned
dependency's `src/README.md` for the public API and examples.

The **Highlight misspelled words** checkbox marks words absent from the selected
trie with a red squiggly underline. It is off by default, requires a prediction
trie and is suppressed for password and numeric fields. Tap a misspelled word,
place the cursor within it, then tap a suggestion to replace the whole word.
This works in externally bound fields as well as the demo editor.

Autocorrect defaults to **90%** confidence. A qualifying top correction appears
in bold; pressing Space accepts it. Configure a different threshold through
`lv_advanced_keyboard_set_autocorrect_threshold(keyboard, 0.90)`. The spellcheck
checkbox is independent of whether automatic correction is enabled.

Every target independently supports unrestricted **Alpha Numeric** (default),
**Upper case**, **Lower case** and **Numeric** input. Configure fields with
`lv_advanced_keyboard_set_textarea_input_mode(field, mode)` and the constants
`LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC`, `_UPPERCASE`, `_LOWERCASE`, `_NUMERIC`.
The keyboard follows the active field immediately. Case conversion preserves
Unicode accents and scripts and applies to physical typing, paste, suggestions,
autocorrect and programmatic edits. Existing accepted-character/length limits
still apply. Numeric accepts only 0–9 and one decimal point, with a 12-key numeric
pad plus Enter/X controls; prediction/autocorrect/Pinyin are disabled there.
The lightweight `lv_textarea_input_mode.h` helper also works without a keyboard.
Legacy board integrations can use `set_typing_view_input_mode(view, mode)` and
`typing_view_input_mode(view)` for their active editor. A different selected field
retains its own restriction.

The default firmware contains the English 16 KiB corpus model. Choose the model
pairs to compile using the semicolon-separated `ADVANCED_KEYBOARD_MODELS` CMake
cache setting, for example:

```powershell
idf.py -B build-keyboard -D "ADVANCED_KEYBOARD_MODELS=en-US:16;zh-CN:16;el-GR:16" build
```

Use `all` only when the application flash partition is large enough; `none`
includes layouts and Pinyin without bundled prediction models. Available model
pairs and their exact trie/index byte sizes are in
`third_party/AdvancedKeyboard/models/bundled/catalog.json`. A generated `bundled-models.json` build
report records what was linked. The bundled NGTR label describes the model
profile, not its exact flash footprint; both NGTR and NGIX consume flash.

If an NGPK model is installed in the existing `ngram` partition and opened by
`ngram_trie::StartTrieRuntime()`, the default board factory uses it and displays
Partition / custom. Selecting a bundled size replaces that predictor. Immutable
model/index bytes prefer one shared PSRAM copy when available and use mapped
flash otherwise. Every keyboard retains its own inference workspace. The
partition's mapping remains alive until the final borrowing keyboard releases
it, even when the default runtime closes or reloads its own predictor.

For CrowPanel ESP32-P4, retain the existing board sdkconfig defaults and build
with `IDF_TARGET=esp32p4`; the board drivers are separate from the shared core.
The keyboard requires LVGL logical bidi (`CONFIG_LV_USE_BIDI=y`) and disabled
`CONFIG_LV_USE_ARABIC_PERSIAN_CHARS` to retain logical Unicode in textareas.
Existing sdkconfig values override appended defaults. See
`third_party/AdvancedKeyboard/src/KeyboardScriptFonts.md` for font licensing and script limits.

## LVGL draw-buffer placement

`lvgl.draw_buffers_in_psram: false` (the default) allocates LVGL's partial draw
buffers in internal RAM. Set it to `true` to require PSRAM for both buffers when
double buffering is selected. Allocation uses Grasp with 64-byte alignment;
neither choice falls back to the other memory region. Startup returns
`ESP_ERR_NO_MEM` and logs the requested count, size and region if allocation
fails. PSRAM must be present and initialized in the board's ESP-IDF settings.

The CrowPanel S3, CrowPanel P4 and QEMU ports copy these draw buffers
synchronously with the CPU into a separate framebuffer before releasing them
to LVGL. They do not request DMA capability for CPU staging data. Panel
framebuffers, S3 internal DMA bounce buffers, rotation scratch and the QEMU
mapped framebuffer have independent placement requirements.
PSRAM draw buffers save internal RAM, but compete for PSRAM bandwidth with the
S3 RGB scanout. Espressif describes this tradeoff in its
[RGB bounce-buffer documentation](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32s3/api-reference/peripherals/lcd/rgb_lcd.html#bounce-buffer-with-single-psram-frame-buffer).
The P4 port keeps the DPI driver's synchronous CPU copy; enabling DMA2D would
require completion and cache handling as described in the
[ESP-IDF MIPI DSI guide](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32p4/api-reference/peripherals/lcd/dsi_lcd.html).

P4 hardware scanout uses the ESP-OS [caller-buffer DPI API](../docs/p4-framebuffer.md).
Grasp owns its DMA-capable PSRAM framebuffer; the scoped driver borrows it until
successful panel deletion. Failed teardown retains the panel, DSI bus, command
interface and power resources for a later retry. The port preserves the
EK79007 controller initialization and panel timings. It supports one active
display and requires the audited ESP-IDF 6.1.1 ABI.

The CrowPanel Advance 7 S3's full 800×480 RGB565 framebuffer (768,000 bytes) is
owned by Grasp in required DMA-accessible PSRAM, independently of the partial
draw-buffer setting. It is zeroed before ESP-IDF borrows it through the public
`esp_lcd_rgb_panel_config_t::user_fbs` interface. The 64-byte aligned Grasp
request retains DMA capability, and the SDK heap allocator strengthens its
alignment for cache/MSPI requirements. ESP-IDF continues to own the internal
DMA bounce buffers, descriptors and scanout hardware. Startup failures and
normal shutdown delete the SDK panel before freeing the framebuffer. If panel
deletion fails, the allocation remains pinned and a clear error is logged so
live hardware cannot access freed memory. Allocation requests appear in Grasp's
advanced diagnostics when enabled. See the SDK's
[custom framebuffer ownership contract](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32s3/api-reference/peripherals/lcd/rgb_lcd.html#user-custom-frame-buffer).

Custom board callbacks own buffer setup. Include
`espos_keyboard/detail/DisplayDrawBuffer.h`, add `grasp` to that component's
dependencies, and allocate each CPU staging buffer with
`grasp::allocate(espos::keyboard::detail::cpu_draw_buffer_request(bytes))`.
The helper reads generated `ESPOS_LVGL_DRAW_BUFFERS_IN_PSRAM`, defaulting to 0
for older configurations. Check every allocation and return `ESP_ERR_NO_MEM`
with a useful log rather than silently switching regions. A custom flush that
reads pixels directly by DMA must retain that peripheral's DMA capability,
alignment, cache synchronization and completion requirements. If it cannot
read PSRAM directly, copy into a separate internal DMA transfer buffer;
release the LVGL buffer only when the flush has finished consuming it. See
[LVGL's display setup contract](https://docs.lvgl.io/9.3/details/main-modules/display/setup.html).

Native placement/failure tests are in `tests/display_buffers`.

## Project-wide keyboard from UI Creator

In LVGL UI Creator, select **Project** above **Screens**, then enable
**Advanced Keyboard** in the Properties panel. Language, prediction trie,
spellcheck, autocorrect confidence, right-to-left display and appearance are configured once for the
whole project. Individual text fields retain their input-mode restrictions.

The editor does not add a visible keyboard to the design or widget palette.
Run (F6), generated C and the protobuf/XML display runtimes create a hidden
keyboard for each screen, bind that screen's text fields, and open it when a
field is selected. Enter or X dismisses it; selecting a field reopens it.
Selected custom models are embedded and shared. Disabled project keyboards
are omitted from runtime exports along with their unused model assets.

Export or regenerate the application's UI to use these options on ESPOS. The
generated code uses the existing pinned portable keyboard API; no Creator
inspector code or separate keyboard implementation belongs in this project.
These authoring options do not replace the language/model controls of an
independently created legacy ESPOS typing view described below.

## Bind externally owned fields

New integrations can use the portable C facade directly. The same object can
watch multiple textareas, with no owned textbox or board dependencies:

```cpp
#include "lv_advanced_keyboard.h"
#include "espos_keyboard/BundledModels.h"

auto* keyboard = lv_advanced_keyboard_create(screen);
lv_obj_set_size(keyboard, LV_PCT(100), 260);
lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
lv_advanced_keyboard_bind_textarea(keyboard, first_field);
lv_advanced_keyboard_bind_textarea(keyboard, second_field);
lv_advanced_keyboard_set_language(keyboard, "zh-CN");
espos::keyboard::bundled::Apply(keyboard, "zh-CN", 16);
lv_advanced_keyboard_set_autocorrect(keyboard, true);
lv_advanced_keyboard_set_autocorrect_threshold(keyboard, 0.90);
lv_advanced_keyboard_set_spellcheck(keyboard, true);
```

Run these calls on the LVGL thread. Textareas and custom lookup contexts are
borrowed. Explicit custom predictors remain caller-owned; destroy them after
detaching. `bundled::Apply` owns its predictor until replaced, cleared or the
keyboard is deleted. Mandarin Pinyin composition works independently of the trie.

## On-device Wi-Fi setup

Full builds with Wi-Fi and LVGL use the same display task for boot progress and
Wi-Fi provisioning. If a saved network cannot connect, the setup screen lists
available networks with signal strength and security. Select a network, enter
its password with the shared Advanced Keyboard, and select **Connect**. **Other
network** supports hidden SSIDs; **Scan again** refreshes the bounded network
list. Passwords are masked, with an explicit **Show** toggle, and keyboard
prediction/autocorrect are disabled for network names and passwords.

The network backend performs scans, association and credential storage away from
the LVGL task. Only a successful connection saves credentials. Errors remain on
screen for retry; success removes the setup overlay and lets startup continue
to the authored UI or default application without restarting. The boot overlay
stays below setup, including the keyboard's Unicode variant popup. UI allocation
failures latch `wifi_setup_status()` so startup fails visibly instead of waiting
for an invisible form. Headless builds retain the browser setup portal; QEMU's
Wi-Fi-disabled build does not create this screen.

`espos_keyboard/WifiSetup.h` defines the bounded, copied snapshot and prompt
backend callbacks. Backend/context storage has process lifetime. Configure it
from the serialized networking lifecycle; only the display task calls
`poll_wifi_setup()` and `close_wifi_setup()`.

Actual LVGL and shared-keyboard tests/bitmap previews are documented in
`tests/startup/ui/wifi_screen/README.md`.

## Legacy board API

`#include "espos_keyboard/TypingView.h"` remains source compatible for consumers
of the `Keyboard` component. Existing factories create an owned textarea plus
language, trie-size, RTL, spellcheck and optional orientation controls. Access the portable
C facade with `typing_view_advanced_keyboard(view)` to bind more textareas or use
other advanced settings; `set_typing_view_editor(view, field)` switches targets.
The raw layout-level `create_en_us_keyboard` API is still available.

The canonical low-level typing view lives in `espos::keyboard::view` and is
declared by `espos_keyboard/AdvancedTypingView.h`. The legacy public functions
remain in `espos::keyboard`, avoiding collisions or duplicate implementations
when the Creator core and ESPOS adapter are linked together.
