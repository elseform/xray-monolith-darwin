# Graphics

Use **F11 → Darwin → Rendering** for scene resolution, MetalFX and frame
generation. **Diagnostics** shows the active setting and any reason it was
bypassed. Startup overrides are listed in the [launcher reference](https://github.com/elseform/xray-monolith-darwin/wiki/Launcher#environment-variables).

## Screen and display

Darwin draws into an ordinary macOS window through a Metal layer.
**Screen mode** changes the window style without changing the display's
resolution or refresh rate.

### Screen modes

| `rs_screenmode` | Window | Picture |
| --- | --- | --- |
| `windowed` (0) | Titled window, centered on the chosen screen | Window sized to the output pixels |
| `borderless` (1) | Covers the screen below the notch; Dock and menu bar hidden | Centered at the output size |
| `fullscreen` (2) | macOS fullscreen | Centered at the output size |

The engine always creates a windowed Direct3D swapchain and never asks for
exclusive fullscreen or a display mode change; AppKit owns the window.

Output resolutions cover both **16:9** (`1280×720` up to `3840×2160`) and
**16:10** (`1280×800` up to `3456×2160`, including MacBook Retina usable sizes
below the camera notch such as `2560×1600`, `2880×1800`, `3024×1890` and
`3456×2160`), plus the largest 16:9 and 16:10 sizes that fit the display's
usable pixel grid. On notched MacBooks, the camera housing strip (`safe_top`) is
excluded automatically so the native below-notch area fills the screen at exact
16:10 without covering top-center HUD elements.

The picture is centered at its pixel size and never stretched, so choosing a
smaller resolution or testing a 16:10 mode on a 16:9 monitor (or vice versa)
leaves black bars around the image. Aspect ratios outside 16:10–16:9 (such as
21:9 ultrawide) clamp to the largest fitting 16:9 or 16:10 area. Changing
`vid_mode` or the screen mode resets the device.

> **16:10 mod note:** Stock Anomaly, 3DSS, shader-driven scopes, NVGs and most
> HUD scripts scale to 16:10 automatically. For GAMMA on 16:10, enabling the
> shipped **259- 2D Scopes 16-10 Resolution Patch** (if using classic 2D scopes)
> and **449- Dynamic Aspect Ratio Tweaks (DART)** in MO2 removes the minor ~10%
> horizontal squeeze on static `_16.xml` circular widgets.

### Display sync

In-game **VSync** (`rs_v_sync`) controls whether the Metal layer waits for the
display's refresh before showing a frame. With VSync on (`SyncInterval == 1`),
DXMT enables `CAMetalLayer.displaySyncEnabled` and presents directly without
double-pacing through an extra software timer; Frame Generation keeps midpoint
cadence pacing while display sync is active.

For troubleshooting, the `DXMT_D3D11_DISPLAY_SYNC` environment override accepts
`auto` (default, follows in-game VSync), `on`, or `off`. With display sync
off, frames show as soon as they're ready and can tear.

### Frame-rate limiting

In upstream Anomaly and Modded Exes, the built-in FPS limiter (`r__framelimit`)
is generally discouraged because its `ECO_RENDER` wait spins in a tight loop at
100% CPU. On macOS, Darwin replaces that busy-wait with a hybrid sleep
(`sleep_for` down to the final millisecond, then a brief `yield`), so:

- **`r__framelimit <fps>`** (`0` disables) caps gameplay frame rate cleanly
  without pegging a CPU core or burning extra power/thermals.
- **Main Menu and Pause Menu** use the same hybrid wait at the display refresh
  rate, keeping idle CPU usage low while paused or in menus.

### Color and HDR

With **HDR10** (`r4_hdr10_on`), the scene renders in 16-bit float and DXMT
presents PQ-encoded output with HDR metadata, scaled into the extra headroom
on EDR displays. `DXMT_DXGI_FORCESDR=1` hides HDR from the game. Gamma,
brightness and contrast go through the swapchain gamma ramp, applied in the
present pass.

### From scene to screen

The 3D scene and HUD have separate sizes, so the scene can render smaller
while text and menus stay at full resolution, including the main menu's
selection effect.

1. **Scene:** the world renders at scene size, including the G-buffer,
   lighting, effects and their history.
2. **Upscale:** MetalFX Temporal reconstructs the scene at output size when enabled; see [MetalFX
   upscaling](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics#native-metalfx).
3. **Output:** the HUD, menus and text draw at output size into the Direct3D
   backbuffer. In MetalFX Temporal mode, world composite, motion blur, late optics,
   post pyramids and presentation effects run at output size before flat UI.
4. **DXMT presenter:** copies the backbuffer pixel for pixel into a drawable of
   its own `CAMetalLayer`, applying the gamma ramp, sRGB or PQ encoding, HDR
   metadata and EDR scaling in the same pass.
5. **Core Animation** composites the layer for the display.

## Native MetalFX

Darwin integrates Apple's MetalFX directly into X-Ray for temporal
upscaling and frame generation. The engine supplies scene color, depth and
motion to a native DXMT extension; it does not depend on translating a game's
DLSS or FSR calls into MetalFX.

The controls are in **F11 → Darwin → Rendering**.

| Scaling | What it does |
| --- | --- |
| Off | Renders directly at screen resolution with the shader pack’s anti-aliasing. |
| MetalFX Temporal | Reconstructs the current frame using history and takes over anti-aliasing from the shader pack. |

Temporal scaling requires MSAA off. When **MetalFX Temporal** is selected
in **Graphics → Basic**, **MSAA** (`r3_msaa`) and **SMAA** (`r2_smaa`) are
disabled in **Graphics → Advanced** and shader-pack TAA is bypassed
automatically. **Temporal quality** sets the scene size as a share of the output
in each direction.

| Preset | Scene size |
| --- | --- |
| Native | 100% (MetalFX anti-aliasing only) |
| Quality | Two-thirds (66.7%, 1.5× upscaling) |
| Balanced | 58% |
| Performance | 50% |
| Ultra Performance | 33% |

Changing the mode or quality resets the renderer for a
moment. See [MetalFX upscaling](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics#native-metalfx) for how it
fits into the frame.

### Temporal sharpness

**Temporal sharpness** (0 to 2) sharpens the image after MetalFX Temporal Scaling
and before late HUD/3DSS/PDA/UI passes. 0 turns it off; 2 is full strength. Lower
it if fine detail looks too harsh.

Screen Space Shaders' own TAA (and its MCM TAA sharpness) is bypassed while
MetalFX Temporal is active, so the two sharpeners never stack: SSS TAA sharpness
applies only with Scaling Off, and **Temporal sharpness**
applies only with MetalFX Temporal.

### Inputs and history

MetalFX uses the lit HDR scene, 32-bit depth, motion vectors and a Halton
jitter sequence. The preparation pass removes current jitter from motion and
reconstructs missing world motion from depth. HUD and excluded surfaces do not
receive camera-fill motion.

History resets on level changes, precache, target or format changes, invalid
transforms, camera cuts and teleports. `d_temporal_inputs` logs the active
extents, jitter, motion and reset reason when needed.

### Late HUD and reactive mask

The PDA, scopes, reticles, detector screens and other thin HUD surfaces draw
after reconstruction at output size. Shader scripts can move a surface with
`afterupscaling`; the renderer resamples the scene data needed to keep the HUD
aligned with the world.

The optional **Reactive mask** (`d_temporal_reactive`) gives particles, fire and
muzzle flashes more weight in the current frame instead of history. It is off
by default.

### Fallback

If reconstruction is rejected, the next reset renders at output size. If DXMT
rejects a submission, that frame finishes at scene size and the next frame
retries.

## Post effects chain

![](images/rostok-distortion.jpg)

In **MetalFX Temporal** mode, the frame splits cleanly between **scene size**
(world rendering and holdouts) and **output size** (reconstruction, optics,
bloom, presentation, and UI):

![MetalFX Temporal frame order: scene lighting and holdouts render at scene size, MetalFX reconstructs to output size before world composite, motion blur and late optics, SSFX bloom uses scene-sized targets while blur, fallback bloom and presentation effects run at output size, and DXMT presents the result.](images/frame-order-dark.svg)

1. **Scene & holdouts (scene size):** G-buffer, lighting, sky, water, and rain
   render into the scene target. Forward transparents, particles, optional
   reactive mask generation, volumetric lights, legacy exposure adaptation
   (`Lum64`/`Lum8`), distortion holdouts, and screen-space sunshafts run at
   scene size, while SSFX fog scattering is extracted into a scene-sized
   holdout buffer instead of compositing before upscaling.
2. **Temporal prepare & MetalFX Temporal (scene → output):** Depth (`D32F`),
   motion (`RG16F`, converted to current-to-previous UV with jitter removed),
   and the optional reactive mask (`L8`) feed MetalFX Temporal, reconstructing
   the lit world at output size.
3. **Output auxiliaries & sharpening (output size):** Output-resolution depth,
   late depth, motion, G-buffer position, heat, and flags are resampled from
   the scene targets. Optional RCAS sharpening (`d_temporal_sharpness`) runs
   next.
4. **World composite & motion blur (output size):** Extracted SSFX fog
   composites into the reconstructed world with depth-aware, jitter-compensated
   upsampling, followed by SSFX world motion blur.
5. **Late optics (output size):** Scene distortion is resampled and composited,
   followed by 3DSS scopes, PiP/fake scopes, PDA, compatible sights, and
   `afterupscaling` HUD emitters. A dedicated scope exclusion mask protects the
   lens area from later screen-space effects.
6. **Post pyramids (scene & output size):** At scene size, SSFX bloom builds its
   mip pyramid when enabled. At output size, when needed by DOF, NVG, heat
   vision, or fallback bloom, `phase_blur` builds the half/quarter/eighth-resolution
   blur pyramid, alongside HDR10 bloom/flare sources and fallback bloom.
7. **Presentation effects (output size):** Depth of field (preserving the scope
   lens), LUT color grading, gas-mask distortion/drops, night vision, heat
   vision (preserving the scope lens), and bloom masking for excluded lenses
   run in sequence. `combine_2` then applies final bloom combination and
   grading, followed by HDR10 bloom/flare composites, sun/lens flares, and
   final post-processing (`phase_pp`).
8. **HUD & present (output size):** Flat HUD, menus, and UI draw into the
   backbuffer, and DXMT presents to `CAMetalLayer` (with optional Frame
   Generation snapshots before and after ordinary UI).

With **Scaling Off**, the renderer skips the temporal output chain and temporal
allocations, running the native R4 post-process chain (`phase_sunshafts`,
`phase_ssfx_fog_scattering`, `phase_ssfx_motion_blur`, late HUD/scopes, blur,
bloom, DOF, LUT, gas mask, NVG, heat vision, fakescope, SMAA, and `ssfx_taa`)
at screen resolution. Older saved `d_temporal_post` values load silently and
have no effect.


## Frame generation

**MetalFX Framegen** in F11 (`d_frame_gen 0|1`) is off by default. On
supported hardware with MSAA off, it can insert an image between rendered
frames. It works with Scaling Off and
MetalFX Temporal. Generated images increase the displayed frame count
without advancing the simulation and may add input latency.

### What gets interpolated

Darwin takes two snapshots of an eligible frame. It uses the finished
world, including post effects and any late HUD surfaces, for interpolation.
The snapshot after the ordinary HUD and UI lets MetalFX preserve the
interface on the generated image.

| Surface | In a generated image |
| --- | --- |
| World, weapon, PDA, reticles, scope lens | Interpolated |
| Ordinary HUD, crosshair, F11, menu over the world | Composited UI |
| Standalone menu, loading, precache, picture-in-picture | Not generated |

Depth and motion come from the upscaler's pass, with zero jitter when scaling is Off. Camera planes, field of view and aspect come from the unjittered
projection, and delta time is the real time between captures.

### Presenting generated frames

DXMT attaches each generated and real pair to the next `Present`. A separate
presenter waits for the GPU work, then shows the generated image halfway
between real frames, timed from the measured frame interval. At most three
pairs wait at once. A late generated image is dropped in favor of its real
frame, so lateness doesn't build up, and a missing drawable or failed
interpolation shows the real frame. After a reset, the first two frames only
warm history.

### Resets

Frame generation history resets on level loads, precache, changes to targets
or formats, focus loss, toggling the option, a camera move over 5 m, a turn
over about 75°, or a field-of-view change over 5°. MetalFX upscaling also
detects camera cuts and teleports automatically. The saved `d_temporal_cut`
setting is retained for configuration compatibility. Use
`d_temporal_inputs start` to log the frame and reason of each submitted reset.

### Measuring

**F11 → Darwin → Diagnostics** shows support, the requested and effective state,
why it's bypassed, and displayed-frame counters. With `DXMT_STATS_LOG` set to
an existing folder, DXMT writes per-pair timings to
`frame-generation-<pid>-<presenter>.csv`. Compare the same scene with frame
generation off and on. Track rendered frame times and real/generated
presentation counts separately.

## Native Metal shaders

**Native Metal shaders** (`d_msc`) uses shaders converted by Apple’s Metal
Shader Converter on compatible draws. It is enabled by default. Use `d_msc 1`
to enable the native route and `d_msc 0` to use translated draws throughout.
The switch applies immediately. Report visible differences between routes.

The launcher can precompile shaders for the selected profile and graphics
settings before play. See [shader precompilation](https://github.com/elseform/xray-monolith-darwin/wiki/Launcher#shader-precompilation).
Draws the native path cannot handle remain on DXMT; see [shaders and native
Metal](https://github.com/elseform/xray-monolith-darwin/wiki/Shaders) for the
routes and [benchmark results](https://github.com/elseform/xray-monolith-darwin/wiki/bench_results)
for `d_msc 1` vs `d_msc 0` numbers.

## Textures

**Mip bias** (`r__tf_mipbias`, −2 to 0.5, default `0`, in **Graphics → Advanced**
and F11) picks finer or coarser texture detail in **Off** mode. Lower is sharper but can shimmer in the distance; move it toward 0 if
textures crawl. **MetalFX Temporal** ignores `r__tf_mipbias` and applies
`log2(max(scene width / output width, scene height / output height))`
automatically to jittered world materials so distant textures don't turn blurry.

### Texture eviction

Darwin adapts upstream's texture eviction for Apple Silicon's unified memory.
Upstream checks texture age in frames at a fixed interval; Darwin starts a
sweep when macOS reports memory pressure. **Eviction is enabled by default**
(`r__tex_evict_enabled 1`); use `r__tex_evict_enabled 0` to disable it.

- **Warning pressure:** unload textures with no remaining references.
- **Critical pressure:** also unload textures with one remaining reference
  that have not been drawn for `r__tex_evict_age_sec` seconds.

UI textures, user-created and explicitly pinned textures, queued loads and
textures with multiple references are protected. Evicted textures reload on
their next use and can appear blank until the background load finishes.

Sweeps scan the texture registry in batches between frames:

| Command | Default | Effect |
| --- | --- | --- |
| `r__tex_evict_enabled` | `1` | Enable (`1`) or disable (`0`) pressure-triggered eviction. |
| `r__tex_evict_age_sec` | `60` | Minimum age in seconds for textures with one reference, at critical pressure; range 10–3600. |
| `r__tex_evict_batch_size` | `200` | Registry entries scanned per frame; range 10–1000. |

`r__tex_evict_age_frames` and `r__tex_evict_interval` remain registered but
have no effect on Darwin. See [texture memory logs](https://github.com/elseform/xray-monolith-darwin/wiki/Performance#telemetry-files)
for completed-sweep statistics.

### DDS textures

On Windows, Anomaly loads textures with Microsoft's D3DX11, which doesn't
exist on the Mac. Darwin has its own DDS loader for the layouts used by the
game and its mods, with uploads into Apple Silicon's unified memory.

#### Loading

The loader checks the header and every mip level's size, then builds the
Direct3D subresources DXMT expects:

- BC1–BC7, uncompressed, float and sRGB formats; 2D, cube and volume textures;
- legacy layouts converted as D3DX11 does: RGB24 to RGBA8, and L8, L16 and A8L8
  luminance to `(L, L, L, 1)` or `(L, L, L, A)`;
- BC top levels that aren't a multiple of four keep their stored size;
- a `.dds` file that's really a PNG or another image loads through ImageIO as
  one RGBA8 level, as D3DX11 does through WIC.

A file that fails both paths is logged with the reason.

#### Cubemaps with missing mips

Some sky cubes ship with only a few mip levels, and D3DX11 generates the rest
on load. Darwin decodes, filters and re-encodes the missing levels with the
cube faces processed in parallel. BC1–BC3 use the engine’s block codec.
BC7 uses bcdec and bc7enc with linear weights for radiance. Darwin caches
the completed cube by file content under `appdata/texture_cache/darwin/`.
The generated levels can differ from D3DX11’s because the BC encoders differ.

#### Uploading

`r__no_ram_textures 1` creates textures on loader threads instead of keeping
a staging copy until first use.

`DXMT_TEXTURE_UPLOAD` picks the upload path:

- `shared` (default): eligible textures upload directly to Shared Metal
  storage without staging or a blit. The texture must be immutable and 2D,
  with one slice, one sample, no CPU access, shader-resource binding only
  and data for every mip. Other uploads take the staged path.
- `private`: data goes through a pool of reusable upload buffers and is blitted
  into a Private texture.

`DXMT_UNCOMPRESSED_TO_PRIVATE=1` (default) restricts Shared uploads to eligible
BC textures. Uncompressed textures go to Private storage, where the GPU can
compress them losslessly. Set it to `0` to allow eligible uncompressed
textures to use Shared storage.

In practice, `shared` cuts CPU staging copies and level-load wall time by
streaming block-compressed DDS textures directly while keeping uncompressed
textures in `private` storage where GPU compression/tiling matter most—leaving
GPU frame times and gameplay FPS at parity while cutting `bench_army` load
time by 22%. Switching between `shared` and `private` only adds a small
resident footprint delta (~125 MiB peak) because BC1–BC7 textures remain
block-compressed and both paths keep a single copy. See
[benchmark results](https://github.com/elseform/xray-monolith-darwin/wiki/bench_results#texture-upload-storage-private-vs-default-hybrid)
for paired measurements.

`DXMT_TEXTURE_UPLOAD_STATS=1` logs upload counts and bytes by format and
fallback reason, timings and pool capacity. **Darwin diagnostics** turns it on.
