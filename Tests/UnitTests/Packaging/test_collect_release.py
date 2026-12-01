"""Distribution payloads contain only selected, hash-verified installers."""
import contextlib
import hashlib
import importlib.util
import io
import json
from pathlib import Path
import re
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("release_collector", ROOT / "Packaging/collect_release.py")
collector = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(collector)


class CollectorTests(unittest.TestCase):
    def setUp(self):
        scratch = ROOT / "build/release-collector-tests"
        scratch.mkdir(parents=True, exist_ok=True)
        temporary = tempfile.TemporaryDirectory(prefix="run-", dir=scratch)
        self.addCleanup(temporary.cleanup)
        self.work = Path(temporary.name)
        self.windows = self.work / "windows"
        self.linux = self.work / "linux"
        self.output = self.work / "release"
        self.metadata = self.work / "evidence"

    def installer(self, platform, architecture, version="0.9.6.1"):
        folder = self.windows if platform == "Windows" else self.linux
        name = (f"LVGL-UI-Creator-{version}-windows-{architecture}-setup.exe" if platform == "Windows" else
                f"LVGL-UI-Creator-{version}-Linux-{architecture}.deb")
        path = folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(("verified fixture: " + name).encode("ascii"))
        Path(str(path) + ".sha256").write_text(hashlib.sha256(path.read_bytes()).hexdigest() + "  " + name + "\n", encoding="ascii")
        return path

    def run_collector(self, *extra):
        arguments = ["--output", str(self.output), "--metadata-output", str(self.metadata), *map(str, extra)]
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            collector.main(arguments)

    def test_four_component_windows_subset_and_separate_evidence(self):
        source = self.installer("Windows", "x64")
        for name in ("build.log", "payload.zip", "portable.tar.gz", "release.json", "installer.manifest.json"):
            (self.windows / name).write_bytes(b"not a distribution asset")
        self.run_collector("--windows-packages", self.windows, "--windows-architectures", "x64")
        self.assertEqual({item.name for item in self.output.iterdir()}, {source.name})
        self.assertEqual((self.output / source.name).read_bytes(), source.read_bytes())
        manifest = json.loads((self.metadata / "release.json").read_text())
        self.assertEqual(manifest["version"], "0.9.6.1")
        self.assertEqual(manifest["defaultWindowsArchitecture"], "x64")
        self.assertEqual([entry["file"] for entry in manifest["packages"]], [source.name])
        self.assertEqual({item.name for item in self.metadata.iterdir()}, {"release.json", source.name + ".sha256"})
        self.run_collector("--windows-packages", self.windows, "--windows-architectures", "x64")

    def test_existing_two_platform_invocation_needs_only_four_installers(self):
        expected = {self.installer(platform, architecture).name for platform, architecture in
                    (("Windows", "x64"), ("Windows", "x86"), ("Linux", "x86_64"), ("Linux", "arm64"))}
        # No portable Linux archives are present or required.
        self.run_collector("--windows-packages", self.windows, "--linux-packages", self.linux)
        self.assertEqual({item.name for item in self.output.iterdir()}, expected)
        manifest = json.loads((self.metadata / "release.json").read_text())
        self.assertTrue(all(item["kind"] == "installer" for item in manifest["packages"]))

    def test_linux_only_three_component_compatibility_and_default_evidence_path(self):
        source = self.installer("Linux", "arm64", version="0.9.6")
        with contextlib.redirect_stdout(io.StringIO()):
            collector.main(["--version", "0.9.6", "--linux-packages", str(self.linux),
                            "--linux-architectures", "arm64", "--output", str(self.output)])
        self.assertEqual({item.name for item in self.output.iterdir()}, {source.name})
        evidence = self.output.with_name(self.output.name + "-metadata")
        self.assertTrue((evidence / "release.json").is_file())
        self.assertNotIn("defaultWindowsArchitecture", json.loads((evidence / "release.json").read_text()))

    def test_unexpected_existing_output_is_preserved_and_rejected(self):
        self.installer("Windows", "x64")
        self.output.mkdir()
        sentinel = self.output / "old-portable.zip"
        sentinel.write_bytes(b"preserve user data")
        with self.assertRaises(FileExistsError):
            self.run_collector("--windows-packages", self.windows, "--windows-architectures", "x64")
        self.assertEqual(sentinel.read_bytes(), b"preserve user data")
        self.assertEqual(list(self.output.iterdir()), [sentinel])
        self.assertFalse(self.metadata.exists())

    def test_checksum_failure_does_not_create_distribution(self):
        self.installer("Windows", "x64")
        broken = self.installer("Windows", "x86")
        broken.write_bytes(b"changed after verification")
        with self.assertRaises(ValueError):
            self.run_collector("--windows-packages", self.windows)
        self.assertFalse(self.output.exists())
        self.assertFalse(self.metadata.exists())

    def test_different_existing_installer_is_not_replaced(self):
        source = self.installer("Windows", "x64")
        self.output.mkdir()
        old = self.output / source.name
        old.write_bytes(b"preserve previous installer")
        with self.assertRaises(FileExistsError):
            self.run_collector("--windows-packages", self.windows, "--windows-architectures", "x64")
        self.assertEqual(old.read_bytes(), b"preserve previous installer")

    def test_invalid_selection_and_nested_metadata_are_rejected(self):
        self.installer("Windows", "x64")
        for extra in ((), ("--windows-packages", self.windows, "--windows-architectures", "arm64"),
                      ("--windows-packages", self.windows, "--windows-architectures", "x64,x64"),
                      ("--windows-packages", self.windows, "--version", "0.9.6.1.2"),
                      ("--windows-packages", self.windows, "--metadata-output", self.output / "evidence")):
            with self.subTest(arguments=extra), self.assertRaises(SystemExit):
                self.run_collector(*extra)
        self.assertFalse(self.output.exists())

    def test_product_display_and_windows_resources_share_release_version(self):
        cmake = (ROOT / "CMakeLists.txt").read_text()
        version = re.search(r"project\(LVGL_UI_Creator VERSION ([0-9.]+)", cmake).group(1)
        self.assertEqual(version, "0.9.6.1")
        self.assertIn('Version = "' + version + '"', (ROOT / "UICreator/Utils/ProductInfo.h").read_text())
        for name in ("UICreator.rc", "UICreatorViewer.rc"):
            resource = (ROOT / "Packaging" / name).read_text()
            self.assertIn("FILEVERSION " + version.replace(".", ","), resource)
            self.assertIn('VALUE "ProductVersion", "' + version + '\\0"', resource)


if __name__ == "__main__":
    unittest.main()
