# PanelForge Studio 1.0.2

## Persistent settings

- Connect widget data to ESP-OS persistent settings from the properties panel.
  Choose the setting key, store, value type, load/save direction and save policy.
  Widgets using the same store and key share a project variable across screens.
- Preserve connections in JSON, Protobuf, XML and generated C. Provide a typed
  runtime API and an optional ESP-OS C++ adapter, with delayed/manual commits,
  pending-write retries and protection against overwriting unreadable settings.
- Keep storage access in firmware; the editor and F6 use authored values.
  MicroPython export reports persistent-setting connections as requiring C export.

## Clock and fonts

- Add a Clock widget with 12/24-hour time, optional date and a 30-second refresh.
  It uses the device's configured local clock and timezone.
- Use the current font by default for all widgets and expose an optional Font
  property. Offer a compact Clock font and include its data only when selected.
- Count the fonts actually used in Screen Memory, share font totals within a
  screen, and show the widget/font breakdown in the memory tooltip.
- Rename the custom Text box to Value spinner and fix deletion while its internal
  entry has focus. Existing projects retain their compatible serialized widget.

## Canvas editing

- Dock dropped widgets into containers, including Window content areas, so they
  move together. Add Undock actions that preserve the visible widget position.
  Preserve nested/group placement, scrolling and undo/redo through save/load.
- Add a canvas right-click menu with Align and Distribute flyouts and a conditional
  Undock action. Keep group selection and disable unavailable layout commands.
- Add Edit > Cut, Copy and Paste with Ctrl+X/C/V for widgets and subtrees. Assign
  fresh names/IDs, preserve internal actions and bindings, and transfer referenced
  fonts, images and tries between projects without resource-ID collisions.
- Preserve normal text clipboard behavior in text fields. A failed clipboard write
  leaves a cut selection intact; widget clipboard operations support undo/redo.

## Project files and compatibility

- Use native system dialogs for project Open and Save As, including Windows
  filters, default JSON extension and overwrite confirmation. Open JSON,
  Protobuf and XML projects through Unicode paths; cancellation preserves edits.
- Fix Window internal geometry and scrolled-container restoration so docking,
  project reload and undo/redo retain authored layout.
- Extend regression coverage for persistent settings, Clock/font memory, generated
  LVGL code, minimal runtimes, docking, canvas menus, native dialogs and clipboard.
- Make private generated-C helpers inline so small exports, including Clock-only
  screens, compile cleanly with strict unused-function warnings enabled.

# PanelForge Studio 1.0.1

## Widget properties

- Add the LED On checkbox and keep it synchronized with brightness.
- Add Curve and Stacked chart types, named axis choices, and correct chart
  type conversion for older LVGL targets.
- Add named image fit and blending choices, Table cell merge/crop controls,
  Gauge/Scale image needles with editable pivots, Label inline text colors,
  and Spinbox initial digit selection.
- Add a structured Line point editor and draggable canvas points, including
  percentage coordinates, Y inversion, undo/redo and Escape cancellation.
- Preserve the new settings through project save/load, Protobuf/XML runtimes,
  generated C and supported MicroPython exports. Reject unsupported target
  combinations before replacing existing export files.

## Canvas resizing

- Enable edge and corner resizing for all 38 authored widget families, with
  horizontal, vertical and diagonal mouse cursors and selection handles.
- Scale a Line's pixel points when resizing its frame, retain percentage
  points, and keep individual vertex editing available.
- Preserve thin widget dimensions, zoomed/nested geometry, layout positioning,
  locked widget geometry, single-step undo/redo and Escape cancellation.
- Keep design resizing isolated from modal dialogs and F6 runtime interaction.

## Installers and verification

- Rebuild Windows x64/x86, Linux x64/ARM64 and macOS Intel/Apple Silicon
  installers with current device SDKs and matching Windows Corpus Workbench
  setups, including Keyboard Simulator.
- Verify widget properties, editable format roundtrips, generated C,
  MicroPython, runtime compatibility and canvas editing. Generated C checks
  cover LVGL 9.6, 9.5, 9.3, 9.2, 9.1 and 8.3; ARM64 execution uses QEMU.
- Keep release downloads installer-only. Build logs, checksums, manifests and
  verification reports remain in the local release evidence.

# PanelForge Studio 1.0.0

## PanelForge Studio

- Rename LVGL UI Creator to PanelForge Studio and move the repository to
  https://github.com/rohmer/PanelForge-Studio while retaining its history and
  existing releases. Publish matching PanelForge-Studio installers.
- Update application titles, installer branding, documentation, Figma plugin
  labels and update discovery. Keep project formats, runtime APIs and saved
  settings compatible; Corpus Workbench and AdvancedKeyboard keep their names.
- For the first upgrade from LVGL UI Creator, download the new installer
  manually; older clients validate the former repository URL. PanelForge's
  updater supports current and legacy release-package names.

## Widget events and native code

- Add an Events section to every authored widget and an Edit > Edit widget
  events command, with searchable event choices matched to each widget and LVGL
  target, ordered bindings, conditions and enable/disable controls.
- Write C or C++ callback bodies in a monospaced editor or call an
  application-owned function. Protect unapplied drafts through widget/screen
  changes, variable renaming, undo/redo, saves and exports.
- Preserve code, callback names and language settings in JSON, Protobuf and XML.
  Generate ui_events.h and separate C/C++ source files, validate conflicting
  definitions before writing, and enable C++ only when a body requires it.
- Trace native callback requests in F6; compiled exports execute native code.
  Protobuf/XML applications can resolve saved callback names through the core,
  window and Linux/Raspberry Pi board runtime APIs.
- Route advanced Text box editing events through its Entry while preserving
  authored widget targets. Handle source deletion, callback exceptions,
  reentrant navigation, deferred runtime destruction and reload error recovery.
- Keep generated device widget closures minimal and discard authoring bodies
  from private runtime metadata. MicroPython exports explicitly report active
  native handlers instead of silently omitting them.

## Multilingual Advanced Keyboard

- Enable multiple project languages and choose each language's keyboard and
  trie. Switch repeatedly from the square globe key beside the space bar;
  changing a language loads its matching layout, model and text direction.
- Give the space bar the remaining row width and keep the numeric keyboard's
  original numeric/delete layout without a language key.
- Bundle all configured language/trie profiles in generated projects and
  portable device toolkits, using the shared AdvancedKeyboard dependency.
- Preserve the keyboard's spell checking, selected-word replacement,
  90% default autocorrect threshold and confident suggestion behavior.
- Allow Windows preview/display projects to share design files safely.

## Installers and verification

- Publish separate Creator installers for Windows x64/x86, Linux x64/ARM64
  (64-bit Raspberry Pi), and macOS Intel/Apple Silicon, plus matching Windows
  Corpus Workbench setups with Keyboard Simulator.
- Include current device SDKs, the Events guide and the pinned shared keyboard.
  Creator's Windows installers automatically install the matching Workbench.
- Validate native exports against LVGL 9.6, 9.5, 9.3, 9.2, 9.1 and 8.3, editable
  format roundtrips, runtime callbacks, editor workflows and minimal device
  consumers. Linux ARM64 execution checks use QEMU. macOS packages use ad-hoc
  application signatures; installer PKGs are unsigned and not notarized.

# LVGL UI Creator 0.9.6.3

- Bundle 36 current radix NGTR v4 models and their NGIX v2 indexes: nine
  languages, including Portuguese, at 16, 64, 256 and 4096 KiB. Preserve the
  supplied bytes, trained scores, hashes and recorded generation settings.
- Support all four sizes in keyboard settings and project serialization.
- Include Corpus Workbench 0.9.6.3 with saved batch recipes, persistent count
  caches, application branding and a 2,735,326-form Portuguese vocabulary.
- Retain the shared keyboard spelling highlights, cursor-word replacement and
  configurable autocorrect confidence from the current dependency.
- Rebuild Windows x64/x86 and Linux x64/ARM64 installers with the current native
  tools and device SDKs. Windows parents install their matching Workbench setup
  automatically; Linux packages contain the native corpus/model tools.
- Keep release downloads installer-only. SDKs, licenses and tool runtimes are
  inside the applications; checksums, build logs and validation reports remain
  separate build evidence.

# LVGL UI Creator 0.9.6.2

## Property inspector and export completion

- Add the missing LVGL style, layout, scrolling, flag and initial-state controls,
  including part/state selectors, inheritance/reset, and native widget options.
- Fix Button Toggle updates and expose range/orientation, scale sections and
  labels, calendar headers, label limits, and optional text-area/dropdown data.
- Preserve the properties through project save/load, Protobuf/XML runtime
  loading, generated C and MicroPython exports. Unsupported older LVGL targets
  report unsupported properties explicitly.
- Add editor, round-trip, generated-C, runtime and MicroPython regressions.
- Rebuild the desktop installers and their embedded device SDKs from the same
  recorded source and locked keyboard dependency.
- Supply architecture-matched Windows x86/x64 Corpus Workbench installers,
  Linux x64/ARM64 DEBs, and native Intel/Apple Silicon macOS PKGs. Mac apps use
  ad-hoc signatures; their PKGs are unsigned and are not notarized.
- Prefer native installers in **Help > Check for Update**, retaining archive
  fallback for older releases. Public release binaries contain installers;
  portable payloads, SDK archives and audit reports remain in build outputs or
  inside the installed applications.

## Automatic Corpus Workbench installation

- The Windows setup now contains the matching self-contained Corpus Workbench
  setup and installs it automatically, including during unattended installation.
  No additional download or separate installer run is required.
- Workbench is shared with ESP-OS at `%LOCALAPPDATA%\Programs\CorpusWorkbench`.
  Creator updates preserve corpus files; removing Creator leaves Workbench
  installed. Workbench has its own uninstall entry.
- A Workbench installation failure stops setup before replacing Creator. Release
  builds require a matching, checksum-verified child setup and producer manifest.
- Windows x86 includes the matching 32-bit Workbench and conversion helpers;
  Windows x64 includes their 64-bit counterparts.
- Installer checks cover isolated clean installation, updates, child failure,
  shared-data preservation and parent uninstall without production settings changes.

# LVGL UI Creator 0.9.6.1

## Trie filtering and installer-only release assets

- Add a checked-by-default **Remove offensive words** option to language-model
  generation. Save the choice with generation settings and use the selected
  language's curated word/phrase list across every n-gram order.
- Reset n-gram context around removals and include the list contents in cache
  identity. Existing tries need regeneration to apply the setting.
- Match the ESP-OS generation interfaces through the shared AdvancedKeyboard
  dependency; bundled data retains its review and attribution notes.
- Collect only built Windows setup EXEs and Linux DEB installers into release
  distribution directories. Checksums and manifests remain in a separate evidence
  directory; portable archives, SDK ZIPs, unpacked payloads and logs are excluded.
- Support a release containing only explicitly selected, available architectures.
  A release version does not imply that every platform has been built or tested.
- Include the self-contained Corpus Workbench Windows x64 installer with every
  release. Collection requires the matching versioned setup and verifies its
  executable header and checksum; it cannot silently omit the corpus tools.

## Changes retained from 0.9.6

## SquareLine 1.6.3 compatibility fixes

- Accept empty inherited style states that omit their property lists.
- Preserve pixel, percentage, content and flex sizes, percentage positions,
  tiled images, and simplified-theme container spacing without overriding
  authored colors, borders, padding or rounded corners.
- Load aliased fonts from local `assets/fonts/*.fcfg` files and their TTF/OTF
  sources using the native C++ converter. Configured sizes, character ranges,
  symbols and bit depths become portable project font data.
- Decode authored text line breaks while preserving escaped backslashes and
  asset paths. Retain delayed screen links as immediate navigation with a
  warning about timing that needs manual review.
- Add sparse-style, geometry and font-asset regressions, including native
  LVGL layout checks and malformed-input rejection. Validate real-project
  import through `.spj`, `.sll` and folder inputs and compile/run exported C.

Animations and custom code still require review. MicroPython exports with
custom bitmap fonts require a compatible native font-binding extension.

## SquareLine Studio project import

- **File > Import SquareLine project...** imports SquareLine Studio 1.5/1.6
  projects as editable Creator screens. Choose a `.spj`, `.sll`, JSON project,
  or a project folder, keeping companion metadata, themes and assets together.
- **Load and review** runs conversion in the background and shows screen,
  object, image and font counts with notes about unsupported features.
- Add imported screens to the current project or explicitly replace it.
  Imports preserve existing content when appending, remap colliding resources
  and cross-screen references, and apply as one undoable edit.
- Converts supported widget properties, hierarchy, layouts, style parts/states,
  images, built-in/portable fonts, navigation and supported variable actions.
  Image catalog links survive saving and undo/redo. Custom callback code,
  animations, theme overrides and other unavailable features are reported for
  manual review; project scripts are never executed.
- Editable source paths, native file/folder selection, cancellation and stale
  review detection protect the current document during conversion.
- The File command has a matching icon and is available through command search.
  The packaged SquareLine guide explains input files and conversion limits.

## Build and compatibility fixes

- Corrected older-LVGL export fixtures and LVGL 8.3 current-event-target support.
- Fixed checkout line endings for embedded MicroPython source, font-license
  integrity checks and keyboard project synchronization.
- Updated serialization coverage for the five advanced controls and native
  macOS memory sampling in the language-model benchmark tools.
- Updated product, installer and device SDK version metadata to 0.9.6, including
  the updater test's future-release fixture.
- Gave the complete editor tests bounded Windows Debug time budgets for slower
  hosted x86 runners, preserving all checks and the existing Release limits.

## Packages and validation

Application, installer, package, companion-tool and runtime SDK metadata use
**0.9.6**. Packages cover Windows x64/x86, Linux x64/Raspberry Pi ARM64, and
Intel/Apple Silicon macOS, together with the existing device SDKs and Windows
Corpus Workbench/Keyboard Simulator archives.

This maintenance rebuild keeps the published 0.9.6 source tag unchanged.
Release verification manifests identify the newer build commit and artifact
hashes separately from that original tag.

SquareLine tests cover original 1.5/1.6 fixtures, real-project import, assets and
fonts, input limits, resource/reference collisions, native runtime behavior,
JSON/Protobuf/XML/C/MicroPython exports, and editor review/apply/undo/cancellation.
Generated C is also compiled and executed against LVGL.

macOS archives are cross-built and ad-hoc signed. Apple notarization, physical
board testing and a separate 32-bit Windows operating system are not part of
the packaging checks. ARM64 Linux execution checks use QEMU.

Each published package has a SHA256 sidecar. Release manifests and
`validation.json` record the source commit, artifact hashes and completed checks.
Mac architecture manifests support native execution checks of the released apps.
