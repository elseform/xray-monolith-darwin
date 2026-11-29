#!/usr/bin/env python3
"""Assemble the standalone native macOS application bundle (native port).

Layout:
  <out>/Contents/MacOS/<name>            engine executable
  <out>/Contents/MacOS/alsoft*.conf      OpenAL Soft configuration (executable-local contract)
  <out>/Contents/Frameworks/*.dylib      staged DXMT dylibs and third-party libraries
  <out>/Contents/Resources/BUILD-MANIFEST.json   what the bundle contains (commits, library hashes, minimum macOS)
  <out>/Contents/Info.plist
  <out>.SHA256SUMS                     with --checksums: final signed binaries, EngineDB
                                     and manifest

The DXMT dylibs come from a `meson install --strip --destdir <stage>` payload, never
from a Meson build directory. Third-party libraries are the engine's non-system
dependencies, resolved transitively for arm64. Universal dylibs contribute only
their arm64 slice. All references are rewritten to @rpath and the executable
carries one rpath, @executable_path/../Frameworks.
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


def run(*cmd, capture=False):
    result = subprocess.run(cmd, check=True, text=True, stdout=subprocess.PIPE if capture else None)
    return result.stdout if capture else ""


def deps(path):
    lines = run("otool", "-arch", "arm64", "-L", path, capture=True).splitlines()[1:]
    return [line.strip().split(" (")[0] for line in lines]


def rpaths(path):
    out = run("otool", "-arch", "arm64", "-l", path, capture=True)
    return re.findall(r"cmd LC_RPATH\s+cmdsize \d+\s+path ([^\n]+) \(offset \d+\)", out)


def remove_signature(path):
    """Discard a copied signature before Mach-O edits; sign the final bytes below."""
    signed = subprocess.run(("codesign", "--display", path), stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL).returncode == 0
    if signed:
        run("codesign", "--remove-signature", path)


def resolve(dep, owner, owner_rpaths):
    """Return the real file for a dependency of `owner`, or None for system/own entries."""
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
    """Minimum macOS version a Mach-O declares, from `otool -l` output; None when absent."""
    match = re.search(r"cmd LC_BUILD_VERSION\s+cmdsize \d+\s+platform \d+\s+minos (\S+)", otool_load_commands)
    if match is None:
        match = re.search(r"cmd LC_VERSION_MIN_MACOSX\s+cmdsize \d+\s+version (\S+)", otool_load_commands)
    return match.group(1) if match else None


def release_version():
    """The user-facing version, kept in bundle/VERSION as MAJOR.MINOR.PATCH."""
    text = (Path(__file__).resolve().parent / "VERSION").read_text(encoding="utf-8").strip()
    if not re.fullmatch(r"\d+\.\d+\.\d+", text):
        raise ValueError(f"bundle/VERSION must be MAJOR.MINOR.PATCH, not {text!r}")
    return text


def build_identity(meta):
    """Info.plist versions: release version and sortable build time. Commit, branch and
    uncommitted changes are recorded only in BUILD-MANIFEST.json."""
    commit = git_value("rev-parse", "HEAD")
    dirty = bool(git_value("status", "--porcelain", "--untracked-files=no"))
    branch = meta.get("branch") or git_value("branch", "--show-current") or "detached"
    digits = re.sub(r"\D", "", meta.get("built_at", ""))
    if len(digits) != 14:
        digits = datetime.datetime.now().strftime("%Y%m%d%H%M%S")
    return {"commit": commit, "dirty": dirty, "branch": branch,
            "short_version": release_version(), "build_version": f"{digits[:8]}.{digits[8:]}"}


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def engine_db_identity(resources):
    """Pack once into the signed bundle and verify every archived member."""
    root = Path(__file__).resolve().parents[4]
    payload = Path(resources) / "EngineDB"
    payload.mkdir()
    first = payload / "00_modded_exes_gamedata.db0"
    packer_dir = root / "tools/packer"
    packer = packer_dir / "native/tools/pack-gamedata.py"
    recipe = packer_dir / "build_patch.ltx"
    run(sys.executable, str(packer), str(root / "gamedata"),
        "--ltx", str(recipe), "--mode", "strong",
        "--windows-text", "--max-volume-mb", "1024", "--out", str(first))
    # Use the exact recipe/packer that produced this payload, including local inputs.
    import runpy
    api = runpy.run_path(str(packer))
    options = api["parse_ltx"](recipe)
    _, inputs = api["collect_files"](root / "gamedata", options)
    expected = {}
    for item in inputs:
        data = item.path.read_bytes()
        if item.path.suffix.casefold() in api["WINDOWS_TEXT_EXTENSIONS"]:
            data = data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
        expected[item.name.replace("\\", "/").casefold()] = data
    actual = {}
    volumes = sorted(payload.glob("*.db*"))
    if {p.name for p in volumes} != {f"00_modded_exes_gamedata.db{i}" for i in range(len(volumes))} or not volumes:
        raise ValueError("Incomplete bundled engine DB")
    for path in volumes:
        with api["Archive"](path) as archive:
            if archive.header != options.header:
                raise ValueError("Engine DB header mismatch")
            for member in archive.members:
                if member.name.endswith(("\\", "/")):
                    continue
                if member.key in actual:
                    raise ValueError("Duplicate engine DB member")
                actual[member.key] = archive.read(member)
    if actual != expected:
        raise ValueError("Bundled engine DB content verification failed")
    return {"volumes": {path.name: sha256_of(path) for path in volumes}}


def git_value(*args):
    here = os.path.dirname(os.path.abspath(__file__))
    try:
        return subprocess.run(("git", "-C", here) + args, check=True, text=True,
                              stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def inspect_bundle(out, name, minimum_system_version):
    """Check the assembled bundle and describe its Mach-O files.

    Returns (errors, warnings, files). Errors fail the build: a dependency that is neither a system
    library nor bundled, a slice other than arm64, or a missing/mis-keyed Info.plist. A library whose
    minimum macOS exceeds the bundle's LSMinimumSystemVersion fails packaging.
    """
    errors, warnings, files = [], [], []
    frameworks = os.path.join(out, "Contents", "Frameworks")
    bundled = set(os.listdir(frameworks))
    machos = [os.path.join(out, "Contents", "MacOS", name),
              os.path.join(out, "Contents", "Helpers", "7zz"),
              os.path.join(out, "Contents", "Helpers", "FunctionKeyHelper")] + \
        [os.path.join(frameworks, f) for f in sorted(bundled)]
    floor = version_tuple(minimum_system_version)
    for path in machos:
        label = os.path.relpath(path, out)
        with open(path, "rb") as handle:
            data = handle.read()
        # Compiler assertions can retain source paths even in stripped binaries.
        if re.search(rb"/(?:Users|home|Volumes)/[^\x00\s]+", data):
            errors.append(f"{label}: contains a builder's absolute source path; rebuild with prefix maps")
        archs = run("lipo", "-archs", path, capture=True).split()
        if archs != ["arm64"]:
            errors.append(f"{label}: architectures {archs}, expected arm64 only")
        for dep in deps(path):
            if dep.startswith(SYSTEM_PREFIXES):
                continue
            if dep.startswith("@rpath/") and os.path.basename(dep) in bundled:
                continue
            if dep.startswith(("@loader_path/", "@executable_path/")):
                continue
            errors.append(f"{label}: dependency not resolved inside the bundle: {dep}")
        minos = parse_minos(run("otool", "-l", path, capture=True))
        if minos is None:
            warnings.append(f"{label}: no minimum macOS version recorded")
        elif version_tuple(minos) > floor:
            errors.append(f"{label}: needs macOS {minos}, above LSMinimumSystemVersion {minimum_system_version}")
        files.append({"path": label, "sha256": sha256_of(path), "archs": archs, "minos": minos})

    plist_path = os.path.join(out, "Contents", "Info.plist")
    with open(plist_path, "rb") as handle:
        plist = plistlib.load(handle)
    executable = os.path.join(out, "Contents", "MacOS", plist.get("CFBundleExecutable", ""))
    if plist.get("CFBundleExecutable") != name or not os.access(executable, os.X_OK):
        errors.append("Info.plist CFBundleExecutable does not name the packaged executable")
    for key in ("LSSupportsGameMode", "GCSupportsGameMode"):
        if plist.get(key) is not True:
            errors.append(f"Info.plist {key} must be true")
    if plist.get("LSApplicationCategoryType") != "public.app-category.games":
        errors.append("Info.plist LSApplicationCategoryType must be public.app-category.games")
    return errors, warnings, files


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", required=True)
    ap.add_argument("--dxmt-stage", required=True, help="meson install --destdir root of the native DXMT build")
    ap.add_argument("--plist", required=True)
    ap.add_argument("--alsoft-conf", required=True)
    ap.add_argument("--splash", required=True, help="Startup splash PNG bundled as splash.png")
    ap.add_argument("--icon", help="Icon Composer .icon document, compiled with actool")
    ap.add_argument("--out", required=True)
    ap.add_argument("--name", default="AnomalyDXMT")
    ap.add_argument("--sevenzip", help="Deployment-compatible 7zz executable to bundle")
    ap.add_argument("--msc-shader-tools", nargs=2, metavar=("DXCOMPILER", "METAL_CONVERTER"),
                    help="Bundle the two native shader compiler dylibs in a development app")
    ap.add_argument("--meta", action="append", default=[], metavar="KEY=VALUE",
                    help="extra build facts recorded in BUILD-MANIFEST.json (branch, dxmt_commit, ...)")
    ap.add_argument("--strict-minos", action="store_true",
                    help="also fail when a bundled binary has no recorded minimum macOS version")
    ap.add_argument("--strip", action="store_true",
                    help="strip local symbols from bundled Mach-O binaries")
    ap.add_argument("--checksums", action="store_true",
                    help="also write <app>.SHA256SUMS with the final signed hashes")
    ap.add_argument("--release", action="store_true",
                    help="refuse to package a working tree with uncommitted changes")
    args = ap.parse_args()

    macos = os.path.join(args.out, "Contents", "MacOS")
    frameworks = os.path.join(args.out, "Contents", "Frameworks")
    if os.path.lexists(args.out):
        sys.exit("Refusing to replace an existing app destination: " + args.out)
    os.makedirs(macos)
    os.makedirs(frameworks)

    exe = os.path.join(macos, args.name)
    shutil.copy2(args.exe, exe)
    helper_source = args.sevenzip or shutil.which("7zz")
    if not helper_source:
        sys.exit("7zz is required to package the archive metadata reader")
    helper = os.path.join(args.out, "Contents", "Helpers", "7zz")
    os.makedirs(os.path.dirname(helper))
    shutil.copy2(helper_source, helper)
    function_helper = os.path.join(args.out, "Contents", "Helpers", "FunctionKeyHelper")
    shutil.copy2(os.path.join(os.path.dirname(args.exe), "FunctionKeyHelper"), function_helper)
    exe_original_rpaths = rpaths(args.exe)

    stage_libs = {}
    for root, _, files in os.walk(args.dxmt_stage):
        for f in files:
            if f.endswith(".dylib"):
                stage_libs[f] = os.path.join(root, f)
    required = ("d3d11.dylib", "dxgi.dylib", "winemetal.dylib", "nvapi64.dylib")
    missing = [n for n in required if n not in stage_libs]
    if missing:
        sys.exit("DXMT stage lacks: " + ", ".join(missing))

    # name -> (source path, source rpaths)
    bundled = {}
    for name, src in stage_libs.items():
        bundled[name] = (src, rpaths(src))
    if args.msc_shader_tools:
        for name, src in zip(("libdxcompiler.dylib", "libmetalirconverter.dylib"), args.msc_shader_tools):
            bundled[name] = (src, rpaths(src))

    # Walk third-party dependencies transitively, starting from the executable.
    queue = [(args.exe, exe_original_rpaths)] + [(s, r) for s, r in bundled.values()]
    seen_files = set()
    while queue:
        owner, owner_rpaths = queue.pop()
        if owner in seen_files:
            continue
        seen_files.add(owner)
        for dep in deps(owner):
            if dep.startswith("@rpath/") and os.path.basename(dep) in bundled:
                continue
            real = resolve(dep, owner, owner_rpaths)
            if real is None:
                if dep.startswith("@rpath/"):
                    sys.exit(f"unresolved @rpath dependency {dep} of {owner}")
                continue
            name = os.path.basename(real)
            if name not in bundled:
                bundled[name] = (real, rpaths(real))
                queue.append((real, rpaths(real)))

    for name, (src, _) in bundled.items():
        dst = os.path.join(frameworks, name)
        if run("lipo", "-archs", src, capture=True).split() == ["arm64"]:
            shutil.copy2(src, dst)
        else:
            run("lipo", src, "-thin", "arm64", "-output", dst)
        os.chmod(dst, 0o755)

    def rewrite(target, target_original, target_rpaths):
        for dep in deps(target_original):
            if dep.startswith(SYSTEM_PREFIXES):
                continue
            if dep.startswith("@rpath/") and os.path.basename(dep) in bundled and \
                    resolve(dep, target_original, target_rpaths) is None:
                new = "@rpath/" + os.path.basename(dep)
            else:
                real = resolve(dep, target_original, target_rpaths)
                if real is None:
                    continue
                new = "@rpath/" + os.path.basename(real)
            if new != dep:
                run("install_name_tool", "-change", dep, new, target)

    for name, (src, src_rpaths) in bundled.items():
        dst = os.path.join(frameworks, name)
        remove_signature(dst)
        run("install_name_tool", "-id", "@rpath/" + name, dst)
        rewrite(dst, src, src_rpaths)
        for rp in src_rpaths:
            run("install_name_tool", "-delete_rpath", rp, dst)
        run("install_name_tool", "-add_rpath", "@loader_path", dst)

    remove_signature(exe)
    rewrite(exe, args.exe, exe_original_rpaths)
    for rp in exe_original_rpaths:
        run("install_name_tool", "-delete_rpath", rp, exe)
    run("install_name_tool", "-add_rpath", "@executable_path/../Frameworks", exe)

    resources = os.path.join(args.out, "Contents", "Resources")
    os.makedirs(resources)
    shutil.copytree(os.path.join(os.path.dirname(__file__), "licenses"), os.path.join(resources, "licenses"))
    shutil.copy2(args.alsoft_conf, os.path.join(resources, "alsoft_darwin.conf"))

    shutil.copy2(args.splash, os.path.join(resources, "splash.png"))

    if args.icon:
        icon_name = os.path.splitext(os.path.basename(args.icon.rstrip("/")))[0]
        icon_out = tempfile.mkdtemp(prefix="icon-build-")
        try:
            run("xcrun", "actool", args.icon, "--compile", icon_out,
                "--output-partial-info-plist", os.path.join(icon_out, "partial.plist"),
                "--app-icon", icon_name, "--include-all-app-icons",
                "--enable-on-demand-resources", "NO", "--development-region", "en",
                "--target-device", "mac", "--minimum-deployment-target", "26.0",
                "--platform", "macosx")
            for produced in (icon_name + ".icns", "Assets.car"):
                shutil.copy2(os.path.join(icon_out, produced), os.path.join(resources, produced))
        finally:
            shutil.rmtree(icon_out, ignore_errors=True)

    meta = dict(item.split("=", 1) for item in args.meta if "=" in item)
    identity = build_identity(meta)
    if args.release and (identity["dirty"] or not identity["commit"]):
        sys.exit("release packaging requires a committed engine tree; commit or stash changes first")
    with open(args.plist, encoding="utf-8") as f:
        plist = (f.read().replace("@EXECUTABLE@", args.name)
                 .replace("@SHORT_VERSION@", identity["short_version"])
                 .replace("@BUILD_VERSION@", identity["build_version"])
                 .replace("@BUILD_BRANCH@", identity["branch"]))
    with open(os.path.join(args.out, "Contents", "Info.plist"), "w", encoding="utf-8") as f:
        f.write(plist)

    if args.strip:
        strip_targets = [exe, helper, function_helper] + [
            os.path.join(frameworks, name) for name in sorted(bundled)
        ]
        for path in strip_targets:
            remove_signature(path)
            run("strip", "-x", path)

    with open(os.path.join(args.out, "Contents", "Info.plist"), "rb") as f:
        minimum_system_version = plistlib.load(f).get("LSMinimumSystemVersion", "0")
    errors, warnings, files = inspect_bundle(args.out, args.name, minimum_system_version)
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
        run("codesign", "--force", "--sign", "-", os.path.join(frameworks, name))
    run("codesign", "--force", "--sign", "-", helper)
    run("codesign", "--force", "--sign", "-", function_helper)
    executable_path = os.path.relpath(exe, args.out)
    for item in files:
        if item["path"] == executable_path:
            del item["sha256"]
            item["integrity"] = "bundle-code-signature"
        else:
            item["sha256"] = sha256_of(os.path.join(args.out, item["path"]))

    manifest = {
        "name": args.name,
        "engine": {
            "commit": identity["commit"],
            "branch": identity["branch"],
            "uncommitted_changes": identity["dirty"],
            "short_version": identity["short_version"],
            "build_version": identity["build_version"],
        },
        "engine_db": engine_db_identity(resources),
        "minimum_system_version": minimum_system_version,
        "meta": {k: v for k, v in meta.items() if k != "branch"},
        "files": files,
        "warnings": warnings,
    }
    with open(os.path.join(resources, "BUILD-MANIFEST.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2, sort_keys=True)
        f.write("\n")

    run("codesign", "--force", "--sign", "-", args.out)
    run("codesign", "--verify", "--deep", "--strict", args.out)

    # Fail packaging if signing ever changes a binary whose hash was sealed.
    for item in files:
        if "sha256" in item and sha256_of(os.path.join(args.out, item["path"])) != item["sha256"]:
            sys.exit(f"signed bundle hash mismatch: {item['path']}")
    for name, digest in manifest["engine_db"]["volumes"].items():
        if sha256_of(os.path.join(resources, "EngineDB", name)) != digest:
            sys.exit(f"signed engine DB hash mismatch: {name}")

    # The companion includes exact final file hashes, including the executable's
    # completed bundle signature. Paths are relative to the output directory so
    # `shasum -a 256 -c <app>.SHA256SUMS` can verify the delivered artifacts.
    if args.checksums:
        app = Path(args.out).resolve()
        checksum_paths = [app / item["path"] for item in files]
        checksum_paths += [Path(resources).resolve() / "EngineDB" / name
                           for name in manifest["engine_db"]["volumes"]]
        checksum_paths.append(Path(resources).resolve() / "BUILD-MANIFEST.json")
        checksums = app.with_name(app.name + ".SHA256SUMS")
        with checksums.open("w", encoding="utf-8") as output:
            for path in checksum_paths:
                name = path.relative_to(app.parent).as_posix()
                escaped = "\\" in name or "\n" in name
                if escaped:
                    name = name.replace("\\", "\\\\").replace("\n", "\\n")
                output.write(("\\" if escaped else "") + sha256_of(path) + "  " + name + "\n")
        print(f"checksums: {checksums}")

    print(f"bundle: {args.out}")
    for name in sorted(bundled):
        print(f"  Frameworks/{name}")
    if "liblzo2" in " ".join(bundled):
        sys.exit("external liblzo2 was bundled; the macOS engine compiles in-tree LZO")
if __name__ == "__main__":
    main()
