"""Check the actual desktop resource inputs and their recorded provenance."""

from hashlib import sha256
import json
from pathlib import Path
import struct
import unittest
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1] / "resources" / "figma"


class FigmaResources(unittest.TestCase):
    def test_published_resources_match_manifest(self):
        manifest = json.loads((ROOT / "sources.json").read_text(encoding="utf-8"))
        entries = {entry["file"]: entry for entry in manifest["assets"]}
        self.assertEqual(set(entries), {"coastal-house.png", "mountain-study.png",
                                        "playhead-marker.svg", "playhead-line.svg"})
        for name, entry in entries.items():
            with self.subTest(name=name):
                data = (ROOT / name).read_bytes()
                self.assertEqual(len(data), entry["bytes"])
                self.assertEqual(sha256(data).hexdigest(), entry["sha256"])
                if name.endswith(".png"):
                    self.assertEqual(data[:8], b"\x89PNG\r\n\x1a\n")
                    self.assertEqual(struct.unpack(">II", data[16:24]), (1536, 1024))
                else:
                    self.assertTrue(ET.fromstring(data).tag.endswith("svg"))

    def test_all_brush_studies_are_present(self):
        for index in range(1, 7):
            with self.subTest(index=index):
                self.assertEqual((ROOT / f"brush-study-{index}.png").read_bytes()[:8],
                                 b"\x89PNG\r\n\x1a\n")


if __name__ == "__main__":
    unittest.main()
