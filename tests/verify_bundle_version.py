"""Check the configured release and built bundle against the release contract."""
import json
from pathlib import Path
import plistlib
import sys

bundle, version, build, contract_path = Path(sys.argv[1]), sys.argv[2], sys.argv[3], Path(sys.argv[4])
contract = json.loads(contract_path.read_text(encoding='utf-8'))
expected = (contract['version'], contract['bundle_build'])
if (version, build) != expected:
    raise SystemExit('Configured version does not match the release contract')
with (bundle / 'Contents/Info.plist').open('rb') as stream:
    info = plistlib.load(stream)
if (info.get('CFBundleShortVersionString'), info.get('CFBundleVersion')) != expected:
    raise SystemExit('Application bundle version does not match the configured release')
print('BUNDLE_VERSION_OK', version, build)
