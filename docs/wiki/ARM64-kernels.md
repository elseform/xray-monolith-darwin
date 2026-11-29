# ARM64 vector kernels

X-Ray's hot math loops were written for x86 SSE, much of it MSVC inline
assembly that can't compile for ARM64. Darwin rewrites them with NEON
intrinsics. Vectorized work can process four 32-bit lanes per instruction.
These kernels reduce CPU work in the listed operations.

| Area | Implementation |
| --- | --- |
| Ray–box tests | All three slab planes in one vector, with explicit handling for axis-parallel rays. |
| Ray–triangle and BVH | Box bounds stay in registers during traversal; ray shuffles are computed once per query; cross products use fused multiply-subtract. |
| Skinning | 1- to 4-weight vertex skinning with lane FMAs. 1-weight skinning reuses the bone matrix across neighbors; each 32-byte vertex is written with two vector stores. |
| Particles | Billboard corners as paired fused multiply-adds, and vectorized turbulence. |
| Matrices and quaternions | 4×4 and affine multiply, transforms, in-register transpose, quaternion add, subtract and normalize, single precision. |
| Occlusion depth pyramid | 2×2 maximum with row and pairwise max, four output pixels per step. |

## Kernel throughput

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

## Engine compatibility

The NEON kernels implement the same X-Ray algorithms used by the Windows
engine. Architecture-specific cases, including parallel rays and vector
padding, are handled explicitly to preserve the existing collision and math
behavior.
