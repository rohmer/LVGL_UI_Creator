"""Language-model selection and pruning without runtime language guesses."""
import base64
import copy
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import trie_assets

ROOT = Path(__file__).resolve().parents[3]
MODEL_A = b"NGTR\x03\0\0\0\x04\0\0\0\0\0\0\0\0\x02\0\x02a\x01\x01a\x01\x01"


class MultilingualTrieAssets(unittest.TestCase):
    def settings(self):
        return {"multiLanguage": True, "language": "fr-FR", "trieId": "french",
                "languages": [{"language": "fr-FR", "trieId": "french"},
                              {"language": "en-US", "trieId": "english"},
                              {"language": "ar-SA", "trieId": ""}]}

    def test_legacy_and_inferred_default(self):
        legacy = trie_assets.normalize_language_settings({})
        self.assertFalse(legacy["multiLanguage"])
        self.assertEqual(legacy["languages"], [{"language": "en-US", "trieId": "builtin-en-us",
                                             "trieSizeKiB": 0, "rightToLeft": False}])
        inferred = trie_assets.normalize_language_settings({"multiLanguage": True,
            "languages": [{"language": "fr-FR", "trieId": "custom", "trieSizeKiB": 16}]})
        self.assertEqual((inferred["language"], inferred["trieId"], inferred["trieSizeKiB"]),
                         ("fr-FR", "custom", 16))

    def test_enabled_profiles_reference_all_models_and_directions(self):
        settings = self.settings()
        profiles = trie_assets.language_profiles(settings)
        self.assertEqual(len(profiles), 3)
        self.assertTrue(profiles[2]["rightToLeft"])
        self.assertEqual(trie_assets.references({"advancedKeyboard": dict(settings, enabled=True)}),
                         {"french", "english"})
        self.assertEqual(trie_assets.references({"advancedKeyboard": dict(settings, enabled=False)}), set())

    def test_disabled_option_retains_choices_but_uses_only_default(self):
        settings = self.settings(); settings["multiLanguage"] = False
        self.assertEqual(len(trie_assets.normalize_language_settings(settings)["languages"]), 3)
        self.assertEqual([p["language"] for p in trie_assets.language_profiles(settings)], ["fr-FR"])
        self.assertEqual(trie_assets.references({"obj": [{"base": {}, "advancedKeyboard": settings}]}), {"french"})
        moved = trie_assets.normalize_language_settings({"language": "fr-FR", "languages": [{"language": "en-US"}]})
        self.assertEqual([p["language"] for p in moved["languages"]], ["fr-FR"])

    def test_top_level_default_is_authoritative(self):
        settings = self.settings()
        settings.update(trieId="replacement", rightToLeft=True, trieSizeKiB=256)
        normalized = trie_assets.normalize_language_settings(settings)
        self.assertEqual(normalized["languages"][0], {"language": "fr-FR", "trieId": "replacement",
                                                      "trieSizeKiB": 256, "rightToLeft": True})
        self.assertEqual(settings["languages"][0]["trieId"], "french", "Normalization mutated caller metadata")

    def test_invalid_profile_configurations_are_rejected_even_when_inactive(self):
        invalid = [{"multiLanguage": 1}, {"multiLanguage": True, "languages": []},
                   {"languages": {}}, {"languages": [{"trieId": "missing-language"}]},
                   {"languages": [{"language": "xx-XX"}]},
                   {"languages": [{"language": "en-US"}, {"language": "en-US"}]},
                   {"languages": [{"language": "fr-FR", "rightToLeft": 1}]},
                   {"languages": [{"language": "fr-FR", "trieSizeKiB": True}]},
                   {"languages": [{"language": "fr-FR", "trieSizeKiB": 32}]},
                   {"languages": [{"language": "fr-FR", "trieId": "bad\0id"}]},
                   {"multiLanguage": True, "language": "fr-FR", "languages": [{"language": "en-US"}]},
                   {"languages": [{"language": "en-US"}] * 15}]
        for settings in invalid:
            with self.subTest(settings=settings), self.assertRaises(ValueError):
                trie_assets.normalize_language_settings(settings)

    def test_prepare_retains_alternate_models_and_prunes_inactive_choices(self):
        records = []
        for identity, letter in (("english", b"a"), ("french", b"b"), ("unused", b"c")):
            model = MODEL_A.replace(b"a", letter)
            records.append({"id": identity, "name": identity, "data": base64.b64encode(model).decode()})
        document = {"obj": [{"base": {}, "advancedKeyboard": self.settings()}], "tries": records}
        report = trie_assets.prepare(document, ROOT, prune=True)
        self.assertEqual(report["referencedTries"], ["english", "french"])
        self.assertEqual({r["id"] for r in document["tries"]}, {"english", "french"})
        single = copy.deepcopy(document); single["obj"][0]["advancedKeyboard"]["multiLanguage"] = False
        trie_assets.prepare(single, ROOT, prune=True)
        self.assertEqual([r["id"] for r in single["tries"]], ["french"])


if __name__ == "__main__":
    unittest.main()
