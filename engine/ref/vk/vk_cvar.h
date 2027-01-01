#pragma once

#include "cvardef.h"

#include "xash3d_types.h" // required for ref_api.h
#include "const.h" // required for ref_api.h
#include "com_model.h" // required for ref_api.h
#include "ref_api.h"

// from engine/common/cvar.h
#define FCVAR_READ_ONLY		(1<<17)	// cannot be set by user at all, and can't be requested by CvarGetPointer from game dlls

#define CVAR_TO_BOOL( x )		((x) && ((x)->value != 0.0f) ? true : false )

void VK_LoadCvars( void );
void VK_LoadCvarsAfterInit( void );

#define DECLARE_CVAR(X) \
	X(cl_lightstyle_lerping) \
	X(r_dlight_virtual_radius) \
	X(r_lighting_modulate) \
	X(r_lightmap) \
	X(r_infotool) \
	X(vk_device_target_id) \
	X(vk_debug_log) \
	X(rt_capable) \
	X(rt_force_disable) \
	X(rt_enable) \
	X(rt_bounces) \
	X(rt_only_diffuse_gi) \
	X(rt_separated_reflection) \
	X(rt_denoise_gi_by_sh) \
	X(rt_disable_gi) \
	X(rt_spatial_reconstruction) \
	X(rt_post) \
	X(rt_post_auto_exposure) \
	X(rt_post_exposure) \
	X(rt_post_exposure_min) \
	X(rt_post_exposure_max) \
	X(rt_post_bloom) \
	X(rt_post_vignette) \
	X(rt_post_grain) \
	X(rt_post_fxaa) \
	X(rt_post_sharpness) \
	X(rt_scale) \
	X(rt_fsr) \
	X(rt_fsr_sharpness) \
	X(rt_max_megapixels) \
	X(rt_post_shadows) \
	X(rt_volumetric) \
	X(rt_volumetric_dust) \
	X(r_fog) \
	X(picture_live) \
	X(rt_default_materials) \

#define EXTERN_CVAR(cvar) extern cvar_t *cvar;
DECLARE_CVAR(EXTERN_CVAR)
#undef EXTERN_CVAR

DECLARE_ENGINE_SHARED_CVAR_LIST()
