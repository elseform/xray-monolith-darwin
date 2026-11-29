#!/usr/bin/env python3
"""Unpack X-Ray .db archives into a standard CoP/Anomaly SDK workspace.

Pure Python standard library (Python 3.10+). Reads archives directly via
pack-gamedata.py's Archive reader, verifies CRCs, and generates SDK fs.ltx /
fs_editor.ltx configurations.
"""

from __future__ import annotations

import argparse
import fnmatch
import os
import runpy
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path


def _load_packer_module() -> dict:
    packer_script = Path(__file__).parent / "pack-gamedata.py"
    if not packer_script.is_file():
        raise FileNotFoundError(f"pack-gamedata.py not found at {packer_script}")
    return runpy.run_path(str(packer_script))


_PACKER = _load_packer_module()
Archive = _PACKER["Archive"]
Member = _PACKER["Member"]
ArchiveError = _PACKER["ArchiveError"]


FS_LTX_CONTENT = """; S.T.A.L.K.E.R. Anomaly Editor File System Configuration
; abbreviation               = recurs|notif|  root|                        add|            ext|                  description
$sdk_root$                  = false| false| $fs_root$
$local_root$                = false| false| $sdk_root$
$server_data_root$          = false| false| rawdata\\
$raw_data$                  = false| false| $sdk_root$|             rawdata\\
$app_data_root$             = true|  false| $sdk_root$|             appdata\\
$game_data$                 = false| true|  $sdk_root$|             gamedata\\
$game_materials$            = true|  false| $game_data$|            materials\\
$game_config$               = true|  false| $game_data$|            configs\\
$game_scripts$              = true|  false| $game_data$|            scripts\\|        *.script|       Game script files
$game_ai$                   = true|  false| $game_data$|            ai\\
$game_spawn$                = true|  false| $game_data$|            spawns\\
$game_levels$               = true|  false| $game_data$|            levels\\
$game_meshes$               = true|  true|  $game_data$|            meshes\\|         *.ogf;*.omf|    Game Object files
$game_anims$                = true|  true|  $game_data$|            anims\\|          *.anm;*.anms|    Animation files
$game_dm$                   = true|  true|  $game_data$|            meshes\\|         *.dm|           Detail Model files
$game_shaders$              = true|  true|  $game_data$|            shaders\\
$game_particles$            = true|  true|  $game_data$|            particles\\
$game_sounds$               = true|  true|  $game_data$|            sounds\\
$game_textures$             = true|  true|  $game_data$|            textures\\
$textures$                  = true|  true|  $game_data$|            textures\\
$level$                     = false| false| $game_levels$
$game_weathers$             = true|  false| $game_config$|          environment\\weathers
$game_weather_effects$      = true|  false| $game_config$|          environment\\weather_effects
$game_fonts$                = true|  false| $game_data$|            fonts\\
$logs$                      = true|  false| $app_data_root$|        logs\\|           *.err;*.log|    Log files
$screenshots$               = true|  false| $app_data_root$|        screenshots\\
$game_saves$                = false| true|  $app_data_root$|        savedgames\\
$sounds$                    = true|  true|  $game_data$|            sounds\\|         *.wav|          Wave files
$objects$                   = true|  true|  $raw_data$|             objects\\|        *.object;*.lwo| XRay objects
$clips$                     = true|  true|  $raw_data$|             objects\\|        *.clip|         Object clips
$maps$                      = true|  true|  $raw_data$|             levels\\|         *.level|        XRay levels
$groups$                    = true|  true|  $raw_data$|             groups\\|         *.group|        XRay groups
$temp$                      = true|  false| $app_data_root$|        temp\\
$import$                    = true|  true|  $raw_data$|             import\\|         *.object;*.lwo;*.txt;*.xr;*.wav;*.obj;*.ltx;*.cpp| Files
$detail_objects$            = true|  true|  $import$|               |                *.dti|          Detail indices
$omotion$                   = true|  true|  $import$|               |                *.anm|          Object animation files
$omotions$                  = true|  true|  $import$|               |                *.anms|         Object animation list files
$smotion$                   = true|  true|  $import$|               |                *.skl;*.skls|   Skeleton motion files
$sbones$                    = true|  true|  $import$|               |                *.bones|        Skeleton bone data files
$themes$                    = true|  false| $app_data_root$|        themes\\|         *.json|         Editor themes
"""

SDK_DIRECTORIES = (
    "gamedata",
    "gamedata/configs",
    "gamedata/scripts",
    "gamedata/spawns",
    "gamedata/levels",
    "gamedata/meshes",
    "gamedata/anims",
    "gamedata/shaders",
    "gamedata/sounds",
    "gamedata/textures",
    "rawdata",
    "rawdata/levels",
    "rawdata/objects",
    "rawdata/sounds",
    "rawdata/textures",
    "rawdata/groups",
    "rawdata/import",
    "appdata",
    "appdata/logs",
    "appdata/screenshots",
    "appdata/savedgames",
    "appdata/themes",
)

KNOWN_CATEGORIES = (
    "base",
    "configs",
    "resources",
    "levels",
    "meshes",
    "sounds",
    "textures",
    "patches",
    "mods",
)


def init_sdk_workspace(out_root: Path, write_fs: bool = True) -> None:
    """Create the standard SDK directory structure and write fs.ltx / fs_editor.ltx."""
    out_root.mkdir(parents=True, exist_ok=True)
    for rel_path in SDK_DIRECTORIES:
        (out_root / rel_path).mkdir(parents=True, exist_ok=True)
    if write_fs:
        fs_path = out_root / "fs.ltx"
        fs_path.write_text(FS_LTX_CONTENT, encoding="utf-8")
        fs_editor_path = out_root / "fs_editor.ltx"
        fs_editor_path.write_text(FS_LTX_CONTENT, encoding="utf-8")


def discover_archives(
    game_root: Path,
    categories: set[str] | None = None,
    include_mods: bool = False,
) -> list[tuple[str, Path]]:
    """Discover .db archives in priority order: base, subfolders, patches, mods."""
    db_root = game_root / "db" if (game_root / "db").is_dir() else game_root
    if not db_root.is_dir():
        raise FileNotFoundError(f"Database root folder not found: {db_root}")

    def sort_key(p: Path) -> tuple[str, int, str]:
        stem = p.stem.casefold()
        suffix = p.suffix.casefold()
        vol = 0
        if suffix.startswith(".db") and suffix[3:].isdigit():
            vol = int(suffix[3:])
        return (stem, vol, suffix)

    discovered: list[tuple[str, Path]] = []

    # 1. Base archives in db root (files.db0, shaders.db0, etc.)
    base_archives = sorted(
        [p for p in db_root.glob("*.db*") if p.is_file()],
        key=sort_key,
    )
    if base_archives and (categories is None or "base" in categories):
        for archive in base_archives:
            discovered.append(("base", archive))

    # 2. Known standard subfolders (configs, resources, levels, meshes, sounds, textures)
    standard_folders = ("configs", "resources", "levels", "meshes", "sounds", "textures")
    for name in standard_folders:
        folder = db_root / name
        if folder.is_dir() and (categories is None or name in categories):
            for archive in sorted(folder.glob("*.db*"), key=sort_key):
                if archive.is_file():
                    discovered.append((name, archive))

    # 3. Any additional non-standard subdirectories (excluding patches, mods)
    for folder in sorted(db_root.iterdir()):
        if (
            folder.is_dir()
            and folder.name.casefold() not in standard_folders
            and folder.name.casefold() not in ("patches", "mods", "addons")
        ):
            cat = folder.name.casefold()
            if categories is None or cat in categories:
                for archive in sorted(folder.glob("*.db*"), key=sort_key):
                    if archive.is_file():
                        discovered.append((cat, archive))

    # 4. Addons subfolder (if present)
    addons_folder = db_root / "addons"
    if addons_folder.is_dir() and (categories is None or "addons" in categories):
        for archive in sorted(addons_folder.glob("*.db*"), key=sort_key):
            if archive.is_file():
                discovered.append(("addons", archive))

    # 5. Patches (highest priority base content)
    patches_folder = db_root / "patches"
    if patches_folder.is_dir() and (categories is None or "patches" in categories):
        for archive in sorted(patches_folder.glob("*.db*"), key=sort_key):
            if archive.is_file():
                discovered.append(("patches", archive))

    # 6. Mods (user overrides)
    if include_mods or (categories is not None and "mods" in categories):
        mods_folder = db_root / "mods"
        if mods_folder.is_dir():
            for archive in sorted(mods_folder.glob("*.db*"), key=sort_key):
                if archive.is_file():
                    discovered.append(("mods", archive))

    return discovered


def unpack_member(
    archive: Archive,
    member: Member,
    gamedata_root: Path,
    rawdata_objects_root: Path,
    verify: bool,
    overwrite: bool,
) -> tuple[bool, int]:
    """Unpack a single member. Returns (was_written, byte_count)."""
    clean_name = member.name.replace("\\", "/").strip("/")
    if not clean_name:
        return (False, 0)

    target = gamedata_root / clean_name

    # Directory marker
    if member.size_real == 0 and member.name.endswith(("\\", "/")):
        target.mkdir(parents=True, exist_ok=True)
        return (False, 0)

    # Check existing file for incremental skip
    if not overwrite and target.is_file() and target.stat().st_size == member.size_real:
        return (False, 0)

    target.parent.mkdir(parents=True, exist_ok=True)
    data = archive.read(member, verify=verify)
    target.write_bytes(data)

    # If member is an .object or .thm file, also mirror to rawdata/objects
    lowered = clean_name.casefold()
    if lowered.endswith(".object"):
        obj_target = rawdata_objects_root / Path(clean_name).name
        obj_target.parent.mkdir(parents=True, exist_ok=True)
        obj_target.write_bytes(data)
    elif lowered.endswith(".thm") and ("levels/" in lowered or "objects/" in lowered):
        thm_target = rawdata_objects_root / Path(clean_name).name
        thm_target.parent.mkdir(parents=True, exist_ok=True)
        thm_target.write_bytes(data)

    return (True, len(data))


def unpack_archive(
    category: str,
    archive_path: Path,
    out_root: Path,
    *,
    verify: bool = True,
    overwrite: bool = False,
    filter_pattern: str | None = None,
    jobs: int = 4,
) -> tuple[int, int, int]:
    """Unpack one archive. Returns (written_count, skipped_count, total_bytes)."""
    gamedata_root = out_root / "gamedata"
    rawdata_objects_root = out_root / "rawdata" / "objects"

    written = 0
    skipped = 0
    total_bytes = 0

    with Archive(archive_path) as archive:
        members_to_unpack = []
        for m in archive.members:
            clean = m.name.replace("\\", "/").strip("/")
            if filter_pattern and not fnmatch.fnmatchcase(clean.casefold(), filter_pattern.casefold()):
                continue
            members_to_unpack.append(m)

        if not members_to_unpack:
            return (0, 0, 0)

        # Worker for ThreadPool
        def worker(member: Member) -> tuple[bool, int]:
            return unpack_member(
                archive,
                member,
                gamedata_root,
                rawdata_objects_root,
                verify,
                overwrite,
            )

        if jobs > 1 and len(members_to_unpack) > 1:
            with ThreadPoolExecutor(max_workers=jobs) as pool:
                for was_written, size in pool.map(worker, members_to_unpack):
                    if was_written:
                        written += 1
                        total_bytes += size
                    else:
                        skipped += 1
        else:
            for member in members_to_unpack:
                was_written, size = worker(member)
                if was_written:
                    written += 1
                    total_bytes += size
                else:
                    skipped += 1

    return (written, skipped, total_bytes)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument(
        "--game-root",
        type=Path,
        required=True,
        help="Anomaly installation root (containing db/ folder or fsgame.ltx)",
    )
    parser.add_argument(
        "--out",
        type=Path,
        required=True,
        help="Destination directory for SDK workspace",
    )
    parser.add_argument(
        "--categories",
        help=f"Comma-separated list of categories to unpack ({', '.join(KNOWN_CATEGORIES)}) or 'all'",
    )
    parser.add_argument(
        "--filter",
        help="Glob pattern to filter extracted files (e.g. '*.xr', 'configs/*')",
    )
    parser.add_argument(
        "--include-mods",
        action="store_true",
        help="Also unpack db/mods/*.db*",
    )
    parser.add_argument(
        "--no-verify",
        action="store_true",
        help="Skip CRC-32 checksum verification",
    )
    parser.add_argument(
        "--overwrite",
        action="store_true",
        help="Overwrite existing files even if file sizes match",
    )
    parser.add_argument(
        "--jobs",
        "-j",
        type=int,
        default=os.cpu_count() or 4,
        help="Worker threads for decompression (default: CPU count)",
    )
    parser.add_argument(
        "--no-fs",
        action="store_true",
        help="Do not generate fs.ltx / fs_editor.ltx",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Scan archives and report member counts without extracting",
    )

    args = parser.parse_args(argv)

    game_root = args.game_root.expanduser().resolve()
    out_root = args.out.expanduser().resolve()

    selected_categories: set[str] | None = None
    if args.categories and args.categories.casefold() != "all":
        selected_categories = {c.strip().casefold() for c in args.categories.split(",") if c.strip()}

    try:
        archives = discover_archives(
            game_root,
            categories=selected_categories,
            include_mods=args.include_mods,
        )
    except Exception as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    if not archives:
        print(f"No archives found in {game_root} for requested categories.", file=sys.stderr)
        return 1

    print(f"Discovered {len(archives)} archives to unpack:")
    for cat, arc in archives:
        print(f"  [{cat}] {arc.name} ({arc.stat().st_size / 1024 / 1024:.1f} MB)")

    if args.dry_run:
        total_members = 0
        for _, arc in archives:
            with Archive(arc) as a:
                total_members += len(a.members)
        print(f"Dry run: {len(archives)} archives contain {total_members} total members.")
        return 0

    # Initialize SDK folder structure and fs configs
    init_sdk_workspace(out_root, write_fs=not args.no_fs)
    print(f"Initialized SDK workspace at: {out_root}")

    start_time = time.perf_counter()
    grand_written = 0
    grand_skipped = 0
    grand_bytes = 0

    for idx, (cat, arc) in enumerate(archives, 1):
        arc_start = time.perf_counter()
        print(f"[{idx}/{len(archives)}] Unpacking [{cat}] {arc.name}...", end="", flush=True)
        try:
            written, skipped, byte_count = unpack_archive(
                cat,
                arc,
                out_root,
                verify=not args.no_verify,
                overwrite=args.overwrite,
                filter_pattern=args.filter,
                jobs=args.jobs,
            )
            arc_dur = time.perf_counter() - arc_start
            speed = (byte_count / 1024 / 1024 / arc_dur) if arc_dur > 0 else 0
            print(
                f" done: {written} written ({byte_count / 1024 / 1024:.1f} MB), "
                f"{skipped} skipped in {arc_dur:.2f}s ({speed:.1f} MB/s)"
            )
            grand_written += written
            grand_skipped += skipped
            grand_bytes += byte_count
        except Exception as exc:
            print(f" FAILED: {exc}", file=sys.stderr)
            return 2

    total_dur = time.perf_counter() - start_time
    print(
        f"\nExtraction complete in {total_dur:.1f}s: "
        f"{grand_written} files written ({grand_bytes / 1024 / 1024:.1f} MB), "
        f"{grand_skipped} skipped identical files."
    )
    print(f"SDK Workspace ready at: {out_root}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
