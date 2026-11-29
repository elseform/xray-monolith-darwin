# Troubleshooting

Start with the problem you see. If nothing here helps, [report it](#reporting-a-problem).

## macOS won't open the app

macOS may block the app because it is not notarized. Clear its quarantine flag
in Terminal, using the path where you put the app:

```sh
xattr -dr com.apple.quarantine "$HOME/Applications/Anomaly.app"
```

If it's still blocked, try to open it once, then choose **System Settings →
Privacy & Security → Open Anyway**. Don't run the app from inside the download
archive.

## Setup won't continue

- **Wrong game folder:** pick the folder that contains `fsgame.ltx` and
  `gamedata`. Folders made by Anomaly flattening tools aren't accepted; use the
  original game folder.
- **A mod is missing:** an enabled mod whose folder no longer exists blocks
  play. Restore the folder, or disable or remove the mod.
- **Engine data doesn't match:** install the engine data the launcher offers.
  Play stays blocked until it matches the app.

## The game won't start or crashes

- If loading fails, the loading window offers to retry, pick another
  installation or show the startup log.
- To rule out stale caches, use **Clear Caches…** under **Play → Launch Options → Maintenance**. See
  [what clearing caches removes](https://github.com/elseform/xray-monolith-darwin/wiki/Launcher#startup-options).
- Then [report the problem](#reporting-a-problem).

## Stutter the first time you see something

[Shader precompilation](https://github.com/elseform/xray-monolith-darwin/wiki/Launcher#shader-precompilation) reduces
compile hitches before launch. A first-use hitch can remain for new Metal
pipelines or shaders introduced during play. If precompilation was skipped,
let it finish on the next launch.

## Upscaling and display

| Problem | Try |
| --- | --- |
| MetalFX has no effect | Check **F11 → Darwin → Diagnostics** for the effective scaler and fallback reason. Turn MSAA off. |
| The picture is smaller than the screen | Choose a larger output resolution. AppKit centers the output image at its pixel size. |
| The scene looks soft | Use a higher temporal quality, or raise temporal sharpness. |
| Distant textures or grass shimmer | In Off mode, move **Mip bias** toward `0`. In MetalFX Temporal mode, mip bias is automatic (`log2(render/output)`); raise **Temporal quality** or lower **Temporal sharpness**. |
| A scope lens looks blurry | Some scope lenses look soft with upscaling. Compare with scaling off. |
| Frame generation doesn't turn on | Check **F11 → Darwin → Diagnostics**. MSAA turns it off. |
| Tearing or uneven pacing | Toggle in-game **VSync** (`rs_v_sync`), or set an FPS cap with `r__framelimit <fps>`. For troubleshooting, you can also override sync with `DXMT_D3D11_DISPLAY_SYNC=on\|off` in **Debug → Environment overrides**. |

See [graphics and upscaling](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics) for what each setting does.

## A mod change has no effect

Restart the game to rebuild the mod index. Check the selected profile and
which mod supplies the file. If the scripts coexist, check whether they patch
the same function. See [mods and MO2](https://github.com/elseform/xray-monolith-darwin/wiki/Launcher#mods-and-mo2).

## Restoring engine data

On first installation, the installer backs up and clears all loose content
in `gamedata/`, keeping only `configs/localization.ltx`,
`configs/axr_options.ltx` and `configs/cache_dbg.ltx` in place. This includes
levels, textures and any other folders or loose files.

Subsequent updates back up and clear the engine folders: `gamedata/configs`
(with the same three exceptions), `gamedata/materials`, `gamedata/scripts`
and `gamedata/shaders`. Both paths replace `db/mods` with the matching
EngineDB. `appdata` is left alone.

Backups are stored under `<Anomaly>/.darwin-backups/<date>-<id>/`, with a
`manifest.json` listing original paths, permissions and file hashes. Cleanup
starts only after the backup is verified. If installation fails after cleanup,
the transaction restores the files from that backup.

- **Interrupted install:** run setup again to recover the recorded transaction.
  Play stays blocked until recovery completes.
- **Undo an install by hand:** close the app, then put the backed-up files back
  at the paths the manifest lists. Don't copy `replacement/` or
  `manifest.json` into the game folder.

## Reporting a problem

**Collect Report** under **Play → Launch Options → Diagnostics** builds a ZIP
in `~/Library/Logs/AnomalyDXMT/Reports`. For a recent run, it includes the
session log and the build, settings and mod list recorded for that run,
plus a matching macOS crash report when available. If no session has these
details, files prefixed `current-` describe the setup at collection time. The
report stays local. Check the ZIP for personal paths before sharing it.

Report on the project's GitHub Issues, or wherever you got the build, with:

- what you did, what you expected and what happened, and whether it's a new
  game, a specific save or a level change;
- the version from **Anomaly → About Anomaly** (or the launcher sidebar footer), your Mac model and macOS version;
- stock Anomaly or which modpack, your profile and the mods involved;
- the report ZIP, plus a screenshot or short video for visual problems.

For performance problems, also include your graphics settings and see
[measuring performance](https://github.com/elseform/xray-monolith-darwin/wiki/Performance). If setup fails before any
game log exists, send the exact error and the **Anomaly → About Anomaly** information instead.
Don't attach game files or a whole modpack.
