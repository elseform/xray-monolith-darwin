# Shaders and native Metal

Before play, the launcher can compile HLSL for the selected profile and
graphics settings. The compiler resolves mod sources through X-Ray’s file
system.
For the launch controls, see [shader precompilation](https://github.com/elseform/xray-monolith-darwin/wiki/Launcher#shader-precompilation).

![The DXMT route compiles HLSL to DXBC. The native route converts eligible vertex and pixel stages via DXIL to Metal libraries. DXMT submits draws from both routes.](https://raw.githubusercontent.com/wiki/elseform/xray-monolith-darwin/images/shader-routes-dark.svg)

## Compiler routes

Darwin prepares DXBC for the translated route and attempts native conversion
for eligible vertex and pixel stages.

- **DXMT route.** vkd3d-shader compiles HLSL to Direct3D bytecode (DXBC), and
  DXMT translates it to Metal. This is also the fallback route when native
  conversion or drawing is unavailable.
- **Native route.** DXC, Microsoft's current HLSL compiler, turns the same
  source into DXIL, and Apple's Metal Shader Converter turns that into a Metal
  library. With **Native Metal shaders** (`d_msc`) on, any vertex and pixel
  shader pair that fits is drawn natively; there is no list of shader names.
  Draws that cannot go native stay on DXMT. The log records native fallback reasons.

DXMT owns resources, submits draw work and presents frames on both routes.
Native and translated draws can share a Metal render encoder within a pass.

## How a native draw executes

Today, native draws run as an extension inside DXMT rather than a separate
engine-owned Metal command pipeline:

1. **Shader preparation.** The engine loads HLSL and includes through VFS/MO2,
   applies in-memory compatibility fixes, compiles DXBC with vkd3d-shader, and
   runs DXC → DXIL → MSC for eligible vertex and pixel stages. MSC reflection
   provides the resource layout, and the resulting metallibs are cached under
   `shaders_cache/darwin/r4/.native-metal` (targeting Apple7 / macOS 26). When
   pixel inputs do not match vertex outputs by name, the engine links them by
   Direct3D register.
2. **State setup and routing.** Both `CBackend::Render` entry points apply the
   full Direct3D 11 state first (shader resources, render targets and depth,
   vertex layout, blend/raster/depth state, and constant buffers), then call
   the MSC pass. Applying D3D11 state beforehand is required because DXMT reads
   its bindings from that state. Draws with a geometry, hull, or domain shader
   skip MSC immediately; any other ineligible draw falls back to ordinary
   `Draw` / `DrawIndexed`.
3. **Encoding in DXMT.** DXMT's `DrawMSCIndexed` reads the bound D3D11 state,
   opens or reuses a Metal render pass, populates an argument buffer, marks
   resources resident, and encodes the draw. It then marks DXMT's translated
   state dirty so the next ordinary draw rebinds cleanly.
4. **Everything else in the frame.** Compute (`Dispatch`), render-target and
   depth clears, resource copies and MSAA resolves, texture/buffer creation and
   uploads (`Map`), geometry/hull/domain shaders, the ImGui overlay
   (`imgui_impl_dx11`), MetalFX (`TemporalUpscale`,
   `InterpolateFrame`), command submission, synchronization, and `CAMetalLayer`
   presentation all stay on the Direct3D 11 / DXMT path. R4 does not issue
   indirect draws or game `DrawIndexedInstanced` calls.

DXMT currently uses Metal 3 APIs while the build targets macOS 26 and Apple7
(M1/A14+).

In Army Warehouses (`bench_army`, `d_msc 1` vs `d_msc 0`), native draws reached
100% coverage across `9,991,789` `CBackend::Render` calls (`0` fallbacks) and
raised average FPS from `30.10` to `35.40` while eliminating mid-playback PSO
stalls. In an earlier Yantar rain playback (`d_msc 1`, 354 frames), all
`2,138,896` draws likewise ran without fallback. Those counts cover only
`CBackend::Render` draws; clears, copies, compute, uploads, MetalFX, ImGui,
presentation, and DXMT internal work remain on DXMT. See
[Benchmark results](https://github.com/elseform/xray-monolith-darwin/wiki/bench_results)
for full numbers.

## Precompilation and caches

Shader compilation runs in parallel and caches its results. Source, graphics
settings and compiler changes invalidate the affected entries. Errors identify
the shader file, line and supplying mod.

DXMT records pipelines first encountered during play and saves them on exit.
With pipeline preparation enabled, the next launch builds the recorded
DXMT pipelines before entering the game. Native draw pipelines can still be
built on first draw. Newly encountered DXMT pipelines and shaders introduced
by a script can also require work during play.

## Checking a shader pack

Darwin compiles resolved `shaders/r3`, using the effective profile's renderer
settings and winning `gamedata/configs/axr_options.ltx`. A shader that compiles
on Windows but fails here is a Darwin bug; report it with the compiler log.

The engine binary inside the app runs the same work from a terminal:

```sh
Contents/MacOS/AnomalyDXMT --game-root /path/to/anomaly --validate-shaders
Contents/MacOS/AnomalyDXMT --game-root /path/to/anomaly --precompile-shaders
Contents/MacOS/AnomalyDXMT --game-root /path/to/anomaly --prepare-metal-pipelines
Contents/MacOS/AnomalyDXMT --game-root /path/to/anomaly --export-shaders
```

`--validate-shaders` and `--precompile-shaders` run the same compiler and
can update the cache. DXBC compilation failures return exit code `1` and
report the shader, stage and provider. Native conversion failures are
listed separately and can fall back to DXMT. `--prepare-metal-pipelines`
builds recorded DXMT pipelines and can be combined with compilation.
Pipeline preparation failures are logged without changing a successful
compile exit code. `--export-shaders [dir]` copies the winning sources.

| Option | Sets |
| --- | --- |
| `--game-root <dir>` | The Anomaly folder. |
| `--fsltx <path>` | Use the path’s parent as the game root if `--game-root` is absent. |
| `--user-ltx <path>` | The settings file the shader defines come from. |
| `--axr-ltx <path>` | The MCM options file. |
| `--mo2-instance <dir>` | Native mod-library or MO2 folder. |
| `--mo2-profile <name>` | The MO2 profile. |
| `--export-shaders [dir]` | Where to copy the winning shader sources. |

## Checking native draws

Use `d_msc 0` to draw everything through DXMT and `d_msc 1` to enable the native
route. Your mod's shaders need no changes. Report a draw that looks different
between the two settings.

Darwin corrects the known inner-loop typo in the SSS23 ambient occlusion shader
at compile time.

To compare GPU captures, start the game with `MTL_CAPTURE_ENABLED=1`, then
capture the same stationary view with the option off and on using
`d_capture_frame`. Traces are written to the installation folder.

## What differs from Windows

- **A separate cache.** Compiled shaders go to `shaders_cache/darwin/r4`, so the
  Windows engine's `shaders_cache/r4` stays as it is.
- **Some draws can't go native.** Point lists, geometry and tessellation
  shaders, stream output, UAVs, MSAA and more than one viewport stay on DXMT.
- **Shaders scripts swap in during play** aren't prepared ahead; they compile
  the first time they're drawn.
- **A crash loses that session's new pipelines.** They're recorded again the
  next time they're used.
