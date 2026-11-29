<div align="center">

<img src="docs/wiki/images/anomaly-app-icon.png" alt="Anomaly.app icon" width="128" height="128">

# X-Ray Monolith Darwin

A native macOS port of [X-Ray Monolith](https://github.com/themrdemonized/xray-monolith), with a custom launcher and engine optimizations for Apple Silicon.

---

**Based on the work of numerous contributors of these projects**

[xray-monolith](https://github.com/themrdemonized/xray-monolith) · [OpenXRay](https://github.com/OpenXRay/xray-16) · [OGSR](https://github.com/OGSR/OGSR-Engine) · [iX-Ray](https://github.com/ixray-team/ixray-1.6-stcop) · [atak](https://github.com/noisethanks/atak)
</div>

---
<div align="center">

**Graphics & Engine:** [Port architecture](docs/wiki/Architecture.md) · [Graphics & MetalFX](docs/wiki/Graphics.md) · [Shader pipeline](docs/wiki/Shaders.md)  
**Mods & Tools:** [Mods and MO2](docs/wiki/Launcher.md#mods-and-mo2) · [ModOverlay](docs/wiki/ModOverlay.md) · [Console commands & F11](docs/wiki/Console.md) · [Editors](docs/wiki/Editors.md)  
**Reference & Help:** [Launcher](docs/wiki/Launcher.md) · [Input](docs/wiki/Input.md) · [Debug](docs/wiki/Performance.md) · [Troubleshooting](docs/wiki/Troubleshooting.md)

</div>

---

<details>
<summary><strong>Installation</strong></summary>

Requires an Apple Silicon Mac running macOS 26 or later.

1. **Prepare Anomaly 1.5.3** — Download Anomaly from [ModDB](https://www.moddb.com/mods/stalker-anomaly/downloads), or build an Anomaly + GAMMA installation with a tool like [stalker-gamma-cli](https://github.com/FaithBeam/stalker-gamma-cli).
2. **Download and unquarantine `Anomaly.app`** — Unzip the latest release into `~/Applications`. Because the app is ad-hoc signed and not notarized, clear macOS quarantine before opening it:

   ```sh
   xattr -dr com.apple.quarantine "$HOME/Applications/Anomaly.app"
   ```

   If macOS still blocks it, try opening the app once, then choose **System Settings → Privacy & Security → Open Anyway**.
3. **Choose your folders & install engine data** — Select your Anomaly folder and optionally an existing MO2 folder or any folder for a native mod library, then confirm installing the matching bundled engine data (`00_modded_exes_gamedata.db0`).
4. **Pick a profile & play** — Select your MO2 profile on the **Mods** page, let the launcher compile shaders if desired, and launch from **Play**.

</details>

<details>
<summary><strong>Building from source</strong></summary>

The macOS source tree provides CMake engine targets and Meson DXMT targets.
`python3 build-source.py` builds the engine and DXMT, then creates a stripped,
ad-hoc signed `Anomaly.app` with matching engine data. Editors are excluded.
The script leaves an existing app untouched; choose a fresh destination for each build:

```sh
python3 build-source.py --deps-root ../builds/deps --output-dir ../builds/Anomaly.app
```

Dependency checkouts default to sibling `dxmt-darwin` and `vkd3d-darwin`
directories. Override them with `--dxmt-root` and `--vkd3d-root` if needed.
The build uses `build-release/` in this checkout. Set `XRAY_WIDL` to the absolute
path of your `widl` executable. This script builds the app; it does not download
the dependency toolchain or game data.

The build expects:

- Sibling checkouts of `dxmt-darwin` ([elseform/dxmt-darwin](https://github.com/elseform/dxmt-darwin)) and `vkd3d-darwin` ([elseform/vkd3d-darwin](https://github.com/elseform/vkd3d-darwin)) at matching release tags across `elseform/xray-monolith-darwin`, `elseform/dxmt-darwin`, and `elseform/vkd3d-darwin`.
- A sibling `builds/` directory with `builds/deps/` toolchain and SDK inputs: LLVM 15.0.7, OpenAL Soft 1.25.2, oneTBB 2023.2.0, DXC 1.9.2609, and Metal Shader Converter 4.0.3.
- Xcode (macOS 26 SDK), CMake, Ninja, Meson, and `widl` (`XRAY_WIDL`).

The upstream Windows build uses the Visual Studio projects, the ReShade code in `src/3rd party/reshade/` and `src/ReShadeCompat/`, and the binaries and libraries in `sdk/`. The macOS build uses CMake and shares some of the headers in `sdk/include/`. See [Port architecture](docs/wiki/Architecture.md) for details.

</details>
