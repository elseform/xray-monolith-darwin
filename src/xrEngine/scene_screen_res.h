#pragma once

// native port: which dimensions the shared `screen_res` shader constant carries.
//
// Scene passes (G-buffer, lighting, combine, effect chains) address targets at
// scene dimensions. UI and output passes address the backbuffer at output
// dimensions: `stub_notransform_t.vs` and `hud_crosshair.vs` turn UI pixels into
// clip space with `screen_res.zw`, so a scene-sized value there scales and crops
// the whole UI whenever scene != output.
//
// Pure function so the engine binder and the smoke test share one definition.
inline bool scene_screen_res_applies(unsigned scene_w, unsigned scene_h, unsigned output_w, unsigned output_h,
                                     unsigned pass_w, unsigned pass_h, bool ui_output_space)
{
	// UI drawn into an intermediate target (legacy PP menu) still carries output-space coordinates.
	if (ui_output_space)
		return false;
	// Equal resolution: baseline behaviour, nothing to distinguish.
	if (scene_w == output_w && scene_h == output_h)
		return false;
	// Output-sized pass (backbuffer, UI, final post-process quad).
	if (pass_w == output_w && pass_h == output_h)
		return false;
	return true;
}
