# Import SquareLine Studio projects

Choose **File > Import SquareLine project...**, or search for **SquareLine** in
the command palette (**Ctrl+Shift+P**).

1. Browse for a `.spj`, `.sll`, or JSON project file, choose its project folder,
   or type the path into the editable field. Keep the original companion
   metadata, `Themes.slt`, and relative asset folders together.
2. Choose **Add screens to current project** to keep the current screens and
   settings, or explicitly select **Replace project** to replace them.
3. Choose **Load and review**. The dialog converts the project in the background
   and lists screen, object, image, and font counts plus conversion warnings.
4. Review the warnings, then choose **Import project**. The complete import is
   one undoable edit. **Ctrl+Z** restores the previous project.

Changing the path, destination, or destination project invalidates the review.
Choose **Load and review** again before importing. A failed or cancelled
conversion leaves the current project unchanged. Closing the dialog or opening
another project safely cancels/discards pending conversion work.

Use the `.spj` or `.sll` file to start the import. `.slp` and `project.info` are
companion settings files and do not contain the screen/widget tree.

The importer reads SquareLine Studio 1.5/1.6 JSON project structures and embeds
supported relative assets into the Creator document. Imported screens remain
editable. Adding screens remaps imported identifiers and resource references,
including event targets between screens, to preserve existing project content.
Empty inherited style states in SquareLine 1.6.3 are accepted. Pixel, percentage,
content and parent-axis flex sizes, together with tiled image alignment, retain
their native LVGL meaning.

Keep `assets/fonts/*.fcfg` and their original TTF/OTF files with the project.
The importer resolves font aliases and converts those fonts to portable data
using the configured size, character ranges, symbols and bit depth. This data
travels with the Creator project and native C, Protobuf and XML exports; no
manual font export is needed. Missing font sources produce a review warning and
use the default font. Custom bitmap fonts in MicroPython require a compatible
native font-binding extension; its exporter reports this requirement.
The review identifies unsupported properties or actions; inspect those warnings
and test the resulting project before exporting it to a device. Project code
and scripts are never executed during import.

Native file and folder selection uses Windows dialogs, macOS dialogs, or Zenity
on Linux. The path field remains usable when a native chooser is unavailable.

The converter accepts at most 256 screens, 50,000 objects, 64 nested widgets,
128 JSON nesting levels, 64 MiB per JSON file, 16 MiB per image, and 64 MiB total
encoded assets. It does not modify the SquareLine source files.

Format mapping follows the [SquareLine project JSON reference](https://github.com/mm-skills/squareline-studio-expert/blob/main/docs/sls_format_reference.md).
The reference describes reverse-engineered 1.5/1.6 layouts; conversion notes
identify assumptions and unsupported features rather than silently discarding
those differences. Custom callback code, animations, theme switching and
unavailable fonts need review. Standard keyboard targets are retained as
metadata where possible; native keyboard binding limitations are reported.
Literal delayed screen-change actions retain their destination as immediate
navigation and report the lost delay for review. Custom timing expressions and
animation code are not executed.
