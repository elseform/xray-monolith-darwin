#!/usr/bin/env python3
"""Assemble the signed Anomaly Editors app.

Layout:
  <out>/Contents/MacOS/AnomalyEditors          launcher, system libraries only
  <out>/Contents/MacOS/<Helper>                editor tools
  <out>/Contents/Frameworks/*.dylib            one DXMT copy, shared by the helpers
  <out>/Contents/Resources/editors.json        helper names the launcher lists
  <out>/Contents/Resources/licenses/*          bundled component notices and licenses
  <out>/Contents/Resources/BUILD-MANIFEST.json
  <out>/Contents/Info.plist
  <out>.SHA256SUMS                             with --checksums: final signed binaries and manifests

Executables stay where Ninja linked them. This script copies them into one bundle
under builds/darwin/editors and rewrites helper dependencies to @rpath. The
launcher is not given DXMT. One shared Icon Composer icon is compiled into the
asset catalog and .icns fallback. Game client bundles
under builds/darwin/dev are refused.
"""
import argparse
import datetime
import hashlib
import json
import os
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

SYSTEM_PREFIXES = ("/System/", "/usr/lib/")
REQUIRED_DYLIBS = ("d3d11.dylib", "dxgi.dylib", "winemetal.dylib")
EDITOR_CORE_SYMBOLS = ("xr_editor_set_project", "editor_prepare_filesystem")


def run(*cmd, capture=False):
    result = subprocess.run(cmd, check=True, text=True, stdout=subprocess.PIPE if capture else None)
    return result.stdout if capture else ""


def editor_roots(engine_dir: Path) -> tuple[Path, Path]:
    darwin = engine_dir.parent / "builds" / "darwin"
    return (darwin / "dev").resolve(), (darwin / "editors").resolve()


def assert_editor_destination(path: Path, engine_dir: Path, output_root: Path | None = None) -> Path:
    """Keep the editor bundle inside the caller-selected or default editor root."""
    destination = path.expanduser().resolve()
    dev, editors = editor_roots(engine_dir)
    if destination == dev or dev in destination.parents:
        raise SystemExit(f"refusing to touch game client builds: {destination}")
    if output_root is not None:
        allowed = Path(output_root).expanduser().resolve()
        if destination != allowed and allowed not in destination.parents:
            raise SystemExit(f"editor output must stay under {allowed}, not {destination}")
        return destination
    if destination != editors and editors not in destination.parents:
        raise SystemExit(f"editor output must stay under {editors}, not {destination}")
    return destination


def deps(path):
    lines = run("otool", "-L", path, capture=True).splitlines()[1:]
    return [line.strip().split(" (")[0] for line in lines]


def rpaths(path):
    out = run("otool", "-l", path, capture=True)
    return re.findall(r"cmd LC_RPATH\s+cmdsize \d+\s+path (\S+) \(offset", out)


def remove_signature(path):
    signed = subprocess.run(("codesign", "--display", path), stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL).returncode == 0
    if signed:
        run("codesign", "--remove-signature", path)


def resolve(dep, owner, owner_rpaths):
    if dep.startswith(SYSTEM_PREFIXES):
        return None
    if dep.startswith("@rpath/"):
        leaf = dep[len("@rpath/"):]
        for rp in owner_rpaths:
            rp = rp.replace("@loader_path", os.path.dirname(owner)).replace(
                "@executable_path", os.path.dirname(owner))
            candidate = os.path.join(rp, leaf)
            if os.path.exists(candidate):
                return os.path.realpath(candidate)
        return None
    if dep.startswith("@loader_path/"):
        return os.path.realpath(os.path.join(os.path.dirname(owner), dep[len("@loader_path/"):]))
    if os.path.isabs(dep):
        return os.path.realpath(dep)
    return None


def version_tuple(text):
    return tuple(int(part) for part in re.findall(r"\d+", text))


def parse_minos(otool_load_commands):
    match = re.search(r"cmd LC_BUILD_VERSION\s+cmdsize \d+\s+platform \d+\s+minos (\S+)", otool_load_commands)
    if match is None:
        match = re.search(r"cmd LC_VERSION_MIN_MACOSX\s+cmdsize \d+\s+version (\S+)", otool_load_commands)
    return match.group(1) if match else None


def release_version():
    text = (Path(__file__).resolve().parent / "VERSION").read_text(encoding="utf-8").strip()
    if not re.fullmatch(r"\d+\.\d+\.\d+", text):
        raise ValueError(f"bundle/VERSION must be MAJOR.MINOR.PATCH, not {text!r}")
    return text


def git_value(repo, *args):
    try:
        return subprocess.run(("git", "-C", str(repo)) + args, check=True, text=True,
                              stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def stage_dylibs(stage):
    found = {}
    for root, _, files in os.walk(stage):
        for name in files:
            if name.endswith(".dylib"):
                found[name] = os.path.join(root, name)
    missing = [name for name in REQUIRED_DYLIBS if name not in found]
    if missing:
        sys.exit("DXMT stage lacks: " + ", ".join(missing))
    return found


def editor_core_symbol(path):
    try:
        symbols = run("nm", path, capture=True)
    except subprocess.CalledProcessError as exc:
        return f"nm failed ({exc.returncode})"
    for needle in EDITOR_CORE_SYMBOLS:
        if needle in symbols:
            return needle
    return ""


def inspect_bundle(out, name, helpers, minimum_system_version, command_line_helpers=()):
    errors, warnings, files = [], [], []
    frameworks = os.path.join(out, "Contents", "Frameworks")
    macos = os.path.join(out, "Contents", "MacOS")
    bundled = set(os.listdir(frameworks))
    for required in REQUIRED_DYLIBS:
        if required not in bundled:
            errors.append(f"Frameworks lacks {required}")
    machos = [os.path.join(macos, name)] + [os.path.join(macos, helper) for helper, _title in helpers]
    machos += [os.path.join(frameworks, entry) for entry in sorted(bundled)]
    floor = version_tuple(minimum_system_version)
    for path in machos:
        label = os.path.relpath(path, out)
        with open(path, "rb") as handle:
            data = handle.read()
        if re.search(rb"/(?:Users|home|Volumes)/[^\x00\s]+", data):
            errors.append(f"{label}: contains a builder's absolute source path")
        archs = run("lipo", "-archs", path, capture=True).split()
        if archs != ["arm64"]:
            errors.append(f"{label}: architectures {archs}, expected arm64 only")
        linked = deps(path)
        is_launcher = os.path.basename(path) == name and path.startswith(macos)
        if is_launcher:
            foreign = [dep for dep in linked if not dep.startswith(SYSTEM_PREFIXES)]
            dxmt = [dep for dep in linked if os.path.basename(dep) in REQUIRED_DYLIBS]
            if foreign or dxmt:
                errors.append(f"{label}: launcher must link only system libraries, found {foreign + dxmt}")
            symbol = editor_core_symbol(path)
            if symbol:
                errors.append(f"{label}: launcher links editor core ({symbol})")
        for dep in linked:
            if dep.startswith(SYSTEM_PREFIXES):
                continue
            if dep.startswith("@rpath/") and os.path.basename(dep) in bundled:
                continue
            if dep.startswith(("@loader_path/", "@executable_path/")):
                continue
            errors.append(f"{label}: dependency not resolved inside the bundle: {dep}")
        if not is_launcher and path.startswith(macos) and os.path.basename(path) not in command_line_helpers:
            linked_names = {os.path.basename(dep) for dep in linked}
            for required in REQUIRED_DYLIBS:
                if required not in linked_names:
                    errors.append(f"{label}: does not link {required}")
        minos = parse_minos(run("otool", "-l", path, capture=True))
        if minos is None:
            warnings.append(f"{label}: no minimum macOS version recorded")
        elif version_tuple(minos) > floor:
            errors.append(f"{label}: needs macOS {minos}, above LSMinimumSystemVersion {minimum_system_version}")
        files.append({"path": label, "archs": archs, "minos": minos})

    plist_path = os.path.join(out, "Contents", "Info.plist")
    with open(plist_path, "rb") as handle:
        plist = plistlib.load(handle)
    executable = os.path.join(macos, plist.get("CFBundleExecutable", ""))
    if plist.get("CFBundleExecutable") != name or not os.access(executable, os.X_OK):
        errors.append("Info.plist CFBundleExecutable does not name the packaged executable")
    if plist.get("CFBundlePackageType") != "APPL":
        errors.append("Info.plist CFBundlePackageType must be APPL")
    if plist.get("LSApplicationCategoryType") != "public.app-category.developer-tools":
        errors.append("Info.plist LSApplicationCategoryType must be public.app-category.developer-tools")
    if plist.get("NSHighResolutionCapable") is not True:
        errors.append("Info.plist NSHighResolutionCapable must be true")
    if plist.get("XRayEditorBundle") is not True:
        errors.append("Info.plist XRayEditorBundle must be true")
    icon_name = plist.get("CFBundleIconFile")
    if isinstance(icon_name, str) and not Path(icon_name).suffix:
        icon_name += ".icns"
    resources = Path(out) / "Contents" / "Resources"
    if not isinstance(icon_name, str) or Path(icon_name).name != icon_name or not icon_name.endswith(".icns"):
        errors.append("Info.plist CFBundleIconFile must name a single .icns resource")
    elif not (resources / icon_name).is_file():
        errors.append(f"Info.plist icon resource is missing: {icon_name}")
    else:
        icon = resources / icon_name
        with icon.open("rb") as handle:
            header = handle.read(8)
        if len(header) != 8 or header[:4] != b"icns" or int.from_bytes(header[4:], "big") != icon.stat().st_size:
            errors.append(f"invalid icon resource: {icon_name}")
    if sorted(path.name for path in resources.rglob("*.icns")) != [icon_name]:
        errors.append("Resources must contain exactly the icon named by CFBundleIconFile")
    catalog_name = plist.get("CFBundleIconName")
    if not isinstance(catalog_name, str) or catalog_name + ".icns" != icon_name:
        errors.append("Info.plist CFBundleIconName must match the shared icon")
    if not (resources / "Assets.car").is_file():
        errors.append("Resources lacks the compiled Icon Composer asset catalog")
    if not (resources / "licenses" / "NOTICE").is_file():
        errors.append("Resources lacks bundled component license notices (licenses/NOTICE)")

    manifest_path = os.path.join(out, "Contents", "Resources", "editors.json")
    try:
        manifest = json.loads(Path(manifest_path).read_text(encoding="utf-8"))
        listed = [(item["executable"], item["title"]) for item in manifest["editors"]]
        commands = [(item["executable"], item["title"]) for item in manifest.get("compilers", [])]
    except (OSError, json.JSONDecodeError, KeyError, TypeError):
        listed = commands = None
    expected = [(helper, title) for helper, title in helpers if helper not in command_line_helpers]
    expected_commands = [(helper, title) for helper, title in helpers if helper in command_line_helpers]
    if listed != expected or commands != expected_commands:
        errors.append("editors.json does not name the packaged helpers")
    for helper, _title in helpers:
        binary = os.path.join(macos, helper)
        if not os.access(binary, os.X_OK):
            errors.append(f"helper is missing: {helper}")
    return errors, warnings, files


def rewrite_deps(target, original, original_rpaths, bundled):
    for dep in deps(original):
        if dep.startswith(SYSTEM_PREFIXES):
            continue
        if dep.startswith("@rpath/") and os.path.basename(dep) in bundled and \
                resolve(dep, original, original_rpaths) is None:
            new = "@rpath/" + os.path.basename(dep)
        else:
            real = resolve(dep, original, original_rpaths)
            if real is None:
                continue
            new = "@rpath/" + os.path.basename(real)
        if new != dep:
            run("install_name_tool", "-change", dep, new, target)


def retarget(target, original, original_rpaths, bundled, rpath):
    remove_signature(target)
    rewrite_deps(target, original, original_rpaths, bundled)
    for rp in original_rpaths:
        run("install_name_tool", "-delete_rpath", rp, target)
    run("install_name_tool", "-add_rpath", rpath, target)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, help="launcher executable")
    parser.add_argument("--helper", action="append", default=[], help="helper executable, in bundle order")
    parser.add_argument("--helper-title", action="append", default=[], help="display title paired with each --helper")
    parser.add_argument("--command-line-helper", action="append", default=[],
                        help="helper executable name listed as a compiler, outside the editor launcher buttons")
    parser.add_argument("--dxmt-stage", required=True)
    parser.add_argument("--plist", required=True)
    parser.add_argument("--icon", required=True, help="shared editor Icon Composer .icon document")
    parser.add_argument("--out", required=True)
    parser.add_argument("--name", required=True)
    parser.add_argument("--display-name", required=True)
    parser.add_argument("--bundle-id", required=True)
    parser.add_argument("--engine-dir", required=True)
    parser.add_argument("--output-root", type=Path,
                        help="caller-selected root that must contain --out")
    parser.add_argument("--meta", action="append", default=[], metavar="KEY=VALUE")
    parser.add_argument("--strict-minos", action="store_true")
    parser.add_argument("--strip", action="store_true",
                        help="strip local symbols from bundled Mach-O binaries")
    parser.add_argument("--checksums", action="store_true",
                        help="also write <app>.SHA256SUMS with the final signed hashes")
    parser.add_argument("--release", action="store_true",
                        help="refuse to package a working tree with uncommitted changes")
    args = parser.parse_args()

    if len(args.helper) != len(args.helper_title):
        sys.exit("--helper and --helper-title must be paired")
    if not re.fullmatch(r"[A-Za-z0-9.]+", args.bundle_id):
        sys.exit(f"invalid bundle id: {args.bundle_id}")
    if re.search(r"[<>&]", args.display_name):
        sys.exit("display name cannot contain XML markup")
    helpers = []
    for path, title in zip(args.helper, args.helper_title):
        helper_name = Path(path).name
        if helper_name == args.name or not re.fullmatch(r"[A-Za-z0-9._+-]+", helper_name):
            sys.exit(f"invalid helper name: {helper_name}")
        if not title.strip():
            sys.exit(f"{helper_name} needs a title")
        helpers.append((helper_name, title, path))
    if len({name for name, _, _ in helpers}) != len(helpers):
        sys.exit("helper names must be unique")

    if not set(args.command_line_helper).issubset({name for name, _, _ in helpers}):
        sys.exit("command-line helpers must name packaged helpers")

    engine_dir = Path(args.engine_dir).resolve()
    icon_source = Path(args.icon).resolve()
    if icon_source.suffix != ".icon" or not (icon_source / "icon.json").is_file():
        sys.exit(f"editor Icon Composer document is missing: {icon_source}")
    icon_name = icon_source.stem
    icon_file = icon_name + ".icns"
    out = assert_editor_destination(Path(args.out), engine_dir, args.output_root)
    if out.exists():
        sys.exit("Refusing to replace an existing app destination: " + str(out))

    for dep in deps(args.exe):
        if not dep.startswith(SYSTEM_PREFIXES):
            sys.exit(f"launcher must link only system libraries, found {dep}")

    stage = stage_dylibs(args.dxmt_stage)
    macos = out / "Contents" / "MacOS"
    frameworks = out / "Contents" / "Frameworks"
    macos.mkdir(parents=True)
    frameworks.mkdir()

    launcher = str(macos / args.name)
    shutil.copy2(args.exe, launcher)
    os.chmod(launcher, 0o755)
    remove_signature(launcher)
    for rp in rpaths(launcher):
        run("install_name_tool", "-delete_rpath", rp, launcher)

    helper_binaries = []
    for helper_name, _title, source in helpers:
        destination = str(macos / helper_name)
        shutil.copy2(source, destination)
        os.chmod(destination, 0o755)
        helper_binaries.append((destination, source, rpaths(source)))

    bundled = {name: (src, rpaths(src)) for name, src in stage.items()}
    queue = [(src, src_rpaths) for _dest, src, src_rpaths in helper_binaries]
    queue += [(src, src_rpaths) for src, src_rpaths in bundled.values()]
    seen = set()
    while queue:
        owner, owner_rpaths = queue.pop()
        if owner in seen:
            continue
        seen.add(owner)
        for dep in deps(owner):
            if dep.startswith("@rpath/") and os.path.basename(dep) in bundled:
                continue
            real = resolve(dep, owner, owner_rpaths)
            if real is None:
                if dep.startswith("@rpath/"):
                    sys.exit(f"unresolved @rpath dependency {dep} of {owner}")
                continue
            name = os.path.basename(real)
            if name in bundled and os.path.realpath(bundled[name][0]) != real:
                sys.exit(f"helpers need different copies of {name}")
            if name not in bundled:
                bundled[name] = (real, rpaths(real))
                queue.append((real, rpaths(real)))

    for name, (src, _) in bundled.items():
        dst = str(frameworks / name)
        if run("lipo", "-archs", src, capture=True).split() == ["arm64"]:
            shutil.copy2(src, dst)
        else:
            run("lipo", src, "-thin", "arm64", "-output", dst)
        os.chmod(dst, 0o755)

    for name, (src, src_rpaths) in bundled.items():
        dst = str(frameworks / name)
        remove_signature(dst)
        run("install_name_tool", "-id", "@rpath/" + name, dst)
        retarget(dst, src, src_rpaths, bundled, "@loader_path")

    for destination, source, source_rpaths in helper_binaries:
        retarget(destination, source, source_rpaths, bundled, "@executable_path/../Frameworks")

    resources = out / "Contents" / "Resources"
    resources.mkdir()
    shutil.copytree(engine_dir / "src/xrEngine/darwin/bundle/licenses", resources / "licenses")
    with tempfile.TemporaryDirectory(prefix="editor-icon-") as icon_out:
        run("xcrun", "actool", str(icon_source), "--compile", icon_out,
            "--output-partial-info-plist", os.path.join(icon_out, "partial.plist"),
            "--app-icon", icon_name, "--include-all-app-icons",
            "--enable-on-demand-resources", "NO", "--development-region", "en",
            "--target-device", "mac", "--minimum-deployment-target", "26.0",
            "--platform", "macosx")
        for produced in (icon_file, "Assets.car"):
            shutil.copy2(Path(icon_out) / produced, resources / produced)
    helper_manifest = [{"executable": name, "title": title} for name, title, _source in helpers]
    (resources / "editors.json").write_text(
        json.dumps({"editors": [item for item in helper_manifest if item["executable"] not in args.command_line_helper],
                    "compilers": [item for item in helper_manifest if item["executable"] in args.command_line_helper]}, indent=2) + "\n", encoding="utf-8")

    meta = dict(item.split("=", 1) for item in args.meta if "=" in item)
    commit = git_value(engine_dir, "rev-parse", "HEAD")
    dirty = bool(git_value(engine_dir, "status", "--porcelain", "--untracked-files=no"))
    if args.release and (dirty or not commit):
        sys.exit("release packaging requires a committed engine tree; commit or stash changes first")
    digits = re.sub(r"\D", "", meta.get("built_at", ""))
    if len(digits) != 14:
        digits = datetime.datetime.now().strftime("%Y%m%d%H%M%S")
    short_version = release_version()
    build_version = f"{digits[:8]}.{digits[8:]}"
    branch = meta.get("branch") or git_value(engine_dir, "branch", "--show-current") or "detached"
    with open(args.plist, encoding="utf-8") as handle:
        plist = (handle.read()
                 .replace("@EXECUTABLE@", args.name)
                 .replace("@BUNDLE_ID@", args.bundle_id)
                 .replace("@DISPLAY_NAME@", args.display_name)
                 .replace("@BUNDLE_NAME@", args.display_name)
                 .replace("@SHORT_VERSION@", short_version)
                 .replace("@BUILD_VERSION@", build_version))
    if re.search(r"@[A-Z_]+@", plist):
        sys.exit("Info.plist template has an unreplaced placeholder")
    plist_path = out / "Contents" / "Info.plist"
    plist_path.write_text(plist, encoding="utf-8")

    if args.strip:
        strip_targets = [launcher] + [destination for destination, _source, _rpaths in helper_binaries] + [
            str(frameworks / name) for name in sorted(bundled)
        ]
        for path in strip_targets:
            remove_signature(path)
            run("strip", "-x", path)

    with plist_path.open("rb") as handle:
        minimum_system_version = plistlib.load(handle).get("LSMinimumSystemVersion", "0")
    listed = [(name, title) for name, title, _source in helpers]
    errors, warnings, files = inspect_bundle(str(out), args.name, listed, minimum_system_version, args.command_line_helper)
    if args.strict_minos:
        errors += warnings
        warnings = []
    for warning in warnings:
        print("warning:", warning, file=sys.stderr)
    if errors:
        sys.exit("bundle verification failed:\n  " + "\n  ".join(errors))

    # Nested binaries reach their final bytes before the sealed manifest records
    # their hashes. Signing the outer bundle will replace the main executable's
    # signature, which seals this manifest: its full-file hash belongs outside
    # the bundle to avoid a self-referential signature/hash dependency.
    for name in bundled:
        run("codesign", "--force", "--sign", "-", str(frameworks / name))
    for destination, _source, _rpaths in helper_binaries:
        run("codesign", "--force", "--sign", "-", destination)
    executable_path = os.path.relpath(launcher, str(out))
    for item in files:
        if item["path"] == executable_path:
            item["integrity"] = "bundle-code-signature"
        else:
            item["sha256"] = sha256_of(out / item["path"])

    manifest = {
        "name": args.name,
        "display_name": args.display_name,
        "bundle_id": args.bundle_id,
        "helpers": helper_manifest,
        "engine": {
            "commit": commit,
            "branch": branch,
            "uncommitted_changes": dirty,
            "short_version": short_version,
            "build_version": build_version,
        },
        "minimum_system_version": minimum_system_version,
        "meta": {k: v for k, v in meta.items() if k != "branch"},
        "icon": {"name": icon_name, "file": icon_file,
                 "sha256": sha256_of(resources / icon_file),
                 "assets_sha256": sha256_of(resources / "Assets.car")},
        "files": files,
        "warnings": warnings,
    }
    (resources / "BUILD-MANIFEST.json").write_text(
        json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    run("codesign", "--force", "--sign", "-", str(out))
    run("codesign", "--verify", "--deep", "--strict", str(out))

    for item in files:
        if "sha256" in item and sha256_of(out / item["path"]) != item["sha256"]:
            sys.exit(f"signed bundle hash mismatch: {item['path']}")

    if args.checksums:
        app = out.resolve()
        checksum_paths = [app / item["path"] for item in files]
        checksum_paths.append(resources.resolve() / "editors.json")
        checksum_paths.append(resources.resolve() / "BUILD-MANIFEST.json")
        checksums = app.with_name(app.name + ".SHA256SUMS")
        with checksums.open("w", encoding="utf-8") as output:
            for path in checksum_paths:
                name = path.relative_to(app.parent).as_posix()
                escaped = "\\" in name or "\n" in name
                if escaped:
                    name = name.replace("\\", "\\\\").replace("\n", "\\n")
                output.write(("\\" if escaped else "") + sha256_of(path) + "  " + name + "\n")
        print(f"checksums: {checksums}")

    if "liblzo2" in " ".join(bundled):
        sys.exit("external liblzo2 was bundled; the macOS engine compiles in-tree LZO")
    print(out)


if __name__ == "__main__":
    main()
