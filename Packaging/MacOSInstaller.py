#!/usr/bin/env python3
"""Wrap a verified, sealed app in a native CPack productbuild installer."""
from __future__ import annotations

import argparse
import importlib.util
import json
import os
from pathlib import Path
import platform
import plistlib
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
APP_NAME = "PanelForge Studio.app"
IDENTIFIER = "org.lvgl.uicreator.Application"
MANIFEST_MARKER = "var uiCreatorPackageManifest = "


def smoke_module():
    spec = importlib.util.spec_from_file_location("installer_smoke_support", ROOT / ".github/scripts/macos_release_smoke.py")
    value = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(value)
    return value


def validate_manifest(manifest, version, architecture, source):
    if (not re.fullmatch(r"\d+\.\d+\.\d+(?:\.\d+)?", version)
            or architecture not in ("x86_64", "arm64")
            or not re.fullmatch(r"[0-9a-f]{40}", source)):
        raise ValueError("Use a numeric version, native architecture and exact source commit")
    if (manifest.get("release") != version or manifest.get("architecture") != architecture
            or manifest.get("buildSource", {}).get("sourceRevision") != source
            or manifest.get("buildSource", {}).get("sourceDirty") is not False):
        raise ValueError("The app manifest does not match the exact clean installer source")
    if not manifest.get("files") or not manifest.get("nativeFiles"):
        raise ValueError("The installer requires a complete app payload/native manifest")
    return manifest


def component_plist(path):
    path.write_bytes(plistlib.dumps([{"RootRelativeBundlePath": "Applications/" + APP_NAME,
        "BundleIsRelocatable": False, "BundleIsVersionChecked": True,
        "BundleHasStrictIdentifier": True, "BundleOverwriteAction": "upgrade"}]))


def manifest_literal(manifest):
    """Data-only JSON which cannot close either an XML CDATA or script block."""
    value = json.dumps(manifest, ensure_ascii=True, separators=(",", ":"))
    for character, escaped in (("<", "\\u003c"), (">", "\\u003e"), ("&", "\\u0026")):
        value = value.replace(character, escaped)
    return value


def distribution_manifest(distribution):
    """Decode one metadata declaration; never evaluate installer JavaScript."""
    matches = []
    for script in distribution.findall("script"):
        text = script.text or ""
        if len(text) > 4 * 1024 * 1024:
            raise ValueError("Oversized installer Distribution metadata")
        matches.extend((text, match.end()) for match in re.finditer(r"(?m)^\s*" + re.escape(MANIFEST_MARKER), text))
    if len(matches) != 1:
        raise ValueError("The PKG must contain one Distribution manifest declaration")
    text, offset = matches[0]
    try:
        manifest, length = json.JSONDecoder().raw_decode(text[offset:])
    except (ValueError, RecursionError) as error:
        raise ValueError("Invalid installer Distribution manifest JSON") from error
    if not isinstance(manifest, dict) or not text[offset + length:].lstrip().startswith(";"):
        raise ValueError("Invalid installer Distribution manifest declaration")
    return manifest


def expanded_package(expanded, version, architecture, source):
    """Only the captured app may be installed; provenance stays in Distribution."""
    distribution = ET.parse(expanded / "Distribution").getroot()
    manifest = validate_manifest(distribution_manifest(distribution), version, architecture, source)
    # productbuild can omit resources which Distribution does not reference.
    # If a separate resource is retained, it must agree with embedded metadata.
    manifests = list(expanded.rglob("macOS-" + architecture + ".manifest.json"))
    if len(manifests) > 1:
        raise ValueError("The PKG must contain at most one architecture manifest resource")
    if manifests and json.loads(manifests[0].read_text()) != manifest:
        raise ValueError("The PKG manifest resource differs from Distribution metadata")
    infos = list(expanded.rglob("PackageInfo"))
    if len(infos) != 1:
        raise ValueError("The installer must have exactly one app component")
    info = ET.parse(infos[0]).getroot()
    if (info.attrib.get("identifier") != IDENTIFIER or info.attrib.get("version") != version
            or info.attrib.get("install-location") != "/"):
        raise ValueError("Unexpected component identifier, version or install location")
    scripts = infos[0].parent / "Scripts"
    if scripts.exists() and (not scripts.is_dir() or any(scripts.rglob("*"))):
        raise ValueError("Application installers must not run package scripts")
    payload = infos[0].parent / "Payload"
    if not payload.is_dir():
        raise ValueError("pkgutil did not expand the component payload")
    if {item.name for item in payload.iterdir()} != {"Applications"}:
        raise ValueError("Installer payload writes outside Applications")
    applications = payload / "Applications"
    if applications.is_symlink() or not applications.is_dir() or {item.name for item in applications.iterdir()} != {APP_NAME}:
        raise ValueError("Installer contains an unexpected application or unsafe destination")
    if (applications / APP_NAME).is_symlink() or not (applications / APP_NAME).is_dir():
        raise ValueError("The installed application must be a real bundle directory")
    smoke_module().verify_payload(applications, manifest)
    domains = distribution.find("domains")
    if domains is None or domains.attrib != {"enable_anywhere": "false", "enable_currentUserHome": "false", "enable_localSystem": "true"}:
        raise ValueError("Installer domains must select the system Applications folder")
    if distribution.find("installation-check") is None or not any("hw.optional.arm64" in (node.text or "") for node in distribution.findall("script")):
        raise ValueError("Installer lacks its architecture check")
    os_versions = distribution.find("allowed-os-versions")
    if os_versions is None or [node.attrib for node in os_versions] != [{"min": manifest["minimumMacOS"]}]:
        raise ValueError("Installer minimum macOS does not match the app")
    return manifest, applications


def check_unsigned(package, output):
    result = subprocess.run(["/usr/sbin/pkgutil", "--check-signature", str(package)],
        capture_output=True, text=True, env=dict(os.environ, LC_ALL="C"), timeout=30)
    text = result.stdout + result.stderr
    (output / "pkg-signature.log").write_text(text)
    if result.returncode != 1 or "no signature" not in text.lower():
        raise ValueError("Expected an explicitly unsigned PKG; inspect pkg-signature.log")
    return {"status": "unsigned", "exitCode": result.returncode, "expectedExitCode": 1,
            "developerIDInstaller": False, "notarized": False}


def validate_receipt(receipt, version):
    # pkgutil reports the root as an empty location relative to volume '/'.
    if (not isinstance(receipt, dict) or receipt.get("pkgid") != IDENTIFIER
            or receipt.get("pkg-version") != version or receipt.get("volume") != "/"
            or receipt.get("install-location") not in ("", "/")):
        raise ValueError("The actual installed package receipt differs")


def inspect_and_install(package, output, version, architecture, source, smoke, install=True):
    if sys.platform != "darwin" or platform.machine() != architecture:
        raise ValueError("Verify the installer on a native Mac matching its architecture")
    signature = check_unsigned(package, output)
    expanded = output / "expanded-pkg"
    smoke.run("pkg-expand", ["/usr/sbin/pkgutil", "--expand-full", package, expanded])
    manifest, parent = expanded_package(expanded, version, architecture, source)
    (output / ("macOS-" + architecture + ".manifest.json")).write_text(json.dumps(manifest, indent=2) + "\n")
    smoke.run("expanded-app-codesign", ["/usr/bin/codesign", "--verify", "--deep", "--strict", "--verbose=2", parent / APP_NAME])
    info = plistlib.loads((parent / APP_NAME / "Contents/Info.plist").read_bytes())
    if info.get("CFBundleShortVersionString") != version or info.get("CFBundleVersion") != version:
        raise ValueError("Installed bundle version differs from the installer")
    if install:
        if os.environ.get("GITHUB_ACTIONS") != "true":
            raise ValueError("Automated system installation is restricted to disposable GitHub runners")
        target = Path("/Applications") / APP_NAME
        if target.exists() or target.is_symlink():
            raise ValueError("Preserve the already-installed application; use a clean runner")
        smoke.run("install-pkg", ["/usr/bin/sudo", "-n", "/usr/sbin/installer", "-pkg", package, "-target", "/"], timeout=180)
        parent = Path("/Applications")
        smoke_module().verify_payload(parent, manifest)
        smoke.run("installer-receipt", ["/usr/sbin/pkgutil", "--pkg-info-plist", IDENTIFIER])
        receipt = plistlib.loads((smoke.output / "installer-receipt.log").read_bytes())
        validate_receipt(receipt, version)
    return manifest, parent, {"signature": signature, "payloadVerified": True,
        "installed": install, "installLocation": str(parent / APP_NAME), "receiptIdentifier": IDENTIFIER,
        "sourceCommit": source, "architecture": architecture}


def build(args):
    support = smoke_module()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    smoke = support.Smoke(output, args.source)
    report = {"schema": 1, "status": "failed", "release": args.version,
              "sourceCommit": args.expected_source_commit, "architecture": args.architecture,
              "generator": "CPack productbuild", "checks": smoke.records}
    try:
        if sys.platform != "darwin" or platform.machine() != args.architecture:
            raise ValueError("Build installers on native Mac runners")
        cmake, cpack = shutil.which(args.cmake), shutil.which(args.cpack)
        if not cmake or not cpack:
            raise ValueError("Install CMake and CPack before building the installer")
        manifest_bytes = args.manifest.read_bytes()
        manifest = validate_manifest(json.loads(manifest_bytes), args.version, args.architecture, args.expected_source_commit)
        record = next(item for item in manifest["packages"] if item["file"] == args.archive.name)
        if record["sha256"] != support.sha256(args.archive) or record["bytes"] != args.archive.stat().st_size:
            raise ValueError("Input archive differs from the exact build manifest")
        support.validate_zip(args.archive)
        extracted = output / "input-app"
        extracted.mkdir()
        smoke.run("extract-input-app", ["/usr/bin/ditto", "-x", "-k", args.archive, extracted])
        support.verify_payload(extracted, manifest)
        bundle = extracted / APP_NAME
        smoke.run("input-app-codesign", ["/usr/bin/codesign", "--verify", "--deep", "--strict", "--verbose=2", bundle])
        resources = output / "installer-resources"
        resources.mkdir()
        literal = output / "installer-manifest-literal.json"
        literal.write_text(manifest_literal(manifest) + "\n", encoding="ascii")
        shutil.copyfile(args.source / "LICENSE", resources / "License.txt")
        (resources / "Welcome.txt").write_text("Install PanelForge Studio " + args.version + " for " + args.architecture + ".\n")
        (resources / "ReadMe.txt").write_text("Installs PanelForge Studio.app in /Applications. Includes the editor, native conversion/export tools and device SDKs.\nThe app is ad-hoc signed. The installer is unsigned and is not Apple-notarized.\n")
        plist = output / "components.plist"
        component_plist(plist)
        directory = output / "cpack-build"
        smoke.run("configure-productbuild", [cmake, "-S", args.source / "Packaging/MacOSInstaller", "-B", directory,
            "-DRELEASE_VERSION=" + args.version, "-DAPP_BUNDLE=" + str(bundle), "-DAPP_MANIFEST=" + str(args.manifest.resolve()),
            "-DINSTALLER_MANIFEST_JSON=" + str(literal),
            "-DTARGET_ARCHITECTURE=" + args.architecture, "-DINSTALLER_OUTPUT=" + str(output),
            "-DINSTALLER_RESOURCES=" + str(resources), "-DCOMPONENT_PLIST=" + str(plist), "-DMINIMUM_MACOS=" + manifest["minimumMacOS"]])
        smoke.run("cpack-productbuild", [cpack, "--config", directory / "CPackConfig.cmake", "-G", "productbuild"], timeout=180)
        package = output / f"PanelForge-Studio-{args.version}-macOS-{args.architecture}.pkg"
        if not package.is_file():
            raise ValueError("CPack did not create the expected native installer")
        support.verify_payload(extracted, manifest)
        packaged, parent, installation = inspect_and_install(package, output, args.version, args.architecture, args.expected_source_commit, smoke)
        if packaged != manifest:
            raise ValueError("The embedded installer manifest changed")
        support.execute_bundle(smoke, parent, manifest, args.architecture)
        report.update(status="passed", installer=installation, nativeFiles=len(manifest["nativeFiles"]),
            inputArchiveSha256=support.sha256(args.archive), manifestSha256=support.sha256(args.manifest),
            file=package.name, bytes=package.stat().st_size, sha256=support.sha256(package),
            appleCodeSign="--verify --deep --strict passed before and after installed execution")
        package.with_name(package.name + ".sha256").write_text(report["sha256"] + "  " + package.name + "\n")
    except Exception as error:
        report["error"] = str(error)
        raise
    finally:
        (output / "installer-report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--version", required=True)
    parser.add_argument("--architecture", choices=("x86_64", "arm64"), required=True)
    parser.add_argument("--expected-source-commit", required=True)
    parser.add_argument("--source", type=Path, default=ROOT)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--cmake", default="cmake")
    parser.add_argument("--cpack", default="cpack")
    print(json.dumps(build(parser.parse_args()), indent=2))


if __name__ == "__main__":
    main()
