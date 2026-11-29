# Mods, native libraries and MO2

The Darwin launcher can create and manage a modlist without Mod Organizer 2.
It can also use the profiles, mods folder and Overwrite from an existing MO2
installation, including one used from Windows or Wine. See the runtime limits
below.

## Starting a modlist from vanilla Anomaly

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

## Connecting an existing MO2 installation

Click **Select…**, select the folder containing `ModOrganizer.ini`,
then choose a profile on **Mods**. Without a library, use **Anomaly only**. The
launcher remembers its own profile selection without changing MO2's selection.
Custom MO2 paths from `ModOrganizer.ini` remain supported.

The launcher reads and writes MO2's existing profile files, preserving their
layout, comments and separators.

## Table columns and Details

![Launcher Mods page showing a modlist with colored separators, columns, and the Details inspector open on the Patches tab](https://raw.githubusercontent.com/wiki/elseform/xray-monolith-darwin/images/launcher-mods.jpg)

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

## X-Ray integration

At launch, Darwin reads the selected mod library and builds an in-memory
index of enabled mods. Resolution happens inside X-Ray's resource loader,
replacing MO2's usvfs interception. Engine lookups and Lua `io` and
LuaFileSystem calls share the same resolved view.

![The importer indexes the selected MO2 profile. Loose reads search Overwrite, enabled mods and the base game. The engine handles archives. Content writes go to the winning loose file or Overwrite. Game state goes to appdata.](https://raw.githubusercontent.com/wiki/elseform/xray-monolith-darwin/images/mod-system-dark.svg)

### How files resolve

Loose files resolve through **Overwrite → enabled mods, highest priority first
→ base game**. As in MO2, place a mod lower in the list if its loose files
should win. The overlay resolves names without regard to case.

`.db` archives keep working as before: the engine reads them itself, in its own
archive order.

Writes to existing loose content go to the winning copy, which can be in
Overwrite, a mod or the base game. If a mod supplies it, every profile
using that mod sees the edit. New content goes to Overwrite. The game
stores its saves, session logs and Darwin settings in the installation’s
`appdata`.

### File rules and limitations

- **Ignored files:** the engine skips names such as `.DS_Store`,
  `desktop.ini`, `fomod`, and names ending in `.bak` or `.old`, including
  in archives. The loose mod overlay also skips `.mohidden` entries.
- **Lua can't open `.db` members directly.** Lua `io` sees loose files only;
  files inside archives need the engine's file functions, as on Windows.
- **Folders from flattening tools are refused.** Use the original game folder.
- **Not handled yet:** custom `fsgame` roots and `-overlaypath`.
  Case-sensitive APFS and non-ASCII file names have had little testing.

## Script-patch inspection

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

## Organizing and installing mods

Use **Install mod** or drag packages and folders onto the launcher. Right-click
a separator and choose **Install Mod…**, or drop directly on a separator, to
place the new mod at the end of that section. Dropping an existing mod on a
separator moves it there. A collapsed separator opens after a short drag hover
and closes again if the pointer leaves its section.

The toolbar contains the profile selector and **Refresh**, **Install mod** and
**New separator**, the enabled-state and text filters, and **Settings**.
**Settings** includes toolbar labels, text size, separator appearance, and
**Ignored files…**. Separator colors preview live in the macOS color picker.

## Conflict filter

Hold **Option** with an enabled mod selected to show only that mod and the
mods it shares loose files with. Release Option to restore the full list.

## Linked development folders

Drag a folder onto the window and choose **Install Mod as Symlink** to keep the
mod in its development folder or Git repository. Edits there are picked up at
the next game start without copying or reinstalling the mod. Linked mods display
**Symlinked** in the **Installation** column (enable the column from the table
header menu) and show their link target in the name tooltip.

## Updates and recovery

Updates keep the mod's position and enabled state in every profile. The launcher
keeps one previous version per mod, which you can restore. Profile edits save
immediately and can be undone.

Enabling, reordering or deleting mods while the game runs takes effect at
the next start. Overwrite is searched live. So are the `appdata` and
`appdata_darwin` trees of enabled mods found with those folders at launch.

## Choosing the setup without the launcher

`DARWIN_MO2_INSTANCE` (the native mod-library or MO2 folder; blank disables the
mod overlay) and `DARWIN_MO2_PROFILE` override the launcher's choice.
`DARWIN_DEBUG=1` logs file lookup counters and loading phase times, which
helps when loading seems slow.
