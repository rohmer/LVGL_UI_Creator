# Widget events and code

Select a widget, expand **Events** in Properties, and choose **Edit events and
code...**. The same editor is available from **Edit > Edit widget events...**.
Every authored widget has the Events section, including labels, images,
containers and advanced controls.

The **Widget** selector changes the source without closing the editor. The left
pane lists its bindings in execution order. The detail pane shows only the
fields needed by the selected behavior. Use **Find an event** to search event
names or groups such as Pointer, Text, Focus or Gesture. Choices match the
widget and the project's LVGL runtime target. A stored event remains visible
when changing targets so it can be reviewed rather than silently removed.

## Add code

1. Choose **Add event code**.
2. Select **When**, for example **Pointer / Clicked** on a button or **Value /
   Value changed** on a slider.
3. Choose **Run C/C++ code**, enter the function name and source language, and
   write its body in **Code body**.
4. Choose **Apply changes**.

The editor provides a unique suggested name and a monospaced code field. Enter
inserts a newline; Tab inserts four spaces. Standard select-all, copy, cut and
paste operate on the focused field. Ctrl+Z/Ctrl+Y undo and redo unapplied draft
edits. Applying bindings creates a normal project undo step. Ctrl+S applies
valid drafts before saving the project.

The generated signature is:

```c
void on_start_clicked(lv_event_t *event)
```

Write the body, not a second function definition:

```c
lv_obj_t *widget = (lv_obj_t *)lv_event_get_target(event);
lv_obj_set_style_bg_color(widget, lv_color_hex(0x2563eb), LV_PART_MAIN);
```

Inline bodies have `ui.h` and LVGL declarations available. Use C++ for bodies
that need C++17 language features. For application headers, hardware access or
larger source files, choose **Call application function** and implement the
callback in an application-owned `.c` or `.cpp` file that includes the generated
`ui_events.h`.

```c
#include "ui_events.h"

void on_start_clicked(lv_event_t *event)
{
    /* Call your application's services here. */
    (void)event;
}
```

Function names are portable C/C++ identifiers. Deliberately reuse a name to
share one callback between widgets or events. Reused inline definitions must
have identical language and body; conflicting definitions are reported before
export. Bindings, source language and bodies travel with the project through
JSON, Protobuf and XML.

## Runtime and preview

**Run (F6)** executes built-in actions and traces native callback requests with
their handler and source widget. It does not interpret or compile the C/C++
body. Native bodies execute in the compiled C/C++ export. Applications that
load Protobuf or XML register their native event handler with the display
runtime instead; the event data stays portable without embedding executable
machine code in a design file.

MicroPython exports reject active native C/C++ callbacks. Disable those bindings
and attach Python callbacks in your application module; disabled bindings stay
in the saved project and are omitted from the MicroPython runtime. Its authored
built-in actions support Clicked, Value changed and Ready / Enter; attach other
events in Python.

Pointer events need **Accept pointer input on this widget**. The editor shows
that control beside pointer bindings, which is useful for labels, images and
containers that normally ignore clicks. It does not enable a deliberately
disabled widget. Input, focus and ready events on an advanced Value spinner are
routed through its editable Entry; the outer frame's pointer setting remains
unchanged.

Advanced drawing and deletion events accept code callbacks. Their descriptions
explain their native context and restrictions. Keep drawing callbacks fast and
avoid changing the widget tree during drawing. Native event names that require
a newer LVGL version are omitted from the choices for older export targets.

## Manage bindings

**Binding enabled** temporarily turns a binding off. **Move up** and **Move
down** control execution order. **Remove binding** removes it from the draft;
Apply saves the removal. Built-in actions remain available through **Add
action** for navigation, variables, show/hide/toggle and text validation.
Optional variable conditions determine when a binding runs.

Switching widgets retains their unapplied drafts. Apply commits the valid
drafts; **Discard changes** discards unapplied drafts. The close button and
Escape keep the editor open when changes need attention. Save, Run, exports
and document-changing commands apply valid drafts first; invalid function
names or other errors stay visible so work is not silently lost.
