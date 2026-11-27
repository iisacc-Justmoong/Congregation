"""Verify the independent beta icon set and its native platform selection."""
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
BETA_ROOT = ROOT / "resources/AppIcon/Beta"
BETA_ICONS = BETA_ROOT / "generated"
SCRIPT = r"""
set(CMAKE_SOURCE_DIR "${TEST_ROOT}")
set(CMAKE_BINARY_DIR "${TEST_SCRATCH}")
if(TEST_WINDOWS)
    set(CMAKE_SYSTEM_NAME "Windows")
    set(APPLE FALSE)
    set(WIN32 TRUE)
else()
    set(CMAKE_SYSTEM_NAME "Darwin")
    set(APPLE TRUE)
    set(WIN32 FALSE)
endif()
function(add_custom_target)
endfunction()
function(enable_language)
endfunction()
include("${TEST_ROOT}/cmake/AppIcon.cmake")
if(TEST_WINDOWS)
    file(READ "${TEST_SCRATCH}/AppIcon.rc" generated_rc)
    string(FIND "${generated_rc}" "${TEST_EXPECTED_PLATFORM}" icon_pos)
    if(icon_pos EQUAL -1 OR NOT _app_icon_resources STREQUAL TEST_EXPECTED_MASTER)
        message(FATAL_ERROR "Windows resources do not use the selected icon set")
    endif()
elseif(NOT _app_icon_resources STREQUAL TEST_EXPECTED_PLATFORM)
    message(FATAL_ERROR "macOS resources do not use the selected icon set: ${_app_icon_resources}")
endif()
"""


class BetaAppIconTests(unittest.TestCase):
    """Keep the default icon and the explicitly selected beta icon separate."""

    def assert_selection(self, platform, master, beta, windows):
        """Exercise the real CMake selection with platform-specific inputs."""
        state = ROOT / "resources/.state"
        state.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="beta-icon-selection-", dir=state) as temp:
            script = Path(temp) / "selection.cmake"
            script.write_text(SCRIPT)
            command = ["cmake", f"-DTEST_ROOT={ROOT}", f"-DTEST_SCRATCH={temp}",
                       f"-DTEST_EXPECTED_PLATFORM={platform}", f"-DTEST_EXPECTED_MASTER={master}",
                       f"-DTEST_WINDOWS={'ON' if windows else 'OFF'}"]
            if beta:
                command.append(f"-DCONGREGATION_APP_ICON_VARIANT_DIRECTORY={BETA_ICONS}")
            command += ["-P", str(script)]
            result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_default_and_beta_are_selected_for_both_platforms(self):
        """macOS and Windows use the requested variant without replacing defaults."""
        for beta in (False, True):
            master = BETA_ICONS / "common/Congregation.png" if beta else ROOT / "resources/AppIcon/Congregation.png"
            for windows in (False, True):
                if beta:
                    platform = BETA_ICONS / ("windows/Appicon.ico" if windows else "macos/Appicon.icns")
                else:
                    platform = ROOT / ("resources/Appicon.ico" if windows else "resources/Appicon.icns")
                with self.subTest(beta=beta, windows=windows):
                    self.assert_selection(platform, master, beta, windows)

    def test_beta_manifest_matches_source_and_platform_assets(self):
        """The selected derivatives retain the hash of the supplied beta master."""
        source = BETA_ROOT / "Congregation-beta-concept.png"
        manifest = json.loads((BETA_ICONS / "manifest.json").read_text())
        digest = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
        self.assertEqual(manifest["source"], source.name)
        self.assertEqual(manifest["source_sha256"], digest(source))
        self.assertEqual(digest(BETA_ICONS / "common/Congregation.png"), digest(source))
        for name in ("macos/Appicon.icns", "windows/Appicon.ico"):
            self.assertEqual(manifest["files"][name]["sha256"], digest(BETA_ICONS / name))


if __name__ == "__main__":
    unittest.main()
