# ModOverlay

For managing profiles, conflicts, and mod packages in the launcher, see
[Mods and MO2](https://github.com/elseform/xray-monolith-darwin/wiki/Launcher#mods-and-mo2).

## Windows + MO2 vs. Wine vs. Darwin

On Windows, X-Ray engines (stock Anomaly, X-Ray Monolith, and other forks)
have no built-in MO2 awareness—they just scan and open files under the game
folder. MO2 bridges that externally: its Anomaly plugin
(`game_stalkeranomaly.py`) maps `appdata` 1:1 to the real game directory, while
`usvfs` builds a shared-memory `RedirectionTree`, injects `usvfs_x64.dll`
(propagating to child processes via `CreateProcessInternalW`), and installs
inline hooks on `ntdll` and `kernelbase`/`kernel32` (`NtCreateFile`,
`NtQueryDirectoryFile[Ex]`, `FindFirstFileExW`, `GetFileAttributes*`,
`NtClose` / `HandleTracker`) so the engine sees one virtual game folder.

Running **Windows X-Ray + MO2 through Wine** stacks `usvfs` on top of Wine's
`ntdll.so`, `wineserver`, and case-insensitive APFS/POSIX lookup. Large
modlist scans hit `usvfs` hook locks and re-entrancy on every directory entry,
compounding Wine translation overhead and `ntdll` buffer/export quirks.

Darwin eliminates both `usvfs` and Wine by resolving paths inside `XRay.Core`
(`ModOverlay` + `LayerCache`) directly over macOS I/O—at the cost of scoping
virtualization to `XRay.Core`-linked binaries (the game, editors, and native
compilers) rather than arbitrary Windows executables.

![](images/mod-overlay-comparison-dark.svg)

**Key:** `usvfs` = MO2's injected user-space VFS DLL (`usvfs_x64.dll`); `SHM` = shared memory (`RedirectionTree` + `m_InverseTree`); `FLAG_CREATETARGET` = `usvfs` flag routing new files to `overwrite/`; `XRay.Core` = Darwin's core engine library.

| Step | Windows + MO2 | Windows + MO2 (Wine) | Darwin (macOS) |
| --- | --- | --- | --- |
| Profile & state | MO2 builds shared-memory `RedirectionTree` + `m_InverseTree` | Same SHM `RedirectionTree` running inside a Wine prefix | Launcher or `CLocatorAPI::setup_fs_ltx` parses profile into `LayerCache` |
| Process setup | Injects `usvfs_x64.dll`; `CreateProcessInternalW` propagates to child procs | Injects `usvfs_x64.dll` via Wine; child procs go through `wineserver` | Single-process `ModOverlay` inside `XRay.Core` (no injection) |
| Directory scan | `_findfirst` → `NtQueryDirectoryFile[Ex]` merged by `usvfs` | `usvfs` directory hooks re-enter under lock, then cross Wine `ntdll` → POSIX | `CLocatorAPI::Recurse` queries `ModOverlay::list` directly |
| File & archive opens | `CreateFile` → `NtCreateFile` redirected by `usvfs` to NTFS | `usvfs` redirects `NtCreateFile`, then Wine translates NT paths & case on APFS | `r_open_impl` & `archive::open` call `xr_mod_read_path` (`Overwrite` → `LayerCache`) |
| Writes & deletes | `FLAG_CREATETARGET` routes new files to `overwrite/`; `appdata` mapped 1:1 | Same `usvfs` redirection, translated through Wine/`wineserver` | `CFileWriter`, `file_rename`, and logger call `xr_mod_write_path`; saves & `appdata` stay local |
| Lua `io` / `lfs` | Unmodified CRT/Win32 calls intercepted by `usvfs` | Same CRT/Win32 calls intercepted by `usvfs`, then translated by Wine | LuaJIT `xr_native_path_hook` (`xr_mod_translate_path`) and `lfs.c` `xr_mod_*` hooks |
| Scope & cost | `AnomalyDX11.exe` & external tools work; inline hooks + SHM | `AnomalyDX11.exe` or tools under Wine + `usvfs`; highest I/O & hook latency | Binaries linked with `XRay.Core` only; direct macOS I/O with zero hook overhead |

## How files resolve

At launch, Darwin reads the selected mod library and builds an in-memory index
(`LayerCache`) of enabled mods. Loose files resolve through **Overwrite →
enabled mods, highest priority first → base game**. As in MO2, place a mod
lower in the list if its loose files should win. The overlay resolves names
without regard to case.

![](images/mod-system-dark.svg)

Mod-provided `.db` and `.xdb` archives are discovered and opened through the
same overlay layers (`CLocatorAPI::Recurse` and `CLocatorAPI::archive::open`),
with ignored names filtered during `LoadArchive`. Once an archive is mounted,
`CLocatorAPI` reads members directly from its mapping in X-Ray's archive order.

Writes to existing loose content go to the winning copy, which can be in
Overwrite, a mod or the base game. If a mod supplies it, every profile
using that mod sees the edit. New content goes to Overwrite. The game
stores its saves, session logs and Darwin settings in the installation’s
`appdata`.

## Engine and Lua hooks

- **Startup & prewarm:** `CLocatorAPI::setup_fs_ltx` initializes the overlay
  (`xr_mod_initialize_from_mo2`, reusing the launcher's prewarmed index when
  present) and resolves `fsgame.ltx`.
- **Directory scan:** `CLocatorAPI::Recurse` queries `ModOverlay::list` for
  merged directory entries instead of scanning OS directories one by one.
- **Reads & archives:** `CLocatorAPI::r_open_impl` (for loose files) and
  `CLocatorAPI::archive::open` (for `.db`/`.xdb` containers) resolve logical
  paths to physical providers via `xr_mod_read_path`.
- **Writes, renames & deletes:** `CFileWriter`, `CLocatorAPI::file_rename`, and
  `xrLogger::OpenLogFile` route writes via `xr_mod_write_path`; `file_delete`,
  `dir_delete`, and failed `w_commit` cleanups resolve the target provider via
  `xr_mod_read_path`.
- **Lua & LuaFileSystem:** `CScriptStorage::init` binds LuaJIT's
  `xr_native_path_hook` to `xr_mod_translate_path`, and `lfs.c` routes path
  translation, `chdir`, and directory iteration through the `xr_mod_*` hooks.

## File rules and limitations

- **Ignored files:** the engine skips names such as `.DS_Store`,
  `desktop.ini`, `fomod`, and names ending in `.bak` or `.old`, including
  in archives. The loose mod overlay also skips `.mohidden` entries.
- **Lua can't open `.db` members directly.** Lua `io` sees loose files only;
  files inside archives need the engine's file functions, as on Windows.
- **Folders from flattening tools are refused.** Use the original game folder.
- **Not handled yet:** custom `fsgame` roots and `-overlaypath`.
  Case-sensitive APFS and non-ASCII file names have had little testing.
