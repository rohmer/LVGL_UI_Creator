"""Exercise both entry points that reject an unverified nested installer."""
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[3]
CMAKE = shutil.which("cmake")
POWERSHELL = shutil.which("pwsh.exe") or shutil.which("powershell.exe")


@unittest.skipUnless(CMAKE, "CMake is required for packaging validation")
class WorkbenchDependencyTests(unittest.TestCase):
    def setUp(self):
        scratch = ROOT / "build/workbench-dependency-tests"
        scratch.mkdir(parents=True, exist_ok=True)
        directory = tempfile.TemporaryDirectory(prefix="run-", dir=scratch)
        self.addCleanup(directory.cleanup)
        self.work = Path(directory.name)
        self.setup = self.work / "CorpusWorkbench-0.9.6.2-windows-x64-setup.exe"
        image = bytearray(512)
        image[:2] = b"MZ"
        struct.pack_into("<I", image, 0x3c, 0x80)
        image[0x80:0x84] = b"PE\0\0"
        struct.pack_into("<H", image, 0x84, 0x14c)
        struct.pack_into("<H", image, 0x94, 224)
        struct.pack_into("<H", image, 0x98, 0x10b)
        # Synthetic headers are validated only, never executed.
        self.setup.write_bytes(image)
        self.producer = dict(file=self.setup.name, version="0.9.6.2", bytes=len(image),
                             sha256=hashlib.sha256(image).hexdigest(), runtimeIdentifier="win-x64")
        self.write_sidecars()

    def write_sidecars(self):
        Path(str(self.setup) + ".sha256").write_text(
            self.producer["sha256"] + "  " + self.setup.name + "\n", encoding="ascii")
        Path(str(self.setup) + ".manifest.json").write_text(json.dumps(self.producer), encoding="utf-8")

    def check_both(self, expected, architecture="x64"):
        script = self.work / "validate.cmake"
        script.write_text(f'set(RELEASE_VERSION "0.9.6.2")\n'
                          f'set(APPLICATION_ARCHITECTURE "{architecture}")\n'
                          f'set(CORPUS_WORKBENCH_INSTALLER "{self.setup.as_posix()}")\n'
                          f'include("{(ROOT / "Packaging/CorpusWorkbench.cmake").as_posix()}")\n', encoding="utf-8")
        result = subprocess.run([CMAKE, "-P", str(script)], cwd=self.work, capture_output=True, text=True)
        self.assertEqual(result.returncode == 0, expected, result.stdout + result.stderr)
        if POWERSHELL:
            ps = self.work / "validate.ps1"
            ps.write_text("$ErrorActionPreference='Stop'\n"
                          f". '{ROOT / 'Packaging/PeTools.ps1'}'\n"
                          f". '{ROOT / 'Packaging/CorpusWorkbenchTools.ps1'}'\n"
                          f"Get-UICreatorCorpusWorkbench -Installer '{self.setup}' -Version '0.9.6.2' -Architecture '{architecture}' | Out-Null\n",
                          encoding="utf-8")
            result = subprocess.run([POWERSHELL, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(ps)],
                                    cwd=self.work, capture_output=True, text=True)
            self.assertEqual(result.returncode == 0, expected, result.stdout + result.stderr)

    def test_verified_matching_setup_is_accepted_by_both_build_entry_points(self):
        self.check_both(True)

    def test_verified_x86_setup_is_accepted_without_a_64_bit_payload(self):
        self.setup = self.setup.with_name(self.setup.name.replace("x64", "x86"))
        self.setup.write_bytes(self.work.joinpath(self.producer["file"]).read_bytes())
        self.producer.update(file=self.setup.name, runtimeIdentifier="win-x86")
        self.write_sidecars()
        self.check_both(True, "x86")

    def test_wrong_or_missing_runtime_architecture_is_rejected(self):
        for runtime in ("win-x86", "linux-x64", None):
            with self.subTest(runtime=runtime):
                self.producer["runtimeIdentifier"] = runtime
                self.write_sidecars()
                self.check_both(False)

    def test_combined_installer_requires_both_matching_children(self):
        x86 = self.setup.with_name(self.setup.name.replace("x64", "x86"))
        x86.write_bytes(self.setup.read_bytes())
        producer = dict(self.producer, file=x86.name, runtimeIdentifier="win-x86")
        Path(str(x86) + ".sha256").write_text(producer["sha256"] + "  " + x86.name + "\n")
        Path(str(x86) + ".manifest.json").write_text(json.dumps(producer))
        for candidate, expected in ((x86, True), (self.setup, False), (self.work / "missing.exe", False)):
            script = self.work / "combined.cmake"
            script.write_text(f'set(RELEASE_VERSION "0.9.6.2")\nset(CORPUS_WORKBENCH_COMBINED ON)\n'
                              f'set(CORPUS_WORKBENCH_INSTALLER "{self.setup.as_posix()}")\n'
                              f'set(CORPUS_WORKBENCH_INSTALLER_X86 "{candidate.as_posix()}")\n'
                              f'include("{(ROOT / "Packaging/CorpusWorkbench.cmake").as_posix()}")\n')
            result = subprocess.run([CMAKE, "-P", str(script)], cwd=self.work, capture_output=True, text=True)
            self.assertEqual(result.returncode == 0, expected, result.stdout + result.stderr)

    @unittest.skipUnless(POWERSHELL, "PowerShell is required for the companion package frontend")
    def test_companion_frontend_keeps_all_release_version_components(self):
        # Execute the frontend's actual version assignment against small source
        # trees, rather than duplicating its regular expression in the test.
        script = self.work / "companion-version.ps1"
        script.write_text("$ErrorActionPreference='Stop'\n"
                          f"$ast=[Management.Automation.Language.Parser]::ParseFile('{ROOT / 'Packaging/BuildCorpusTools.ps1'}',[ref]$null,[ref]$null)\n"
                          "$assignment=$ast.Find({param($node) $node -is [Management.Automation.Language.AssignmentStatementAst] -and $node.Left.Extent.Text -eq '$version'},$true)\n"
                          f"$repo='{self.work}'\n"
                          "foreach($expected in @('0.9.6','0.9.6.2')){\n"
                          "[IO.File]::WriteAllText((Join-Path $repo 'CMakeLists.txt'),\"project(Example VERSION $expected LANGUAGES NONE)\")\n"
                          "Invoke-Expression $assignment.Extent.Text\n"
                          "if($version -ne $expected){throw \"Companion version truncated: $version\"}\n}\n")
        result = subprocess.run([POWERSHELL, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(script)],
                                cwd=self.work, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_companion_cpack_supports_three_and_four_component_release_versions(self):
        payload = self.work / "payload"
        payload.mkdir()
        (payload / "corpus-tools-manifest.json").write_text("{}")
        for version, accepted in (("0.9.6", True), ("0.9.6.2", True), ("0.9.6.2.1", False),
                                  ("0.9.a", False), ("0x9x6", False), ("0.9.6x2", False)):
            build = self.work / ("cpack-" + version)
            result = subprocess.run([CMAKE, "-S", str(ROOT / "Packaging/CorpusTools"), "-B", str(build),
                                     "-DTOOLS_ARCHITECTURE=x86", "-DRELEASE_VERSION=" + version,
                                     "-DTOOLS_PAYLOAD=" + str(payload)], cwd=self.work, capture_output=True, text=True)
            with self.subTest(version=version):
                self.assertEqual(result.returncode == 0, accepted, result.stdout + result.stderr)
                if accepted:
                    config = (build / "CPackConfig.cmake").read_text()
                    self.assertIn(f'set(CPACK_PACKAGE_FILE_NAME "AdvancedKeyboard-CorpusTools-{version}-windows-x86")', config)

    def test_missing_setup_is_rejected(self):
        self.setup.unlink()
        self.check_both(False)

    def test_missing_checksum_is_rejected(self):
        Path(str(self.setup) + ".sha256").unlink()
        self.check_both(False)

    def test_wrong_checksum_filename_is_rejected(self):
        Path(str(self.setup) + ".sha256").write_text(self.producer["sha256"] + "  another.exe\n")
        self.check_both(False)

    def test_changed_executable_is_rejected(self):
        self.setup.write_bytes(self.setup.read_bytes() + b"tampered")
        self.check_both(False)

    def test_missing_producer_is_rejected(self):
        Path(str(self.setup) + ".manifest.json").unlink()
        self.check_both(False)

    def test_malformed_producer_is_rejected(self):
        Path(str(self.setup) + ".manifest.json").write_text("{unfinished")
        self.check_both(False)

    def test_producer_version_must_match_parent(self):
        self.producer["version"] = "0.9.6.1"
        self.write_sidecars()
        self.check_both(False)

    def test_producer_filename_must_match_setup(self):
        self.producer["file"] = "renamed.exe"
        self.write_sidecars()
        self.check_both(False)

    def test_producer_size_must_match_bytes(self):
        self.producer["bytes"] += 1
        self.write_sidecars()
        self.check_both(False)

    def test_producer_checksum_must_match_bytes(self):
        self.producer["sha256"] = "0" * 64
        Path(str(self.setup) + ".manifest.json").write_text(json.dumps(self.producer))
        self.check_both(False)

    def test_parent_version_cannot_use_previous_setup(self):
        previous = self.setup.with_name(self.setup.name.replace("0.9.6.2", "0.9.6.1"))
        self.setup.rename(previous)
        self.setup = previous
        self.check_both(False)

    def test_non_executable_with_self_consistent_sidecars_is_rejected(self):
        self.setup.write_bytes(b"a download error instead of an executable")
        self.producer.update(bytes=self.setup.stat().st_size, sha256=hashlib.sha256(self.setup.read_bytes()).hexdigest())
        self.write_sidecars()
        self.check_both(False)


if __name__ == "__main__":
    unittest.main()
