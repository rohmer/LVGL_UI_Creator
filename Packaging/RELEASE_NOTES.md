# LVGL UI Creator 0.9.5

## Update checks

- **Help > Check for Update** appears immediately after Keyboard Shortcuts.
  It checks the latest stable release in the project's GitHub repository and
  shows the new version, release notes, and matching download.
- The app also checks in the background when it starts. The update window opens
  only when a newer stable release exists. Current versions, unavailable
  releases, and network errors keep startup quiet.
- **Download release** selects the package for the running app's operating
  system and architecture. Windows x86 apps select the 32-bit installer even
  when running on 64-bit Windows. Linux uses the portable archive; macOS uses
  the Intel or Apple Silicon archive.
- Downloads show progress and support cancellation and destination selection.
  They stream directly to disk and verify the package size and SHA256 before
  saving the completed file. Existing downloads are preserved.
- A startup result is reused when opening the dialog. Manual checks take
  precedence, retry makes a fresh request, and shutdown cancels pending work.
- The new Help command uses a matching vector icon and remains available in
  command search.

## Packages and validation

Application, installer, package, companion-tool and runtime SDK metadata use
**0.9.5**. Packages cover Windows x64/x86, Linux x64/Raspberry Pi ARM64, and
Intel/Apple Silicon macOS, together with the existing device SDKs and Windows
Corpus Workbench/Keyboard Simulator archives.

Update-service tests cover semantic versions, all six platform/architecture
combinations, missing or malformed release metadata, rate limits, checksums,
file preservation, cancellation, and partial-download cleanup. Editor tests
exercise manual and startup checks, cached results, retry, download progress,
keyboard focus restoration, and close/reopen lifetimes.

macOS archives are cross-built and ad-hoc signed. macOS execution/notarization,
physical board testing and a separate 32-bit Windows operating system are not
part of the packaging checks. ARM64 desktop execution checks use QEMU.

Each published package has a SHA256 sidecar. Release manifests and
`validation.json` record the source commit, artifact hashes and completed checks.
