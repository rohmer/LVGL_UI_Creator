# LVGL UI Creator 0.9.6.2

## Automatic Corpus Workbench installation

- The Windows setup now contains the matching self-contained Corpus Workbench
  setup and installs it automatically, including during unattended installation.
  No additional download or separate installer run is required.
- Workbench is shared with ESP-OS at `%LOCALAPPDATA%\Programs\CorpusWorkbench`.
  Creator updates preserve corpus files; removing Creator leaves Workbench
  installed. Workbench has its own uninstall entry.
- A Workbench installation failure stops setup before replacing Creator. Release
  builds require a matching, checksum-verified child setup and producer manifest.
- Windows releases require 64-bit Windows because Workbench is currently x64.
  The optional x86 Creator payload remains usable on a 64-bit Windows host.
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
