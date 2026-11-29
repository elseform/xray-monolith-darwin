# Start here

You need an Apple Silicon Mac and an installed copy of Anomaly 1.5.3.
The app targets macOS 26 or later. MO2 is optional. See the
[release information](https://github.com/elseform/xray-monolith-darwin/releases)
for tested macOS versions.

## Install

Download Anomaly from [ModDB](https://www.moddb.com/mods/stalker-anomaly/downloads), or
use a tool like [stalker-gamma-cli](https://github.com/FaithBeam/stalker-gamma-cli) to create an
Anomaly + GAMMA installation. When done:

1. Unzip the app from the latest release in this repository and move it to `~/Applications`.
2. The app isn't notarized, so clear macOS quarantine before opening it. In
   Terminal (drag the app onto the window to insert its path):

   ```sh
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

> **First installation backs up and clears loose gamedata.** Everything in
> the Anomaly installation's `gamedata/` is backed up before removal, except
> `configs/localization.ltx`, `configs/axr_options.ltx` and
> `configs/cache_dbg.ltx`, which stay in place. See
> [restoring engine data](https://github.com/elseform/xray-monolith-darwin/wiki/Troubleshooting#restoring-engine-data)
> for the backup location and recovery.

To change folders later, hold Option while opening the app.

![Launcher setup sheet showing Anomaly and optional Mod library folder selection](https://raw.githubusercontent.com/wiki/elseform/xray-monolith-darwin/images/launcher-setup.jpg)

## Play

If you use MO2, pick your profile on the **Mods** page. Then start from a save
or the main menu on **Play**. The first start compiles shaders, which takes a
while; later starts reuse them.

## Before playing

1. **Mod changes apply the next time the game starts.** The launcher edits
   your MO2 profile directly; see [mods and MO2](https://github.com/elseform/xray-monolith-darwin/wiki/Mods).
2. **MetalFX upscaling and frame generation need MSAA off.** See [graphics and
   upscaling](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics).
3. **Darwin uses the installation’s existing saves.** Keep backups when
   switching engine builds. Saved Lua closures are written in the Windows
   LuaJIT 2.0 format by default (`DARWIN_PORTABLE_SAVES`) so saves stay
   portable with Windows builds; set `DARWIN_PORTABLE_SAVES=0` to disable this.
   The game saves Darwin settings to `appdata/darwin-user.ltx`, seeded from
   `user.ltx` if present, with Darwin defaults applied.

See [what differs from Windows](https://github.com/elseform/xray-monolith-darwin/wiki/Architecture#what-differs-from-windows) for unsupported features.

Something wrong? See [troubleshooting](https://github.com/elseform/xray-monolith-darwin/wiki/Troubleshooting). For every launcher
option, see [launcher options](https://github.com/elseform/xray-monolith-darwin/wiki/Launcher).
