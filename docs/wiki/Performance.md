# Measuring performance

## Capture & Logging

Under **F11 → Darwin → Diagnostics → Captures & Logging**, use **Start**
beside **Lua profile** to record a play session. Press **Stop** there to finish.
`d_luaprofile session` (or `d_luaprofile` alone) toggles the same session. Files are written in
segments of `d_luaprofile_segment` seconds, so a crash loses at most the
current segment.

**Start in every level** (`d_luaprofile_auto 1`) is an optional, saved setting;
it defaults to off. Clear the checkbox or run `d_luaprofile_auto 0` to disable
future automatic starts. Press **Stop** as well if a session is already
running.

For frame times alone, use **Frame-time capture → Start**, or
`d_frametime start`. It ends after the chosen duration; **Stop** or
`d_frametime stop` ends it early.

For periodic memory logging, turn on **Memory log** in F11 or run
`d_mem_log on`. Turn it off with the
same checkbox or `d_mem_log off`. This setting is saved and defaults to off.

For a gameplay report, play as usual and keep F11 closed during recording.
The frame-time CSV marks pauses and menus. Lua profile frame data adds
context such as combat and open UI.

See [console commands](Vars.md#console-commands) for the command reference.

## Benchmarks, demo record

### Recording and editing camera paths

![](images/demo-editor-overlay.jpg)

1. In a level, open the console and run `demo_record <name>` to record a new
   route, or `demo_edit <name>` to reopen an existing
   `appdata/savedgames/<name>.xrdemo` at point `0` (with its `.xrdemo.txt`
   timing sidecar if present). Save the game at the start of the route so the
   save preserves the map, weather and time of day.
2. Fly the camera route and press **Space** at each point to keep. **Delete**
   removes the last point. Roll the **mouse wheel** while flying to scale
   movement speed from `0.05x` to `20.00x` on top of the active speed tier.
3. While recording or editing, numbered markers joined by a line show the path
   in the world (the selected point is highlighted in blue), and the top-left
   readout shows the file name, point count, total duration, current fly speed,
   and `(unsaved)` status. Nothing is written to disk until you press **Save**
   or exit after making changes, so recording over an existing name only
   replaces it once you add or edit points.
4. Press **F11** to open the **Demo editor** window (close **F11** to fly
   again):
   - **Fly speed** (`0.05x`–`20.00x`) adjusts camera flight speed for the
     current session without changing saved playback timing.
   - **Seconds / point** (`0.05`–`30.00` s, default `1.00`) sets playback pace
     and is saved alongside the path in `appdata/savedgames/<name>.xrdemo.txt`,
     so `demo_play` and `DARWIN_BENCHMARK` honor it automatically.
   - **Point list & editing:** Click a point in the list to select it (or
     double-click to jump there), then use **Jump to**, **Replace** (overwrite
     with the current view), **Delete**, **Insert after** / **Add**, or **Undo
     last**.
   - **Preview from selected** plays the spline from the selected point at the
     configured **Seconds / point** pace. It stops at the end—or wherever you
     press **Stop preview**, **Space**, or **Delete**—and leaves the camera
     there.
   - **Save** (`Save*` when unsaved) writes `.xrdemo` and `.xrdemo.txt`
     immediately without exiting; **Esc** exits and saves if there are unsaved
     changes.

## GPU diagnostics

`MTL_HUD_ENABLED=1` shows the Metal HUD and `MTL_CAPTURE_ENABLED=1` allows
frame captures; both must be set before the game starts. **Capture frame** in
F11 (`d_capture_frame`) then saves a `.gputrace` into the installation folder,
which opens in Xcode. Leave capture off when comparing frame rates: it slows
the GPU.

## Output

Recordings go into the installation folder. The build manifest is inside the
app bundle. Keep the Lua session file together with the files it lists.

| File | What it holds |
| --- | --- |
| `appdata/logs/luaprofile_session_<time>.txt` | The list of recorded segments and levels |
| `appdata/logs/luaprofile_<time>_*.csv`, `.folded` | Lua samples, allocations and frame data |
| `appdata/logs/frametime_<time>.csv` | Frame times and memory |
| `appdata/logs/darwin-*.log` | The launch log, including memory events and capture notes |
| `*.gputrace` | Metal frame captures |
| `appdata/benchmark.result` | Summary from an automated camera benchmark |
| `Contents/Resources/BUILD-MANIFEST.json` inside the app | Which build you ran |

### Frame times

A frame-time capture writes `appdata/logs/frametime_<epoch>.csv`, with one row
per recorded frame:
| Columns | Meaning |
| --- | --- |
| `frame`, `t_ms`, `dt_ms` | Row number, elapsed time and frame time |
| `paused`, `menu` | Game paused, or a menu is open |
| `footprint_mb` | Process physical footprint in MiB; `-1` if unavailable |
| `device_frame` | The engine frame number, for matching log lines |
| `tex_loads`, `tex_wait_ms`, `tex_waits` | DDS textures created, and render-thread waits for an in-flight load |
| `tex_read_ms`, `tex_info_ms`, `tex_parse_ms`, `tex_mips_ms`, `tex_create_ms` | Texture load stages, summed across loader threads |
| `phase_pre_ms`, `phase_render_ms`, `phase_game_ms`, `phase_wait_ms` | The previous frame's main-thread work before render, render submission, the parallel game thread and the wait for secondary tasks |

Texture stages and the game phase run alongside other work, so they can add up
to more than `dt_ms`. The header records the output and scene sizes, texture
totals and eviction settings. Leave out paused and menu frames when reading
gameplay statistics.

With `DARWIN_DEBUG=1`, precache frames of 250 ms or longer are logged
as `slow precache` with the same counters, since frame captures start only
after precache.

### Lua profile

While Lua profiling is running, a session records in segments of
`d_luaprofile_segment` seconds; a level change ends a segment early. `luaprofile_session_<epoch>.txt` lists each segment's
level and files.

- **Sampling:** LuaJIT's timer samples the Lua stack and VM state: interpreted,
  JIT, C calls, GC and host work. It's statistical, not exact per-function
  timing.
- **Allocations:** an allocator wrapper charges allocation growth to the next
  sampled stack, with an extra sample every 256 KiB. This shows allocation
  traffic, not retained memory.
- **Frames:** `_frames.csv` has heap size, VM state ticks, allocations and
  engine GC step times, plus context: `paused`, `ui` (inventory, trade, PDA or
  dialogue), `combat` (damage or a shot in the last 10 s) and `objects`.
- **Flame graphs:** `.folded` and `_alloc.folded` feed time and allocation
  flame graphs.

The GC settings in effect are written to the header; recording doesn't change
them.

### Texture memory

Use **Memory log** for `[Mem]` snapshots of process footprint and texture state. These
are written every 60 s, at level-load boundaries and on pressure changes.
Turn them off with `d_mem_log off`.

`[TexEvict]` entries report completed texture-eviction sweeps. See [texture eviction](Graphics.md#texture-eviction)
for controls and [texture uploads](Graphics.md#uploading) for storage options.

### GPU capture files

Set **Metal HUD** and **Metal capture** under **Play → Launch Options →
Diagnostics**. Metal reads `MTL_HUD_ENABLED` and `MTL_CAPTURE_ENABLED` at process
start, so changing either switch restarts the launcher. **Metal capture**
enables the **Capture frame** action. Each requested capture writes one
`.gputrace` and a `[Capture]` log entry with the frame, level, game time,
weather and camera.

Use traces to inspect labeled passes, draw counts, attachments and copies.
The traces collected on M1 Pro lacked per-pass GPU timings. Use
`DXMT_STATS_LOG` or a matched benchmark on the same route for timing, with
capture off. For interpolation, read real and generated presentation counters
separately from engine frame times. See
[frame generation measurements](Graphics.md#measuring).
