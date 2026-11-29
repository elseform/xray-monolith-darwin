// Robust contrast-adaptive sharpening (after AMD FidelityFX FSR1 RCAS, MIT).
// The single negative lobe weight comes from luma in a compressed [0, 1)
// range, so HDR excursions cannot break the RCAS limiter; that weight is then
// applied to the original RGB, bounded to the neighborhood range. Alpha is kept.
static const float temporal_rcas_limit = 0.25 - (1.0 / 16.0);

float temporal_rcas_luma(float3 c)
{
	const float l = dot(max(c, 0.0), float3(0.2126, 0.7152, 0.0722));
	return l / (1.0 + l);
}

float4 temporal_rcas_sample(Texture2D image, int2 px, float strength)
{
	uint w, h;
	image.GetDimensions(w, h);
	const int2 limit = int2(w, h) - 1;
	const int2 p = clamp(px, int2(0, 0), limit);
	const float4 center = image.Load(int3(p, 0));
	// Slider 0-2 scales the lobe linearly: 2 is full RCAS, 1 is half (one stop), 0 is identity.
	const float sharp = clamp(strength, 0.0, 2.0) * 0.5;
	if (sharp <= 0.0)
		return center;

	const float3 north = image.Load(int3(clamp(p + int2(0, -1), int2(0, 0), limit), 0)).rgb;
	const float3 south = image.Load(int3(clamp(p + int2(0, 1), int2(0, 0), limit), 0)).rgb;
	const float3 east = image.Load(int3(clamp(p + int2(1, 0), int2(0, 0), limit), 0)).rgb;
	const float3 west = image.Load(int3(clamp(p + int2(-1, 0), int2(0, 0), limit), 0)).rgb;

	const float ln = temporal_rcas_luma(north);
	const float ls = temporal_rcas_luma(south);
	const float le = temporal_rcas_luma(east);
	const float lw = temporal_rcas_luma(west);
	const float lc = temporal_rcas_luma(center.rgb);
	const float mn = min(lc, min(min(ln, ls), min(le, lw)));
	const float mx = max(lc, max(max(ln, ls), max(le, lw)));

	// Largest negative lobe that keeps the result inside [mn, mx] (no ringing).
	const float hit_min = mn / max(4.0 * mx, 1e-5);
	const float hit_max = (1.0 - mx) / min(4.0 * mn - 4.0, -1e-5);
	// RCAS noise damping: a center far from its neighbors' mean, relative to the
	// local range, is grain (particles, foliage shimmer, leftover jitter) rather
	// than an edge. Such pixels get at most half the lobe.
	const float noise = saturate(abs(0.25 * (ln + ls + le + lw) - lc) / max(mx - mn, 1e-5));
	const float lobe = max(-temporal_rcas_limit, min(max(-hit_min, hit_max), 0.0)) * sharp * (1.0 - 0.5 * noise);

	const float3 sum = north + south + east + west;
	const float3 sharpened = (lobe * sum + center.rgb) / (4.0 * lobe + 1.0);
	const float3 low = min(center.rgb, min(min(north, south), min(east, west)));
	const float3 high = max(center.rgb, max(max(north, south), max(east, west)));
	return float4(clamp(sharpened, low, high), center.a);
}
