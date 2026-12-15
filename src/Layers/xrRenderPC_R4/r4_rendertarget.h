#pragma once
#ifdef __APPLE__
class IGame_Level;
#endif

#include "../xrRender/ColorMapManager.h"
#include "../xrRender/light_db.h"
#ifdef __APPLE__
#include "../xrRender/hud_scene_snapshot.h"
#include "darwin/r4_msc_pass.h"
#include "darwin/temporal_frame_plan.h"
#include "../xrRender/temporal_history.h"
#endif
class light;
namespace sun { struct cascade; }

//#define DU_SPHERE_NUMVERTEX 92
//#define DU_SPHERE_NUMFACES	180
//#define DU_CONE_NUMVERTEX	18
//#define DU_CONE_NUMFACES	32
//	no less than 2
#define	VOLUMETRIC_SLICES	100

class CRenderTarget : public IRender_Target
{
private:
	u32 dwWidth;
	u32 dwHeight;
	u32 dwSceneWidth = 0;
	u32 dwSceneHeight = 0;
	bool m_ui_output_space = false;
	u32 dwAccumulatorClearMark;
public:
#ifdef __APPLE__
	HudSceneSnapshot sorted_hud_scene;
	ref_texture t_sorted_hud_scene;
	CTexture* sorted_hud_scene_texture();
#endif
	enum eStencilOptimizeMode
	{
		SO_Light = 0,
		//	Default
		SO_Combine,
		//	Default
	};

	u32 dwLightMarkerID;
	//
	IBlender* b_occq;
	IBlender* b_accum_mask;
	IBlender* b_accum_direct;
	IBlender* b_accum_point;
	IBlender* b_accum_spot;
	IBlender* b_accum_reflected;
	IBlender* b_bloom;
	IBlender* b_luminance;
	IBlender* b_combine;
	IBlender* b_sunshafts;
	IBlender* b_postprocess_msaa;
	IBlender* b_bloom_msaa;
	IBlender* b_combine_msaa[8];
	IBlender* b_accum_mask_msaa[8];
	IBlender* b_accum_spot_msaa[8];
	IBlender* b_accum_direct_msaa[8];
	IBlender* b_accum_direct_volumetric_msaa[8];
	IBlender* b_accum_direct_volumetric_sun_msaa[8];
	IBlender* b_accum_volumetric_msaa[8];
	IBlender* b_accum_point_msaa[8];
	IBlender* b_accum_reflected_msaa[8];
	IBlender* b_ssao;
	IBlender* b_ssao_msaa[8];

	IBlender* b_hdr10_bloom_downsample;
	IBlender* b_hdr10_bloom_blur;
	IBlender* b_hdr10_bloom_upsample;
	
	IBlender* b_hdr10_lens_flare_downsample;
	IBlender* b_hdr10_lens_flare_fgen;
	IBlender* b_hdr10_lens_flare_blur;
	IBlender* b_hdr10_lens_flare_upsample;
#ifdef __APPLE__
	IBlender* b_temporal_motion = nullptr;
	IBlender* b_temporal_hud = nullptr;
	IBlender* b_temporal_output_aux = nullptr;
	IBlender* b_temporal_distort = nullptr;
	IBlender* b_temporal_sharpen = nullptr;
	IBlender* b_temporal_reactive = nullptr;
	IBlender* b_temporal_fog_holdout = nullptr;
	IBlender* b_temporal_world_composite = nullptr;
	IBlender* b_temporal_world_motion = nullptr;
	IBlender* b_temporal_distort_composite = nullptr;
	IBlender* b_temporal_scope_blur = nullptr;
	IBlender* b_temporal_late_mask = nullptr;
	IBlender* b_temporal_p11_exclude = nullptr;
#endif

	IBlender* b_blur;
	IBlender* b_dof;
	IBlender* b_pp_bloom;
	IBlender* b_gasmask_drops;
	IBlender* b_gasmask_dudv;
	IBlender* b_nightvision;
	IBlender* b_fakescope; //crookr
	IBlender* b_heatvision; //--DSR-- HeatVision
	IBlender* b_lut;
	IBlender* b_smaa;
	// compute shader for hdao
	IBlender* b_hdao_cs;
	IBlender* b_hdao_msaa_cs;

	// [SSS Stuff]
	IBlender* b_ssfx_fog_scattering;
	IBlender* b_ssfx_motion_blur;
	IBlender* b_ssfx_taa;
	IBlender* b_ssfx_rain;
	IBlender* b_ssfx_water_blur;
	IBlender* b_ssfx_rain_ripples;
	IBlender* b_ssfx_bloom_downsample;
	IBlender* b_ssfx_bloom_upsample;
	IBlender* b_ssfx_bloom;
	IBlender* b_ssfx_bloom_lens;
	IBlender* b_ssfx_sss_ext;
	IBlender* b_ssfx_sss;
	IBlender* b_ssfx_ssr;
	IBlender* b_ssfx_volumetric_blur;
	IBlender* b_ssfx_ao;

#ifdef DEBUG
	struct		dbg_line_t		{
		Fvector	P0,P1;
		u32		color;
	};
	xr_vector<std::pair<Fsphere,Fcolor> >		dbg_spheres;
	xr_vector<dbg_line_t>										dbg_lines;
	xr_vector<Fplane>												dbg_planes;
#endif

	// MRT-path
	ref_rt rt_Depth; // Z-buffer like - initial depth
	ref_rt rt_MSAADepth; // z-buffer for MSAA deferred shading
#ifndef __APPLE__
	ref_rt rt_SceneDepth; // non-MSAA scene-sized depth buffer when scene != output
#endif
	ref_rt rt_Generic_0_r; // MRT generic 0
	ref_rt rt_Generic_1_r; // MRT generic 1
	ref_rt rt_Generic;
	ref_rt rt_Position; // 64bit,	fat	(x,y,z,?)				(eye-space)
	ref_rt rt_Color; // 64/32bit,fat	(r,g,b,specular-gloss)	(or decompressed MET-8-8-8-8)
#ifdef __APPLE__
    // One owner for the existing allocations and main-view temporal state.
    // Scope/PiP and frame-generation histories are deliberately external.
    struct TemporalResources
    {
        ref_rt sceneDepth;
        ref_rt depth, motion, reactive;
        // Three-slot output-resolution color pool (sceneOutput + color + postScratch,
        // all at scene_fmt) shared across P4->P6->P7->P8->P9->P10->P11->P12.
        ref_rt sceneOutput, color, postScratch;
        ref_rt lateDepth, position, postPosition, heat, distort;
        ref_rt outputDepth, outputMotion, outputFlags;
        ref_rt distortionScene;
        // Lazily allocated optional feature targets (persistent once created).
        ref_rt fogQuarter, fogHalf, fogHoldout;
        ref_rt worldMotion;
        ref_rt scopeBlurH, scopeBlur, scopeExclusion, fallbackBloomScratch;
        ref_rt blurHalfH, blurHalf, blurQuarterH, blurQuarter, blurEighthH, blurEighth;
        ref_rt hdrBloomSource, hdrFlareSource;
        HudSceneSnapshot reactiveSnapshot;
        ref_texture reactiveSnapshotTexture;
        r4_temporal::FramePlan plan;
        bool planValid = false;
        u32 planFrame = u32(-1), reactiveFrame = u32(-1), auxFrame = u32(-1), outputAuxFrame = u32(-1), inputsFrame = u32(-1);
        u32 worldMotionFrame = u32(-1);
        bool submit = false, lateDepthBuilt = false, outputMotionFlagsBuilt = false;
        xr_temporal::History history;
        u32 jitterFrame = u32(-1), reconstructedFrame = u32(-1);
        float jitterX = 0.f, jitterY = 0.f;
        IGame_Level* level = nullptr;
        Fvector camera = {}, direction = {};
        float fov = 0;
        bool cameraValid = false;
        Fmatrix acceptedView, acceptedProject, currentView, currentProject;
        Fmatrix currentVP, previousVP;
        Fvector4 acceptedWind = {};
        Fvector4 acceptedGrassPosition[16] = {}, acceptedGrassDirection[16] = {};
        unsigned resetReasons = xr_temporal::Created;
        u32 inputAllocationWidth = 0, inputAllocationHeight = 0;
        Fvector4 reactiveContract = {};
        bool settingsInitialized = false;
        unsigned latePlan = 0;
        bool outputPost = false, sharpened = false, sceneScreenRes = false;
        bool outputDistort = false, lateOutput = false, lateExcludeActive = false;
        ref_rt currentPostScene, currentPostColor, currentPostScratch;
    } temporal;
    void temporal_plan_begin();
    void temporal_plan_phase(r4_temporal::Phase phase) const;
    void temporal_plan_check(r4_temporal::Phase phase, r4_temporal::Resource resource,
        const ref_rt& target, D3DFORMAT legacy_format = D3DFMT_UNKNOWN) const;
    ref_rt temporal_other_color(const ref_rt& exclude_a, const ref_rt& exclude_b = ref_rt()) const;
    bool temporal_ensure_prepare_targets();
    bool temporal_ensure_world_motion();
    bool temporal_ensure_scope_blur();
    bool temporal_ensure_scope_exclusion();
    bool temporal_ensure_fog_targets();
    bool temporal_ensure_fallback_bloom();
    bool temporal_ensure_blur_targets();
    bool temporal_ensure_hdr_bloom();
    bool temporal_ensure_hdr_flare();
    ref_rt& temporal_post_scene();
    ref_rt& temporal_post_color();
    ref_rt& temporal_post_scratch();
    ref_rt& temporal_post_blur_h_2();
    ref_rt& temporal_post_blur_2();
    ref_rt& temporal_post_blur_h_4();
    ref_rt& temporal_post_blur_4();
    ref_rt& temporal_post_blur_h_8();
    ref_rt& temporal_post_blur_8();
    void temporal_set_post_element(ShaderElement* element, u32 pass = 0);
	bool temporal_post_ready() const;
	void temporal_build_aux(bool build_output_aux = true, bool build_late_depth = true, bool build_output_motion_flags = true);
	static inline void discard_rt(ID3DRenderTargetView* rt)
	{
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
		if (rt && HW.pContext)
			HW.pContext->DiscardView(rt);
#else
		(void)rt;
#endif
	}
	static inline void discard_rt(const ref_rt& rt)
	{
		if (rt)
			discard_rt(rt->pRT);
	}
	static inline void discard_zb(ID3DDepthStencilView* zb)
	{
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
		if (zb && HW.pContext)
			HW.pContext->DiscardView(zb);
#else
		(void)zb;
#endif
	}
	bool temporal_resample_distort();
	void temporal_sharpen_scene();
	void temporal_composite_world(bool do_sunshafts, bool do_fog, bool apply_sharpen = false);
	bool temporal_prepare_world_motion();
	void temporal_compose_distortion();
	void temporal_prepare_scope_blur(const ref_rt& scene);
	void temporal_fakescope();
	void temporal_mark_scope_mask(float cx, float cy, float radius, float aspect);
	void temporal_mark_stencil_mask();
	void temporal_restore_excluded(const ref_rt& pre, const ref_rt& dst);
	void temporal_mask_bloom_excluded(const ref_rt& bloom_rt);
	void temporal_timing_mark(int stage);
	void temporal_timing_shutdown();
	bool temporal_late_ready() const;
	void temporal_compose_late(bool reconstructed, ref_rt& image);
	void temporal_present_end(bool restore_backbuffer = true);
	bool phase_ssfx_fog_extract();
	bool pp_one_to_one = false;
	void temporal_choose_scene_size();
	void temporal_create_targets();
	void temporal_apply_jitter();
    void temporal_finish_frame();
    void temporal_reset_handoff(unsigned reason, const char* description);
	void temporal_jitter_hud();
	bool temporal_prepare(bool frame_generation = false);
	bool temporal_reject(const char* reason);
	bool temporal_upscale();
	CTexture* temporal_prepare_reactive();
	void temporal_build_reactive(CTexture& snapshot);
    struct FrameGenerationSlot
    {
        ID3D11Texture2D *color = nullptr, *depth = nullptr, *motion = nullptr, *ui = nullptr, *output = nullptr;
        u64 generation = 0, frame = 0, retire_frame = 0;
        bool pending = false;
        ~FrameGenerationSlot() {
            _RELEASE(color); _RELEASE(depth); _RELEASE(motion); _RELEASE(ui); _RELEASE(output);
        }
    } frame_gen_slots[4];
    int frame_gen_history = -1, frame_gen_capture_slot = -1;
    bool frame_gen_capture_busy = false;
    bool frame_gen_history_gap = false;
    u32 frame_gen_capture_frame = 0;
    double frame_gen_time = 0, frame_gen_capture_time = 0, frame_gen_delta = 0;
    IGame_Level* frame_gen_level = nullptr;
    Fvector frame_gen_position, frame_gen_direction;
    float frame_gen_fov = 0;
    void frame_generation_capture();
    void frame_generation_present();
    void frame_generation_reset(const char* reason);
#endif

	//--DSR-- HeatVision_start
	ref_rt rt_Heat;
	//--DSR-- HeatVision_end

	//
	ref_rt rt_Accumulator; // 64bit		(r,g,b,specular)
	ref_rt rt_Accumulator_temp; // only for HW which doesn't feature fp16 blend
	ref_rt rt_sunshafts_0; // ss0
	ref_rt rt_sunshafts_1; // ss1
	ref_rt rt_Generic_0; // 32bit		(r,g,b,a)				// post-process, intermidiate results, etc.
	ref_rt rt_Generic_1; // 32bit		(r,g,b,a)				// post-process, intermidiate results, etc.

	resptr_core<CRT, resptrcode_crt> rt_Generic_temp;

	ref_rt rt_secondVP;	// 32bit		(r,g,b,a) --//#SM+#-- +SecondVP+


	ref_rt rt_fakescope;	// crookr fakescope

	ref_rt rt_dof;
	ref_rt rt_ui_pda;
	ref_rt rt_ui_3d_icons;
	ref_rt rt_ui_3d_icons_raw;
	ref_rt rt_ui_3d_icons_raw_msaa;
	ref_rt rt_ui_3d_icons_depth;

	ref_rt rt_blur_h_2;
	ref_rt rt_blur_2;

	ref_rt rt_blur_h_4;
	ref_rt rt_blur_4;

	ref_rt rt_blur_h_8;
	ref_rt rt_blur_8;

	ref_rt rt_pp_bloom;

	ref_rt rt_smaa_edgetex;
	ref_rt rt_smaa_blendtex;

	//	Igor: for volumetric lights
	ref_rt rt_Generic_2; // 32bit		(r,g,b,a)				// post-process, intermidiate results, etc.
	ref_rt rt_Bloom_1; // 32bit, dim/4	(r,g,b,?)
	ref_rt rt_Bloom_2; // 32bit, dim/4	(r,g,b,?)
	ref_rt rt_LUM_64; // 64bit, 64x64,	log-average in all components
	ref_rt rt_LUM_8; // 64bit, 8x8,		log-average in all components

	ref_rt rt_LUM_pool[2]; // 1xfp32,1x1,		exp-result -> scaler
	ref_texture t_LUM_src; // source
	ref_texture t_LUM_dest; // destination & usage for current frame

	// HDR10
	ref_rt rt_HDR10_HalfRes[2];

	// env
	ref_texture t_envmap_0; // env-0
	ref_texture t_envmap_1; // env-1

	// smap
	ref_rt rt_smap_surf; // 32bit,		color
	ref_rt rt_smap_depth; // 24(32) bit,	depth

	// SSS24 per-cascade sun shadow maps. Used only while ssfx_cascades_resolution or
	// ssfx_cascades_delay is set; otherwise every cascade shares rt_smap_depth.
	struct SsfxCascadeMap
	{
		ref_rt rt;
		u32 size = 0;
		bool valid = false; // holds a main-view render that may be reused
		u32 frame = 0;
		float extent = 0.f;
		Fmatrix xform;
		Fvector camera;
		Fvector view_dir;
		Fvector view_top;
		float fov = 0.f;
		bool reset_chain = false;
		Fvector light_dir;
	};
	SsfxCascadeMap ssfx_cascade_maps[3];
	u32 ssfx_cascade_delayed_frame = 0; // last frame that rendered a map with a delay
	ref_rt smap_direct_target; // when set, phase_smap_direct renders the sun here

	bool ssfx_cascades_enabled() const;
	u32 ssfx_cascade_prepare(u32 index); // creates or resizes the map; returns its size
	float ssfx_cascade_cull_margin(u32 index, float extent) const; // meters, 0 without a delay
	bool ssfx_cascade_reuse(u32 index, const sun::cascade& cascade, const Fvector& light_dir) const;
	void ssfx_cascade_store(u32 index, const sun::cascade& cascade, const Fvector& light_dir);
	ref_rt rt_smap_depth_minmax; //	is used for min/max sm
	//	TODO: DX10: CHeck if we need old-style SMAP
	//	IDirect3DSurface9*			rt_smap_ZB;		//

	// Screen Space Shaders Stuff
	ref_rt rt_ssfx;
	ref_rt rt_ssfx_temp;
	ref_rt rt_ssfx_temp2;
	ref_rt rt_ssfx_temp3;

	ref_rt rt_ssfx_accum;
	//ref_rt rt_ssfx_hud; // DEPRECATED
	ref_rt rt_ssfx_ssr;
	ref_rt rt_ssfx_water;
	bool ssfx_water_history = false; // rt_ssfx_water holds the last main-view frame
	ref_rt rt_ssfx_water_waves;
	ref_rt rt_ssfx_water_waves_tmp;
	ref_rt rt_ssfx_rain_ripples;
	ref_rt rt_ssfx_rain_ripples_sim[2];
	u32 ssfx_rain_ripples_current = 0; // Index of the simulation target that holds the latest state
	ref_rt rt_ssfx_pos_special;
	ref_rt rt_ssfx_white;
	ref_rt rt_ssfx_ao;
	ref_rt rt_ssfx_il;
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	ref_rt rt_ssfx_ao_hist;
	ref_rt rt_ssfx_il_hist;
	bool ssfx_ao_parity = false;
	bool ssfx_il_parity = false;
#endif

	ref_rt rt_ssfx_sss;
	ref_rt rt_ssfx_sss_ext;
	ref_rt rt_ssfx_sss_ext2;
	ref_rt rt_ssfx_sss_tmp;
	ref_rt rt_ssfx_bloom1;
	ref_rt rt_ssfx_bloom_emissive;
	ref_rt rt_ssfx_bloom_lens;
	ref_rt rt_ssfx_rain;
	ref_rt rt_ssfx_volumetric;
	ref_rt rt_ssfx_volumetric_tmp;

	ref_rt rt_ssfx_bloom_tmp2;
	ref_rt rt_ssfx_bloom_tmp4;
	ref_rt rt_ssfx_bloom_tmp8;
	ref_rt rt_ssfx_bloom_tmp16;
	ref_rt rt_ssfx_bloom_tmp32;
	ref_rt rt_ssfx_bloom_tmp64;

	ref_rt rt_ssfx_bloom_tmp32_2;
	ref_rt rt_ssfx_bloom_tmp16_2;
	ref_rt rt_ssfx_bloom_tmp8_2;
	ref_rt rt_ssfx_bloom_tmp4_2;

	ref_rt rt_ssfx_taa;
	ref_rt rt_ssfx_prev_frame;
	ref_rt rt_ssfx_motion_vectors;

	ref_rt rt_ssfx_prevPos;

	ref_shader s_ssfx_water;
	ref_shader s_ssfx_water_blur;
	ref_shader s_ssfx_rain_ripples;
	ref_shader s_ssfx_pos_special;
	ref_shader s_ssfx_water_ssr;
	ref_shader s_ssfx_ao;
	//ref_shader s_ssfx_hud[5]; // SSS23: DEPRECATED

	Fmatrix Matrix_previous, Matrix_current;
	//Fmatrix Matrix_HUD_previous, Matrix_HUD_current;
	Fvector3 Position_previous;
	//bool RVelocity;

	ref_rt rt_tempzb; // Redotix99: for 3D Shader Based Scopes

	ref_shader s_ssfx_dumb;

	//	Igor: for async screenshots
	ID3DTexture2D* t_ss_async; //32bit		(r,g,b,a) is situated in the system memory

	// Textures
	ID3DTexture3D* t_material_surf;
	ref_texture t_material;

	ID3DTexture2D* t_noise_surf [TEX_jitter_count];
	ref_texture t_noise [TEX_jitter_count];
	ID3DTexture2D* t_noise_surf_mipped;
	ref_texture t_noise_mipped;
private:
	// OCCq

	ref_shader s_occq;
	ref_shader s_sunshafts;
	// SSAO
	ref_rt rt_ssao_temp;
	ref_rt rt_half_depth;
	ref_shader s_ssao;
	ref_shader s_ssao_msaa[8];
	ref_shader s_hdao_cs;
	ref_shader s_hdao_cs_msaa;



	// Accum
	ref_shader s_accum_mask;
	ref_shader s_accum_direct;
	ref_shader s_accum_direct_volumetric;
	ref_shader s_accum_direct_volumetric_minmax;
	ref_shader s_accum_point;
	ref_shader s_accum_spot;
	ref_shader s_accum_reflected;
	ref_shader s_accum_volume;
	ref_shader s_blur;
	ref_shader s_dof;
	ref_shader s_pp_bloom;
	ref_shader s_gasmask_drops;
	ref_shader s_gasmask_dudv;
	ref_shader s_nightvision;
	ref_shader s_fakescope; //crookr
	ref_shader s_heatvision; //--DSR-- HeatVision
	ref_shader s_smaa;

	ref_shader s_lut;
	//	generate min/max
	ref_shader s_create_minmax_sm;

	//	DX10 Rain
	ref_shader s_rain;

	ref_shader s_rain_msaa[8]; // up to 8 shaders for DX10.0 support
	ref_shader s_accum_direct_volumetric_msaa[8];
	ref_shader s_accum_mask_msaa[8];
	ref_shader s_accum_direct_msaa[8];
	ref_shader s_mark_msaa_edges;
	ref_shader s_accum_point_msaa[8];
	ref_shader s_accum_spot_msaa[8];
	ref_shader s_accum_reflected_msaa[8];
	ref_shader s_accum_volume_msaa[8];

	// Screen Space Shaders Stuff
	ref_shader s_ssfx_fog_scattering;
	ref_shader s_ssfx_motion_blur;
	ref_shader s_ssfx_taa;
	ref_shader s_ssfx_rain;
	ref_shader s_ssfx_bloom;
	ref_shader s_ssfx_bloom_lens;
	ref_shader s_ssfx_bloom_upsample;
	ref_shader s_ssfx_bloom_downsample;
	ref_shader s_ssfx_sss_ext;
	ref_shader s_ssfx_sss;

	ref_shader s_ssfx_ssr;
	ref_shader s_ssfx_volumetric_blur;

	ref_geom g_accum_point;
	ref_geom g_accum_spot;
	ref_geom g_accum_omnipart;
	ref_geom g_accum_volumetric;

	ID3DVertexBuffer* g_accum_point_vb;
	ID3DIndexBuffer* g_accum_point_ib;

	ID3DVertexBuffer* g_accum_omnip_vb;
	ID3DIndexBuffer* g_accum_omnip_ib;

	ID3DVertexBuffer* g_accum_spot_vb;
	ID3DIndexBuffer* g_accum_spot_ib;

	ID3DVertexBuffer* g_accum_volumetric_vb;
	ID3DIndexBuffer* g_accum_volumetric_ib;

	// Bloom
	ref_geom g_bloom_build;
	ref_geom g_bloom_filter;
	ref_shader s_bloom_dbg_1;
	ref_shader s_bloom_dbg_2;
	ref_shader s_bloom;
	ref_shader s_bloom_msaa;
	float f_bloom_factor;

	// HDR10
	ref_shader s_hdr10_bloom_downsample;
	ref_shader s_hdr10_bloom_blur;
	ref_shader s_hdr10_bloom_upsample;
	
	ref_shader s_hdr10_lens_flare_downsample;
	ref_shader s_hdr10_lens_flare_fgen;
	ref_shader s_hdr10_lens_flare_blur;
	ref_shader s_hdr10_lens_flare_upsample;
#ifdef __APPLE__
	ref_shader s_temporal_motion;
	ref_shader s_temporal_hud;
	ref_shader s_temporal_output_aux;
	ref_shader s_temporal_distort;
	ref_shader s_temporal_sharpen;
	ref_shader s_temporal_reactive;
	ref_shader s_temporal_fog_holdout;
	ref_shader s_temporal_world_composite;
	ref_shader s_temporal_world_motion;
	ref_shader s_temporal_distort_composite;
	ref_shader s_temporal_scope_blur;
	ref_shader s_temporal_late_mask;
	ref_shader s_temporal_p11_exclude;
#endif

	// Luminance
	ref_shader s_luminance;
	float f_luminance_adapt;

	// Combine
	ref_geom g_KD;
	ref_geom g_combine;
	ref_geom g_combine_VP; // xy=p,zw=tc
	ref_geom g_combine_2UV;
	ref_geom g_combine_cuboid;
	ref_geom g_aa_blur;
	ref_geom g_aa_AA;
	ref_shader s_combine_dbg_0;
	ref_shader s_combine_dbg_1;
	ref_shader s_combine_dbg_Accumulator;
	ref_shader s_combine;
	ref_shader s_combine_msaa[8];
	ref_shader s_combine_volumetric;
public:
	ref_shader s_postprocess;
	ref_shader s_postprocess_msaa;
	ref_geom g_postprocess;
	ref_shader s_menu;
	ref_geom g_menu;
	ref_shader s_ui_icons[6];
	ref_shader s_ui_3d_icons_postprocess;
private:
	float im_noise_time;
	u32 im_noise_shift_w;
	u32 im_noise_shift_h;

	float param_blur;
	float param_gray;
	float param_duality_h;
	float param_duality_v;
	float param_noise;
	float param_noise_scale;
	float param_noise_fps;
	u32 param_color_base;
	u32 param_color_gray;
	Fvector param_color_add;

	//	Color mapping
	float param_color_map_influence;
	float param_color_map_interpolate;
	ColorMapManager color_map_manager;

	//	Igor: used for volumetric lights
	bool m_bHasActiveVolumetric;
	bool m_bHasActiveVolumetric_spot;
public:
	CRenderTarget();
	~CRenderTarget();
	void accum_point_geom_create();
	void accum_point_geom_destroy();
	void accum_omnip_geom_create();
	void accum_omnip_geom_destroy();
	void accum_spot_geom_create();
	void accum_spot_geom_destroy();
	//	Igor: used for volumetric lights
	void accum_volumetric_geom_create();
	void accum_volumetric_geom_destroy();

	void u_stencil_optimize(eStencilOptimizeMode eSOM = SO_Light);
	void u_compute_texgen_screen(Fmatrix& dest);
	void u_compute_texgen_jitter(Fmatrix& dest);
	void u_setrt(const ref_rt& _1, const ref_rt& _2, const ref_rt& _3, const ref_rt& _4, ID3DDepthStencilView* zb);
	void u_setrt(const ref_rt& _1, const ref_rt& _2, const ref_rt& _3, ID3DDepthStencilView* zb);
	void u_setrt(const ref_rt& _1, const ref_rt& _2, ID3DDepthStencilView* zb);
	void u_setrt(u32 W, u32 H, ID3DRenderTargetView* _1, ID3DRenderTargetView* _2, ID3DRenderTargetView* _3,
	             ID3DDepthStencilView* zb);
	void u_setrt(u32 W, u32 H, ID3DRenderTargetView* _1, ID3DRenderTargetView* _2, ID3DRenderTargetView* _3,
	             ID3DRenderTargetView* _4, ID3DDepthStencilView* zb);
	void u_calc_tc_noise(Fvector2& p0, Fvector2& p1);
	void u_calc_tc_duality_ss(Fvector2& r0, Fvector2& r1, Fvector2& l0, Fvector2& l1, u32 tex_w = 0, u32 tex_h = 0,
	                          bool force_unblurred = false);
	BOOL u_need_PP();
	bool u_need_CM();
	BOOL u_DBT_enable(float zMin, float zMax);
	void u_DBT_disable();
	#ifdef __APPLE__
	bool phase_sunshafts(bool extract_only = false);
#else
	void phase_sunshafts();
#endif
	void phase_blur();
	void phase_pp_bloom();
	void phase_dof();
	void phase_gasmask_drops();
	void phase_gasmask_dudv();
	void phase_nightvision();
	void phase_fakescope(); //crookr
	void phase_heatvision(); //--DSR-- HeatVision
	void phase_3DSSReticle(); // Redotix99: for 3D Shader Based Scopes
	void phase_lut();
	void phase_smaa();
	void phase_scene_prepare();
	void phase_scene_begin();
	void phase_scene_end();
	void phase_occq();
	void phase_ssao();
	void phase_hdao();
	void phase_downsamp();
	void phase_wallmarks();
	void phase_smap_direct(light* L, u32 sub_phase);
	void phase_smap_direct_tsh(light* L, u32 sub_phase);
	void phase_smap_spot_clear();
	void phase_smap_spot(light* L);
	void phase_smap_spot_tsh(light* L);
	void phase_accumulator();
	void phase_vol_accumulator();
	void shadow_direct(light* L, u32 dls_phase);

	// SSS Stuff
	void phase_ssfx_taa();
	void phase_ssfx_motion_blur();
	void phase_ssfx_fog_scattering();
	void phase_ssfx_rain(); // Bloom PP
	void phase_ssfx_bloom(); // Bloom PP
	void phase_ssfx_sss(); // SSS
	void phase_ssfx_sss_ext(light_Package& LP); // SSS Spot lights

	void phase_ssfx_ssr(); // SSR Phase
	void phase_ssfx_volumetric_blur(); // Volumetric Blur
	void phase_ssfx_water_blur(); // Water Blur
	void phase_ssfx_water_waves(); // Water Waves
	void phase_ssfx_rain_ripples(); // SSS24 rain ripples
	void phase_ssfx_pos_special(); // SSS24 s_pos_special
	void phase_ssfx_ao(); // AO
	void phase_ssfx_il(); // IL
	void set_viewport_size(ID3DDeviceContext* dev, float w, float h);

	// HDR10
	void phase_hdr10_bloom(const ref_rt* source = nullptr, const ref_rt* filtered = nullptr, const ref_rt* destination = nullptr);
	void phase_hdr10_lens_flare(const ref_rt* source = nullptr, const ref_rt* filtered = nullptr, const ref_rt* destination = nullptr);

	//	Generates min/max sm
	void create_minmax_SM();

	void phase_rain();
	void draw_rain(light& RainSetup);

	void mark_msaa_edges();

	bool need_to_render_sunshafts();
	bool use_minmax_sm_this_frame();

	BOOL enable_scissor(light* L); // true if intersects near plane
	void enable_dbt_bounds(light* L);

	void disable_aniso();

	void draw_volume(light* L);
	void accum_direct(u32 sub_phase);
	void accum_direct_cascade(u32 sub_phase, Fmatrix& xform, Fmatrix& xform_prev, float fBias);
	void accum_direct_f(u32 sub_phase);
	void accum_direct_lum();
	void accum_direct_blend();
	void accum_direct_volumetric(u32 sub_phase, const u32 Offset, const Fmatrix& mShadow);
	void accum_point(light* L);
	void accum_spot(light* L);
	void accum_reflected(light* L);
	//	Igor: for volumetric lights
	void accum_volumetric(light* L);
	void accum_volumetric_lv(light* L);
	void phase_bloom();
	void phase_luminance();
	void phase_combine();
	void phase_combine_volumetric();
	void phase_ui_3d_icons_postprocess();
	void phase_pp(const ref_rt* image = nullptr);

	virtual void set_blur(float f) { param_blur = f; }
	virtual void set_gray(float f) { param_gray = f; }
	virtual void set_duality_h(float f) { param_duality_h = _abs(f); }
	virtual void set_duality_v(float f) { param_duality_v = _abs(f); }
	virtual void set_noise(float f) { param_noise = f; }
	virtual void set_noise_scale(float f) { param_noise_scale = f; }
	virtual void set_noise_fps(float f) { param_noise_fps = _abs(f) + EPS_S; }
	virtual void set_color_base(u32 f) { param_color_base = f; }
	virtual void set_color_gray(u32 f) { param_color_gray = f; }
	virtual void set_color_add(const Fvector& f) { param_color_add = f; }

	virtual u32 get_width() { return dwWidth; }
	virtual u32 get_height() { return dwHeight; }
	virtual u32 get_scene_width() override { return dwSceneWidth ? dwSceneWidth : dwWidth; }
	virtual u32 get_scene_height() override { return dwSceneHeight ? dwSceneHeight : dwHeight; }
	u32 get_post_width() const
	{
#ifdef __APPLE__
		if (temporal.outputPost) return Device.dwWidth;
#endif
		return dwSceneWidth ? dwSceneWidth : dwWidth;
	}
	u32 get_post_height() const
	{
#ifdef __APPLE__
		if (temporal.outputPost) return Device.dwHeight;
#endif
		return dwSceneHeight ? dwSceneHeight : dwHeight;
	}
	u32 get_post_pyramid_width() const { return get_post_width(); }
	u32 get_post_pyramid_height() const { return get_post_height(); }
	virtual bool use_scene_screen_res() override;
	// UI geometry drawn into an intermediate (scene-sized) target keeps output-space pixel coordinates.
	void set_ui_output_space(bool v) { m_ui_output_space = v; }
	ID3DDepthStencilView* get_scene_zb();

	virtual void set_cm_imfluence(float f) { param_color_map_influence = f; }
	virtual void set_cm_interpolate(float f) { param_color_map_interpolate = f; }

	virtual void set_cm_textures(const shared_str& tex0, const shared_str& tex1)
	{
		color_map_manager.SetTextures(tex0, tex1);
	}

	//	Need to reset stencil only when marker overflows.
	//	Don't clear when render for the first time
	void reset_light_marker(bool bResetStencil = false);
	void increment_light_marker();

	void DoAsyncScreenshot();

#ifdef DEBUG
	IC void						dbg_addline				(Fvector& P0, Fvector& P1, u32 c)					{
		dbg_lines.push_back		(dbg_line_t());
		dbg_lines.back().P0		= P0;
		dbg_lines.back().P1		= P1;
		dbg_lines.back().color	= c;
	}
	IC void						dbg_addplane			(Fplane& P0,  u32 c)								{
		dbg_planes.push_back(P0);
	}
#else
	IC void dbg_addline(Fvector& P0, Fvector& P1, u32 c)
	{
	}

	IC void dbg_addplane(Fplane& P0, u32 c)
	{
	}
#endif
};
