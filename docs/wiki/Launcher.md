# Launcher and setup

The launcher selects the Anomaly installation, manages mods and profiles, loads
saves, and sets startup options. Most changes apply at the next game start.

You need an Apple Silicon Mac running macOS 26 or later and an Anomaly 1.5.3
installation. MO2 is optional. See the [release information](https://github.com/elseform/xray-monolith-darwin/releases)
for the current limits.

## First launch

Download Anomaly from [ModDB](https://www.moddb.com/mods/stalker-anomaly/downloads).
Alternatively, use a tool such as [stalker-gamma-cli](https://github.com/FaithBeam/stalker-gamma-cli)
to create an Anomaly + GAMMA installation. When the installation is ready:

1. Unzip the app from the latest release in this repository and move it to `~/Applications`.
2. The app isn't notarized, so clear macOS quarantine before opening it. In
   Terminal (drag the app onto the window to insert its path):
   ```s
   xattr -dr com.apple.quarantine "$HOME/Applications/Anomaly.app"
   ```

   If macOS still blocks it, try to open it once, then choose **System Settings
   → Privacy & Security → Open Anyway**.
3. Choose your Anomaly folder, the one containing `fsgame.ltx` and `gamedata`.
   Optionally click **Select…** for an MO2/native mod library, or
   **Create New…** to create a modlist folder (suggested name: `new-modpack`).
   The launcher initializes the standard directory/profile layout.
4. Confirm to install the build’s bundled engine data into the Anomaly folder.
   Play is blocked until the installed engine data matches the app. For an
   update, setup displays `Backup will be created in: <Anomaly>/.darwin-backups`
   with `<Anomaly>` replaced by the selected folder before changing files.

> **First installation backs up and clears anomaly/gamedata.** Everything in the Anomaly installation's `gamedata/` is backed up before removal, except `configs/localization.ltx`, `configs/axr_options.ltx` and `configs/cache_dbg.ltx`, which stay in place. See [restoring engine data](https://github.com/elseform/xray-monolith-darwin/wiki/Troubleshooting#restoring-engine-data) for the backup location and recovery.

To change folders later, hold Option while opening the app, or use Settings.

![](images/launcher-setup.jpg)

For every launcher option, see [launcher options](https://github.com/elseform/xray-monolith-darwin/wiki/Launcher#launcher-options).

## Launcher options

![](images/launcher-play.jpg)

| Page | What it's for |
| --- | --- |
| **Play** | Load a save or start at the main menu, and set startup options. |
| **Mods** | Your mod profile and mods; see [mod management](#mods-and-mo2). |
| **Settings** | Installation folders, display, input and the **Debug** page toggle. |
| **About** | Repository links, documentation links and credits. Build information is in the sidebar footer and **Anomaly → About Anomaly**. |

Hold **Option** while opening the app (or choose **Anomaly → Pick installation**)
to go back to installation setup. Hold **Shift** to start in safe mode
(ignoring saved launcher settings and overrides), or hold **Control** to skip
the launcher and start the game directly.

## Installation setup

![](images/launcher-setup-enginedb.jpg)

Setup checks that the selected Anomaly folder and the app's bundled EngineDB
match before enabling Play. When an existing installation needs an EngineDB
update, the callout shows the selected backup root before changing any files:

`Backup will be created in: <Anomaly>/.darwin-backups`

The path uses the selected Anomaly folder in place of `<Anomaly>`. See
[installation](https://github.com/elseform/xray-monolith-darwin/wiki/Launcher#first-launch)
for first-time setup and
[restoring engine data](https://github.com/elseform/xray-monolith-darwin/wiki/Troubleshooting#restoring-engine-data)
for backup contents and recovery.

## Mods and MO2

The launcher can create a modlist without Mod Organizer 2, or use the profiles,
mods folder and Overwrite from an existing MO2 installation, including one
used from Windows or Wine. See [ModOverlay](https://github.com/elseform/xray-monolith-darwin/wiki/ModOverlay)
for how the engine resolves mod files at runtime and its limits.

### Starting a modlist from vanilla Anomaly

In **Settings → Mod library**, click **Create New…**. Choose the parent folder
and keep the suggested `new-modpack` name or enter your own. The launcher
creates the new folder and this portable layout inside it:

```text
downloads/
mods/
overwrite/
profiles/Default/modlist.txt
```

Existing folders under `mods/` appear in the new profile disabled, ready to
enable and order on the **Mods** page. Install a folder or a ZIP, 7z or RAR
package there, or drag it onto the Mods page.

To adopt a compatible library you already have, click **Select…**.
Its existing files, standard directories and valid profiles are preserved.

The directory and `modlist.txt` formats match MO2's portable layout, so the
library remains compatible with MO2.

### Connecting an existing MO2 installation

Click **Select…**, select the folder containing `ModOrganizer.ini`,
then choose a profile on **Mods**. Without a library, use **Anomaly only**. The
launcher remembers its own profile selection without changing MO2's selection.
Custom MO2 paths from `ModOrganizer.ini` remain supported.

The launcher reads and writes MO2's existing profile files, preserving their
layout, comments and separators.

### Table columns and Details

![](images/launcher-mods.jpg)

Drag column headings to change their order, and their edges to adjust widths.
Right-click the table header to choose additional columns. Turn on **Fit column
size to contents** there to size every visible column from its widest value;
dragging a column edge turns automatic fitting off again.

Opening **Details** adapts the list to the remaining space. **Name** keeps at
least 160 pt, and **Enabled**, **Priority** and **Conflicts** use compact widths
that fit their contents. Additional columns shrink to their minimum widths,
then disappear from right to left in your current column order as space runs
out. Widen the list to bring them back. Closing Details restores your chosen
column widths and visibility. Horizontal scrolling keeps the required columns
accessible when the list is too narrow to fit them.

### X-Ray integration

Darwin wires mod resolution directly into X-Ray's `CLocatorAPI` virtual file
system (`FS`), replacing MO2's `usvfs` interception. See
[ModOverlay](https://github.com/elseform/xray-monolith-darwin/wiki/ModOverlay)
for resolution order, `.db` archive handling, engine/Lua hooks, runtime limits,
and a comparison with Windows + MO2 and Wine.

### Script-patch inspection

The launcher scans loose `.script` files for functions and tables patched by
several enabled mods, including overlaps across different files that MO2's
file-conflict view cannot show.

- **ƒ Patches** counts the shared functions and tables the selected mod patches.
- The **Patches** tab lists them in an outline. Expand an entry to see the mods in load order;
  the last loaded mod runs its patch last.

A shared patch is a place to investigate. Mods that wrap and call the previous
function can coexist; replacements and incompatible assumptions can cause a
problem. Scripts inside `.db` archives aren't scanned.

The **Conflicts** tab shows a **Wins / Loses** summary of distinct game files.
Use **All**, **This mod wins**, or **This mod loses** to narrow the list; each
option shows its total file count, independent of the search. Search matches
file paths and mod names and keeps results grouped by mod. Matching groups
expand while searching. Search and outcome choices remain active when you
select another mod.

The **Conflicts** tab groups overlapping loose files by provider. An
**Identical** badge marks byte-for-byte matching copies. Right-click a file to
view text, show it in Finder, copy its relative path, hide, rename, or delete
it, or jump to its provider with **Go to Mod**.

### Organizing and installing mods

Use **Install mod** or drag packages and folders onto the launcher. Right-click
a separator and choose **Install Mod…**, or drop directly on a separator, to
place the new mod at the end of that section. Dropping an existing mod on a
separator moves it there. A collapsed separator opens after a short drag hover
and closes again if the pointer leaves its section.

The toolbar contains the profile selector and **Refresh**, **Install mod** and
**New separator**, the enabled-state and text filters, and **Settings**.
**Settings** includes toolbar labels, text size, separator appearance, and
**Ignored files…**. Separator colors preview live in the macOS color picker.

### Conflict filter

Hold **Option** with an enabled mod selected to show only that mod and the
mods it shares loose files with. Release Option to restore the full list.

### Linked development folders

Drag a folder onto the window and choose **Install Mod as Symlink** to keep the
mod in its development folder or Git repository. Edits there are picked up at
the next game start without copying or reinstalling the mod. Linked mods display
**Symlinked** in the **Installation** column (enable the column from the table
header menu) and show their link target in the name tooltip.

### Updates and recovery

Updates keep the mod's position and enabled state in every profile. The launcher
keeps one previous version per mod, which you can restore. Profile edits save
immediately and can be undone.

Enabling, reordering or deleting mods while the game runs takes effect at
the next start. Overwrite is searched live. So are the `appdata` and
`appdata_darwin` trees of enabled mods found with those folders at launch.

### Choosing the setup without the launcher

`DARWIN_MO2_INSTANCE` (the native mod-library or MO2 folder; blank disables the
mod overlay) and `DARWIN_MO2_PROFILE` override the launcher's choice.
`DARWIN_DEBUG=1` logs file lookup counters and loading phase times, which
helps when loading seems slow.

## Startup options

The **Startup flags** field under **Launch Options → Startup** passes
arguments to the engine. Other arguments than the ones below pass through unchanged.

| Flag | Purpose |
| --- | --- |
| `-devtools` | Developer tools: Fake Start (F2 in the main menu), the F7 debug launcher, pause-menu tools and commands such as `g_god`, `jump_to_level`, `run_script` and `run_string`. Needs matching engine data. |
| `-dbg` | General debug output. |
| `-dbgact` | Actor and planner diagnostics. |
| `-dbgbullet` | Bullet, outfit and helmet diagnostics. |

Debug flags can change script behavior and slow the game. Open **Launch Options**
on Play and choose **Start Test Map** beside **Test map** to run the fakestart map with
`-devtools`.

**Shadow map size** sets the sun shadow map resolution: 1536, 2048, 2560, 3072
or 4096. Larger is sharper and slower and uses more GPU memory. A
`-smapNNNN` flag overrides it. After a change, the next start compiles the
shadow shaders again.

Under **Launch Options → Maintenance**, **Clear Caches…** removes compiled shaders, generated texture mips, DXMT and
Metal caches, and the launcher's mod and save listings. Saves and settings
stay. Close the game first.

## Shader precompilation

**Loading mods** shows the name of the last mod scanned while the launcher
indexes the enabled folders. It then resolves file priority in load order.

With **Compile shaders before launch** enabled, the launcher compiles the
resolved HLSL for the selected profile and graphics settings, including mod
shaders. It reuses valid cache entries. A separate step prepares DXMT Metal
pipelines recorded in earlier sessions. New pipelines and shaders introduced
by scripts can still cause first-use hitches. See
[shader routes and caches](https://github.com/elseform/xray-monolith-darwin/wiki/Shaders#precompilation-and-caches).

**Skip** on the splash skips the remaining work for one launch;
skipped shaders compile when needed. `DARWIN_COMPILE_SHADERS=0` disables
precompilation, and `DARWIN_PREPARE_METAL_PIPELINES=0` skips only recorded
pipeline preparation.

**Abort** stops mod indexing or shader and pipeline preparation and returns to
the launcher. The next Play starts cleanly with the selected launch options;
the button disappears once the game handoff begins.

## Diagnostics

On **Play → Launch Options → Diagnostics**, use **Metal HUD** or **Metal capture**,
open the logs folder, or collect a support report. Changing either Metal switch
restarts the launcher.

Enable the **Debug** page from **Settings** for detailed diagnostics, runtime
options and environment overrides. Leave detailed diagnostics off for normal
play. Errors and one-line summaries still appear in the log.

The **Darwin diagnostics** switch (`DARWIN_DEBUG=1`) enables file lookup
counters, startup/loading traces, native Metal pipeline progress, DXMT texture
upload statistics and pipeline archive checks, plus physics/AI traces and
physics lifetime checks. It adds overhead and can slow loading. Diagnostic
commands remain available when it is off. Metal capture, HUD and validation
retain their separate controls; `DXMT_GPU_DIAGNOSTICS` remains opt-in.

Saved per-area diagnostic switches migrate to this one setting. An explicit
`DARWIN_DEBUG` value takes precedence; otherwise any enabled old switch enables
it. Changing the switch saves and restarts the launcher.

Under **Tools** on the Debug page, **Export Shaders** copies the winning
shader sources into `appdata/resolved_shaders`, **Effective Settings** shows
each value and where it came from, and **Reset Debug** restores default Debug
options.

## Environment variables

For settings backed by environment variables, a value set before launching
takes precedence, followed by saved Debug overrides and then launcher
controls. An overridden control is locked until you remove the
override.

| Variable | Values | Controls |
| --- | --- | --- |
| `DARWIN_FLAGS` | Engine arguments | Startup flags |
| `DARWIN_SMAP_SIZE` | `1536`, `2048`, `2560`, `3072`, `4096` | Shadow map size |
| `DARWIN_COMPILE_SHADERS` | `0`, `1` | Shader precompilation |
| `DARWIN_PREPARE_METAL_PIPELINES` | `0`, `1` | Pipeline preparation before launch |
| `MTL_HUD_ENABLED`, `MTL_CAPTURE_ENABLED` | `0`, `1` | Metal HUD and Metal frame capture |
| `MTL_DEBUG_LAYER`, `MTL_SHADER_VALIDATION` | `0`, `1` | Metal API and GPU shader validation for debugging (restarts launcher) |
| `DARWIN_DEBUG` | `0`, `1` | File system, startup, rendering, physics, and AI diagnostics |
| `DXMT_SHADER_CACHE_PATH` | Directory path | Custom DXMT shader and pipeline cache location (also honored by **Clear Caches…**) |
| `DXMT_D3D11_DISPLAY_SYNC` | `auto`, `on`, `off` | Environment override for display sync (default `auto` follows in-game VSync); see [graphics](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics#display-sync) |
| `DXMT_DXGI_FORCESDR`, `DXMT_NANTOZERO` | `0`, `1` | Force SDR and Sample NaN as zero |
| `DARWIN_FUNCTION_KEYS` | `0`, `1` | Function row sends F-keys while the game has focus |
| `DARWIN_RAW_MOUSE` | `0`, `1` | `1` (default) uses raw `GCMouse` motion, `0` standard macOS mouse input (override only; no Settings control) |
| `DARWIN_THREAD_PRIORITY` | `off`, `a`, `b`, `c` | Experimental thread priority; default `off`, applied on restart |
| `DXMT_TEXTURE_UPLOAD` | `shared`, `private` | Texture upload storage |
| `DXMT_UNCOMPRESSED_TO_PRIVATE` | `0`, `1` | With shared uploads, `1` puts uncompressed textures in private storage |
| `DARWIN_MO2_INSTANCE` | Native mod-library or MO2 folder; blank turns the mod overlay off | Mod library |
| `DARWIN_MO2_PROFILE` | Profile name | MO2 profile |
| `DARWIN_PORTABLE_SAVES` | `1` (default), `0` | Write marshaled Lua closures in Windows LuaJIT 2.0 format for cross-platform save compatibility |

`DARWIN_THREAD_PRIORITY` leaves macOS scheduling unchanged when unset or `off`.
Set `a` to raise priority for the render and DXMT encode threads, `b` to also
raise the finish thread, or `c` to also raise event listener threads. These
modes use user-interactive QoS and disable priority decay for the selected
threads. They are experimental; performance depends on the workload.

For the function-row option, allow the app in **System Settings → Privacy &
Security → Accessibility** so macOS shortcuts such as Spotlight don't take
those keys. It's made for Apple keyboards; Touch Bar and other keyboards are
untested.

Launcher preferences are stored under `com.elseform.AnomalyDXMT`. The game
stores its settings separately in `appdata/darwin-user.ltx`.

## Checking a download

Release builds come with a `.SHA256SUMS` file. From the folder containing both:

```sh
shasum -a 256 -c <app>.SHA256SUMS
codesign --verify --deep --strict <app>
```
