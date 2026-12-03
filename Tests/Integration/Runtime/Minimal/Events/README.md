# Minimal device event callbacks

This fixture generates a real self-contained device component with only
button, label, textarea and flex enabled. It compiles the public event catalog
with the existing embedded/minimal flags and checks that rich editor labels,
descriptions and categories are omitted.

The embedded project deliberately contains invalid C/C++ authoring bodies. A
native host resolver handles the saved callback names; the runtime never
interprets or retains those bodies in private widget event metadata. The
consumer checks callback order, typed variable updates, disabled/unresolved
handlers, native Text box Entry insertion/key/Ready routing, outer-widget self
actions, rendering, repeated cleanup and immutable input bytes.

`CheckPlan.py` verifies the generated source list and feature closure, including
the absence of keyboard/prediction, chart, dropdown, checkbox, image, QR and XML
implementations. `Verify.cmake` automates generation/build/CTest when passed
`SOURCE_ROOT`, `BINARY_DIR` and `PYTHON`; optional parent generator/toolchain and
emulator settings support native and cross-compiled test profiles.
