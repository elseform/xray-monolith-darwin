# MetalFX upscaling

X-Ray has native MetalFX support through a dedicated DXMT extension.
See [Graphics](https://github.com/elseform/xray-monolith-darwin/wiki/Graphics) for the controls.

## Where it runs in the frame

MetalFX reconstructs the lit world at output size before holdout compositing,
world motion blur and late optics (3D scopes, fake scopes, sights and PDA),
feeding scene-sized blur, output-sized bloom and the final presentation pass before
ordinary flat UI.

![MetalFX Temporal frame order: scene lighting and holdouts render at scene size, MetalFX reconstructs to output size before world composite, motion blur and late optics, blur uses a scene-sized target while bloom and presentation effects run at output size, and DXMT presents the result.](https://raw.githubusercontent.com/wiki/elseform/xray-monolith-darwin/images/frame-order-dark.svg)

For post effects at output size, every pass selects its named target resources
directly without mutating scene dimensions:

| Phase | Domain | Key operations & target resources |
| --- | --- | --- |
| 1. `SceneWorld` | Scene | G-buffer, decals, lighting, AO/IL, sky, `combine_1`, SSR, water, rain → `SceneColor`, `SceneDepth`, `SceneMotion`, `ScenePosition`, `SceneHeat`, `SceneFlags` |
| 2. `WorldHoldouts` | Scene / Pyramid | Forward transparents, particles, optional reactive mask, volumetric accumulation/combine, legacy exposure adaptation (`Lum64`/`Lum8`), `DistortionScene`, `phase_sunshafts`, `FogHoldout` (`FogHalf`, `FogQuarter`) |
| 3. `TemporalPrepare` | Scene | Canonical `D32F` depth and current-to-previous UV motion (`RG16F`) with current jitter removed |
| 4. `TemporalUpscale` | Scene → Output | MetalFX Temporal reconstructs `OutputSceneColor` (with optional reactive mask) |
| 5. `OutputAuxiliaries` | Output | Resamples `OutputDepth`, `LateDepth`, `OutputMotion`, `OutputPosition`, `OutputPostPosition`, `OutputHeat`, `OutputFlags` |
| 6. `TemporalSharpen` | Output | Optional RCAS pass (`d_temporal_sharpness` > 0) → `OutputSharpScene` |
| 7. `WorldComposite` | Output | Depth-aware, jitter-compensated SSFX fog holdout composite → `OutputWorldColor` |
| 8. `WorldMotionBlur` | Output | Adapts `OutputMotion`/`OutputFlags` → `WorldMotion`, then `phase_ssfx_motion_blur` → `OutputBlurredWorld` |
| 9. `LateOptics` | Output | Distortion resample/composite (`DistortionOutput`), 3DSS snapshot & reticles, PiP/fake scopes, PDA, `afterupscaling` HUD, `ScopeExclusion` → `OutputComposedColor` |
| 10. `PostPyramids` | Scene & Output | Scene-sized `phase_blur` (`BlurHalf`/`Quarter`/`Eighth`) & `phase_ssfx_bloom` (`Bloom1`, `BloomDown*`, `BloomUp*`, `BloomLens`); output-sized `FallbackBloom` and `HdrBloomSource`/`HdrFlareSource` |
| 11. `PresentationEffects` | Output | DOF & heat vision (preserving `ScopeExclusion`), LUT, gas mask, NVG, excluded-lens bloom mask, `combine_2` grading → `FinalSceneColor`, HDR10 bloom/flare composites, flares, `phase_pp` |
| 12. `UIAndPresent` | Output | Flat HUD/menus/UI, screenshots, optional Frame Generation snapshots, DXMT presenter → `CAMetalLayer` |

## Modes and presets

| Command | Values |
| --- | --- |
| `d_upscale_mode` | `temporal`: MetalFX Temporal reconstructs the scene and replaces the shader pack's anti-aliasing. `off`: the scene renders at screen resolution with the shader pack’s anti-aliasing. |
| `d_temporal_preset` | Scene size as a share of the output: `native` 100%, `quality` two-thirds (66.7%), `balanced` 58%, `performance` 50%, `ultra` 33%. |
| `d_temporal_post` | Retired. Saved values load silently and have no effect. |

Scene sizes are even and never exceed the output; `ultra` rounds up to stay
within MetalFX's 3× limit. Mode and preset changes reset the renderer at the
start of the next frame. MSAA or an odd output size turns temporal
reconstruction off, and F11 shows the reason.

Temporal Quality uses MetalFX jitter and resolve. Off keeps the SSS `ssfx_taa` controls for resolve, jitter and sharpening. Settings save in `appdata/darwin-user.ltx`.

## Inputs

- **Color:** the lit HDR scene before depth of field, motion blur and tone
  mapping.
- **Depth:** a 32-bit float target, near at 0.
- **Motion:** normalized UV displacement from the current pixel to its previous
  position (+X right, +Y down), multiplied by positive scene dimensions for
  MetalFX. The named preparation pass converts shader-pack SSS motion and
  removes current jitter. Missing world motion is reconstructed from depth;
  HUD and explicit exclusions never receive camera-fill motion.
- **Exposure:** pre-exposure is 1, with no exposure texture or automatic exposure.
- **Jitter:** one Halton (2, 3) sample per frame, with more phases at larger
  ratios. The world and the HUD use the same offset.

One full-screen pass writes depth and motion together; frame generation
reuses them. Main-view history is independent of frame generation. Its jitter
index and accepted camera/object transforms advance only after successful
reconstruction and after all frame consumers finish. A failed, skipped or native
fallback frame retains those transforms and requests a reset on the next valid
submission. Scope/PiP stays unjittered and cannot advance main-view history.

History resets on level changes, precache, target/format/extent recreation,
reactive or composition-plan changes, invalid transforms, camera/FOV cuts and
teleports over 5 m. `d_temporal_inputs` logs active versus allocation extents,
pixel/projection jitter, motion/depth/exposure conventions and reset reason bits
without a debug launch flag. MetalFX has no phase-count query; the renderer
bounds its ratio-derived Halton cycle to 8–128 samples.

## Late HUD

Thin, bright HUD detail jitters through any temporal upscaler and smears into
history. These surfaces are drawn after reconstruction, at output size without
jitter:

- the PDA;
- scope and reflex reticles, including the Boomsticks and Sharpsticks dot;
- detector screens, tritium and laser light planes, and the Exo arm screen.

Shader scripts can move any HUD surface in or out with `afterupscaling`. The
late surfaces get depth, position and heat resampled from the scene, matching
HUD to HUD and world to world, so weapon housing doesn't bleed into a scope
opening. No geometry is drawn twice.

## Reactive mask

**Reactive mask** in **Graphics → Basic** and F11 (`d_temporal_reactive`, off by
default: `1, 0, 0.9, 0`) builds an `L8` reactive mask for MetalFX Temporal so
forward-rendered effects (particles, fire, muzzle flashes) trust the current
frame over history.

When enabled, the engine snapshots scene color before forward rendering and
computes the compressed luminance difference afterward, applying the optional
foliage floor (for SSS foliage-tagged motion pixels) and upper cap before
submitting the mask to MetalFX.

## Sharpening and mip bias

`d_temporal_sharpness` (`0` to `2`, default `0.6`) runs a contrast-adaptive filter based on
AMD's FSR 1 RCAS after reconstruction and before the late HUD. It weighs
neighbors by compressed luminance, so HDR highlights can't break its limiter.
`2` matches full RCAS; `0` skips the pass. The filter compares each pixel
with its four direct neighbors. Compressed luminance caps the result to their
range; isolated detail such as grain gets at most half the strength.

A smaller scene picks blurrier mips, so in Temporal mode the jittered world
material passes sample with `log2(max(scene width / output width, scene height /
output height))` automatically and return to
`0` after the upscale for the HUD, post effects and UI. `r__tf_mipbias`
(default `0`) applies only in Off mode.

## Fallback

If the engine rejects reconstruction, the next reset renders at output size.
If DXMT rejects a submission, that frame finishes at scene size, unstretched,
and the next frame retries.
