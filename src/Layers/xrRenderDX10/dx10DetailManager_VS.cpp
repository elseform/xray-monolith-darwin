#include "stdafx.h"
#include "../xrRender/DetailManager.h"

#include "../../xrEngine/igame_persistent.h"
#include "../../xrEngine/environment.h"

#include "../xrRenderDX10/dx10BufferUtils.h"

// Vars to store wind prev frame data ( Motion vectors )
static u32 prev_frame = -1;
static float prev_time = 0;
static Fvector4	prev_dir1 = { 0, 0, 0 }, prev_dir2 = { 0, 0, 0 };

const int quant = 16384;
const int c_hdr = 10;
const int c_size = 4;

static D3DVERTEXELEMENT9 dwDecl[] =
{
	{0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}, // pos
	{0, 12, D3DDECLTYPE_SHORT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0}, // uv
	D3DDECL_END()
};

#pragma pack(push,1)
struct vertHW
{
	float x, y, z;
	short u, v, t, mid;
};
#pragma pack(pop)

short QC(float v);
//{
//	int t=iFloor(v*float(quant)); clamp(t,-32768,32767);
//	return short(t&0xffff);
//}

#if defined(USE_DX11)
// One element of detail_buffer in the SSS24 detail vertex shaders. Keep it in step with
// struct InstanceData in deffer_detail_s_flat.vs and deffer_detail_w_flat.vs.
struct CDetailManager::InstanceData
{
	Fvector hpb;
	float scale;
	Fvector pos;
	float hemi; // the sign carries the sun term: the shader uses sign(hemi) * 0.25 + 0.25
	Fvector4 exdata; // terrain normal, grass alpha
};
static_assert(sizeof(CDetailManager::InstanceData) == 48, "detail_buffer element is 48 bytes");

static constexpr u32 instance_capacity = 65536; // 3 MB
static constexpr u32 instance_view_step = 128; // each draw starts on a multiple of this
static_assert(instance_capacity % instance_view_step == 0, "views cover the whole buffer");

static bool reads_instance_buffer(const SPass& pass)
{
	const R_constant_table* T = pass.constants._get();
	return T && (T->vs_structured_slots & 1u);
}
#endif

// False when the item is outside the shadow volume. The extra half meter covers wind and benders.
static bool casts_into(const CFrustum* volume, const CDetail& object, const CDetailManager::SlotItem& item)
{
	if (!volume)
		return true;
	Fvector position = item.mRotY.c;
	return volume->testSphere_dirty(position,
		(object.bv_sphere.P.magnitude() + object.bv_sphere.R) * item.scale + 0.5f);
}

float GoToValue(float& current, float go_to)
{
	float diff = abs(current - go_to);

	float r_value = Device.fTimeDelta;

	if (diff - r_value <= 0)
	{
		current = go_to;
		return 0;
	}

	return current < go_to ? r_value : -r_value;
}

void CDetailManager::hw_Load_Shaders()
{
	// Create shader to access constant storage
	ref_shader S;
	S.create("details\\set");
	R_constant_table& T0 = *(S->E[0]->passes[0]->constants);
	R_constant_table& T1 = *(S->E[1]->passes[0]->constants);
	hwc_consts = T0.get("consts");
	hwc_wave = T0.get("wave");
	hwc_wind = T0.get("dir2D");
	hwc_array = T0.get("array");
	hwc_s_consts = T1.get("consts");
	hwc_s_xform = T1.get("xform");
	hwc_s_array = T1.get("array");

#if defined(USE_DX11)
	u32 instanced = 0, batched = 0;
	for (CDetail* object : objects)
	{
		Shader* S = object->shader._get();
		if (!S)
			continue;
		for (u32 lod_id = 0; lod_id < 2; ++lod_id)
			if (ShaderElement* E = S->E[lod_id]._get())
				for (const auto& pass : E->passes)
					++(reads_instance_buffer(*pass) ? instanced : batched);
	}
	if (!instanced)
		return;
	Msg("* [DETAILS] %u passes instanced, %u batched", instanced, batched);
	hw_Create_instance_buffer();
#endif
}

#if defined(USE_DX11)
void CDetailManager::hw_Create_instance_buffer()
{
	D3D11_BUFFER_DESC desc = {};
	desc.ByteWidth = instance_capacity * sizeof(InstanceData);
	desc.Usage = D3D11_USAGE_DYNAMIC;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
	desc.StructureByteStride = sizeof(InstanceData);
	if (FAILED(HW.pDevice->CreateBuffer(&desc, nullptr, &hw_instance_buffer)))
	{
		Msg("! [DETAILS] cannot create the instance buffer, instanced details are not drawn");
		hw_instance_buffer = nullptr;
		return;
	}
	D3D11_FEATURE_DATA_D3D11_OPTIONS options = {};
	hw_instance_append = SUCCEEDED(HW.pDevice->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options))) &&
		options.MapNoOverwriteOnDynamicBufferSRV;
	hw_instance_views.assign(instance_capacity / instance_view_step, nullptr);
	hw_instance_cursor = instance_capacity; // the first map discards
}

void CDetailManager::hw_Destroy_instance_buffer()
{
	for (ID3D11ShaderResourceView*& view : hw_instance_views)
		_RELEASE(view);
	hw_instance_views.clear();
	_RELEASE(hw_instance_buffer);
}

// Returns room for 'wanted' instances at hw_instance_cursor. Draws append to the buffer, and only a
// full buffer is discarded, so a draw with a few blades does not take a whole new allocation.
CDetailManager::InstanceData* CDetailManager::hw_Map_instances(u32 wanted)
{
	const bool append = hw_instance_append && hw_instance_cursor + wanted <= instance_capacity;
	if (!append)
		hw_instance_cursor = 0;
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(HW.pContext->Map(hw_instance_buffer, 0, append ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
		return nullptr;
	return static_cast<InstanceData*>(mapped.pData) + hw_instance_cursor;
}

// SV_InstanceID does not include StartInstanceLocation, so each draw reads through a view that
// starts at its first instance. Views are created on first use and kept.
ID3D11ShaderResourceView* CDetailManager::hw_Instance_view(u32 first)
{
	ID3D11ShaderResourceView*& cached = hw_instance_views[first / instance_view_step];
	if (!cached)
	{
		D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
		desc.Format = DXGI_FORMAT_UNKNOWN;
		desc.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
		desc.Buffer.FirstElement = first;
		desc.Buffer.NumElements = instance_capacity - first;
		if (FAILED(HW.pDevice->CreateShaderResourceView(hw_instance_buffer, &desc, &cached)))
			cached = nullptr;
	}
	return cached;
}

void CDetailManager::hw_Render_instances(CDetail& Object, xr_vector<SlotItemVec*>& vis, light* L)
{
	if (!hw_instance_buffer || !Object.hw_Geom._get())
		return;
	if (!RImplementation.GMBase.is_sector_visible(RImplementation.pOutdoorSector))
		return;
	const bool smap = RImplementation.phase == CRender::PHASE_SMAP && L;
	if (smap && !L->GMLight.is_sector_visible(RImplementation.pOutdoorSector))
		return;

	u32 remaining = 0;
	for (const SlotItemVec* items : vis)
		remaining += u32(items->size());

	RCache.set_Geometry(Object.hw_Geom);

	InstanceData* out = nullptr;
	u32 count = 0, limit = 0;
	const auto flush = [&]
	{
		if (out)
		{
			HW.pContext->Unmap(hw_instance_buffer, 0);
			out = nullptr;
		}
		if (!count)
			return;
		if (ID3D11ShaderResourceView* view = hw_Instance_view(hw_instance_cursor))
		{
			// set_Element applied the pass textures, so bind the buffer after it.
			RCache.set_VSBuffer(0, view);
			Device.Statistic->RenderDUMP_DT_Count += count;
			RCache.RenderInstanced(D3DPT_TRIANGLELIST, Object.number_vertices, Object.number_indices / 3, count);
			RCache.stat.r.s_details.add(count * Object.number_vertices);
		}
		hw_instance_cursor += (count + instance_view_step - 1) / instance_view_step * instance_view_step;
		count = 0;
	};

	for (SlotItemVec* items : vis)
	{
		for (SlotItem* item : *items)
		{
			SlotItem& Instance = *item;
			const u32 left = remaining--;
			if (smap && L->position.distance_to_sqr(Instance.position) >= _sqr(L->range))
				continue;
			if (!casts_into(shadow_volume, Object, Instance))
				continue;

			// Same alpha step and fade as the batched path. A faded item skips only itself;
			// the batched path stops the rest of its slot list there.
			Instance.alpha += GoToValue(Instance.alpha, Instance.alpha_target);
			float fade = 1.f;
			if (fade_distance <= -1)
				fade *= 1.0f - Instance.position.distance_to_xz_sqr(light_position) * 0.005f;
			else if (Instance.distance > fade_distance)
				fade *= 1.0f - abs(Instance.distance - fade_distance) * 0.005f;
			if (fade <= 0 || Instance.alpha <= 0)
				continue;

			if (!out)
			{
				limit = _min(left, instance_capacity);
				out = hw_Map_instances(limit);
				if (!out)
					return;
			}
			InstanceData& data = out[count++];
			data.hpb = Instance.hpb;
			data.scale = Instance.scale_calculated * fade;
			data.pos = Instance.mRotY.c;
			data.hemi = (Instance.c_hemi + EPS) * (Instance.c_sun > 0.07f ? 1.f : -1.f);
			data.exdata.set(Instance.normal.x, Instance.normal.y, Instance.normal.z, Instance.alpha);
			if (count == limit)
				flush();
		}
	}
	flush();
	RCache.set_VSBuffer(0, nullptr);
}
#endif

void CDetailManager::hw_Render(light* L)
{
	PROF_EVENT("CDetailManager::hw_Render", PROF_CAT(Rendering));
	// Render-prepare
	//	Update timer
	//	Can't use Device.fTimeDelta since it is smoothed! Don't know why, but smoothed value looks more choppy!
	float fDelta = Device.fTimeGlobal - m_global_time_old;
	if ((fDelta < 0) || (fDelta > 1)) fDelta = 0.03;
	m_global_time_old = Device.fTimeGlobal;

	m_time_rot_1 += (PI_MUL_2 * fDelta / swing_current.rot1);
	m_time_rot_2 += (PI_MUL_2 * fDelta / swing_current.rot2);
	m_time_pos += fDelta * swing_current.speed;

	//float		tm_rot1		= (PI_MUL_2*Device.fTimeGlobal/swing_current.rot1);
	//float		tm_rot2		= (PI_MUL_2*Device.fTimeGlobal/swing_current.rot2);
	float tm_rot1 = m_time_rot_1;
	float tm_rot2 = m_time_rot_2;

	Fvector4 dir1, dir2;
	dir1.set(_sin(tm_rot1), 0, _cos(tm_rot1), 0).normalize().mul(swing_current.amp1);
	dir2.set(_sin(tm_rot2), 0, _cos(tm_rot2), 0).normalize().mul(swing_current.amp2);

	// Setup geometry and DMA
	RCache.set_CullMode(CULL_NONE);
	RCache.set_xform_world(Fidentity);
	RCache.set_Geometry(hw_Geom);
	float scale = 1.f / float(quant);
	Fvector4 wave, prev_wave;
	Fvector4 consts;

	// Wave0
	consts.set(scale, scale, ps_r__Detail_l_aniso, ps_r__Detail_l_ambient);
	//wave.set				(1.f/5.f,		1.f/7.f,	1.f/3.f,	Device.fTimeGlobal*swing_current.speed);
	wave.set(1.f / 5.f, 1.f / 7.f, 1.f / 3.f, m_time_pos);
	prev_wave.set(1.f / 5.f, 1.f / 7.f, 1.f / 3.f, prev_time);
	//RCache.set_c			(&*hwc_consts,	scale,		scale,		ps_r__Detail_l_aniso,	ps_r__Detail_l_ambient);				// consts
	//RCache.set_c			(&*hwc_wave,	wave.div(PI_MUL_2));	// wave
	//RCache.set_c			(&*hwc_wind,	dir1);																					// wind-dir
	//hw_Render_dump			(&*hwc_array,	1, 0, c_hdr );
	hw_Render_dump(consts, wave.div(PI_MUL_2), dir1, prev_wave.div(PI_MUL_2), prev_dir1, 1, 0, L);

	// Wave1
	//wave.set				(1.f/3.f,		1.f/7.f,	1.f/5.f,	Device.fTimeGlobal*swing_current.speed);
	wave.set(1.f / 3.f, 1.f / 7.f, 1.f / 5.f, m_time_pos);
	prev_wave.set(1.f / 3.f, 1.f / 7.f, 1.f / 5.f, prev_time);
	//RCache.set_c			(&*hwc_wave,	wave.div(PI_MUL_2));	// wave
	//RCache.set_c			(&*hwc_wind,	dir2);																					// wind-dir
	//hw_Render_dump			(&*hwc_array,	2, 0, c_hdr );
	hw_Render_dump(consts, wave.div(PI_MUL_2), dir2, prev_wave.div(PI_MUL_2), prev_dir2, 2, 0, L);

	// Still
	consts.set(scale, scale, scale, 1.f);
	//RCache.set_c			(&*hwc_s_consts,scale,		scale,		scale,				1.f);
	//RCache.set_c			(&*hwc_s_xform,	Device.mFullTransform);
	//hw_Render_dump			(&*hwc_s_array,	0, 1, c_hdr );
	hw_Render_dump(consts, wave.div(PI_MUL_2), dir2, prev_wave.div(PI_MUL_2), prev_dir2, 0, 1, L);

	if (prev_frame != Device.dwFrame)
	{
		prev_frame = Device.dwFrame;

		// Prev Frame swing time
		prev_time = m_time_pos;

		// Prev frame dir
		prev_dir1.set(dir1);
		prev_dir2.set(dir2);
	}

	RCache.set_CullMode(CULL_CCW);
}

void CDetailManager::hw_Render_dump(const Fvector4& consts, const Fvector4& wave, const Fvector4& wind,
									const Fvector4& prev_wave, const Fvector4& prev_wind, u32 var_id, u32 lod_id, light* L)
{
	if (RImplementation.phase == CRender::PHASE_SMAP && var_id == 0)
		return;

	static shared_str strConsts("consts");
	static shared_str strWave("wave");
	static shared_str strDir2D("dir2D");
	static shared_str strArray("array");
	static shared_str strXForm("xform");

	// Vanilla grass/trees wind
	static shared_str strWavePrev("wave_prev");
	static shared_str strDir2DPrev("dir2D_prev");

	// Grass Benders
	static shared_str strPrevPos("benders_prevpos");
	static shared_str strPos("benders_pos");
	static shared_str strGrassSetup("benders_setup");

	static shared_str strExData("exdata");
	static shared_str strGrassAlign("grass_align");

	// Grass benders data
	IGame_Persistent::grass_data& GData = g_pGamePersistent->grass_shader_data;
	Fvector4 player_pos = { 0, 0, 0, 0 };
	int BendersQty = _min(16, ps_ssfx_grass_interactive.y + 1);

	// Add Player?
	if (ps_ssfx_grass_interactive.x > 0)
		player_pos.set(Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z, -1);

	Device.Statistic->RenderDUMP_DT_Count = 0;

	// Matrices and offsets
	u32 vOffset = 0;
	u32 iOffset = 0;

	vis_list& list = m_visibles[var_id];

	CEnvDescriptor& desc = *g_pGamePersistent->Environment().CurrentEnv;
	Fvector c_sun, c_ambient, c_hemi;
	c_sun.set(desc.sun_color.x, desc.sun_color.y, desc.sun_color.z);
	c_sun.mul(.5f);
	c_ambient.set(desc.ambient.x, desc.ambient.y, desc.ambient.z);
	c_hemi.set(desc.hemi_color.x, desc.hemi_color.y, desc.hemi_color.z);

	// Iterate
	for (u32 O = 0; O < objects.size(); O++)
	{
		CDetail& Object = *objects[O];
		xr_vector<SlotItemVec*>& vis = list[O];
		if (!vis.empty())
		{
			for (u32 iPass = 0; iPass < Object.shader->E[lod_id]->passes.size(); ++iPass)
			{
				// Setup matrices + colors (and flush it as necessary)
				//RCache.set_Element				(Object.shader->E[lod_id]);
				RCache.set_Element(Object.shader->E[lod_id], iPass);
				RImplementation.apply_lmaterial();

				//	This could be cached in the corresponding consatant buffer
				//	as it is done for DX9
				RCache.set_c(strConsts, consts);
				RCache.set_c(strWave, wave);
				RCache.set_c(strDir2D, wind);
				RCache.set_c(strXForm, Device.mFullTransform);
				RCache.set_c(strGrassAlign, ps_ssfx_terrain_grass_align);

				RCache.set_c(strWavePrev, prev_wave);
				RCache.set_c(strDir2DPrev, prev_wind);

				if (ps_ssfx_grass_interactive.y > 0)
				{
					RCache.set_c(strGrassSetup, ps_ssfx_int_grass_params_1);

					Fvector4* c_grass;
					{
						void* GrassData;
						RCache.get_ConstantDirect(strPos, BendersQty * sizeof(Fvector4) * 2, &GrassData, 0, 0);
						c_grass = (Fvector4*)GrassData;
					}
					VERIFY(c_grass);

					if (c_grass)
					{
						c_grass[0].set(player_pos);
						c_grass[16].set(0.0f, -99.0f, 0.0f, 1.0f);

						for (int Bend = 1; Bend < BendersQty; Bend++)
						{
							c_grass[Bend].set(GData.pos[Bend].x, GData.pos[Bend].y, GData.pos[Bend].z, GData.radius_curr[Bend]);
							c_grass[Bend + 16].set(GData.dir[Bend].x, GData.dir[Bend].y, GData.dir[Bend].z, GData.str[Bend]);
						}
					}

					Fvector4* c_prev_grass;
					{
						void* prev_GrassData;
						RCache.get_ConstantDirect(strPrevPos, BendersQty * sizeof(Fvector4) * 2, &prev_GrassData, 0, 0);
						c_prev_grass = (Fvector4*)prev_GrassData;
					}
					VERIFY(c_prev_grass);

					if (c_prev_grass)
					{
						for (int Bend = 0; Bend < BendersQty; Bend++)
						{
							c_prev_grass[Bend].set(GData.prev_pos[Bend]);
							c_prev_grass[Bend + 16].set(GData.prev_dir[Bend]);
						}
					}
				}

#if defined(USE_DX11)
				if (reads_instance_buffer(*Object.shader->E[lod_id]->passes[iPass]))
				{
					hw_Render_instances(Object, vis, L);
					continue;
				}
				RCache.set_Geometry(hw_Geom); // an instanced object may have set its own
#endif

				Fvector4* c_ExData = 0;
				{
					void* pExtraData;
					RCache.get_ConstantDirect(strExData, hw_BatchSize * sizeof(Fvector4), &pExtraData, 0, 0);
					c_ExData = (Fvector4*)pExtraData;
				}
				VERIFY(c_ExData);

				//ref_constant constArray = RCache.get_c(strArray);
				//VERIFY(constArray);

				//u32			c_base				= x_array->vs.index;
				//Fvector4*	c_storage			= RCache.get_ConstantCache_Vertex().get_array_f().access(c_base);
				Fvector4* c_storage = 0;
				//	Map constants to memory directly
				{
					void* pVData;
					RCache.get_ConstantDirect(strArray,
					                          hw_BatchSize * sizeof(Fvector4) * 4,
					                          &pVData, 0, 0);
					c_storage = (Fvector4*)pVData;
				}
				VERIFY(c_storage);
				if (!c_storage)
					continue; // the shader has no 'array' constant, so this path cannot feed it

				u32 dwBatch = 0;

				xr_vector<SlotItemVec*>::iterator _vI = vis.begin();
				xr_vector<SlotItemVec*>::iterator _vE = vis.end();
				for (; _vI != _vE; _vI++)
				{
					SlotItemVec* items = *_vI;
					SlotItemVecIt _iI = items->begin();
					SlotItemVecIt _iE = items->end();
					for (; _iI != _iE; _iI++)
					{
						SlotItem& Instance = **_iI;

						if (!RImplementation.GMBase.is_sector_visible(RImplementation.pOutdoorSector))
							continue;

						if (RImplementation.phase == CRender::PHASE_SMAP && L)
						{
							if (!L->GMLight.is_sector_visible(RImplementation.pOutdoorSector))
								continue;

							if (L->position.distance_to_sqr(Instance.position) >= _sqr(L->range))
								continue;
						}
						if (!casts_into(shadow_volume, Object, Instance))
							continue;

						u32 base = dwBatch * 4;

						Instance.alpha += GoToValue(Instance.alpha, Instance.alpha_target);

						float scale = 1.f;

						// Sort of fade using the scale
						// fade_distance == -1 use light_position to define "fade", anything else uses fade_distance
						if (fade_distance <= -1)
							scale *= 1.0f - Instance.position.distance_to_xz_sqr(light_position) * 0.005f;
						else if (Instance.distance > fade_distance)
							scale *= 1.0f - abs(Instance.distance - fade_distance) * 0.005f;

						if (scale <= 0 || Instance.alpha <= 0)
							break;

						// Build matrix ( 3x4 matrix, last row - color )
						Fmatrix& M = Instance.mRotY_calculated;
						c_storage[base + 0].set(M._11 * scale, M._21 * scale, M._31 * scale, M._41);
						c_storage[base + 1].set(M._12 * scale, M._22 * scale, M._32 * scale, M._42);
						c_storage[base + 2].set(M._13 * scale, M._23 * scale, M._33 * scale, M._43);
						//RCache.set_ca(&*constArray, base+0, M._11*scale,	M._21*scale,	M._31*scale,	M._41	);
						//RCache.set_ca(&*constArray, base+1, M._12*scale,	M._22*scale,	M._32*scale,	M._42	);
						//RCache.set_ca(&*constArray, base+2, M._13*scale,	M._23*scale,	M._33*scale,	M._43	);

						// Build color
						// R2 only needs hemisphere
						float h = Instance.c_hemi;
						float s = Instance.c_sun;
						c_storage[base + 3].set(s, s, s, h);

						if (c_ExData)
							c_ExData[dwBatch].set(Instance.normal.x, Instance.normal.y, Instance.normal.z, Instance.alpha);

						//RCache.set_ca(&*constArray, base+3, s,				s,				s,				h		);
						dwBatch ++;
						if (dwBatch == hw_BatchSize)
						{
							// flush
							Device.Statistic->RenderDUMP_DT_Count += dwBatch;
							u32 dwCNT_verts = dwBatch * Object.number_vertices;
							u32 dwCNT_prims = (dwBatch * Object.number_indices) / 3;
							//RCache.get_ConstantCache_Vertex().b_dirty				=	TRUE;
							//RCache.get_ConstantCache_Vertex().get_array_f().dirty	(c_base,c_base+dwBatch*4);
							RCache.Render(D3DPT_TRIANGLELIST, vOffset, 0, dwCNT_verts, iOffset, dwCNT_prims);
							RCache.stat.r.s_details.add(dwCNT_verts);

							// restart
							dwBatch = 0;

							//	Remap constants to memory directly (just in case anything goes wrong)
							{
								void* pVData;
								RCache.get_ConstantDirect(strArray,
								                          hw_BatchSize * sizeof(Fvector4) * 4,
								                          &pVData, 0, 0);
								c_storage = (Fvector4*)pVData;
							}
							VERIFY(c_storage);
						}
					}
				}
				// flush if nessecary
				if (dwBatch)
				{
					Device.Statistic->RenderDUMP_DT_Count += dwBatch;
					u32 dwCNT_verts = dwBatch * Object.number_vertices;
					u32 dwCNT_prims = (dwBatch * Object.number_indices) / 3;
					//RCache.get_ConstantCache_Vertex().b_dirty				=	TRUE;
					//RCache.get_ConstantCache_Vertex().get_array_f().dirty	(c_base,c_base+dwBatch*4);
					RCache.Render(D3DPT_TRIANGLELIST, vOffset, 0, dwCNT_verts, iOffset, dwCNT_prims);
					RCache.stat.r.s_details.add(dwCNT_verts);
				}
			}
			// Clean up
			// KD: we must not clear vis on r2 since we want details shadows
			if (ps_ssfx_grass_shadows.x <= 0)
			{
				if (!psDeviceFlags2.test(rsGrassShadow) || RImplementation.PHASE_NORMAL == RImplementation.phase) // phase normal without shadows
					vis.clear_not_free();
			}
		}
		vOffset += hw_BatchSize * Object.number_vertices;
		iOffset += hw_BatchSize * Object.number_indices;
	}
}
