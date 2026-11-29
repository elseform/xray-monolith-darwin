<div align="center">

<img src="docs/wiki/images/anomaly-app-icon.png" alt="Anomaly.app icon" width="128" height="128">

# X-Ray Monolith Darwin

Play **S.T.A.L.K.E.R. Anomaly 1.5.3** and your **Mod Organizer 2** modpacks natively on Apple Silicon.

A native macOS port of the [X-Ray Monolith engine](https://github.com/themrdemonized/xray-monolith) with a built-in Mac launcher and mod manager, MetalFX upscaling and frame generation, and Apple Silicon performance work.

[Releases](https://github.com/elseform/xray-monolith-darwin/releases) · [Start Here](docs/wiki/Installation.md) · [Mods & MO2](docs/wiki/Mods.md) · [Graphics & MetalFX](docs/wiki/Graphics.md) · [Troubleshooting](docs/wiki/Troubleshooting.md) · [Release Notes](RELEASE_NOTES.md)

**Apple Silicon** · **macOS 26+** · **Direct3D 11 → Metal (DXMT)** · **Anomaly 1.5.3**

</div>

---

## What's included

- **Native Mac launcher & mod manager** — Launch stock Anomaly or point at an existing Mod Organizer 2 instance (including GAMMA) and jump straight into a save or the main menu. Reorder mods, manage separators, duplicate profiles, install archives, and inspect loose-file conflicts and script patches directly on macOS.
- **MetalFX upscaling & frame generation** — Enable MetalFX Temporal upscaling and frame generation from the in-game **F11 → Darwin** menu, paired with native Metal shader execution (`d_msc`) for compatible draws and clean MacBook Retina / below-notch display scaling.
- **Tuned for Apple Silicon** — Parallel shader precompilation before you play, NEON kernels for collision, skinning, particles, and occlusion, native ARM64 LuaJIT 2.1 with Windows-portable saves, and raw mouse input with temporary function-row support.
- **Local-only diagnostics** — Per-launch logs, support report bundles, frame-time capture, Lua profiling, Metal HUD, and Metal frame capture when you need them. Nothing is ever uploaded automatically.

## Quick start

1. **Prepare Anomaly 1.5.3** — Download Anomaly from [ModDB](https://www.moddb.com/mods/stalker-anomaly/downloads), or build an Anomaly + GAMMA installation with a tool like [stalker-gamma-cli](https://github.com/FaithBeam/stalker-gamma-cli).
2. **Download and unquarantine `Anomaly.app`** — Unzip the latest release into `~/Applications`. Because the app is ad-hoc signed and not notarized, clear macOS quarantine before opening it:

   ```sh
   xattr -dr com.apple.quarantine "$HOME/Applications/Anomaly.app"
   ```

   If macOS still blocks it, try opening the app once, then choose **System Settings → Privacy & Security → Open Anyway**.
3. **Choose your folders & install engine data** — Select your Anomaly folder and optionally an existing MO2 folder or any folder for a native mod library, then confirm installing the matching bundled engine data (`00_modded_exes_gamedata.db0`).
4. **Pick a profile & play** — Select your MO2 profile on the **Mods** page, let the launcher compile shaders if desired, and launch from **Play**.

> [!NOTE]
> **First installation backs up `gamedata/`** before clearing loose files, keeping `configs/localization.ltx`, `configs/axr_options.ltx`, and `configs/cache_dbg.ltx` in place. Hold **Option** while opening `Anomaly.app` to change folders later. See [Installation](docs/wiki/Installation.md) and [backup and recovery](docs/wiki/Troubleshooting.md#restoring-engine-data) for details.

## How it works

Darwin reads your MO2 profile directly through X-Ray's resource loader—no Wine or virtual filesystem wrapper required—while routing saves, logs, and settings cleanly to `appdata`.

<p align="center">
  <img src="docs/wiki/images/mod-system-dark.svg" alt="Darwin mod overlay: reads resolve loose files through Overwrite, enabled mods by priority, and the base game; writes target the winning loose file, put new content in Overwrite, and send saves, logs, and settings to appdata." width="760">
</p>

<details>
<summary><strong>MetalFX rendering & presentation pipeline</strong></summary>

<p align="center">
  <img src="docs/wiki/images/frame-order-dark.svg" alt="MetalFX Temporal frame order: scene rendering runs at scene size, MetalFX Temporal reconstructs to output size, late post-processing and HUD draw at output size, and DXMT presents directly to CAMetalLayer." width="760">
</p>

See [Graphics](docs/wiki/Graphics.md), [MetalFX](docs/wiki/MetalFX.md), and [Port architecture](docs/wiki/Architecture.md) for the full rendering and shader breakdown.

</details>

## Good to know

- **Requirements**: Apple Silicon Mac running **macOS 26 or later** (tested on macOS 27 on a 14-inch MacBook Pro with M1 Pro and 16 GB memory).
- **Bring your own game data**: Players supply their own Anomaly 1.5.3 installation and modpacks.
- **MetalFX & MSAA**: Turn **MSAA off** in-game to use MetalFX upscaling and frame generation.
- **Not included**: Multiplayer, DirectX 9/10 renderers, ReShade, and Windows-only DLL / FFI plugins.
- **Darwin editors (`AnomalyEditors.app`)**: Excluded from the game release; the source contains an unsupported development preview. It is not a working workflow for editing Anomaly's shipped levels; see [Darwin editors](docs/wiki/Editors.md).

## Documentation

| Player guides | Reference & internals |
| :--- | :--- |
| [Start here (Installation)](docs/wiki/Installation.md) | [Launcher options](docs/wiki/Launcher.md) |
| [Mods and MO2](docs/wiki/Mods.md) | [Console commands & F11](docs/wiki/Console.md) |
| [Graphics & MetalFX](docs/wiki/Graphics.md) | [Performance recording](docs/wiki/Performance.md) |
| [Input & function row](docs/wiki/Input.md) | [Benchmark results](docs/wiki/bench_results.md) |
| [Troubleshooting](docs/wiki/Troubleshooting.md) | [Shader tools](docs/wiki/Shaders.md#checking-a-shader-pack) |
| [Wiki overview](docs/wiki/Home.md) | [Port architecture](docs/wiki/Architecture.md) |
| | [Darwin editors](docs/wiki/Editors.md) |

Also see the [release information](https://github.com/elseform/xray-monolith-darwin/releases), [credits](docs/wiki/Credits.md), and the [upstream X-Ray Monolith README](https://github.com/themrdemonized/xray-monolith#readme) for features shared with Windows Monolith.

## Building from source

<details>
<summary><strong>Build prerequisites and commands</strong></summary>

Use `python3 build-source.py` in current source releases; see its README for prerequisites.

The build expects:

- Sibling checkouts of `dxmt-darwin` ([elseform/dxmt-darwin](https://github.com/elseform/dxmt-darwin)) and `vkd3d` ([elseform/vkd3d-darwin](https://github.com/elseform/vkd3d-darwin)) at matching release tags across `elseform/xray-monolith-darwin`, `elseform/dxmt-darwin`, and `elseform/vkd3d-darwin`.
- A sibling `builds/` directory with `builds/deps/` toolchain and SDK inputs: LLVM 15.0.7, OpenAL Soft 1.25.2, oneTBB 2023.2.0, DXC 1.9.2609, and Metal Shader Converter 4.0.3.
- Xcode (macOS 26 SDK), CMake, Ninja, Meson, and `widl` (`XRAY_WIDL`).

The upstream Windows build uses the Visual Studio projects, the ReShade code in `src/3rd party/reshade/` and `src/ReShadeCompat/`, and the binaries and libraries in `sdk/`. The macOS build uses CMake and shares some of the headers in `sdk/include/`. See [Port architecture](docs/wiki/Architecture.md) for details.

</details>

## Credits

- [GSC Game World](https://www.gsc-game.com/), the [Anomaly team](https://www.moddb.com/mods/stalker-anomaly), and the [X-Ray Monolith](https://github.com/themrdemonized/xray-monolith) contributors for the original game, Anomaly, and inherited engine.
- The [iX-Ray](https://github.com/ixray-team/ixray-1.6-stcop) team for particle loading and update code inherited through Monolith and for the editors used by the Anomaly Editors port.
- [DXMT](https://github.com/3Shain/dxmt) for the Direct3D 11 to Metal layer.
- [OpenXRay](https://github.com/OpenXRay/xray-16), [OGSR](https://github.com/OGSR/OGSR-Engine), and [Atak](https://github.com/noisethanks/atak) for fixes, texture-handling research, and earlier work this port draws on.

See the [Credits page](docs/wiki/Credits.md) for individual attributions. Licenses: [License.txt](License.txt) and the [component notices](src/xrEngine/darwin/bundle/licenses/NOTICE).
