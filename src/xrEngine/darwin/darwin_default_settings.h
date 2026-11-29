#pragma once

// Darwin graphics and threading defaults: the owner-tuned values applied once
// when darwin-user.ltx is first created. Each line replaces the same console
// command copied from user.ltx; binds, gameplay, sound and display tuning are
// left as the player set them. vid_mode is the render size (16:9 or 16:10).
namespace xr_config {
inline constexpr const char darwin_default_settings[] = R"ltx(vid_mode 1920x1080
d_upscale_mode temporal
d_temporal_preset quality
d_temporal_reactive (1,0,0.9,0)
d_temporal_sharpness 0.6
mt_bullets on
mt_calc_bones 1
mt_level_call 0
mt_particles on
mt_scheduler 1
mt_schedulerRT 0
mt_task_manager 0
mt_ui 0
mt_update_weapon_sounds 1
r1_detail_textures on
r1_dlights on
r1_dlights_clip 40.
r1_fog_luminance 1.
r1_glows_per_frame 16
r1_lmodel_lerp 0.1
r1_pps_u 0.
r1_pps_v 0.
r1_software_skinning 0
r1_ssa_lod_a 64.
r1_ssa_lod_b 48.
r2_aa off
r2_aa_break (0.800000, 0.100000, 0.000000)
r2_aa_kernel 0.5
r2_aa_weight (0.250000, 0.250000, 0.000000)
r2_allow_r1_lights off
r2_detail_bump off
r2_dof -1.000000,0.000000,800.000000
r2_dof_enable on
r2_dof_radius 0.25
r2_dof_sky 30.
r2_drops_control (0.000000, 0.000000, 0.000000)
r2_exp_donttest_shad off
r2_gi off
r2_gi_clip 0.001
r2_gi_depth 1
r2_gi_photons 16
r2_gi_refl 0.9
r2_gloss_factor 0.001
r2_gloss_min 0.5
r2_lights_details off
r2_ls_bloom_fast off
r2_ls_bloom_kernel_b 0.1
r2_ls_bloom_kernel_g 1.
r2_ls_bloom_kernel_scale 0.05
r2_ls_bloom_speed 100.
r2_ls_bloom_threshold 0.
r2_ls_depth_bias -0.00005
r2_ls_depth_scale 1.00001
r2_ls_dsm_kernel 0.7
r2_ls_psm_kernel 0.7
r2_ls_squality 1.
r2_ls_ssm_kernel 0.7
r2_mask_control (1.000000, 3.000000, 0.000000, 1.000000)
r2_mblur 0.
r2_mblur_enabled off
r2_mt on
r2_parallax_h 0.02
r2_qsync 0
r2_shadow_cascede_old off
r2_shadow_lod_min 0.02
r2_shadow_omnipart_vischeck 0
r2_slight_fade 0.5
r2_smaa off
r2_soft_particles off
r2_soft_water on
r2_ss_sunshafts_length 1.
r2_ss_sunshafts_radius 1.
r2_ssa_lod_a 64.
r2_ssa_lod_b 48.
r2_ssao st_opt_off
r2_ssao_blur off
r2_ssao_half_data off
r2_ssao_hbao off
r2_ssao_hdao off
r2_ssao_mode disabled
r2_ssao_opt_data off
r2_steep_parallax off
r2_sun on
r2_sun_depth_far_bias -0.00002
r2_sun_depth_far_scale 0.9999
r2_sun_depth_near_bias 0.00001
r2_sun_depth_near_scale 0.9999
r2_sun_details off
r2_sun_far 100.
r2_sun_focus on
r2_sun_lumscale 2.4
r2_sun_lumscale_amb 1.
r2_sun_lumscale_color (1.000000, 1.000000, 1.000000)
r2_sun_lumscale_hemi 1.05
r2_sun_near 20.
r2_sun_near_border 0.75
r2_sun_quality st_opt_medium
r2_sun_tsm on
r2_sun_tsm_bias -0.01
r2_sun_tsm_proj 0.3
r2_sunshafts_min 0.15
r2_sunshafts_mode screen_space
r2_sunshafts_quality st_opt_high
r2_sunshafts_value 0.7
r2_terrain_z_prepass off
r2_tnmp_a 0.15
r2_tnmp_b 0.5
r2_tnmp_c 0.1
r2_tnmp_d 0.2
r2_tnmp_e 0.2
r2_tnmp_exposure 0.16033
r2_tnmp_f 0.3
r2_tnmp_gamma 0.76667
r2_tnmp_onoff 0.
r2_tnmp_w 1.12
r2_tonemap on
r2_tonemap_adaptation 3.5
r2_tonemap_amount 1.
r2_tonemap_lowlum 0.45
r2_tonemap_middlegray 1.925
r2_volumetric_lights on
r2_wait_sleep 0
r2_water_reflections on
r2_zfill off
r2_zfill_depth 0.25
r3_dynamic_wet_surfaces on
r3_dynamic_wet_surfaces_far 30.
r3_dynamic_wet_surfaces_near 70.
r3_dynamic_wet_surfaces_sm_res 128
r3_minmax_sm off
r3_msaa st_opt_off
r3_msaa_alphatest st_opt_atest_msaa_dx10_1
r3_use_dx10_1 on
r3_volumetric_smoke off
r4_enable_tessellation off
r4_full_detail_distance_scale 0.5
r4_hdr10_bloom_blur_passes 20
r4_hdr10_bloom_blur_scale 1.
r4_hdr10_bloom_intensity 0.06
r4_hdr10_bloom_on 0
r4_hdr10_brightness 0.
r4_hdr10_colorspace 2
r4_hdr10_contrast 0.
r4_hdr10_contrast_middle_gray 0.5
r4_hdr10_exposure 0.8
r4_hdr10_flare_blur_passes 12
r4_hdr10_flare_blur_scale 1.
r4_hdr10_flare_center_falloff 1.1
r4_hdr10_flare_ghost_ca 3.
r4_hdr10_flare_ghost_dispersal 0.6
r4_hdr10_flare_ghost_intensity 0.04
r4_hdr10_flare_ghosts 1
r4_hdr10_flare_halo_ca 10.
r4_hdr10_flare_halo_intensity 0.04
r4_hdr10_flare_halo_scale 0.47
r4_hdr10_flare_lens_color (1.000000, 0.700000, 1.000000)
r4_hdr10_flare_on 0
r4_hdr10_flare_power 0.04
r4_hdr10_flare_threshold 0.
r4_hdr10_gamma 1.1
r4_hdr10_on 0
r4_hdr10_pda_intensity 1.
r4_hdr10_saturation 0.1
r4_hdr10_sun_dawn_begin 4.5
r4_hdr10_sun_dawn_end 6.
r4_hdr10_sun_dusk_begin 18.5
r4_hdr10_sun_dusk_end 21.
r4_hdr10_sun_inner_radius 0.2
r4_hdr10_sun_intensity 80.
r4_hdr10_sun_on 0
r4_hdr10_sun_outer_radius 0.4
r4_hdr10_tonemap_mode 1
r4_hdr10_tonemapper 0
r4_hdr10_ui_nits 400.
r4_hdr10_ui_saturation 0.5
r4_hdr10_whitepoint_nits 400.
r4_wireframe off
r__3Dfakescope 1
r__actor_shadow on
r__actor_shadow_in_demo_record 1
r__blood_decals_on_objects 0
r__bloom_thresh (0.700000, 0.800000, 0.900000, 0.000000)
r__bloom_weight (0.330000, 0.330000, 0.330000, 0.000000)
r__clear_models_on_unload off
r__clear_resources_on_unload off
r__color_grading (0.100000, 0.100000, 0.100000)
r__detail_density 0.35
r__detail_height 0.7
r__detail_radius 150
r__dtex_range 50.
r__enable_grass_shadow off
r__exposure 1.
r__fakescope 0
r__fast_details_update off
r__framelimit 0
r__gamma 1.
r__geometry_lod 1.5
r__heatvision 0
r__hom_dynamic off
r__lens_flares on
r__nightvision 0
r__no_ram_textures on
r__no_scale_on_fade off
r__occq_debug 0
r__optimize_calculate_bones 1
r__optimize_dynamic_geom 1
r__optimize_shadow_geom on
r__optimize_static_geom 1
r__optimize_torch 1
r__portal_traverse_stats 0
r__rain_exp 1.
r__rain_k 99.
r__saturation 1.
r__ssa_discard 7.
r__ssa_discard_exp 0.5
r__ssa_discard_fade_k 4.
r__supersample 1
r__tex_evict_age_frames 1800
r__tex_evict_age_sec 60
r__tex_evict_batch_size 200
r__tex_evict_enabled 1
r__tex_evict_interval 600
r__tf_aniso 16
r__tf_mipbias 0.
r__use_precompiled_shaders on
r__wallmark_ttl 50.
r_particles_real_dt 0
r_screenshot_mode png
r_wallmarks_dynamic 1
r_wallmarks_ssa_k 0.5
r_wallmarks_static 1
rs_skeleton_update 32
rs_v_sync on
rs_vis_distance 1.
scope_2dtexactive 0
scope_blur_inner 0.2
scope_blur_outer 1.
scope_brightness 1.
scope_ca 0.0066
scope_factor 1.
scope_fog_interp 0.15
scope_fog_radius 1.25
scope_fog_sharp 4.
scope_fog_swayAim 0.66
scope_fog_swayMove 0.25
scope_fog_travel 0.25
scope_radius 0.
ssfx_ao (1.000000, 5.000000, 1.000000, 1.000000)
ssfx_ao_quality 8
ssfx_ao_setup1 (150.000000, 1.000000, 1.000000, 0.130000)
ssfx_blood_decals (0.600000, 0.600000, 0.000000, 0.000000)
ssfx_bloom_1 (3.500000, 3.000000, 0.000000, 0.600000)
ssfx_bloom_2 (1.700000, 1.350000, 1.200000, 0.800000)
ssfx_bloom_use_presets 1
ssfx_florafixes_1 (0.300000, 0.600000, 0.300000, 0.600000)
ssfx_florafixes_2 (0.700000, 0.000000, 0.000000, 0.000000)
ssfx_floravariation (0.000000, 0.000000, 0.000000, 0.000000)
ssfx_fog (20.000000, 1.400000, 0.030000, 0.000000)
ssfx_fog_scattering 0.6
ssfx_gloss_factor 0.336
ssfx_gloss_method 1
ssfx_gloss_minmax (0.350000, 0.760000, 0.000000)
ssfx_grass_interactive (1.000000, 8.000000, 2000.000000, 1.000000)
ssfx_grass_shadows (1.000000, 0.350000, 30.000000, 0.000000)
ssfx_hud_drops_1 (0.000000, 0.000000, 30.000000, 0.050000)
ssfx_hud_drops_2 (0.225000, 1.250000, 0.180000, 1.000000)
ssfx_hud_hemi 0.1
ssfx_il (6.666667, 1.250000, 0.600000, 5.000000)
ssfx_il_quality 32
ssfx_il_setup1 (150.000000, 1.000000, 0.600000, 0.000000)
ssfx_int_grass_params_1 (1.000000, 1.000000, 1.000000, 25.000000)
ssfx_int_grass_params_2 (1.000000, 5.000000, 0.300000, 2.000000)
ssfx_is_underground 0
ssfx_lightsetup_1 (1.000000, 0.300000, 0.000000, 0.000000)
ssfx_lut (1.000000, 0.000000, 0.000000, 0.000000)
ssfx_motionblur (4.000000, 0.000000, 0.000000, 0.000000)
ssfx_pom (16.000000, 12.000000, 0.035000, 0.500000)
ssfx_pom_refine 0
ssfx_rain_1 (2.000000, 0.060000, 1.000000, 2.000000)
ssfx_rain_2 (0.200000, 0.900000, 7.000000, 2.000000)
ssfx_rain_3 (0.100000, 0.300000, 0.000000, 0.000000)
ssfx_rain_drops_setup (3500.000000, 20.000000, 0.000000, 0.000000)
ssfx_shadow_bias (0.400000, 0.030000, 0.000000)
ssfx_shadow_cascades (20.000000, 60.000000, 160.000000)
ssfx_shadows (256.000000, 1536.000000, 0.000000)
ssfx_ssr (1.000000, 0.200000, 0.000000, 0.000000)
ssfx_ssr_2 (1.000000, 0.900000, 1.000000, 1.000000)
ssfx_ssr_quality 0
ssfx_sss (1.000000, 1.000000, 0.000000, 0.000000)
ssfx_sss_quality (12.000000, 4.000000, 1.000000, 1.000000)
ssfx_taa (1.000000, 0.500000, 0.000000, 0.000000)
ssfx_terrain_grass_align 1
ssfx_terrain_grass_slope 1.
ssfx_terrain_offset (-0.070000, -0.050000, 0.000000, -0.050000)
ssfx_terrain_pom (12.000000, 20.000000, 0.040000, 1.000000)
ssfx_terrain_pom_refine 1
ssfx_terrain_quality (8.000000, 0.000000, 0.000000, 0.000000)
ssfx_volumetric (1.000000, 0.320000, 4.000000, 1.000000)
ssfx_water (1.000000, 0.200000, 1.000000, 0.000000)
ssfx_water_quality (1.000000, 2.000000, 0.000000)
ssfx_water_setup1 (0.800000, 5.000000, 0.300000, 0.050000)
ssfx_water_setup2 (0.850000, 4.800000, 0.300000, 0.500000)
ssfx_wetness_multiplier (1.400000, 0.500000, 0.000000)
ssfx_wetsurfaces_1 (0.500000, 1.400000, 0.700000, 1.250000)
ssfx_wetsurfaces_2 (0.800000, 1.500000, 0.200000, 0.350000)
ssfx_wind_grass (9.700000, 1.500000, 1.600000, 0.500000)
ssfx_wind_trees (11.100000, 0.170000, 0.900000, 0.100000)
ssfx_wpn_dof_1 (0.150000, 0.400000, 0.000000, 0.000000)
ssfx_wpn_dof_2 0.
texture_lod 0
)ltx";
}
