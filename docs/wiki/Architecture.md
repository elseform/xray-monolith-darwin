# Port architecture

Darwin builds [X-Ray Monolith](https://github.com/themrdemonized/xray-monolith)
as a native ARM64 Mac app. The engine calls macOS directly, Lua runs on
LuaJIT's ARM64 JIT, and Direct3D 11 reaches Metal through DXMT in the same
process. Darwin aims to keep Windows engine behavior where possible.
See [Mods and MO2](https://github.com/elseform/xray-monolith-darwin/wiki/Mods)
for the overlay and its limits.

![The xray-monolith parts Darwin keeps, and each Windows part next to the macOS part that replaces it](https://raw.githubusercontent.com/wiki/elseform/xray-monolith-darwin/images/architecture-dark.svg)

## Components

Darwin upgrades the engine from C++17 to C++20, built with Apple Clang for ARM64.
A platform layer gives the engine the Win32 types and behavior it expects on
top of POSIX: threads, events, timers, memory
mapping. oneTBB replaces Microsoft PPL for parallel work, and audio runs on
OpenAL Soft over CoreAudio.

CPU math kernels use NEON; see [ARM64 kernels](https://github.com/elseform/xray-monolith-darwin/wiki/ARM64-kernels).

The window layer uses AppKit directly. The engine loop stays on the main
thread and handles window events each frame. See [input](https://github.com/elseform/xray-monolith-darwin/wiki/Input) and
[display and presentation](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics#screen-and-display) for the Mac integration.

macOS Game Mode activates in fullscreen.

Darwin's render is built around existing R4 (Direct3D 11) calls.
DXMT (currently on Metal 3 APIs) owns GPU resources, clears, copies, compute,
uploads, ImGui draws, command submission, synchronization, and `CAMetalLayer`
presentation for both translated and native Metal draws. Engine extensions
add MetalFX (temporal scaling and frame interpolation) and the
[native shader route](https://github.com/elseform/xray-monolith-darwin/wiki/Shaders#how-a-native-draw-executes),
which compiles eligible vertex and pixel shaders via DXC and Metal Shader
Converter (Apple7 / macOS 26) and executes them through DXMT using the bound
Direct3D 11 state.

The port implements texture loading, DXBC reflection and texture export,
which use D3DX on Windows. See [DDS textures](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics#dds-textures).

## What differs from Windows

Darwin omits the DX9 and DX10 renderers, ReShade, and multiplayer.

| Area | Difference |
| --- | --- |
| Save compatibility | LuaJIT runs on 2.1 on ARM64, while `lmarshal` converts saved Lua closures to the Windows LuaJIT 2.0 format by default (`DARWIN_PORTABLE_SAVES`). |
