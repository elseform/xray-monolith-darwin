# Profiling and telemetry

Darwin includes optional tools for recording frame times, Lua activity and
memory. These profiling captures and periodic memory logging are **off by
default**. You start and stop recording in **F11 → Darwin → Diagnostics** or
the console. Automatic Lua profiling is a separate setting you can enable.

See [measuring performance](https://github.com/elseform/xray-monolith-darwin/wiki/Performance#recording-a-play-session)
for starting, stopping and disabling automatic recording. The sections below
describe the files and counters produced when these tools are enabled.

## Frame times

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

## Lua profile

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

## Texture memory

Use **Memory log** for `[Mem]` snapshots of process footprint and texture state. These
are written every 60 s, at level-load boundaries and on pressure changes.
Turn them off with `d_mem_log off`.

`[TexEvict]` entries report completed texture-eviction sweeps. See [texture eviction](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics#texture-eviction)
for controls and [texture uploads](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics#uploading) for storage options.

## GPU diagnostics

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
[frame generation measurements](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics#measuring).
