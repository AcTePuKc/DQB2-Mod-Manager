"""Run with Python 3.10+ against tiny synthetic files. No native modules required."""
import copy
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
EXAMPLE = ROOT / "docs/room-labels.example.json"


class RoomManifest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.pack = Path(tmp.name) / "sample"
        self.pack.mkdir()
        self.output = self.pack / "manifest.json"
        self.labels = self.pack / "input.json"
        self.example = json.loads(EXAMPLE.read_text(encoding="utf-8"))
        for suffix, data in (("IDX", b"i"), ("BIN", b"b")):
            (self.pack / ("LINKDATA_PATCH." + suffix)).write_bytes(data)

    def generate(self, *extra, ok=True):
        result = subprocess.run(
            [sys.executable, "-B", str(ROOT / "tools/make_localization_manifest.py"),
             str(self.pack), "--name", "Sample", "--locale", "xx", "--version", "1", *extra],
            capture_output=True)
        self.assertEqual(result.returncode, 0 if ok else 1, result.stderr)
        self.assertFalse((self.pack.parent / "selection.json").exists())
        self.assertEqual((self.pack / "LINKDATA_PATCH.IDX").read_bytes(), b"i")
        self.assertEqual((self.pack / "LINKDATA_PATCH.BIN").read_bytes(), b"b")

    def test_legacy(self):
        self.generate()
        original = self.output.read_bytes()
        self.assertEqual(json.loads(original)["schema"], 1)
        self.assertNotIn("room_labels", json.loads(original))
        self.generate("--room-labels", str(EXAMPLE), ok=False)
        self.assertEqual(self.output.read_bytes(), original)

    def test_v2(self):
        self.generate("--room-labels", str(EXAMPLE))
        doc = json.loads(self.output.read_bytes())
        self.assertEqual(doc["schema"], 2)
        self.assertEqual(doc["room_labels"], self.example)

    def test_field_gender(self):
        for value in (None, 1, "P", "f", "F ", [], {} , "F"):
            self.example["field_gender"] = value
            self.labels.write_text(json.dumps(self.example), encoding="utf-8")
            self.generate("--room-labels", str(self.labels), ok=value == "F")
            self.assertEqual(self.output.exists(), value == "F")
        self.assertEqual(json.loads(self.output.read_bytes())["room_labels"], self.example)

    def test_invalid(self):
        samples = ['{"encoding":1,"encoding":2}', 'null', '[]']
        for bad in [None, "a", "a  ", " a ", "a\t ", "a\0 ", "%s ", "x" * 17 + " ", "☆" * 11 + " "]:
            obj = copy.deepcopy(self.example)
            obj["sizes"]["tiny"]["N"] = bad
            samples.append(json.dumps(obj))
        for sample in samples:
            with self.subTest(sample=sample[:50]):
                self.labels.write_text(sample, encoding="utf-8")
                self.generate("--room-labels", str(self.labels), ok=False)
                self.assertFalse(self.output.exists())


if __name__ == "__main__":
    unittest.main()
