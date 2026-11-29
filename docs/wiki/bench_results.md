# Benchmark results

Measured Darwin benchmarks on Apple Silicon (**14-inch MacBook Pro, M1 Pro, 16 GB unified memory, macOS 27.2.1**, AC power). These pages use **Anomaly 1.5.3 + GAMMA** (`clean-custom` profile, `2560×1440`, MetalFX Temporal upscaling, frame generation off, `r__no_ram_textures on`) on the **Army Warehouses** route (`bench_army`, 76.0 s camera path).

## Native Metal shaders (`d_msc 1` vs `d_msc 0`)

Comparing the native Metal Shader Converter route (`d_msc 1`, default) against DXMT shader translation (`d_msc 0`) on `bench_army`:

| Metric | `d_msc 0` (DXMT) | `d_msc 1` (Native MSC) |
| --- | --- | --- |
| Rendered frames | 2,298 (76.4 s) | 2,693 (76.0 s) |
| Average engine FPS | 30.10 | **35.40 (+17.6%)** |
| Engine frame `p50` | 32.80 ms | **28.12 ms** |
| Engine frame `p95` | 36.57 ms | **30.56 ms** |
| Engine frame `p99` | 41.03 ms | **34.48 ms** |
| Max frame spike | 250.82 ms | **124.97 ms** |
| Frames > 50 ms / > 100 ms | 9 / 5 | **2 / 1** |
| GPU `p95` (DXMT) | 54.85 ms | **48.08 ms** |
| DXMT PSO waits during playback | 4 (711.4 ms) | **0 (0.0 ms)** |
| DXMT PSOs / shaders compiled | 26 / 27 | **0 / 0** |

With `d_msc 1`, `DARWIN_BENCHMARK_MSC_COVERAGE=1` recorded **`9,991,789` native draws and `0` ordinary fallbacks (`100.0000%` MSC coverage across `2,694` elapsed frames)**, including zero fallbacks across all alpha-tested and solid `shadow_direct*` shadow passes (`shadow_direct_base_aref`: `43,087` + `99,837` draws) and zero MSC shader errors.

In an earlier Yantar rain playback (`d_msc 1`, 354 frames), all `2,138,896` calls to the two `CBackend::Render` entry points likewise routed through MSC with zero fallbacks. That counter covers `CBackend::Render` draws; clears, copies, compute, uploads, MetalFX, ImGui, presentation, and DXMT internal work remain on DXMT.

## Texture upload storage (`private` vs default `hybrid`)

Paired comparison on `Anomaly.app` (`d_msc 1`, display sync overridden off with `DXMT_D3D11_DISPLAY_SYNC=off` and `DXMT_DISPLAY_SYNC_OFF=1`):

- **`private`**: `DXMT_TEXTURE_UPLOAD=private` (all textures routed through staging buffers into Private Metal storage).
- **`hybrid` (default)**: `DXMT_TEXTURE_UPLOAD=shared` with `DXMT_UNCOMPRESSED_TO_PRIVATE=1` (eligible BC1–BC7 2D textures upload directly to Shared storage; uncompressed textures and mip/dimension/usage exceptions go to Private storage).

One warmup run (`hybrid`) was followed by three mirrored pairs (`private`, `hybrid`, `hybrid`, `private`, `private`, `hybrid`), reporting medians and min–max ranges across the three measured runs per mode:

| Metric | `private` (staged) | `hybrid` (default) | Delta |
| --- | --- | --- | --- |
| Level load (`outer loading begin` → `end`) | 22.26 s (21.17–22.36) | **17.31 s (17.12–17.36)** | **-4.95 s (-22.2%)** |
| Deferred `texture loading time` flush | 5,553 ms (5,341–5,698) | **1,559 ms (1,496–1,695)** | **-3,994 ms (-71.9%)** |
| Load start → last `slow precache` | 32.54 s (31.49–34.05) | **28.50 s (28.45–30.67)** | **-4.04 s (-12.4%)** |
| Precache `tex_create_ms` sum | 11,562.9 ms (11,311.4–11,713.3) | **7,080.9 ms (7,003.7–7,617.2)** | **-38.8%** |
| Peak precache frame wall | 5,815.9 ms (5,792.4–5,882.9) | **5,578.5 ms (5,463.8–5,782.0)** | -4.1% |
| Average engine FPS | 35.50 (35.50–35.80) | **35.70 (35.60–35.90)** | +0.6% |
| Engine frame `p50` | 27.95 ms (27.81–28.01) | **27.89 ms (27.79–27.96)** | -0.2% |
| Engine frame `p95` | 30.75 ms (30.38–30.77) | **30.46 ms (30.31–30.68)** | -0.9% |
| Engine frame `p99` | 34.35 ms (34.34–35.07) | **33.78 ms (33.62–34.54)** | -1.7% |
| DXMT GPU `p95` | 37.89 ms (36.47–37.95) | **36.83 ms (36.70–38.04)** | parity |
| Capture-start footprint | 17,625.5 MiB (17,603.3–17,734.1) | 17,859.1 MiB (17,828.7–17,865.6) | +233.6 MiB |
| Peak gameplay footprint | 17,734.6 MiB (17,655.7–17,755.2) | 17,859.3 MiB (17,829.7–17,867.4) | +124.7 MiB |

In the paired `DXMT_TEXTURE_UPLOAD_STATS=1` attribution runs:

- `hybrid` placed **`2,856` BC textures (`8,518.18 MiB` / `8.32 GiB` logical bytes)** on direct `Shared` (`785` BC1, `64` BC2, `1,947` BC3, `60` BC7), while **`145` uncompressed** (`775.83 MiB`), **`624` dimension/array/cube** (`3,638.35 MiB`), and **`94` usage-ineligible** (`476.15 MiB`) textures stayed on staged `Private` (`863` `allocate-private` allocations).
- Direct BC uploads reduced staging `initializer-lock-wait` from **`101.17 s` (`62,320` waits)** to **`18.26 s` (`38,012` waits, `-82%`)**, `staging-copy` from **`22.39 s`** to **`4.80 s` (`-79%`)**, and staging pool flushes from `242` (`204` throttles) to `84` (`70` throttles).
- Keeping uncompressed textures on `Private` avoided the GPU sampling regression seen earlier when uncompressed formats shared the direct path: DXMT GPU `p95` and gameplay FPS stayed at parity while cutting load wall time by 22%.
