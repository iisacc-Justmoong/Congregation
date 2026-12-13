#!/usr/bin/env python3
"""Keep public version claims aligned with both checked-in build contracts."""
import json
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parent.parent


class VersionDocumentation(unittest.TestCase):
    def test_source_and_distribution_versions(self):
        cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        source = json.loads((ROOT / "tests/release_version.json").read_text(encoding="utf-8"))
        distribution = json.loads((ROOT / "resources/iiSDKBuilder/macos-arm64-name-target-version.json").read_text(encoding="utf-8"))
        readme = (ROOT / "README.md").read_text(encoding="utf-8")
        changelog = (ROOT / "docs/Changelog.md").read_text(encoding="utf-8")
        for variable, key in (("CONGREGATION_RELEASE_VERSION", "version"),
                              ("CONGREGATION_RELEASE_BUILD", "bundle_build")):
            match = re.search(rf'set\({variable}\s+"([^"]+)"', cmake)
            self.assertIsNotNone(match, variable)
            self.assertEqual(match.group(1), source[key])
        self.assertIn(f"Default source version: `{source['version']}`; macOS bundle build: `{source['bundle_build']}`", readme)
        self.assertIn(f"distribution override: `{distribution['version']}`; macOS bundle build: `{distribution['bundle_build']}`", readme)
        self.assertIn(f"현재 기본 소스: `{source['version']}`; macOS 번들 빌드: `{source['bundle_build']}`", changelog)


if __name__ == "__main__":
    unittest.main()
