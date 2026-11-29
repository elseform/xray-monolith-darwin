#pragma once

#include <cstring>
#include <vector>
#include <utility>

// DX10+ CResourceManager::_CreatePS appends "_<MSAASample>" (e.g. "_0") to SPS::cName,
// and scripted passes may also include "(params)". Normalize to the base PS name.
inline const char* temporal_base_ps_name(const char* pixel_shader, char* scratch, std::size_t capacity)
{
	if (!pixel_shader || !scratch || capacity == 0)
		return nullptr;
	std::size_t len = std::strlen(pixel_shader);
	if (len >= 2 && pixel_shader[len - 2] == '_' && pixel_shader[len - 1] >= '0' && pixel_shader[len - 1] <= '7')
		len -= 2;
	if (const void* paren = std::memchr(pixel_shader, '(', len))
		len = static_cast<std::size_t>(static_cast<const char*>(paren) - pixel_shader);
	if (len >= capacity)
		len = capacity - 1;
	std::memcpy(scratch, pixel_shader, len);
	scratch[len] = '\0';
	return scratch;
}

// Exact compatibility names: ordinary weapon/body materials stay in the scene.
// Additive no-zwrite HUD emitters (detector screens, tritium/laser planes) flicker
// under jittered reconstruction, so they compose after upscaling like reticles.
inline bool temporal_surface_compatibility(const char* pixel_shader)
{
	char base[128];
	const char* normalized = temporal_base_ps_name(pixel_shader, base, sizeof(base));
	const char* names[] = {"pda_overlay", "models_scope_reticle", "models_scope_reticle_precise",
		"models_reflex_reticle", "models_reflex_reticle_simple", "models_reflex_reticle_3db",
		"models_reflex_reticle_simple_3db", "models_reflex_lens", "models_lfo_light_dot_weapons",
		"models_laserbeam", "models_laserbeam_dot",
		"models_selflight_det_DAR", "model_exoscreen", "transparent_hud"};
	for (const char* name : names)
		if (normalized && std::strcmp(normalized, name) == 0)
			return true;
	return false;
}

// FDDA also uses base_lplanes for an opaque cigarette ember over its body.
// Reconstructed depth cuts that overlay into a grid. Only blended no-zwrite
// light planes belong in late composition; inspect the final scripted state.
inline bool temporal_light_plane_compatibility(const char* pixel_shader, bool blended, bool depth_write)
{
	char base[128];
	const char* normalized = temporal_base_ps_name(pixel_shader, base, sizeof(base));
	return normalized && std::strcmp(normalized, "base_lplanes") == 0 && blended && !depth_write;
}

// P11 NVG/heat/DOF/bloom exclude only the scope subgraph (stencil == 254 / fakescope)
// via scopeExclusion. Opaque late displays (pda_overlay, model_exoscreen) stay at output
// resolution in P9 without exclusion so NVG glare/blooming and DOF match native gameplay.
inline bool temporal_late_display_exclusion(const char*)
{
	return false;
}

// Distinguish actual 3DSS stencil-254 lens writers (models_scope_reticle*) from
// iScopeLense==3 shaders that only test stencil != 254 (transparent_hud, cutouts)
// or omit stencil writes.
inline bool temporal_is_scope_stencil_writer(unsigned scope_lense, bool stencil_enable,
	unsigned stencil_write_mask, bool stencil_replace, unsigned stencil_ref)
{
	return scope_lense == 3 && stencil_enable && stencil_write_mask != 0 &&
		stencil_replace && stencil_ref == 254;
}

// Active ADS zoom (m_hud_params.x = weapon zoom rotate factor). At hipfire (0.0),
// held weapons do not need snapshot refresh or P11 scope exclusion passes.
inline bool temporal_scope_zoom_active(float zoom_rotate_factor)
{
	return zoom_rotate_factor > 0.f;
}

// Explicit Step 6 P9 contract classification across:
//  1) camera/history (unjittered HUD view, no world motion history dependency),
//  2) depth (output lateDepth / compatible depth test & write state),
//  3) resolution (output-sized screen_res / viewport),
//  4) sharpening placement (composed in P9 after P6 TemporalSharpen),
//  5) FG UI capture (composed before P12 Frame Generation capture).
// Any unknown or unsupported :afterupscaling(true) shader is kept in its valid
// scene phase and reported explicitly via rejected_reason.
inline bool temporal_classify_late_shader(const char* pixel_shader, bool blended, bool depth_write,
	bool requested_after_upscaling, unsigned scope_lense, bool distort, const char*& rejected_reason)
{
	rejected_reason = nullptr;
	const bool verified_family = temporal_surface_compatibility(pixel_shader) ||
		temporal_light_plane_compatibility(pixel_shader, blended, depth_write);
	const bool valid_scope_kind = (scope_lense == 0 || scope_lense == 3);
	if (verified_family && valid_scope_kind && !distort)
		return true;
	if (requested_after_upscaling)
	{
		if (!verified_family)
			rejected_reason = "unknown or unverified pixel shader contract";
		else if (distort)
			rejected_reason = "distort shaders run in P2/P9 distortion";
		else if (!valid_scope_kind)
			rejected_reason = "unsupported scope lens stage";
	}
	return false;
}

inline bool temporal_defer_surface(bool ready, bool secondary_view, bool hud, bool camera_attached,
	bool marked, unsigned scope_kind)
{
	return ready && !secondary_view && hud && !camera_attached && marked &&
		(scope_kind == 0 || scope_kind == 3);
}

// Entries borrow visuals/objects only within one render frame. Drain before drawing,
// so reentry cannot draw them twice; reset/skip/new-frame paths discard old borrows.
template<class Item, class Container = std::vector<Item>>
class TemporalFrameQueue
{
	Container entries;
	unsigned frame = 0;
	bool valid = false;
public:
	void clear() { entries.clear(); valid = false; }
	void begin(unsigned current)
	{
		if (!valid || frame != current)
		{
			clear();
			frame = current;
			valid = true;
		}
	}
	void push(unsigned current, Item item) { begin(current); entries.push_back(std::move(item)); }
	bool empty(unsigned current) const { return !valid || frame != current || entries.empty(); }
	Container take(unsigned current)
	{
		begin(current);
		Container result;
		result.swap(entries);
		return result;
	}
	// Hand a drained container back so its storage serves the next frame's pushes instead of
	// being freed and reallocated every frame. Drops contents; never replaces queued entries.
	void recycle(Container& drained)
	{
		drained.clear();
		if (entries.empty() && entries.capacity() < drained.capacity())
			entries.swap(drained);
	}
};
