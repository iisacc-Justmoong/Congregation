"""Close the native bundle's Mach-O dependency graph and sign its local result."""
import argparse
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from native_dependency_policy import forbidden_ui_dependency


def run(*args):
    return subprocess.check_output(args, text=True, stderr=subprocess.STDOUT)


def dependencies(binary):
    # Universal binaries contain a separate, unindented header for each
    # architecture. Only compatibility-version lines are load commands; the
    # headers must never be interpreted as extra library names.
    return list(dict.fromkeys(
        line.strip().split(" (compatibility version ", 1)[0]
        for line in run("otool", "-L", str(binary)).splitlines()
        if " (compatibility version " in line
    ))


def rpaths(binary):
    output = run("otool", "-l", str(binary)).splitlines()
    found = []
    for index, line in enumerate(output):
        if line.strip() == "cmd LC_RPATH":
            found.append(output[index + 2].strip().split("path ", 1)[1].split(" (offset", 1)[0])
    return list(dict.fromkeys(found))


def system(name):
    return name.startswith(("/System/Library/", "/usr/lib/"))


def trusted_library(path, prefix, frameworks, library_dirs):
    resolved = path.resolve()
    return (resolved.is_relative_to(prefix) or resolved.is_relative_to(frameworks)
            or any(resolved.parent == directory for directory in library_dirs))


def validate_selected_library(path, prefix, frameworks, library_dirs):
    resolved = path.resolve()
    if forbidden_ui_dependency(resolved):
        raise RuntimeError("Qt or LVRS dependency selected from: " + str(resolved))
    if not trusted_library(resolved, prefix, frameworks, library_dirs):
        raise RuntimeError("Dependency escapes the installed native kit: " + str(resolved))
    return resolved


def library_candidates(filename, prefix, frameworks, library_dirs, linked_libraries=()):
    # A directory can contain stale copies of other SDKs; exact linked targets
    # must win even when another selected directory appears earlier.
    return ([path for alias, path in linked_libraries if alias == filename]
            + [directory / filename for directory in library_dirs]
            + [prefix / "lib" / filename, frameworks / filename])


def copy_distinct(source, destination):
    """Retain an existing resource hardlink; copy only genuinely distinct files."""
    if os.path.exists(destination) and os.path.samefile(source, destination):
        return str(destination)
    return shutil.copy2(source, destination)


def copy_license_notices(prefix, bundle, additional):
    destination = bundle / "Contents/Resources/licenses"
    notices = prefix / "share/licenses"
    if notices.is_dir():
        shutil.copytree(notices, destination, dirs_exist_ok=True, copy_function=copy_distinct)
    for notices in additional:
        if not notices.is_dir():
            raise RuntimeError("Required license directory is missing: " + str(notices))
        shutil.copytree(notices, destination, dirs_exist_ok=True, copy_function=copy_distinct)


def prune_obsolete_libraries(frameworks, completed):
    """Keep only dylibs in the verified load graph when rebuilding a bundle.

    This packager stages its complete runtime dependency closure above; a dylib
    left by an earlier build is neither signed as part of that closure nor a
    required runtime input. Restrict removal to the bundle's Frameworks files.
    """
    for path in frameworks.glob("*.dylib"):
        if path not in completed and (path.is_file() or path.is_symlink()):
            path.unlink()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--bundle", type=pathlib.Path, required=True)
    parser.add_argument("--prefix", type=pathlib.Path, required=True)
    parser.add_argument("--library-dir", action="append", type=pathlib.Path, default=[])
    parser.add_argument("--library", action="append", type=pathlib.Path, default=[])
    parser.add_argument("--license-dir", action="append", type=pathlib.Path, default=[])
    args = parser.parse_args()
    bundle, prefix = args.bundle.resolve(), args.prefix.resolve()
    library_dirs = [path.resolve() for path in args.library_dir]
    linked_libraries = []
    for path in args.library:
        path = path.resolve()
        identities = dependencies(path)
        if not identities:
            raise RuntimeError("Linked library has no install name: " + str(path))
        linked_libraries.append((path.name, path))
        linked_libraries.append((pathlib.Path(identities[0]).name, path))
    executable = bundle / "Contents/MacOS/Congregation"
    frameworks = bundle / "Contents/Frameworks"
    frameworks.mkdir(parents=True, exist_ok=True)
    queue = [(executable, executable)]
    completed = set()
    # A dependency can be reached from several parents. Copy it exactly once:
    # copying the original again after rewriting it silently restores its old
    # install names and invalidates the already-processed dependency graph.
    staged_sources = {}
    minimum_versions = {}
    while queue:
        binary, source = queue.pop(0)
        if binary in completed:
            continue
        completed.add(binary)
        source_paths = rpaths(source)
        linked = dependencies(binary)
        for dependency in linked:
            if forbidden_ui_dependency(dependency):
                raise RuntimeError("Qt or LVRS dependency in native bundle: " + dependency)
            if system(dependency):
                continue
            filename = pathlib.Path(dependency).name
            if binary != executable and filename == binary.name:
                continue  # dylib install id, not another dependency
            candidates = library_candidates(filename, prefix, frameworks, library_dirs, linked_libraries)
            if dependency.startswith("@loader_path/"):
                candidates.insert(0, source.parent / dependency.removeprefix("@loader_path/"))
            elif dependency.startswith("@executable_path/"):
                candidates.insert(0, executable.parent / dependency.removeprefix("@executable_path/"))
            elif dependency.startswith("@rpath/"):
                suffix = dependency.removeprefix("@rpath/")
                for entry in source_paths:
                    entry = entry.replace("@loader_path", str(source.parent)).replace("@executable_path", str(executable.parent))
                    candidates.append(pathlib.Path(entry) / suffix)
            elif dependency.startswith("/"):
                candidates.insert(0, pathlib.Path(dependency))
            located = next((path for path in candidates if path.is_file()), None)
            if located is None:
                raise RuntimeError("Unresolved native dependency: " + dependency)
            located = validate_selected_library(located, prefix, frameworks, library_dirs)
            destination = frameworks / filename
            if destination not in staged_sources:
                if located != destination.resolve() or not destination.exists():
                    shutil.copy2(located, destination)
                subprocess.run(["chmod", "u+w", str(destination)], check=True)
                staged_sources[destination] = located
                queue.append((destination, located))
            elif located != staged_sources[destination] and located != destination.resolve():
                raise RuntimeError("Different native libraries share a bundle name: " + str(destination))
            if dependency != "@rpath/" + filename:
                subprocess.run(["install_name_tool", "-change", dependency, "@rpath/" + filename, str(binary)], check=True, capture_output=True)
        if binary != executable and (not linked or linked[0] != "@rpath/" + binary.name):
            subprocess.run(["install_name_tool", "-id", "@rpath/" + binary.name, str(binary)], check=True, capture_output=True)
        for entry in rpaths(binary):
            if entry.startswith("/"):
                subprocess.run(["install_name_tool", "-delete_rpath", entry, str(binary)], check=True, capture_output=True)
        required = "@executable_path/../Frameworks" if binary == executable else "@loader_path"
        if required not in rpaths(binary):
            result = subprocess.run(["install_name_tool", "-add_rpath", required, str(binary)],
                                    capture_output=True, text=True)
            if result.returncode:
                # A third-party dylib may have no room for a new load command.
                # Its rewritten @rpath dependencies remain resolvable through
                # the executable's bundle-local runpath on the dyld load chain.
                # Other errors, and failures on the executable itself, remain
                # fatal: the bundle must never fall back to an external path.
                no_header_space = "larger updated load commands do not fit" in result.stderr
                executable_runpath = "@executable_path/../Frameworks" in rpaths(executable)
                if binary == executable or not no_header_space or not executable_runpath:
                    raise RuntimeError("Cannot add bundle runpath to " + str(binary) + ": " + result.stderr.strip())
        versions = re.findall(r"minos\s+(\d+(?:\.\d+){1,2})", run("xcrun", "vtool", "-show-build", str(binary)))
        if any((tuple(map(int, version.split("."))) + (0,0))[:3] > (12, 0, 0) for version in versions):
            raise RuntimeError("A native dependency requires a newer OS: " + str(binary) + " " + str(versions))
        minimum_versions[binary] = versions
    # Re-read the finished bundle, not an earlier snapshot: another parent may
    # otherwise have overwritten a library after it was checked. Every private
    # load command must resolve through the bundle-local runpath.
    report = []
    for binary in sorted(completed):
        linked = dependencies(binary)
        for dependency in linked:
            if forbidden_ui_dependency(dependency):
                raise RuntimeError("Qt or LVRS dependency in native bundle: " + dependency)
            if system(dependency):
                continue
            filename = pathlib.Path(dependency).name
            if dependency != "@rpath/" + filename or not (frameworks / filename).is_file():
                raise RuntimeError("Native bundle dependency is not bundle-local: " + dependency)
        report.append({"binary": str(binary.relative_to(bundle)), "minos": minimum_versions[binary],
                       "dependencies": linked, "rpaths": rpaths(binary)})
    prune_obsolete_libraries(frameworks, completed)
    copy_license_notices(prefix, bundle, [path.resolve() for path in args.license_dir])
    for binary in sorted(completed - {executable}):
        subprocess.run(["codesign", "--force", "--sign", "-", str(binary)], check=True, capture_output=True)
    subprocess.run(["codesign", "--force", "--sign", "-", str(bundle)], check=True, capture_output=True)
    subprocess.run(["codesign", "--verify", "--deep", "--strict", str(bundle)], check=True, capture_output=True)
    output = bundle.parent / "native-bundle-dependencies.json"
    output.write_text(json.dumps({"qt": False, "lvrs": False, "minimum_macos": "12.0", "binaries": report}, indent=2) + "\n")
    print("NATIVE_BUNDLE_OK", len(report), "Mach-O images; closed dependency graph; ad-hoc signature verified")


if __name__ == "__main__":
    main()
