// Nearest/farthest same-class sample selector shared by P5 OutputAuxiliaries shaders.
struct TemporalAuxFootprint
{
	int2 selected;
	int2 post_center;
	float nearest;
	float farthest;
};

TemporalAuxFootprint temporal_sample_aux_footprint(Texture2D<float> depth_tex, Texture2D<float4> motion_tex, float2 uv, float2 jitter)
{
	uint w, h;
	depth_tex.GetDimensions(w, h);
	int2 limit = int2(w, h) - 1;
	int2 center = clamp(int2(uv * float2(w, h)), int2(0, 0), limit);
	bool hud = motion_tex.Load(int3(center, 0)).z > 0.5;
	// HUD and world G-buffer projections share the frame jitter.
	float2 source_uv = uv + jitter;
	int2 base = int2(floor(source_uv * float2(w, h) - 0.5));
	TemporalAuxFootprint fp;
	fp.selected = center;
	fp.post_center = clamp(int2(source_uv * float2(w, h)), int2(0, 0), limit);
	fp.nearest = 2.0;
	fp.farthest = -1.0;
	float nearest_distance = 1e10;
	bool found = false;
	[unroll] for (int y = 0; y < 2; ++y)
	[unroll] for (int x = 0; x < 2; ++x)
	{
		int2 p = clamp(base + int2(x, y), int2(0, 0), limit);
		// Preserve the unjittered center's surface class: near HUD housing must
		// not dilate into the world aperture, nor may world depth erode the HUD.
		if ((motion_tex.Load(int3(p, 0)).z > 0.5) != hud) continue;
		float depth = depth_tex.Load(int3(p, 0));
		float2 delta = float2(p) + 0.5 - source_uv * float2(w, h);
		float distance = dot(delta, delta);
		fp.farthest = max(fp.farthest, depth);
		if (depth < fp.nearest || (depth == fp.nearest && distance < nearest_distance))
		{ fp.nearest = depth; fp.selected = p; nearest_distance = distance; found = true; }
	}
	// A shifted footprint can contain only the opposite class. Keep a valid
	// center depth with its matching position/heat instead of the sentinel.
	if (!found) fp.nearest = fp.farthest = depth_tex.Load(int3(center, 0));
	return fp;
}

int2 temporal_select_nearest_same_class(Texture2D<float> depth_tex, Texture2D<float4> motion_tex, float2 uv, float2 jitter)
{
	return temporal_sample_aux_footprint(depth_tex, motion_tex, uv, jitter).selected;
}
