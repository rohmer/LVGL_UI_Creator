# ESP-OS persistent settings

PanelForge Studio can connect widget data to the typed `persistent_settings`
module in ESP-OS. The project stores the connection; firmware supplies the
settings store at runtime.

## Configure a widget

1. Select a text field, slider, switch, dropdown, or another widget with data.
2. Expand **ESP-OS persistent setting** in its properties.
3. Enable **Connect to persistent storage** and select the widget data property.
4. Enter the exact **Setting key**, select **Default**, **NVS**, or **FAT**, and
   choose the value type used by the firmware.
5. Choose **Load and save**, **Load only**, or **Save only** where supported.
6. Choose the save policy and click **Connect setting**.

Keys are logical UTF-8 setting names of 1–63 bytes, with no control characters.
They are not NVS namespace names or snapshot filenames. Default chooses the
store configured by ESP-OS; explicitly selecting NVS or FAT uses that store.

Widgets connected to the same store and key share a project variable, including
widgets on other screens. Their value type and save policy must agree. The
Variables tab also shows this shared variable. Removing one widget's connection
preserves the other connections. Authored defaults remain available when a key
does not exist; opening a screen never writes a missing default to storage.

**When editing finishes** saves text after Enter or focus loss and saves a
slider/arc after release. Choices and toggles save after their selection changes.
**After a short delay** batches changes using the configured idle delay.
**Manual commit** leaves changes pending until firmware explicitly commits.
Programmatic variable changes are staged; call the commit API when appropriate.

The editor and its simulator use authored values without accessing ESP-OS
storage. The connection is preserved in JSON, Protobuf, XML and generated C.
MicroPython export currently reports that ESP-OS persistent settings require C
export; it does not silently remove these connections.

## Generated C integration

Exports that use persistent settings include `lvgl_persistent_settings.h` and
the optional `lvgl_persistent_settings_espos.hpp` adapter. The generated UI is C;
the ESP-OS integration caller must be compiled as C++20 and require the ESP-OS
`espos_persistent_settings` component.

```cpp
#include "ui.h"
#include "lvgl_persistent_settings_espos.hpp"

static lvgl::persistent_settings::EspOsProvider settings;

// Run on the LVGL thread, after the ESP-OS persistent.settings.ready event.
if (!ui_init() || !ui_set_settings_provider(settings.provider(), &settings)) {
    // Report ui_settings_error() through the application's error handling.
}

// For manual saves or before orderly UI shutdown:
if (!ui_commit_settings()) {
    // Keep the UI/provider alive and retry; pending changes are retained.
}
```

`ui_refresh_settings()` reads external store changes into connected widgets.
`ui_settings_pending_count()` reports pending keys. Failed reads block writes
for that setting until a successful refresh, protecting incompatible stored
data. Failed writes or commits remain pending for retry. Missing defaults are
not saved until an actual change occurs.

## Protobuf/XML runtime integration

Use the same adapter with the display library:

```cpp
#include "lvgl_runtime.h"
#include "lvgl_persistent_settings_espos.hpp"

static lvgl::persistent_settings::EspOsProvider settings;

// runtime has already loaded the exported project; the settings module is ready.
if (!lvgl_runtime_set_settings_provider(runtime, settings.provider(), &settings)) {
    // Inspect lvgl_runtime_error(runtime).
}

// Flush manual or pending changes before shutdown.
bool saved = lvgl_runtime_commit_settings(runtime);
```

Use `lvgl_runtime_refresh_settings()` to load external changes and
`lvgl_runtime_settings_pending_count()` to inspect pending edits. Refresh keeps
pending edits. Runtime destruction does not implicitly perform storage I/O.

All provider and UI operations run on the LVGL thread. Marshal changes from
other firmware tasks to that thread. Keep the provider object alive until it is
detached or the UI is destroyed. The adapter borrows configured ESP-OS stores;
it does not initialize, format, or own them, and reacquires the selected store
on each operation. Stop UI access before the ESP-OS settings module shuts down.

## Types and limits

Supported settings are string, signed/unsigned 64-bit integer, finite double,
boolean, date, time, timestamp and duration. Dates use `YYYY-MM-DD`; times use
`HH:MM:SS`. Timestamp and duration values use signed milliseconds. Partial date
or time edits remain editable; an invalid final value fails the save and stays
pending without changing the persisted value.

The existing project integer transport uses signed 64-bit values. An unsigned
setting binding therefore accepts 0–`INT64_MAX`; a larger stored value produces
an error and is protected from overwrite. Widget-specific limits still apply,
such as a slider's minimum and maximum. Boolean bindings use checked state;
date pickers use date values rather than their displayed captions.

The adapter stages writes using `WriteMode::Deferred` and commits each changed
store as a batch. ESP-OS enforces its configured key, string, entry and snapshot
limits. Applications should surface save errors and retry when storage becomes
available. A portable application can instead implement the callbacks in
`lvgl_persistent_settings.h` for its own storage backend.
