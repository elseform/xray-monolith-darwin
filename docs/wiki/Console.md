# Console and F11 commands

The native app adds a **Darwin** section to the F11 tools menu and a set of
`d_` console commands. Rebind F11 with `bind editor <key>`. Any command can
get its own key with `bind_console <command> <key>`.

## F11 → Darwin

Starting a capture from this menu closes the F11 window.

| Control | What it does |
| --- | --- |
| **Rendering → Screen mode** | Fullscreen, Borderless or Windowed (`rs_screenmode`). |
| **Rendering → Screen resolution** | Output swapchain size (`vid_mode`), listing fitting 16:9 and 16:10 modes for the active display. |
| **Rendering → Scaling** | Off or MetalFX Temporal. |
| **Rendering → Temporal quality** | Native, Quality, Balanced, Performance or Ultra Performance. |
| **Rendering → Temporal sharpness** | `0.0`–`2.0`; applies on the next frame. |
| **Rendering → Reactive mask** | Enable and tune the [MetalFX Temporal reactive mask](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics#late-hud-and-reactive-mask) (`d_temporal_reactive`). |
| **Rendering → Mip bias** | Texture LOD bias (`r__tf_mipbias`, default `0`) for Off; disabled for Temporal, which sets `log2(render/output)` automatically. |
| **Rendering → MetalFX Framegen** | Request frame generation. See [eligibility and presentation](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics#frame-generation). |
| **Rendering → VSync** | Display sync (`rs_v_sync`). |
| **Rendering → Lighting editor** | Opens the existing Lua lighting editor for the loaded level. |
| **Diagnostics** | Effective resolutions and scaler, frame generation state and reason. **Captures & Logging** is inside this menu. |
| **Captures & Logging → Capture frame** | Saves one Metal `.gputrace` (needs `MTL_CAPTURE_ENABLED=1`). |
| **Captures & Logging → Frame-time capture** | Records frame times and memory for 1–3600 s. |
| **Captures & Logging → Lua profile** | Records Lua samples, allocations and frame times. |
| **Captures & Logging → Memory log** | Writes memory and texture state to the log. |

See [measuring performance](https://github.com/elseform/xray-monolith-darwin/wiki/Performance) for how to use the captures.

## Console commands

| Command | Purpose |
| --- | --- |
| `d_capture_frame` | Save the next frame as a `.gputrace` in the installation folder (needs `MTL_CAPTURE_ENABLED=1`). |
| `d_frametime [start\|stop]` | Record `appdata/logs/frametime_<time>.csv`. |
| `d_frametime_length <s>` | Frame-time capture length, 1–3600 s. |
| `d_luaprofile [session\|start\|stop\|both]` | Use `session` or no argument to toggle a continuous session. Use `start`, `stop` or `both` for a timed Lua capture. `both` starts it with matching frame times. |
| `d_luaprofile_length <s>` | Single capture length, 4–3600 s. |
| `d_luaprofile_interval <ms>` | Sampling interval, 1–10 ms. |
| `d_luaprofile_segment <s>` | Session segment length, 60–3600 s. |
| `d_luaprofile_auto <0\|1>` | Saved automatic Lua profiling; off by default. `1` enables it, `0` disables future automatic starts. |
| `d_mem_log on\|off` | Log memory and textures every 60 s, at level-load boundaries and on pressure changes. |
| `d_dump_draw [<ps>\|* [count]]` | Dump the next draw calls matching a pixel shader substring (or `*`); no argument disables. |
| `d_font_x`, `d_font_y` | Font scale, 0.2–5. |
| `d_font_shadows on\|off` | Text shadows. |
| `d_frame_gen 0\|1` | Frame generation. |
| `d_upscale_mode off\|temporal` | Scaling mode (`temporal` default; `off` renders at native screen resolution). |
| `d_temporal_preset native\|quality\|balanced\|performance\|ultra` | MetalFX Temporal scene-scale preset (`quality` default). |
| `d_temporal_sharpness <0..2>` | Post-upscale contrast-adaptive sharpening (`0.6` default; `0` skips the pass). |
| `d_temporal_reactive <scale,floor,cap,enable>` | MetalFX Temporal reactive-mask parameters (default `1, 0, 0.9, 0`; off by default). |
| `d_temporal_post` | Retired. Older saved values load silently and have no effect. |
| `d_temporal_cut 0\|1` | Retained for config compatibility; camera cuts and teleports now always reset main-view history. |
| `d_temporal_inputs` | Log active/allocation extents, jitter, motion/depth/exposure conventions and reset reasons. |
| `d_temporal_inputs start\|stop` | Log the frame number and reason of each submitted MetalFX history reset. Available during normal play and benchmark playback. |
| `d_msc 0\|1` | Native Metal Shader Converter draw route (`1` default; `0` uses DXMT translation). |
| `d_msc_coverage start\|stop` | Count MSC vs. ordinary draws over an interval and log the summary. |
| `r__tf_mipbias <-2..0.5>` | Texture LOD bias in Off mode (`0` default; ignored while MetalFX Temporal sets automatic scene bias). |
| `r__framelimit <fps>` | In-game frame-rate cap (`0` disables). Unlike upstream's CPU spin-wait, Darwin uses a hybrid sleep-and-yield wait on macOS so `r__framelimit` works cleanly without pinning a CPU core; see [frame-rate limiting](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics#frame-rate-limiting). |
| `demo_edit <name>` | Open `appdata/savedgames/<name>.xrdemo` in the demo path editor; see [repeatable benchmark runs](https://github.com/elseform/xray-monolith-darwin/wiki/Performance#repeatable-benchmark-runs). |

Capture start/stop actions are not saved. Tuning options, automatic Lua
profiling and the memory-log setting are saved in `darwin-user.ltx`.

## Console keys

Suggestions complete a command name or argument; history recalls what you
typed before.

| Key | Action |
| --- | --- |
| Up / Down | Move through suggestions. On an empty line, browse history. |
| Control + Up / Down | Browse history. Down past the newest entry clears the line. |
| Option + Home / End / Page Up / Page Down | Move through long suggestion lists (Alt on Windows). |
| Enter | Insert the selected suggestion, or run the command if none is selected. |
| Escape | Close suggestions; press again to close the console. |
| Tab / Shift + Tab | Cycle through command names. |

Editing a recalled command switches back from history to suggestions.
