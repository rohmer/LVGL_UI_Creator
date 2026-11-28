"""Exercise real Git checkout filters for embedded and hash-pinned resources."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[3]
FONTS = Path("UICreator/Fonts/builtin")
MODULES = Path("CodeGeneration/MicroPython")


class ByteStableAssetTests(unittest.TestCase):
    def test_git_checkout_keeps_embedded_modules_and_pinned_font_licenses(self):
        catalog = json.loads((ROOT / FONTS / "catalog.json").read_text(encoding="utf-8"))
        licenses = {FONTS / entry["licenseFile"]: entry["licenseSHA256"]
                    for entry in catalog["fonts"] if entry.get("origin") == "upstream"}
        modules = [path.relative_to(ROOT) for path in (ROOT / MODULES).glob("*.py")]
        self.assertTrue(modules)
        self.assertEqual(len(licenses), 8)
        with tempfile.TemporaryDirectory(prefix="lvgl-checkout-contract-") as directory:
            repository = Path(directory) / "repository"
            repository.mkdir()
            for relative in [Path(".gitattributes"), *modules, *licenses]:
                destination = repository / relative
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(ROOT / relative, destination)

            def git(*arguments):
                result = subprocess.run(["git", "-c", "core.longpaths=true", "-C", str(repository), *arguments], capture_output=True)
                if result.returncode:
                    raise AssertionError(result.stderr.decode("utf-8", errors="replace"))
                return result

            git("init", "--quiet", "--template=")
            git("-c", "core.autocrlf=false", "add", "--all")
            for autocrlf, eol in [("false", "lf"), ("true", "crlf")]:
                with self.subTest(autocrlf=autocrlf, eol=eol):
                    checkout = Path(directory) / ("checkout-" + eol)
                    git("-c", "core.autocrlf=" + autocrlf, "-c", "core.eol=" + eol,
                        "checkout-index", "--all", "--force", "--prefix=" + checkout.as_posix() + "/")
                    for relative in modules:
                        actual = (checkout / relative).read_bytes()
                        self.assertNotIn(b"\r\n", actual, str(relative))
                        # Embedding reads UTF-8 text and writes canonical LF. Its
                        # output must remain byte-identical to the source checkout.
                        self.assertEqual(actual, (ROOT / relative).read_text(encoding="utf-8-sig").encode("utf-8"), str(relative))
                    for relative, expected in licenses.items():
                        self.assertEqual(hashlib.sha256((checkout / relative).read_bytes()).hexdigest(), expected, str(relative))


if __name__ == "__main__":
    unittest.main()
