"""A macOS bundle must copy the codec actually selected for linking."""
import pathlib
import plistlib
import subprocess
import sys
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class VideoBundleSelection(unittest.TestCase):
    @unittest.skipUnless(sys.platform == "darwin", "Mach-O packaging requires macOS")
    def test_selected_codec_precedes_stale_directory_and_carries_dependencies(self):
        with tempfile.TemporaryDirectory(prefix="video-bundle-source-", dir=ROOT / "resources") as source_raw, \
             tempfile.TemporaryDirectory(prefix="video-bundle-build-", dir=ROOT / "build") as build_raw:
            source, build = pathlib.Path(source_raw), pathlib.Path(build_raw)
            selected, stale = source / "selected", source / "stale"
            selected.mkdir(); stale.mkdir()
            (source / "helper.c").write_text("int helper(void) { return 1; }\n")
            (source / "selected.c").write_text("extern int helper(void); int codec(void) { return helper(); }\n")
            (source / "stale.c").write_text("int codec(void) { return 0; }\n")
            (source / "main.c").write_text("extern int codec(void); int main(void) { return codec(); }\n")
            clang = ["xcrun", "clang", "-mmacosx-version-min=12.0", "-Wl,-headerpad_max_install_names"]
            def compile_binary(arguments):
                subprocess.run(clang + arguments, check=True, capture_output=True)
            compile_binary(["-dynamiclib", str(source / "helper.c"), "-Wl,-install_name,@rpath/libhelper.dylib",
                            "-o", str(selected / "libhelper.dylib")])
            compile_binary(["-dynamiclib", str(source / "selected.c"), "-L" + str(selected), "-lhelper",
                            "-Wl,-install_name,@rpath/libcodec.dylib", "-o", str(selected / "libcodec.dylib")])
            compile_binary(["-dynamiclib", str(source / "stale.c"), "-Wl,-install_name,@rpath/libcodec.dylib",
                            "-o", str(stale / "libcodec.dylib")])
            (selected / "libstatic.a").write_bytes(b"not a runtime library")

            # Configure the same helper the real app uses, with an imported
            # target selecting one library and pkg-config reporting another.
            (source / "CMakeLists.txt").write_text(f'''cmake_minimum_required(VERSION 3.24)
project(VideoBundleSelection NONE)
add_library(PkgConfig::VisualFFmpeg INTERFACE IMPORTED)
set_target_properties(PkgConfig::VisualFFmpeg PROPERTIES INTERFACE_LINK_LIBRARIES "{selected / 'libcodec.dylib'};{selected / 'libstatic.a'}")
include("{ROOT / 'cmake/NativeVideoBundle.cmake'}")
congregation_video_bundle_arguments(args PkgConfig::VisualFFmpeg "{stale}")
file(WRITE "${{CMAKE_BINARY_DIR}}/bundle-arguments.txt" "${{args}}")
''')
            configured = subprocess.run(["cmake", "-S", str(source), "-B", str(build / "cmake")],
                                        text=True, capture_output=True)
            self.assertEqual(configured.returncode, 0, configured.stdout + configured.stderr)
            arguments = (build / "cmake/bundle-arguments.txt").read_text().split(";")
            self.assertEqual(arguments[:4], ["--library-dir", str(selected), "--library", str(selected / "libcodec.dylib")])
            self.assertEqual(arguments[-2:], ["--library-dir", str(stale)])
            self.assertNotIn(str(selected / "libstatic.a"), arguments)

            bundle = build / "Congregation.app"
            contents = bundle / "Contents"
            executable = contents / "MacOS/Congregation"
            executable.parent.mkdir(parents=True)
            (contents / "Info.plist").write_bytes(plistlib.dumps({
                "CFBundleIdentifier": "com.iisacc.congregation.video-bundle-test",
                "CFBundleExecutable": "Congregation", "CFBundlePackageType": "APPL",
                "CFBundleInfoDictionaryVersion": "6.0"}))
            compile_binary([str(source / "main.c"), "-L" + str(selected), "-lcodec",
                            "-Wl,-rpath," + str(selected), "-o", str(executable)])
            packaged = subprocess.run([sys.executable, "-B", str(ROOT / "cmake/package_native_macos.py"),
                                       "--bundle", str(bundle), "--prefix", str(build / "prefix"), *arguments],
                                      text=True, capture_output=True)
            self.assertEqual(packaged.returncode, 0, packaged.stdout + packaged.stderr)
            frameworks = contents / "Frameworks"
            self.assertTrue((frameworks / "libcodec.dylib").is_file())
            self.assertTrue((frameworks / "libhelper.dylib").is_file())
            dependencies = subprocess.check_output(["otool", "-L", str(frameworks / "libcodec.dylib")], text=True)
            self.assertIn("@rpath/libhelper.dylib", dependencies)


if __name__ == "__main__":
    unittest.main()
