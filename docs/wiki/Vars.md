# Variables & Commands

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
| `r__framelimit <fps>` | In-game frame-rate cap (`0` disables). Unlike upstream's CPU spin-wait, Darwin uses a hybrid sleep-and-yield wait on macOS so `r__framelimit` works cleanly without pinning a CPU core; see [frame-rate limiting](Graphics.md#screen-and-display). |
| `demo_edit <name>` | Open `appdata/savedgames/<name>.xrdemo` in the demo path editor; see [repeatable benchmark runs](Performance.md#recording-and-editing-camera-paths). |

## Launcher environmental variables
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
| `DXMT_D3D11_DISPLAY_SYNC` | `auto`, `on`, `off` | Environment override for display sync (default `auto` follows in-game VSync); see [graphics](Graphics.md#screen-and-display) |
| `DXMT_DXGI_FORCESDR`, `DXMT_NANTOZERO` | `0`, `1` | Force SDR and Sample NaN as zero |
| `DARWIN_FUNCTION_KEYS` | `0`, `1` | Function row sends F-keys while the game has focus |
| `DARWIN_RAW_MOUSE` | `0`, `1` | `1` (default) uses raw `GCMouse` motion, `0` standard macOS mouse input (override only; no Settings control) |
| `DARWIN_THREAD_PRIORITY` | `off`, `a`, `b`, `c` | Experimental thread priority; default `off`, applied on restart |
| `DXMT_TEXTURE_UPLOAD` | `shared`, `private` | Texture upload storage |
| `DXMT_UNCOMPRESSED_TO_PRIVATE` | `0`, `1` | With shared uploads, `1` puts uncompressed textures in private storage |
| `DARWIN_MO2_INSTANCE` | Native mod-library or MO2 folder; blank turns the mod overlay off | Mod library |
| `DARWIN_MO2_PROFILE` | Profile name | MO2 profile |
| `DARWIN_PORTABLE_SAVES` | `1` (default), `0` | Write marshaled Lua closures in Windows LuaJIT 2.0 format for cross-platform save compatibility |

Launcher preferences are stored under `com.elseform.AnomalyDXMT`.
