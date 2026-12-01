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
                             sha256=hashlib.sha256(image).hexdigest())
        self.write_sidecars()

    def write_sidecars(self):
        Path(str(self.setup) + ".sha256").write_text(
            self.producer["sha256"] + "  " + self.setup.name + "\n", encoding="ascii")
        Path(str(self.setup) + ".manifest.json").write_text(json.dumps(self.producer), encoding="utf-8")

    def check_both(self, expected):
        script = self.work / "validate.cmake"
        script.write_text(f'set(RELEASE_VERSION "0.9.6.2")\n'
                          f'set(CORPUS_WORKBENCH_INSTALLER "{self.setup.as_posix()}")\n'
                          f'include("{(ROOT / "Packaging/CorpusWorkbench.cmake").as_posix()}")\n', encoding="utf-8")
        result = subprocess.run([CMAKE, "-P", str(script)], cwd=self.work, capture_output=True, text=True)
        self.assertEqual(result.returncode == 0, expected, result.stdout + result.stderr)
        if POWERSHELL:
            ps = self.work / "validate.ps1"
            ps.write_text("$ErrorActionPreference='Stop'\n"
                          f". '{ROOT / 'Packaging/PeTools.ps1'}'\n"
                          f". '{ROOT / 'Packaging/CorpusWorkbenchTools.ps1'}'\n"
                          f"Get-UICreatorCorpusWorkbench -Installer '{self.setup}' -Version '0.9.6.2' | Out-Null\n",
                          encoding="utf-8")
            result = subprocess.run([POWERSHELL, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(ps)],
                                    cwd=self.work, capture_output=True, text=True)
            self.assertEqual(result.returncode == 0, expected, result.stdout + result.stderr)

    def test_verified_matching_setup_is_accepted_by_both_build_entry_points(self):
        self.check_both(True)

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
