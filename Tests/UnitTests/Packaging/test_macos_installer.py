"""Installer provenance, installation scope and untrusted transfer boundaries."""
import argparse
import hashlib
import io
import importlib.util
import json
import os
from pathlib import Path
import plistlib
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
import urllib.error
import xml.etree.ElementTree as ET
import zipfile

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "Packaging"))
import MacOSInstaller as installer


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    value = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(value)
    return value


transfer = module("macos_installer_transfer_tests", ROOT / ".github/scripts/macos_installer.py")
smoke = installer.smoke_module()
SOURCE = "a" * 40
VERSION = "0.9.6.2"


class MacOSInstallerTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="lvgl-native-installer-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def fixture(self):
        expanded = self.root / "expanded"
        component = expanded / "Application.pkg"
        applications = component / "Payload/Applications"
        bundle = applications / installer.APP_NAME
        contents = bundle / "Contents"
        contents.mkdir(parents=True)
        data = plistlib.dumps({"CFBundleShortVersionString": VERSION, "CFBundleVersion": VERSION})
        info = contents / "Info.plist"
        info.write_bytes(data)
        manifest = {"release": VERSION, "architecture": "arm64", "minimumMacOS": "13.5",
            "buildSource": {"sourceRevision": SOURCE, "sourceDirty": False},
            "nativeFiles": [{"path": "Contents/MacOS/UICreator"}],
            "files": {installer.APP_NAME + "/Contents/Info.plist": {
                "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(), "mode": oct(stat.S_IMODE(info.stat().st_mode))}}}
        resources = expanded / "Resources"
        resources.mkdir()
        (resources / "macOS-arm64.manifest.json").write_text(json.dumps(manifest))
        (component / "PackageInfo").write_text('<pkg-info identifier="org.lvgl.uicreator.Application" version="0.9.6.2" install-location="/"/>')
        (expanded / "Distribution").write_text('''<installer-gui-script>
          <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
          <allowed-os-versions><os-version min="13.5"/></allowed-os-versions>
          <installation-check script="checkArchitecture()"/>
          <script><![CDATA[
          ''' + installer.MANIFEST_MARKER + installer.manifest_literal(manifest) + ''';
          function checkArchitecture(){ return system.sysctl('hw.optional.arm64') == 1; }
          ]]></script>
        </installer-gui-script>''')
        return expanded, component, manifest

    def test_version_and_clean_source_provenance(self):
        _, _, manifest = self.fixture()
        self.assertIs(installer.validate_manifest(manifest, VERSION, "arm64", SOURCE), manifest)
        manifest["release"] = "0.9.6"
        installer.validate_manifest(manifest, "0.9.6", "arm64", SOURCE)
        for version in ("0.9", "0.9.6-beta", "0.9.6.2.1", "../0.9.6"):
            with self.subTest(version=version), self.assertRaises(ValueError):
                installer.validate_manifest(manifest, version, "arm64", SOURCE)
        manifest["release"] = VERSION
        for field, replacement in (("sourceDirty", True), ("sourceRevision", "b" * 40)):
            original = manifest["buildSource"][field]
            manifest["buildSource"][field] = replacement
            with self.assertRaises(ValueError):
                installer.validate_manifest(manifest, VERSION, "arm64", SOURCE)
            manifest["buildSource"][field] = original

    def test_payload_and_embedded_source_survive_expansion(self):
        expanded, component, expected = self.fixture()
        manifest, parent = installer.expanded_package(expanded, VERSION, "arm64", SOURCE)
        self.assertEqual(expected, manifest)
        self.assertEqual(component / "Payload/Applications", parent)
        (parent / installer.APP_NAME / "Contents/Info.plist").write_bytes(b"modified after packaging")
        with self.assertRaisesRegex(ValueError, "Release file differs"):
            installer.expanded_package(expanded, VERSION, "arm64", SOURCE)

    def test_extra_payload_and_install_scripts_are_rejected(self):
        expanded, component, _ = self.fixture()
        extra = component / "Payload/etc"
        extra.mkdir()
        with self.assertRaisesRegex(ValueError, "outside Applications"):
            installer.expanded_package(expanded, VERSION, "arm64", SOURCE)
        extra.rmdir()
        scripts = component / "Scripts"
        scripts.mkdir()
        (scripts / "postinstall").write_text("echo unwanted installation hook")
        with self.assertRaisesRegex(ValueError, "must not run package scripts"):
            installer.expanded_package(expanded, VERSION, "arm64", SOURCE)

    def test_wrong_receipt_destination_and_distribution_rejected(self):
        expanded, component, _ = self.fixture()
        package_info = component / "PackageInfo"
        original = package_info.read_text()
        for bad in (original.replace('install-location="/"', 'install-location="/tmp"'),
                    original.replace("org.lvgl.uicreator.Application", "org.other.application"),
                    original.replace(VERSION, "0.9.6")):
            package_info.write_text(bad)
            with self.assertRaisesRegex(ValueError, "component identifier"):
                installer.expanded_package(expanded, VERSION, "arm64", SOURCE)
        package_info.write_text(original)
        distribution = expanded / "Distribution"
        original = distribution.read_text()
        for bad in (original.replace('enable_anywhere="false"', 'enable_anywhere="true"'),
                    original.replace("hw.optional.arm64", "not-an-architecture-check"),
                    original.replace('min="13.5"', 'min="12.0"')):
            distribution.write_text(bad)
            with self.assertRaises(ValueError):
                installer.expanded_package(expanded, VERSION, "arm64", SOURCE)

    def test_duplicate_component_and_manifest_rejected(self):
        expanded, component, manifest = self.fixture()
        duplicate = expanded / "Resources/other/macOS-arm64.manifest.json"
        duplicate.parent.mkdir()
        duplicate.write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, "one architecture manifest"):
            installer.expanded_package(expanded, VERSION, "arm64", SOURCE)
        duplicate.unlink()
        second = expanded / "Other.pkg"
        second.mkdir()
        (second / "PackageInfo").write_text((component / "PackageInfo").read_text())
        with self.assertRaisesRegex(ValueError, "exactly one app component"):
            installer.expanded_package(expanded, VERSION, "arm64", SOURCE)

    def test_distribution_manifest_survives_productbuild_omitting_unreferenced_resources(self):
        expanded, _, expected = self.fixture()
        (expanded / "Resources/macOS-arm64.manifest.json").unlink()
        manifest, _ = installer.expanded_package(expanded, VERSION, "arm64", SOURCE)
        self.assertEqual(manifest, expected)
        expected["buildSource"]["sourceRevision"] = "b" * 40
        (expanded / "Resources/macOS-arm64.manifest.json").write_text(json.dumps(expected))
        with self.assertRaisesRegex(ValueError, "differs from Distribution"):
            installer.expanded_package(expanded, VERSION, "arm64", SOURCE)

    def test_distribution_metadata_escapes_xml_and_script_terminators_without_changing_data(self):
        payload = {"untrusted": "]]></script><script>throw 'injected';</script>&\u2028\u2029\n" + installer.MANIFEST_MARKER}
        literal = installer.manifest_literal(payload)
        for unsafe in ("<", ">", "&", "\u2028", "\u2029"):
            self.assertNotIn(unsafe, literal)
        self.assertTrue(literal.isascii())
        xml = '<installer-gui-script><script><![CDATA[\n' + installer.MANIFEST_MARKER + literal + ';\n]]></script></installer-gui-script>'
        self.assertEqual(installer.distribution_manifest(ET.fromstring(xml)), payload)

    def test_distribution_manifest_rejects_duplicates_truncation_and_executable_expressions(self):
        value = installer.MANIFEST_MARKER + '{"data":"preserved"};'
        for text in (value + '\n' + value, installer.MANIFEST_MARKER + '{"truncated":',
                     installer.MANIFEST_MARKER + 'fetch("https://invalid.example/");',
                     installer.MANIFEST_MARKER + '{"data":1} || runExternal();',
                     installer.MANIFEST_MARKER + '[1,2,3];'):
            root = ET.Element('installer-gui-script')
            ET.SubElement(root, 'script').text = text
            with self.subTest(text=text), self.assertRaises(ValueError):
                installer.distribution_manifest(root)
        root = ET.Element('installer-gui-script')
        ET.SubElement(root, 'script').text = value
        ET.SubElement(root, 'script').text = value
        with self.assertRaisesRegex(ValueError, 'one Distribution manifest'):
            installer.distribution_manifest(root)

    def test_real_cpack_config_and_distribution_preserve_json_metacharacters(self):
        cmake = shutil.which("cmake")
        if not cmake or not shutil.which("ninja"):
            self.skipTest("CMake 4 and Ninja are required for the configuration wiring check")
        version = subprocess.check_output([cmake, "--version"], text=True).splitlines()[0]
        if int(version.split()[2].split('.')[0]) < 4:
            self.skipTest("The installer project requires CMake 4")
        expanded, component, manifest = self.fixture()
        manifest["escaping"] = {"text": "non-ASCII 日本語 ; C:\\fonts\\${literal} @variable@ ]]> </script> & \u2028\u2029"}
        bundle = component / "Payload/Applications" / installer.APP_NAME
        metadata = self.root / "manifest.json"
        metadata.write_text(json.dumps(manifest))
        literal = self.root / "literal.json"
        literal.write_text(installer.manifest_literal(manifest), encoding="ascii")
        for name in ("License.txt", "Welcome.txt", "ReadMe.txt"):
            (self.root / name).write_text(name)
        plist = self.root / "component.plist"
        installer.component_plist(plist)
        directory = self.root / "configuration"
        arguments = [cmake, "-G", "Ninja", "-S", str(ROOT / "Packaging/MacOSInstaller"), "-B", str(directory),
            "-DCMAKE_SYSTEM_NAME=Darwin", "-DRELEASE_VERSION=" + VERSION, "-DAPP_BUNDLE=" + bundle.as_posix(),
            "-DAPP_MANIFEST=" + metadata.as_posix(), "-DINSTALLER_MANIFEST_JSON=" + literal.as_posix(),
            "-DTARGET_ARCHITECTURE=arm64", "-DINSTALLER_OUTPUT=" + self.root.as_posix(),
            "-DINSTALLER_RESOURCES=" + self.root.as_posix(), "-DCOMPONENT_PLIST=" + plist.as_posix(), "-DMINIMUM_MACOS=13.5"]
        configured = subprocess.run(arguments, capture_output=True, text=True)
        self.assertEqual(configured.returncode, 0, configured.stdout + configured.stderr)
        script = self.root / "render.cmake"
        output = self.root / "rendered-Distribution"
        script.write_text('include("' + (directory / "CPackConfig.cmake").as_posix() + '")\n' +
            'configure_file("' + (ROOT / "Packaging/MacOSInstaller/CPack.distribution.dist.in").as_posix() +
            '" "' + output.as_posix() + '" @ONLY)\n')
        rendered = subprocess.run([cmake, "-P", str(script)], capture_output=True, text=True)
        self.assertEqual(rendered.returncode, 0, rendered.stdout + rendered.stderr)
        self.assertEqual(installer.distribution_manifest(ET.parse(output).getroot()), manifest)

    def test_component_upgrade_does_not_relocate_existing_bundle(self):
        output = self.root / "components.plist"
        installer.component_plist(output)
        records = plistlib.loads(output.read_bytes())
        self.assertEqual(len(records), 1)
        self.assertEqual(records[0]["RootRelativeBundlePath"], "Applications/" + installer.APP_NAME)
        self.assertFalse(records[0]["BundleIsRelocatable"])
        self.assertTrue(records[0]["BundleHasStrictIdentifier"])
        self.assertEqual(records[0]["BundleOverwriteAction"], "upgrade")

    def test_unsigned_installer_is_reported_explicitly(self):
        result = subprocess.CompletedProcess([], 1, "Status: no signature\n", "")
        with mock.patch.object(installer.subprocess, "run", return_value=result):
            record = installer.check_unsigned(self.root / "application.pkg", self.root)
        self.assertEqual(record["status"], "unsigned")
        self.assertFalse(record["notarized"])
        self.assertEqual(record["expectedExitCode"], 1)
        for result in (subprocess.CompletedProcess([], 1, "Package corrupt", ""),
                       subprocess.CompletedProcess([], 0, "signed", "")):
            with mock.patch.object(installer.subprocess, "run", return_value=result), self.assertRaises(ValueError):
                installer.check_unsigned(self.root / "application.pkg", self.root)

    def test_actual_native_pkgutil_receipt_uses_empty_root_relative_location(self):
        # Captured from the successful Intel installation in native run 46734959288.
        captured = b'''<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>install-location</key><string></string>
<key>install-time</key><integer>1796156022</integer>
<key>pkg-version</key><string>0.9.6.2</string>
<key>pkgid</key><string>org.lvgl.uicreator.Application</string>
<key>receipt-plist-version</key><real>1</real>
<key>volume</key><string>/</string>
</dict></plist>'''
        receipt = plistlib.loads(captured)
        installer.validate_receipt(receipt, VERSION)
        installer.validate_receipt(dict(receipt, **{"install-location": "/"}), VERSION)

    def test_receipt_requires_exact_package_version_volume_and_explicit_root_location(self):
        receipt = {"pkgid": installer.IDENTIFIER, "pkg-version": VERSION, "volume": "/", "install-location": ""}
        for field, values in (("pkgid", (None, "org.other.application")),
                              ("pkg-version", (None, "0.9.6", "0.9.6.2.1")),
                              ("volume", (None, "", "/Volumes/USB")),
                              ("install-location", (None, "/tmp", "../", "./", "Applications", "//", False))):
            for value in values:
                with self.subTest(field=field, value=value), self.assertRaises(ValueError):
                    installer.validate_receipt(dict(receipt, **{field: value}), VERSION)
            missing = dict(receipt)
            del missing[field]
            with self.subTest(missing=field), self.assertRaises(ValueError):
                installer.validate_receipt(missing, VERSION)
        for value in (None, [], "not a receipt"):
            with self.subTest(receipt=value), self.assertRaises(ValueError):
                installer.validate_receipt(value, VERSION)

    def test_transfer_draft_is_exact_and_unpublished(self):
        good = {"draft": True, "tag_name": "build-installer-inputs-" + SOURCE[:12], "target_commitish": SOURCE}
        transfer.validate_draft(good, SOURCE)
        for field, value in (("draft", False), ("target_commitish", "b" * 40), ("tag_name", "0.9.6.2")):
            with self.subTest(field=field), self.assertRaises(ValueError):
                transfer.validate_draft(dict(good, **{field: value}), SOURCE)
        self.assertEqual(transfer.input_names(VERSION, "arm64")[0], "PanelForge-Studio-0.9.6.2-macOS-arm64.zip")

    def test_brand_changes_keep_upgrade_identifiers_and_normalize_release_tags(self):
        self.assertEqual(installer.APP_NAME, "PanelForge Studio.app")
        self.assertEqual(smoke.APP_NAME, installer.APP_NAME)
        self.assertEqual(installer.IDENTIFIER, "org.lvgl.uicreator.Application")
        self.assertEqual(transfer.REPOSITORY, "rohmer/PanelForge-Studio")
        self.assertEqual(smoke.REPOSITORY, transfer.REPOSITORY)
        for tag in ("1.0.0", "V1.0.0", "v1.0.0", "V1.0.0.1"):
            self.assertEqual(smoke.release_version(tag), tag.lstrip("vV"))
        for tag in ("V1.0", "V1.0.0/other", "V../1.0.0", "V1.0.0.1.2", "1.0.0-rc1"):
            with self.subTest(tag=tag), self.assertRaises(ValueError):
                smoke.release_version(tag)

    def test_artifact_requires_only_flat_regular_input_files(self):
        expected = transfer.input_names(VERSION, "arm64")
        archive = self.root / "input.zip"
        output = self.root / "output"
        output.mkdir()
        with zipfile.ZipFile(archive, "w") as stream:
            for name in expected:
                stream.writestr(name, b"captured source input")
        transfer.unpack_artifact(archive, output, expected)
        self.assertEqual({p.name for p in output.iterdir()}, set(expected))
        for name in ("../escape.zip", "other.zip"):
            with zipfile.ZipFile(archive, "w") as stream:
                stream.writestr(name, b"unexpected")
                stream.writestr(expected[1], b"{}")
            with self.subTest(name=name), self.assertRaises(ValueError):
                transfer.unpack_artifact(archive, output, expected)
        with zipfile.ZipFile(archive, "w") as stream:
            entry = zipfile.ZipInfo(expected[0])
            entry.external_attr = (stat.S_IFLNK | 0o777) << 16
            stream.writestr(entry, b"../escape")
            stream.writestr(expected[1], b"{}")
        with self.assertRaisesRegex(ValueError, "link or special"):
            transfer.unpack_artifact(archive, output, expected)

    def test_package_execution_has_no_workflow_credentials(self):
        with mock.patch.dict(os.environ, {"GH_TOKEN": "private", "GITHUB_TOKEN": "private", "ACTIONS_RUNTIME_TOKEN": "private", "DYLD_LIBRARY_PATH": "/tmp/injected"}):
            env = smoke.Smoke(self.root / "smoke").env
        for key in ("GH_TOKEN", "GITHUB_TOKEN", "ACTIONS_RUNTIME_TOKEN", "DYLD_LIBRARY_PATH"):
            self.assertNotIn(key, env)
        self.assertEqual(env["PATH"], "/usr/bin:/bin:/usr/sbin:/sbin")

    def test_asset_redirect_does_not_forward_bearer_token(self):
        data = b"verified transfer input"
        digest = "sha256:" + hashlib.sha256(data).hexdigest()
        destination = self.root / "download.zip"
        url = transfer.API + "/releases/assets/123"
        redirected = "https://release-assets.githubusercontent.com/signed-input?token=short-lived"
        error = urllib.error.HTTPError(url, 302, "Found", {"Location": redirected}, None)
        self.addCleanup(error.close)
        opener = mock.Mock()
        opener.open.side_effect = error
        with mock.patch.dict(os.environ, {"GH_TOKEN": "repository-token"}), \
                mock.patch.object(transfer.urllib.request, "build_opener", return_value=opener), \
                mock.patch.object(transfer.urllib.request, "urlopen", return_value=io.BytesIO(data)) as public:
            transfer.download(url, destination, digest, len(data))
        self.assertEqual(destination.read_bytes(), data)
        authenticated = opener.open.call_args.args[0]
        self.assertEqual(authenticated.get_header("Authorization"), "Bearer repository-token")
        redirected_request = public.call_args.args[0]
        self.assertEqual(redirected_request.full_url, redirected)
        self.assertIsNone(redirected_request.get_header("Authorization"))

    def test_wrong_asset_hash_or_oversized_download_is_rejected(self):
        url = transfer.API + "/releases/assets/123"
        for index, (digest, size, message) in enumerate((("sha256:" + "0" * 64, 5, "digest/size"),
                                                       ("sha256:" + "0" * 64, 1, "size limit"))):
            opener = mock.Mock()
            opener.open.return_value = io.BytesIO(b"bytes")
            with mock.patch.dict(os.environ, {"GH_TOKEN": "repository-token"}), \
                    mock.patch.object(transfer.urllib.request, "build_opener", return_value=opener), \
                    self.assertRaisesRegex(ValueError, message):
                transfer.download(url, self.root / str(index), digest, size)
        with mock.patch.dict(os.environ, {"GH_TOKEN": "repository-token"}), self.assertRaisesRegex(ValueError, "another repository"):
            transfer.api_request("https://attacker.invalid/releases/assets/123")


if __name__ == "__main__":
    unittest.main()
