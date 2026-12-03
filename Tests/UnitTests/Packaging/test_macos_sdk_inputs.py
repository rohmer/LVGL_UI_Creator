"""Offline tests for recovering device SDKs from installer-only releases."""
from contextlib import nullcontext
import hashlib
import importlib.util
import io
import json
from pathlib import Path
import tarfile
import tempfile
import unittest
from unittest import mock
import urllib.error

ROOT = Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("macos_sdk_inputs_test", ROOT / "Packaging/BuildMacOS.py")
frontend = importlib.util.module_from_spec(spec)
spec.loader.exec_module(frontend)
VERSION = "0.9.6.2"
PREFIX = "https://github.com/rohmer/PanelForge-Studio/releases/download/" + VERSION + "/"
DEB = "PanelForge-Studio-" + VERSION + "-Linux-x86_64.deb"


def digest(data):
    return hashlib.sha256(data).hexdigest()


def entries():
    result = {}
    for platform, name in zip(("esp32", "arduino", "pico", "linux", "linux", "linux", "linux", "windows"), frontend.SDK_ARCHIVES):
        path = "usr/lib/lvgl-ui-creator/sdk/" + platform + "/" + name
        result[path] = ("portable SDK " + name).encode()
        result[path + ".sha256"] = (digest(result[path]) + "  " + name + "\n").encode()
    return result


def payload(files=None, *, version=VERSION, architecture="x86_64", special=None, duplicate=None, bad_manifest=False):
    files = dict(entries() if files is None else files)
    manifest = {"release": version, "architecture": architecture,
        "files": {name.removeprefix("usr/"): {"bytes": len(data), "sha256": digest(data)} for name, data in files.items()}}
    if bad_manifest:
        next(iter(manifest["files"].values()))["sha256"] = "0" * 64
    files["usr/lib/lvgl-ui-creator/package-manifest.json"] = json.dumps(manifest).encode()
    files["usr/lib/lvgl-ui-creator/unrelated/MacOSX.sdk/Apple.h"] = b"must not copy"
    stream = io.BytesIO()
    with tarfile.open(fileobj=stream, mode="w") as archive:
        for name, data in files.items():
            entry = tarfile.TarInfo("./" + name)
            entry.size = len(data)
            archive.addfile(entry, io.BytesIO(data))
        if special is not None:
            archive.addfile(special)
        if duplicate is not None:
            entry = tarfile.TarInfo(duplicate)
            entry.size = len(files[duplicate])
            archive.addfile(entry, io.BytesIO(files[duplicate]))
    return stream.getvalue()


def release(body=b"verified DEB bytes"):
    return {"id": 1234, "tag_name": VERSION, "draft": False, "assets": [
        {"id": 7654, "name": DEB, "size": len(body), "digest": "sha256:" + digest(body),
         "state": "uploaded", "browser_download_url": PREFIX + DEB}]}


class MacOSSdkInputTests(unittest.TestCase):
    def copy(self, data, directory):
        return frontend._copy_installer_sdks(io.BytesIO(data), Path(directory), VERSION)

    def test_installer_only_release_verifies_api_digest_and_recovers_only_eight_inputs(self):
        body = b"verified DEB bytes"
        responses = [urllib.error.HTTPError(PREFIX + "release.json", 404, "not found", {}, None),
                     io.BytesIO(json.dumps(release(body)).encode()), io.BytesIO(body)]
        with tempfile.TemporaryDirectory() as directory, \
                mock.patch.object(frontend.urllib.request, "urlopen", side_effect=responses) as fetch, \
                mock.patch.object(frontend, "_installer_payload", return_value=nullcontext(io.BytesIO(payload()))):
            destination = frontend.download_sdk_inputs(Path(directory), VERSION)
            expected = set(frontend.SDK_ARCHIVES) | {name + ".sha256" for name in frontend.SDK_ARCHIVES}
            self.assertEqual({path.name for path in destination.iterdir()}, expected | {DEB, "release-inputs.json"})
            manifest = json.loads((destination / "release-inputs.json").read_text())
            self.assertEqual(manifest["method"], "linux-installer")
            self.assertEqual(set(manifest["sdkInputs"]), set(frontend.SDK_ARCHIVES))
            self.assertEqual(manifest["installer"]["sha256"], digest(body))
            self.assertEqual(fetch.call_args_list[1].args[0].full_url,
                             "https://api.github.com/repos/rohmer/PanelForge-Studio/releases/tags/" + VERSION)
            self.assertFalse(list(destination.rglob("Apple.h")))

    def test_manifest_without_sdk_assets_uses_installer_fallback(self):
        with tempfile.TemporaryDirectory() as directory, \
                mock.patch.object(frontend, "_json_url", return_value={"version": VERSION, "packages": []}), \
                mock.patch.object(frontend, "_download_installer_sdks", return_value={"version": VERSION}) as fallback:
            frontend.download_sdk_inputs(Path(directory), VERSION)
            fallback.assert_called_once()

    def test_v_prefixed_release_tag_keeps_numeric_panel_forge_installer_name(self):
        body = b'verified DEB bytes'
        value = release(body)
        value['tag_name'] = 'V' + VERSION
        value['assets'][0]['browser_download_url'] = PREFIX.replace('/' + VERSION + '/', '/V' + VERSION + '/') + DEB
        missing = urllib.error.HTTPError('https://api.github.com', 404, 'not found', {}, None)
        with tempfile.TemporaryDirectory() as directory, \
                mock.patch.object(frontend, '_json_url', side_effect=[missing, value]) as fetch, \
                mock.patch.object(frontend.urllib.request, 'urlopen', return_value=io.BytesIO(body)), \
                mock.patch.object(frontend, '_installer_payload', return_value=nullcontext(io.BytesIO(payload()))):
            manifest = frontend._download_installer_sdks(Path(directory), VERSION, PREFIX)
            self.assertEqual(manifest['installer']['file'], DEB)
            self.assertEqual(fetch.call_args_list[1].args[0],
                             'https://api.github.com/repos/rohmer/PanelForge-Studio/releases/tags/V' + VERSION)

    def test_legacy_installer_filename_remains_readable_after_repository_rename(self):
        body = b'verified legacy DEB bytes'
        value = release(body)
        name = 'LVGL-UI-Creator-' + VERSION + '-Linux-x86_64.deb'
        value['assets'][0].update(name=name, browser_download_url=PREFIX + name)
        with tempfile.TemporaryDirectory() as directory, \
                mock.patch.object(frontend, '_json_url', return_value=value), \
                mock.patch.object(frontend.urllib.request, 'urlopen', return_value=io.BytesIO(body)), \
                mock.patch.object(frontend, '_installer_payload', return_value=nullcontext(io.BytesIO(payload()))):
            manifest = frontend._download_installer_sdks(Path(directory), VERSION, PREFIX)
            self.assertEqual(manifest['installer']['file'], name)

    def test_existing_legacy_assets_and_all_windows_aliases_remain_supported(self):
        for remote in ("LVGLProtobufDisplay-" + VERSION + "-windows-x64.zip", "LVGLProtobufDisplay-windows-x64.zip", "LVGLProtobufDisplay-windows.zip"):
            with self.subTest(remote=remote), tempfile.TemporaryDirectory() as directory:
                body = b"SDK"
                name = "LVGLProtobufDisplay-windows.zip"
                metadata = {"version": VERSION, "packages": [{"file": remote, "bytes": len(body), "sha256": digest(body)}]}
                with mock.patch.object(frontend, "SDK_ARCHIVES", (name,)), \
                        mock.patch.object(frontend.urllib.request, "urlopen", side_effect=[io.BytesIO(json.dumps(metadata).encode()), io.BytesIO(body)]), \
                        mock.patch.object(frontend, "_download_installer_sdks") as fallback:
                    destination = frontend.download_sdk_inputs(Path(directory), VERSION)
                    self.assertEqual((destination / name).read_bytes(), body)
                    fallback.assert_not_called()

    def test_release_versions_have_three_or_four_complete_components(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for version in ("0.9.6", "0.9.6.2"):
                (root / "CMakeLists.txt").write_text("project(LVGL_UI_Creator VERSION " + version + " LANGUAGES C CXX)")
                self.assertEqual(frontend.project_version(root), version)
            for version in ("../../escape", "0.9", "0.9.6.2.1", "0.9.6/other"):
                with self.subTest(version=version), mock.patch.object(frontend, "_json_url") as fetch:
                    with self.assertRaises(ValueError):
                        frontend.download_sdk_inputs(root, version)
                    fetch.assert_not_called()

    def test_missing_or_wrong_release_identity_digest_and_download_url_are_rejected(self):
        invalid = []
        for key, value in (("tag_name", "0.9.6"), ("draft", True)):
            data = release(); data[key] = value; invalid.append(data)
        for key, value in (("digest", None), ("digest", "sha256:bad"), ("browser_download_url", "https://example.com/installer.deb"), ("state", "starter")):
            data = release(); data["assets"][0][key] = value; invalid.append(data)
        data = release(); data["assets"] *= 2; invalid.append(data)
        for data in invalid:
            with self.subTest(data=data), tempfile.TemporaryDirectory() as directory, \
                    mock.patch.object(frontend, "_json_url", return_value=data), \
                    mock.patch.object(frontend, "_verified_download") as download:
                with self.assertRaises(ValueError):
                    frontend._download_installer_sdks(Path(directory), VERSION, PREFIX)
                download.assert_not_called()

    def test_wrong_installer_hash_and_download_overflow_preserve_existing_file(self):
        for body in (b"bad", b"too large"):
            with self.subTest(body=body), tempfile.TemporaryDirectory() as directory:
                target = Path(directory) / DEB; target.write_bytes(b"previous verified installer")
                with mock.patch.object(frontend.urllib.request, "urlopen", return_value=io.BytesIO(body)):
                    with self.assertRaises(ValueError):
                        frontend._verified_download(PREFIX + DEB, target, 3, "0" * 64, 100)
                self.assertEqual(target.read_bytes(), b"previous verified installer")
                self.assertFalse(list(Path(directory).glob("*.download")))

    def test_unsafe_tar_paths_and_sdk_links_are_never_extracted(self):
        for name, kind in (("../../outside", tarfile.REGTYPE), ("/absolute", tarfile.REGTYPE),
                           ("usr\\outside", tarfile.REGTYPE),
                           (next(iter(entries())), tarfile.SYMTYPE),
                           (next(iter(entries())) + ".extra", tarfile.LNKTYPE)):
            special = tarfile.TarInfo(name); special.type = kind; special.linkname = "../../outside"
            with self.subTest(name=name), tempfile.TemporaryDirectory() as directory:
                target = Path(directory) / frontend.SDK_ARCHIVES[0]; target.write_bytes(b"preserve cache")
                with self.assertRaises(ValueError):
                    self.copy(payload(special=special), directory)
                self.assertEqual(target.read_bytes(), b"preserve cache")

    def test_duplicate_missing_and_oversized_sdk_members_are_rejected(self):
        files = entries(); name = next(iter(files)); del files[name]
        oversize = tarfile.TarInfo(next(iter(entries()))); oversize.size = 512 * 1024 * 1024 + 1
        cases = (payload(files), payload(duplicate=next(iter(entries()))), oversize.tobuf() + b"\0" * 1024)
        for data in cases:
            with tempfile.TemporaryDirectory() as directory, self.assertRaises(ValueError):
                self.copy(data, directory)

    def test_embedded_version_architecture_inventory_and_checksums_are_verified(self):
        files = entries(); files[next(iter(files)) + ".sha256"] = b"0" * 64 + b"  wrong.zip\n"
        for data in (payload(version="0.9.6"), payload(architecture="aarch64"), payload(bad_manifest=True), payload(files)):
            with tempfile.TemporaryDirectory() as directory:
                target = Path(directory) / frontend.SDK_ARCHIVES[0]; target.write_bytes(b"preserve cache")
                with self.assertRaises(ValueError):
                    self.copy(data, directory)
                self.assertEqual(target.read_bytes(), b"preserve cache")

    def test_cached_symlink_and_http_errors_do_not_trigger_untrusted_fallback(self):
        with tempfile.TemporaryDirectory() as directory:
            with mock.patch.object(Path, "is_symlink", return_value=True), \
                    mock.patch.object(frontend.urllib.request, "urlopen") as fetch:
                with self.assertRaises(ValueError):
                    frontend._verified_download(PREFIX + DEB, Path(directory) / DEB, 3, "0" * 64, 100)
                fetch.assert_not_called()
            for error in (urllib.error.HTTPError(PREFIX, 403, "rate limit", {}, None), ValueError("invalid JSON")):
                with mock.patch.object(frontend, "_json_url", side_effect=error), \
                        mock.patch.object(frontend, "_download_installer_sdks") as fallback:
                    with self.assertRaises(type(error)):
                        frontend.download_sdk_inputs(Path(directory), VERSION)
                    fallback.assert_not_called()


if __name__ == "__main__":
    unittest.main()
