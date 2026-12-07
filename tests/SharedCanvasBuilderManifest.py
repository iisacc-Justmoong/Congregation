"""Verify that the standard application manifest composes its canvas SDK."""
import json
from pathlib import Path
import sys

manifest_path = Path(sys.argv[1])
manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
if "iiSharedCanvas" not in manifest["app"]["depends"]:
    raise AssertionError("The standard app build does not stage iiSharedCanvas")
projects = [project for project in manifest["sdks"] if project["name"] == "iiSharedCanvas"]
if len(projects) != 1 or projects[0].get("source") != "../../SDK/iiSharedCanvas":
    raise AssertionError("The canvas SDK source must be composed exactly once")
options = projects[0].get("cache", {})
if options.get("IISHAREDCANVAS_BUILD_QT_API") != "OFF":
    raise AssertionError("The desktop build must select the Qt-free native canvas")
if options.get("IISHAREDCANVAS_BUILD_PYTHON_API") != "OFF":
    raise AssertionError("Cross builds must not require a target Python interpreter")
if projects[0].get("depends") != []:
    raise AssertionError("The builder requires independent SDK manifest entries")
print("SHARED_CANVAS_STANDARD_BUILDER_MANIFEST_OK")
