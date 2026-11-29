# Port architecture

Darwin is a native ARM64 macOS build of
[X-Ray Monolith](https://github.com/themrdemonized/xray-monolith). The engine calls macOS directly, Lua runs on
LuaJIT's ARM64 JIT, and Direct3D 11 reaches Metal through DXMT in the same
process. Darwin aims to keep Windows engine behavior where possible.
See [ModOverlay](https://github.com/elseform/xray-monolith-darwin/wiki/ModOverlay)
for the engine-level overlay and its limits.

![The xray-monolith parts Darwin keeps, and each Windows part next to the macOS part that replaces it](images/architecture-dark.svg)

## Components

Darwin upgrades the engine from C++17 to C++20, built with Apple Clang for ARM64.
A platform layer gives the engine the Win32 types and behavior it expects on
top of POSIX: threads, events, timers, memory
mapping. oneTBB replaces Microsoft PPL for parallel work, and audio runs on
OpenAL Soft over CoreAudio.

CPU math kernels use NEON; see [ARM64 kernels](https://github.com/elseform/xray-monolith-darwin/wiki/Architecture#arm64-kernels).

The window layer uses AppKit directly. The engine loop stays on the main
thread and handles window events each frame. See [input](https://github.com/elseform/xray-monolith-darwin/wiki/Input) and
[display and presentation](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics#screen-and-display) for the Mac integration.

macOS Game Mode activates in fullscreen.

Darwin’s renderer is built around the existing R4 (Direct3D 11) calls.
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

## ARM64 kernels

### Kernel throughput

Historical local microbenchmarks comparing scalar and NEON throughput.
The table measures individual kernels. For gameplay frame times, see
[Measuring performance](https://github.com/elseform/xray-monolith-darwin/wiki/Performance).

| Kernel | Scalar | NEON | Speedup | Unit |
| --- | --- | --- | --- | --- |
| Ray–box slab test | 110 | 157.5 | 1.4× | million rays/s |
| Ray–triangle | 75.8 | 82.9 | 1.1× | million tests/s |
| BVH box evaluation | 579.3 | 775.7 | 1.3× | million boxes/s |
| Skinning, 1 weight | 227 | 676 | 3.0× | million vertices/s |
| Skinning, 2 weights | 172 | 473 | 2.8× | million vertices/s |
| Skinning, 4 weights | 87 | 275 | 3.2× | million vertices/s |
| Particle quads | 252.5 | 298.9 | 1.2× | million quads/s |
| Matrix multiply | 85.9 | 646.2 | 7.5× | million ops/s |
| In-place transpose | 395.2 | 800.8 | 2.0× | million ops/s |
| Transform4 | 427.1 | 880.7 | 2.1× | million ops/s |
| Quaternion add | 1,796.1 | 1,877.3 | 1.0× | million ops/s |
| Occlusion depth reduction | 3,768.7 | 8,844.1 | 2.3× | million pixels/s |

OpenAL Soft brings its own NEON mixer.

### Engine compatibility

The NEON kernels implement the same X-Ray algorithms used by the Windows
engine. Architecture-specific cases, including parallel rays and vector
padding, are handled explicitly to preserve the existing collision and math
behavior.
