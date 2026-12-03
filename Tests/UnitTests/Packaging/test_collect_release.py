"""Distribution payloads contain only selected, hash-verified installers."""
import contextlib
import hashlib
import importlib.util
import io
import json
from pathlib import Path
import re
import struct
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
        self.macos = self.work / "macos"
        self.output = self.work / "release"
        self.metadata = self.work / "evidence"
        self.corpus = self.corpus_installer()
        self.corpus_x86 = self.corpus_installer(architecture="x86")

    @staticmethod
    def windows_fixture(name):
        # Synthetic PE headers for format validation; these fixtures are never executed.
        data = bytearray(512)
        data[:2] = b"MZ"
        struct.pack_into("<I", data, 0x3c, 0x80)
        data[0x80:0x84] = b"PE\0\0"
        struct.pack_into("<H", data, 0x84, 0x14c)
        struct.pack_into("<H", data, 0x94, 224)
        struct.pack_into("<H", data, 0x98, 0x10b)
        return bytes(data) + name.encode("ascii")

    @staticmethod
    def checksum(path):
        Path(str(path) + ".sha256").write_text(hashlib.sha256(path.read_bytes()).hexdigest() + "  " + path.name + "\n", encoding="ascii")

    def corpus_installer(self, version="1.0.0", architecture="x64"):
        path = self.work / "corpus" / f"CorpusWorkbench-{version}-windows-{architecture}-setup.exe"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(self.windows_fixture(path.name))
        self.checksum(path)
        Path(str(path) + ".manifest.json").write_text(json.dumps(dict(
            file=path.name, bytes=path.stat().st_size, sha256=collector.sha256(path), version=version,
            runtimeIdentifier="win-" + architecture, sourceRevision="a" * 40, sourceDirty=False)))
        return path

    def installer(self, platform, architecture, version="1.0.0"):
        folder = self.windows if platform == "Windows" else self.linux
        name = (f"PanelForge-Studio-{version}-windows-{architecture}-setup.exe" if platform == "Windows" else
                f"PanelForge-Studio-{version}-Linux-{architecture}.deb")
        path = folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(self.windows_fixture(name) if platform == "Windows" else ("verified fixture: " + name).encode("ascii"))
        self.checksum(path)
        if platform == "Windows":
            corpus = self.corpus if architecture == "x64" else self.corpus_x86
            producer = dict(release=version, generator="CPack NSIS", architecture=architecture,
                            installer=dict(file=path.name, bytes=path.stat().st_size,
                                           sha256=hashlib.sha256(path.read_bytes()).hexdigest()),
                            corpusWorkbench=dict(file=corpus.name, version=version, runtimeIdentifier="win-" + architecture,
                                                 bytes=corpus.stat().st_size,
                                                 sha256=hashlib.sha256(corpus.read_bytes()).hexdigest(),
                                                 automaticInstall=True))
            Path(str(path) + ".manifest.json").write_text(json.dumps(producer), encoding="utf-8")
        return path

    def macos_installer(self, architecture="arm64"):
        path = self.macos / architecture / f"PanelForge-Studio-1.0.0-macOS-{architecture}.pkg"
        path.parent.mkdir(parents=True)
        path.write_bytes(b"xar!" + path.name.encode("ascii"))
        self.checksum(path)
        report = dict(schema=1, status="passed", release="1.0.0", architecture=architecture,
                      sourceCommit="b" * 40, generator="CPack productbuild", file=path.name,
                      bytes=path.stat().st_size, sha256=collector.sha256(path), checks=[dict(exitCode=0)],
                      installer=dict(payloadVerified=True, installed=True, sourceCommit="b" * 40,
                                     architecture=architecture, receiptIdentifier="org.lvgl.uicreator.Application",
                                     installLocation="/Applications/PanelForge Studio.app"))
        (path.parent / "installer-report.json").write_text(json.dumps(report))
        return path

    def run_collector(self, *extra):
        arguments = ["--version", "1.0.0", "--output", str(self.output), "--metadata-output", str(self.metadata),
                     "--corpus-workbench-installer", str(self.corpus),
                     "--corpus-workbench-installer-x86", str(self.corpus_x86), *map(str, extra)]
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            collector.main(arguments)

    def test_release_windows_subset_and_separate_evidence(self):
        source = self.installer("Windows", "x64")
        for name in ("build.log", "payload.zip", "portable.tar.gz", "release.json", "installer.manifest.json"):
            (self.windows / name).write_bytes(b"not a distribution asset")
        self.run_collector("--windows-packages", self.windows, "--windows-architectures", "x64")
        self.assertEqual({item.name for item in self.output.iterdir()}, {source.name, self.corpus.name})
        self.assertEqual((self.output / source.name).read_bytes(), source.read_bytes())
        manifest = json.loads((self.metadata / "release.json").read_text())
        self.assertEqual(manifest["version"], "1.0.0")
        self.assertEqual(manifest["defaultWindowsArchitecture"], "x64")
        self.assertEqual([entry["file"] for entry in manifest["packages"]], [source.name, self.corpus.name])
        self.assertEqual({item.name for item in self.metadata.iterdir()}, {"release.json", source.name + ".sha256", source.name + ".manifest.json", self.corpus.name + ".sha256", self.corpus.name + ".manifest.json"})
        workbench = manifest["packages"][-1]
        self.assertEqual((workbench["product"], workbench["os"], workbench["architecture"]), ("CorpusWorkbench", "Windows", "x64"))
        self.assertEqual(workbench["bytes"], self.corpus.stat().st_size)
        self.assertEqual(workbench["sha256"], hashlib.sha256(self.corpus.read_bytes()).hexdigest())
        self.run_collector("--windows-packages", self.windows, "--windows-architectures", "x64")

    def test_parent_without_automatic_child_proof_cannot_publish(self):
        source = self.installer("Windows", "x64")
        Path(str(source) + ".manifest.json").unlink()
        with self.assertRaises(FileNotFoundError):
            self.run_collector("--windows-packages", self.windows, "--windows-architectures", "x64")
        self.assertFalse(self.output.exists())

    def test_mismatched_or_development_parent_proof_cannot_publish(self):
        source = self.installer("Windows", "x64")
        sidecar = Path(str(source) + ".manifest.json")
        original = json.loads(sidecar.read_text())
        mutations = [("corpusWorkbench", "automaticInstall", False),
                     ("corpusWorkbench", "automaticInstall", "true"),
                     ("corpusWorkbench", "sha256", "0" * 64),
                     ("corpusWorkbench", "version", "0.9.6.1"),
                     ("corpusWorkbench", "runtimeIdentifier", "win-x86"),
                     ("corpusWorkbench", "bytes", 1),
                     ("corpusWorkbench", "file", "a-different-workbench.exe"),
                     ("installer", "sha256", "0" * 64),
                     ("installer", "bytes", 1),
                     ("installer", "file", "a-development-setup.exe"),
                     (None, "release", "0.9.6.1"),
                     (None, "architecture", "test"),
                     (None, "generator", "diagnostic NSIS"),
                     (None, "development", True),
                     (None, "sourceState", "dirty")]
        for section, key, value in mutations:
            with self.subTest(section=section, key=key, value=value):
                producer = json.loads(json.dumps(original))
                (producer[section] if section else producer)[key] = value
                sidecar.write_text(json.dumps(producer))
                with self.assertRaises(ValueError):
                    self.run_collector("--windows-packages", self.windows, "--windows-architectures", "x64")
                self.assertFalse(self.output.exists())

    def test_two_platform_invocation_collects_matching_children_for_both_windows_architectures(self):
        expected = {self.installer(platform, architecture).name for platform, architecture in
                    (("Windows", "x64"), ("Windows", "x86"), ("Linux", "x86_64"), ("Linux", "arm64"))}
        expected.add(self.corpus.name)
        expected.add(self.corpus_x86.name)
        # No portable Linux archives are present or required.
        self.run_collector("--windows-packages", self.windows, "--linux-packages", self.linux)
        self.assertEqual({item.name for item in self.output.iterdir()}, expected)
        manifest = json.loads((self.metadata / "release.json").read_text())
        self.assertTrue(all(item["kind"] == "installer" for item in manifest["packages"]))

    def test_linux_only_three_component_compatibility_and_default_evidence_path(self):
        source = self.installer("Linux", "arm64", version="0.9.6")
        self.corpus = self.corpus_installer(version="0.9.6")
        with contextlib.redirect_stdout(io.StringIO()):
            collector.main(["--version", "0.9.6", "--corpus-workbench-installer", str(self.corpus), "--linux-packages", str(self.linux),
                            "--linux-architectures", "arm64", "--output", str(self.output)])
        self.assertEqual({item.name for item in self.output.iterdir()}, {source.name})
        evidence = self.output.with_name(self.output.name + "-metadata")
        self.assertTrue((evidence / "release.json").is_file())
        self.assertNotIn("defaultWindowsArchitecture", json.loads((evidence / "release.json").read_text()))

    def test_macos_only_collects_both_native_verified_pkg_installers(self):
        expected = {self.macos_installer(architecture).name for architecture in ("x86_64", "arm64")}
        self.run_collector("--macos-packages", self.macos, "--source-commit", "b" * 40)
        self.assertEqual({path.name for path in self.output.iterdir()}, expected)
        self.assertEqual({path.name for path in self.metadata.glob("*.report.json")},
                         {name + ".report.json" for name in expected})

    def test_macos_evidence_must_match_installer_architecture_source_and_success(self):
        path = self.macos_installer()
        report_path = path.parent / "installer-report.json"
        original = json.loads(report_path.read_text())
        mutations = (("sha256", "0" * 64), ("architecture", "x86_64"), ("sourceCommit", "a" * 40),
                     ("status", "failed"), ("checks", [dict(exitCode=1)]),
                     ("installer", dict(original["installer"], installed=False)))
        for key, value in mutations:
            report = dict(original)
            report[key] = value
            report_path.write_text(json.dumps(report))
            with self.subTest(key=key), self.assertRaises(ValueError):
                self.run_collector("--macos-packages", self.macos, "--macos-architectures", "arm64", "--source-commit", "b" * 40)
            self.assertFalse(self.output.exists())
        report_path.write_text(json.dumps(original))
        path.write_bytes(b"not a native package")
        self.checksum(path)
        with self.assertRaisesRegex(ValueError, "XAR"):
            self.run_collector("--macos-packages", self.macos, "--macos-architectures", "arm64")
        self.assertFalse(self.output.exists())

    def test_workbench_producer_must_prove_matching_architecture_and_clean_source(self):
        self.installer("Windows", "x86")
        sidecar = Path(str(self.corpus_x86) + ".manifest.json")
        original = json.loads(sidecar.read_text())
        for key, value in (("runtimeIdentifier", "win-x64"), ("sourceDirty", True),
                           ("sourceRevision", None), ("sha256", "0" * 64)):
            producer = dict(original)
            producer[key] = value
            sidecar.write_text(json.dumps(producer))
            with self.subTest(key=key), self.assertRaises(ValueError):
                self.run_collector("--windows-packages", self.windows, "--windows-architectures", "x86")
            self.assertFalse(self.output.exists())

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
                      ("--windows-packages", self.windows, "--version", "0.9.6.2.2"),
                      ("--windows-packages", self.windows, "--metadata-output", self.output / "evidence")):
            with self.subTest(arguments=extra), self.assertRaises(SystemExit):
                self.run_collector(*extra)
        self.assertFalse(self.output.exists())

    def test_product_display_and_windows_resources_share_release_version(self):
        cmake = (ROOT / "CMakeLists.txt").read_text()
        version = re.search(r"project\(LVGL_UI_Creator VERSION ([0-9.]+)", cmake).group(1)
        self.assertRegex(version, r"^[0-9]+\.[0-9]+\.[0-9]+$")
        self.assertIn('Version = "' + version + '"', (ROOT / "UICreator/Utils/ProductInfo.h").read_text())
        for name in ("UICreator.rc", "UICreatorViewer.rc"):
            resource = (ROOT / "Packaging" / name).read_text()
            self.assertIn("FILEVERSION " + ",".join((version.split(".") + ["0"] * 4)[:4]), resource)
            self.assertIn('VALUE "ProductVersion", "' + version + '\\0"', resource)

    def test_corpus_installer_is_mandatory_and_must_match_release_version(self):
        self.installer("Windows", "x64")
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            collector.main(["--windows-packages", str(self.windows), "--windows-architectures", "x64", "--output", str(self.output)])
        with self.assertRaises(SystemExit):
            self.run_collector("--windows-packages", self.windows, "--windows-architectures", "x64",
                               "--corpus-workbench-installer", self.corpus_installer(version="0.9.6"))
        self.assertFalse(self.output.exists())

    def test_corpus_header_or_checksum_failure_does_not_publish_any_installer(self):
        self.installer("Windows", "x64")
        original = self.corpus.read_bytes()
        for content, refresh_checksum in ((b"not an installer", True), (original[:100], True),
                                          (original.replace(b"PE\0\0", b"BAD!", 1), True), (original + b"changed", False)):
            self.corpus.write_bytes(content)
            if refresh_checksum:
                self.checksum(self.corpus)
            with self.subTest(content=len(content)), self.assertRaises(ValueError):
                self.run_collector("--windows-packages", self.windows, "--windows-architectures", "x64")
            self.assertFalse(self.output.exists())
            self.assertFalse(self.metadata.exists())
            self.corpus.write_bytes(original)
            self.checksum(self.corpus)


if __name__ == "__main__":
    unittest.main()
