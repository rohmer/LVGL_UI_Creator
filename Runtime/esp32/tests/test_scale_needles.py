import base64
import copy
import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import feature_plan


class ScaleNeedles(unittest.TestCase):
    def document(self, kind):
        root = Path(__file__).resolve().parents[3]
        image = {"name": "needle.png", "sourceData": base64.b64encode((root / "Tests/Fixtures/Images/sample.png").read_bytes()).decode()}
        return {"formatVersion": 2, "lvglVersion": "9.6.0", "runtimeTarget": "9.6",
                "canvas": {"width": 320, "height": 240},
                "images": [{"id": "needle", "name": "Needle", "image": image}],
                "obj": [{"oid": 0, "par": -1, "base": {}, "scale": {"mode": 8, "needleType": kind,
                    "needleImage": {"asset": image, "imageId": "needle"}, "needlePivot": {"x": 0, "y": 0}}}]}

    def test_image_needle_requires_image_widget_but_no_line_widget(self):
        plan = feature_plan.analyze_projects([self.document("image")])
        self.assertIn("SCALE", plan["enabledFeatures"])
        self.assertIn("IMAGE", plan["enabledFeatures"])
        self.assertNotIn("LINE", plan["enabledFeatures"])

    def test_line_and_no_needle_do_not_deploy_the_remembered_image(self):
        for kind in ("none", "line"):
            with self.subTest(kind=kind):
                document = self.document(kind)
                original = copy.deepcopy(document)
                optimized = feature_plan.optimize_document(document)
                self.assertIsNone(optimized["obj"][0]["scale"]["needleImage"])
                self.assertEqual(optimized["images"], [])
                self.assertNotIn("sourceData", json.dumps(optimized))
                features = feature_plan.analyze_projects([document])["enabledFeatures"]
                self.assertNotIn("IMAGE", features)
                self.assertEqual("LINE" in features, kind == "line")
                self.assertEqual(document, original)

    def test_another_widget_can_keep_the_same_remembered_project_image(self):
        document = self.document("none")
        document["obj"].append({"oid": 1, "par": -1, "base": {"imageId": "needle"}, "img": {"asset": {"projectImage": "needle"}}})
        self.assertEqual(len(feature_plan.optimize_document(document)["images"]), 1)

    def test_unrelated_unused_catalog_entries_remain_unchanged(self):
        document = self.document("none")
        extra = copy.deepcopy(document["images"][0]); extra["id"] = "unrelated"; extra["name"] = "Unrelated"
        document["images"].append(extra)
        self.assertEqual(feature_plan.optimize_document(document)["images"], [extra])

    def test_legacy_gauge_still_selects_only_the_line_widget(self):
        document = self.document("line"); document["obj"][0]["scale"].pop("needleType")
        document["obj"][0]["scale"]["variant"] = "gauge"
        features = feature_plan.analyze_projects([document])["enabledFeatures"]
        self.assertIn("LINE", features)
        self.assertNotIn("IMAGE", features)


if __name__ == "__main__":
    unittest.main()
