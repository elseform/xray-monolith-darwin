#pragma once

#include <cmath>

// MetalFX temporal upscaling: preset fraction, even render size, and one Halton sample.
// Pure functions so the renderer and the scene-resolution smoke test share one definition.

inline float xr_temporal_preset_fraction(unsigned preset)
{
	switch (preset)
	{
	case 0: return 1.f;
	case 1: return 2.f / 3.f; // 1.5x upscale; round only the final texture dimensions
	case 2: return 0.58f;
	case 3: return 0.50f;
	default: return 1.f / 3.f; // sized by xr_temporal_third_extent
	}
}

// Round half-up, then if the result is odd take the even neighbour closer to the
// exact value. A tie, or a neighbour above the output, goes down.
inline unsigned xr_temporal_even_extent(double exact, unsigned output)
{
	if (output < 2)
		return 0;
	double rounded = std::floor(exact + 0.5);
	if (rounded < 2.0)
		rounded = 2.0;
	if (rounded > double(output))
		rounded = double(output);
	unsigned value = static_cast<unsigned>(rounded);
	if ((value & 1u) == 0)
		return value;
	const unsigned down = value - 1u;
	const unsigned up = value + 1u;
	if (up > output)
		return down;
	const double dist_down = exact - double(down);
	const double dist_up = double(up) - exact;
	if (dist_up < dist_down)
		return up;
	return down;
}

// MetalFX temporal scaler limit (inputContentMaxScale in DXMT d3d11_context_impl.cpp).
constexpr double xr_temporal_max_scale = 3.0;

// Smallest even extent of at least output/3, so output/render never exceeds the limit.
inline unsigned xr_temporal_third_extent(unsigned output)
{
	unsigned value = (output + 2u) / 3u;
	value += value & 1u;
	return value > output ? output : value;
}

// True when output/render exceeds the scaler limit on either axis.
inline bool xr_temporal_scale_exceeds(unsigned output_w, unsigned output_h, unsigned render_w, unsigned render_h)
{
	return !render_w || !render_h || double(output_w) > xr_temporal_max_scale * double(render_w) ||
		double(output_h) > xr_temporal_max_scale * double(render_h);
}

// Match the less-reduced axis so non-uniform extents never receive an extra
// negative LOD offset. Output/full-screen passes keep zero bias.
inline float xr_temporal_mip_bias(unsigned scene_w, unsigned scene_h, unsigned output_w, unsigned output_h)
{
    if (!scene_w || !scene_h || !output_w || !output_h)
        return 0.f;
    const float ratio = std::max(float(scene_w) / float(output_w), float(scene_h) / float(output_h));
    return ratio < 1.f ? std::log2(ratio) : 0.f;
}

// False when the output cannot be a MetalFX temporal output (under 2, or odd).
inline bool xr_temporal_render_size(unsigned preset, unsigned output_w, unsigned output_h,
                                    unsigned& render_w, unsigned& render_h)
{
	if (output_w < 2 || output_h < 2 || (output_w & 1u) || (output_h & 1u))
		return false;
	if (preset >= 4)
	{
		render_w = xr_temporal_third_extent(output_w);
		render_h = xr_temporal_third_extent(output_h);
	}
	else
	{
		const double fraction = xr_temporal_preset_fraction(preset);
		render_w = xr_temporal_even_extent(double(output_w) * fraction, output_w);
		render_h = xr_temporal_even_extent(double(output_h) * fraction, output_h);
	}
	if (render_w < 2 || render_h < 2 || render_w > output_w || render_h > output_h)
		return false;
	if ((render_w & 1u) || (render_h & 1u))
		return false;
	return true;
}

// ceil(8 * max(output/input)^2), bounded to the renderer sampling range 8..128.
// MetalFX exposes scale limits, but no jitter-phase-count limit/query.
inline unsigned xr_temporal_phase_count(unsigned output_w, unsigned render_w)
{
	if (render_w == 0)
		return 8;
	const double scale = double(output_w) / double(render_w);
	double count = std::ceil(8.0 * scale * scale);
	if (count < 8.0)
		count = 8.0;
	if (count > 128.0)
		count = 128.0;
	return static_cast<unsigned>(count);
}

inline float xr_halton(unsigned index, unsigned base)
{
	float fraction = 1.f;
	float result = 0.f;
	while (index > 0)
	{
		fraction /= float(base);
		result += fraction * float(index % base);
		index /= base;
	}
	return result;
}

inline unsigned xr_temporal_phase_count(unsigned ow, unsigned oh, unsigned rw, unsigned rh)
{
    if (!rw || !rh) return 8;
    return double(ow) / rw >= double(oh) / rh ?
        xr_temporal_phase_count(ow, rw) : xr_temporal_phase_count(oh, rh);
}

// Content and allocation are distinct even when today's targets use exact sizes.
// The DXMT bridge's selected descriptor advertises inputContentMin/MaxScale 1..3.
inline bool xr_temporal_content_valid(unsigned w, unsigned h, unsigned aw, unsigned ah,
                                      unsigned ow, unsigned oh)
{
    return w >= 2 && h >= 2 && !(w & 1u) && !(h & 1u) &&
        w <= aw && h <= ah && aw <= ow && ah <= oh &&
        !xr_temporal_scale_exceeds(ow, oh, w, h);
}

struct XrTemporalJitter
{
    float pixelX, pixelY, clipX, clipY;
};
inline XrTemporalJitter xr_temporal_jitter(unsigned index, unsigned ow, unsigned oh, unsigned rw, unsigned rh)
{
    if (!rw || !rh) return {};
    const unsigned sample = index % xr_temporal_phase_count(ow, oh, rw, rh) + 1;
    const float x = xr_halton(sample, 2) - .5f, y = xr_halton(sample, 3) - .5f;
    return {x, y, 2.f * x / rw, -2.f * y / rh};
}

// Shared with the real DXMT GPU fixture. Texture formats/usage and capability
// validation stay in the bridge; X-Ray owns these semantic input conventions.
template<class Descriptor>
inline void xr_temporal_configure_inputs(Descriptor& desc, unsigned width, unsigned height,
                                         float jitter_x, float jitter_y, bool reset)
{
    desc.InputContentWidth = width;
    desc.InputContentHeight = height;
    desc.AutoExposure = false;
    desc.InReset = reset;
    desc.DepthReversed = false;
    desc.MotionVectorInDisplayRes = false;
    desc.MotionVectorScaleX = float(width);
    desc.MotionVectorScaleY = float(height);
    desc.PreExposure = 1.f;
    desc.ExposureTexture = nullptr;
    desc.JitterOffsetX = jitter_x;
    desc.JitterOffsetY = jitter_y;
}
