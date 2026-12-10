import importlib.util
import json
import os
import pathlib
import plistlib
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('package_native_macos', ROOT / 'cmake/package_native_macos.py')
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

class NativePackageDirectoryTests(unittest.TestCase):
    @unittest.skipUnless(sys.platform == 'darwin', 'Mach-O packaging requires macOS')
    def test_shared_transitive_library_is_not_restored_after_rewriting(self):
        """A library reached directly and through a parent retains bundle-local load names."""
        with tempfile.TemporaryDirectory(prefix='package-shared-source-', dir=ROOT / 'resources') as source_raw, \
             tempfile.TemporaryDirectory(prefix='package-shared-build-', dir=ROOT / 'build') as build_raw:
            source, build = pathlib.Path(source_raw), pathlib.Path(build_raw)
            prefix = build / 'kit'
            libraries = prefix / 'lib'
            libraries.mkdir(parents=True)
            shared = source / 'shared.c'
            parent = source / 'parent.c'
            main = source / 'main.c'
            shared.write_text('int shared(void) { return 1; }\n')
            parent.write_text('extern int shared(void); int parent(void) { return shared(); }\n')
            main.write_text('extern int shared(void), parent(void); int main(void) { return shared() + parent(); }\n')
            common = ['xcrun', 'clang', '-mmacosx-version-min=12.0', '-Wl,-headerpad_max_install_names']
            subprocess.run(common + ['-dynamiclib', str(shared), '-Wl,-install_name,libshared.dylib',
                           '-o', str(libraries / 'libshared.dylib')], check=True, capture_output=True)
            subprocess.run(common + ['-dynamiclib', str(parent), '-L' + str(libraries), '-lshared',
                           '-Wl,-install_name,libparent.dylib', '-o', str(libraries / 'libparent.dylib')],
                           check=True, capture_output=True)
            bundle = build / 'Congregation.app'
            contents = bundle / 'Contents'
            executable = contents / 'MacOS/Congregation'
            executable.parent.mkdir(parents=True)
            (contents / 'Info.plist').write_bytes(plistlib.dumps({
                'CFBundleIdentifier': 'com.iisacc.congregation.package-test',
                'CFBundleExecutable': 'Congregation', 'CFBundlePackageType': 'APPL',
                'CFBundleInfoDictionaryVersion': '6.0'}))
            subprocess.run(common + [str(main), '-L' + str(libraries), '-lshared', '-lparent',
                           '-o', str(executable)], check=True, capture_output=True)
            # Repackaging an existing build must not retain a dependency from
            # an older version when it is outside the new load graph.
            frameworks = contents / 'Frameworks'
            frameworks.mkdir()
            obsolete = frameworks / 'libobsolete.0.dylib'
            obsolete.write_bytes((libraries / 'libshared.dylib').read_bytes())
            subprocess.run(['codesign', '--force', '--sign', '-', str(obsolete)],
                           check=True, capture_output=True)
            packaged = subprocess.run([sys.executable, '-B', str(ROOT / 'cmake/package_native_macos.py'),
                                       '--bundle', str(bundle), '--prefix', str(prefix)],
                                      text=True, capture_output=True)
            self.assertEqual(packaged.returncode, 0, packaged.stdout + packaged.stderr)
            self.assertFalse(obsolete.exists(), 'stale library remained in the packaged bundle')
            installed = contents / 'Frameworks/libshared.dylib'
            self.assertIn('@rpath/libshared.dylib', module.dependencies(installed))
            self.assertIn('@rpath/libshared.dylib', module.dependencies(contents / 'Frameworks/libparent.dylib'))
            self.assertNotIn('libshared.dylib', module.dependencies(installed))
            report = json.loads((build / 'native-bundle-dependencies.json').read_text())
            shared_report = next(row for row in report['binaries'] if row['binary'].endswith('/libshared.dylib'))
            self.assertEqual(shared_report['dependencies'], module.dependencies(installed))

    def test_license_resource_hardlinks_are_preserved(self):
        """Packaging can revisit a linked resource without overwriting its source."""
        with tempfile.TemporaryDirectory(prefix='package-notices-', dir=ROOT / 'resources') as raw:
            root = pathlib.Path(raw)
            source = root / 'source'
            source.mkdir()
            notice = source / 'notice.txt'
            notice.write_text('required notice', encoding='utf-8')
            bundle = root / 'Congregation.app'
            destination = bundle / 'Contents/Resources/licenses'
            destination.mkdir(parents=True)
            os.link(notice, destination / notice.name)
            module.copy_license_notices(root / 'empty-prefix', bundle, [source])
            self.assertTrue(os.path.samefile(notice, destination / notice.name))
            self.assertEqual(notice.read_text(encoding='utf-8'), 'required notice')

    def test_repository_build_guard_allows_only_build_tree_with_build_leaf(self):
        """Reject escaped or misnamed outputs without touching the real build tree."""
        with tempfile.TemporaryDirectory(prefix='builder-root-', dir=ROOT / 'resources') as raw:
            root = pathlib.Path(raw)
            project = root / 'project'
            valid = [project / 'build', project / 'build/iiSDKBuilder/kits/host/Release/app/isolated/build']
            invalid = [project / 'other/build', project / 'build-sibling/build', project / 'build/not-a-build']
            for path in valid + invalid:
                path.mkdir(parents=True, exist_ok=True)
            outside = root / 'outside/build'
            outside.mkdir(parents=True)
            escape = project / 'build/escape'
            escape.symlink_to(outside, target_is_directory=True)
            script = root / 'probe.cmake'
            script.write_text('include("${MODULE}")\ncongregation_require_repository_build("${SOURCE}" "${BINARY}")\n')
            for path in valid + invalid + [escape]:
                result = subprocess.run(['cmake', '-DMODULE=' + str(ROOT / 'cmake/BuildRootGuard.cmake'),
                    '-DSOURCE=' + str(project), '-DBINARY=' + str(path), '-P', str(script)],
                    text=True, capture_output=True)
                with self.subTest(path=path):
                    self.assertEqual(result.returncode == 0, path in valid, result.stdout + result.stderr)

    def test_standard_builder_composes_print_and_current_color_sdks(self):
        """Require the standard app manifest to stage both new SDK dependencies."""
        manifest = json.loads((ROOT / 'iiSDKBuilder.json').read_text(encoding='utf-8'))
        dependencies = set(manifest['app']['depends'])
        self.assertTrue({'iiPrint', 'iiColorManager'} <= dependencies)
        projects = {entry['name']: entry for entry in manifest['sdks']}
        for name, option in (('iiPrint', 'IIPRINT_BUILD_PYTHON'),
                             ('iiColorManager', 'IICOLORMANAGER_BUILD_PYTHON')):
            with self.subTest(name=name):
                self.assertEqual(projects[name]['source'], '../../SDK/' + name)
                self.assertEqual(projects[name]['cache'][option], 'OFF')

    def test_build_script_forwards_explicit_sdk_prefixes(self):
        with tempfile.TemporaryDirectory(prefix='sdk-script-', dir=ROOT / 'resources') as raw:
            root = pathlib.Path(raw)
            capture = root / 'arguments.txt'
            cmake = root / 'cmake'
            cmake.write_text('#!/bin/sh\nprintf "%s\\n" "$@" > "$CAPTURE_FILE"\n', encoding='utf-8')
            cmake.chmod(0o755)
            xcrun = root / 'xcrun'
            xcrun.write_text('#!/bin/sh\nprintf "%s\\n" /fixture/sdk\n', encoding='utf-8')
            xcrun.chmod(0o755)
            selected = root / 'selected sdk'
            environment = dict(os.environ, PATH=str(root) + os.pathsep + os.environ['PATH'], CAPTURE_FILE=str(capture),
                               CONGREGATION_LVUI_PREFIX=str(selected), CONGREGATION_IIGUI_PREFIX=str(root / 'gui'),
                               CONGREGATION_COLOR_MANAGER_PREFIX=str(root / 'color'), CONGREGATION_CORE_PREFIX=str(root / 'core'),
                               CONGREGATION_DOCUMENT_SESSION_PREFIX=str(root / 'document session'),
                               LVUI_HOST_COMPILER=str(root / 'compiler'))
            result = subprocess.run(['/bin/bash', str(ROOT / 'build.sh'), '--configure-only'],
                                    cwd=root, env=environment, text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            arguments = capture.read_text(encoding='utf-8').splitlines()
            self.assertIn('-DCONGREGATION_LVUI_PREFIX=' + str(selected), arguments)
            self.assertIn('-DCONGREGATION_IIGUI_PREFIX=' + str(root / 'gui'), arguments)
            self.assertIn('-DCONGREGATION_COLOR_MANAGER_PREFIX=' + str(root / 'color'), arguments)
            self.assertIn('-DCONGREGATION_CORE_PREFIX=' + str(root / 'core'), arguments)
            self.assertIn('-DCONGREGATION_DOCUMENT_SESSION_PREFIX=' + str(root / 'document session'), arguments)
            self.assertIn('-DLVUI_HOST_COMPILER=' + str(root / 'compiler'), arguments)
            self.assertIn('-DCMAKE_DISABLE_FIND_PACKAGE_LVRS=ON', arguments)

    def test_explicit_sdk_packages_override_the_aggregate_kit(self):
        with tempfile.TemporaryDirectory(prefix='sdk-overrides-', dir=ROOT / 'resources') as raw:
            root = pathlib.Path(raw)
            for package in ('LVUI', 'iiGUI', 'iiColorManager', 'iiSDKCore', 'iiDocumentSession'):
                directory = root / package / 'lib/cmake' / package
                directory.mkdir(parents=True)
                (directory / (package + 'Config.cmake')).touch()
            script = root / 'probe.cmake'
            script.write_text('''include("${MODULE}")
foreach(package IN ITEMS LVUI iiGUI iiColorManager iiSDKCore iiDocumentSession)
  set(${package}_DIR "old-aggregate" CACHE PATH "" FORCE)
  set(prefix "${ROOT}/${package}")
  congregation_override_native_package("${prefix}" "${package}")
  if(NOT "${${package}_DIR}" STREQUAL "${prefix}/lib/cmake/${package}")
    message(FATAL_ERROR "Selected package was not used: ${package}")
  endif()
endforeach()
''', encoding='utf-8')
            command = ['cmake', '-DMODULE=' + str(ROOT / 'cmake/NativeSDKOverrides.cmake'),
                       '-DROOT=' + str(root), '-P', str(script)]
            result = subprocess.run(command, text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            (root / 'iiGUI/lib/cmake/iiGUI/iiGUIConfig.cmake').unlink()
            rejected = subprocess.run(command, text=True, capture_output=True)
            self.assertNotEqual(rejected.returncode, 0)
            self.assertIn('iiGUI', rejected.stdout + rejected.stderr)

    def test_legacy_ui_libraries_are_rejected_by_install_name(self):
        for name in ('@rpath/LVRS.framework/Versions/A/LVRS', '@rpath/libLVRS.1.dylib',
                     '@rpath/libLVRSCore.1.dylib', '@rpath/libLVRSCoreplugin.a',
                     '@rpath/LVRSNative.framework/Versions/A/LVRSNative',
                     '@rpath/QtCore.framework/QtCore', '/kit/lib/libQt6Gui.dylib',
                     r'C:\sdk\qt6core.dll'):
            with self.subTest(name=name):
                self.assertTrue(module.forbidden_ui_dependency(name))
        for name in ('@rpath/libiiSDKCore.dylib', '@rpath/libLVRSCompatible.dylib',
                     '/System/Library/Frameworks/AppKit.framework/AppKit'):
            with self.subTest(name=name):
                self.assertFalse(module.forbidden_ui_dependency(name))

    def test_only_selected_library_directories_are_trusted(self):
        with tempfile.TemporaryDirectory(prefix='package-dirs-', dir=ROOT / 'resources') as raw:
            root = pathlib.Path(raw).resolve()
            prefix, frameworks, selected, other = (root / name for name in ('prefix', 'frameworks', 'selected', 'other'))
            for path in (prefix, frameworks, selected, other):
                path.mkdir()
            library = selected / 'libfixture.dylib'
            library.touch()
            self.assertTrue(module.trusted_library(library, prefix, frameworks, [selected]))
            self.assertFalse(module.trusted_library(other / 'libfixture.dylib', prefix, frameworks, [selected]))
            (selected / 'escape.dylib').symlink_to(other / 'libfixture.dylib')
            self.assertFalse(module.trusted_library(selected / 'escape.dylib', prefix, frameworks, [selected]))

    def test_selected_library_cannot_hide_legacy_ui_behind_a_symlink(self):
        with tempfile.TemporaryDirectory(prefix='package-legacy-', dir=ROOT / 'resources') as raw:
            root = pathlib.Path(raw).resolve()
            legacy = root / 'libLVRSCore.dylib'
            legacy.touch()
            alias = root / 'libpainting.dylib'
            alias.symlink_to(legacy.name)
            with self.assertRaisesRegex(RuntimeError, 'Qt or LVRS'):
                module.validate_selected_library(alias, root, root / 'frameworks', [])
            compatible = root / 'libLVRSCompatible.dylib'
            compatible.touch()
            alias.unlink()
            alias.symlink_to(compatible.name)
            self.assertEqual(module.validate_selected_library(alias, root, root / 'frameworks', []), compatible)

    def test_explicit_linked_library_precedes_stale_prefix_copy(self):
        prefix = pathlib.Path('/kit')
        frameworks = pathlib.Path('/bundle/Frameworks')
        selected = pathlib.Path('/selected')
        candidates = module.library_candidates('libfixture.dylib', prefix, frameworks, [selected])
        self.assertEqual(candidates[0], selected / 'libfixture.dylib')
        self.assertEqual(candidates[1], prefix / 'lib/libfixture.dylib')

    def test_exact_linked_target_precedes_stale_copy_in_another_selected_directory(self):
        stale, actual = pathlib.Path('/other-sdk'), pathlib.Path('/linked-sdk')
        candidates = module.library_candidates('libfixture.dylib', pathlib.Path('/kit'),
            pathlib.Path('/bundle/Frameworks'), [stale, actual], [('libfixture.dylib', actual / 'libfixture.dylib')])
        self.assertEqual(candidates[0], actual / 'libfixture.dylib')
        self.assertEqual(candidates[1], stale / 'libfixture.dylib')

    def test_install_name_alias_selects_the_exact_link_target(self):
        actual = pathlib.Path('/linked-sdk/libfixture.0.11.dylib')
        candidates = module.library_candidates('libfixture.0.dylib', pathlib.Path('/kit'),
            pathlib.Path('/bundle/Frameworks'), [pathlib.Path('/stale')],
            [('libfixture.0.dylib', actual)])
        self.assertEqual(candidates[0], actual)

    def test_staged_canvas_library_wins_over_an_older_kit_copy(self):
        with tempfile.TemporaryDirectory(prefix='package-canvas-', dir=ROOT / 'resources') as raw:
            root = pathlib.Path(raw).resolve()
            prefix, frameworks, selected = root / 'kit', root / 'frameworks', root / 'selected'
            (prefix / 'lib').mkdir(parents=True)
            frameworks.mkdir()
            selected.mkdir()
            name = 'libiiSharedCanvasNative.dylib'
            (prefix / 'lib' / name).touch()
            exact = selected / name
            exact.touch()
            candidates = module.library_candidates(name, prefix, frameworks, [selected], [(name, exact)])
            located = next(path for path in candidates if path.is_file())
            self.assertEqual(module.validate_selected_library(located, prefix, frameworks, [selected]), exact)
            self.assertFalse(module.trusted_library(root / 'unselected' / name, prefix, frameworks, [selected]))

    def test_bundle_arguments_include_shared_sdk_but_omit_static_archive(self):
        with tempfile.TemporaryDirectory(prefix='bundle-sdk-source-', dir=ROOT / 'resources') as source, \
             tempfile.TemporaryDirectory(prefix='bundle-sdk-build-', dir=ROOT / 'build') as output:
            for library_type in ('STATIC', 'SHARED'):
                fixture = pathlib.Path(source) / library_type
                fixture.mkdir()
                (fixture / 'CMakeLists.txt').write_text(
                    'cmake_minimum_required(VERSION 3.31)\nproject(BundleSDK NONE)\n'
                    f'add_library(canvas {library_type} IMPORTED)\n'
                    'set_target_properties(canvas PROPERTIES IMPORTED_LOCATION "/fixture/libcanvas.dylib")\n'
                    'include("${BUNDLE_MODULE}")\n'
                    'congregation_bundle_sdk_arguments(arguments canvas)\n'
                    'file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/arguments.txt" CONTENT "${arguments}")\n',
                    encoding='utf-8')
                build = pathlib.Path(output) / library_type
                result = subprocess.run(['cmake', '-S', str(fixture), '-B', str(build),
                    '-DBUNDLE_MODULE=' + str(ROOT / 'cmake/NativeBundleSDK.cmake')],
                    text=True, capture_output=True)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                arguments = (build / 'arguments.txt').read_text(encoding='utf-8')
                if library_type == 'STATIC':
                    self.assertEqual(arguments, '')
                else:
                    self.assertEqual(arguments.split(';'),
                                     ['--library', '/fixture/libcanvas.dylib', '--library-dir', '/fixture'])

    def test_additional_static_sdk_notices_are_packaged(self):
        with tempfile.TemporaryDirectory(prefix='package-notices-', dir=ROOT / 'resources') as raw:
            root = pathlib.Path(raw)
            prefix, bundle, extra = (root / name for name in ('kit', 'bundle', 'extra'))
            (prefix / 'share/licenses/base').mkdir(parents=True)
            (prefix / 'share/licenses/base/LICENSE').write_text('base')
            (extra / 'iiGraphicAdjust/photocraft').mkdir(parents=True)
            (extra / 'iiGraphicAdjust/photocraft/LICENSE-MIT').write_text('photocraft')
            module.copy_license_notices(prefix, bundle, [extra])
            dest = bundle / 'Contents/Resources/licenses'
            self.assertEqual((dest / 'base/LICENSE').read_text(), 'base')
            self.assertEqual((dest / 'iiGraphicAdjust/photocraft/LICENSE-MIT').read_text(), 'photocraft')
            with self.assertRaises(RuntimeError):
                module.copy_license_notices(prefix, bundle, [root / 'missing'])

if __name__ == '__main__':
    unittest.main()
