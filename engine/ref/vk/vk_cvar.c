#include "vk_cvar.h"
#include "vk_common.h"
#include "vk_core.h"
#include "vk_logs.h"

#define NONEXTERN_CVAR(cvar) cvar_t *cvar;
DECLARE_CVAR(NONEXTERN_CVAR)
#undef NONEXTERN_CVAR

DEFINE_ENGINE_SHARED_CVAR_LIST()

static void setDebugLog( void ) {
	const int argc = gEngine.Cmd_Argc();
	const char *const modules = argc > 1 ? gEngine.Cmd_Argv(1) : "";
	gEngine.Cvar_Set("vk_debug_log_", modules);
	R_LogSetVerboseModules( modules );
}

void VK_LoadCvars( void )
{
#define gEngfuncs gEngine // ...
	RETRIEVE_ENGINE_SHARED_CVAR_LIST()

	r_dlight_virtual_radius = gEngine.Cvar_Get( "r_dlight_virtual_radius", "3", FCVAR_GLCONFIG, "increase dlight radius virtually by this amount" );
	r_lighting_modulate = gEngine.Cvar_Get( "r_lighting_modulate", "0.6", FCVAR_ARCHIVE, "lightstyles modulate scale" );
	cl_lightstyle_lerping = gEngine.pfnGetCvarPointer( "cl_lightstyle_lerping" );
	r_lightmap = gEngine.Cvar_Get( "r_lightmap", "0", FCVAR_CHEAT, "lightmap debugging tool" );
	r_infotool = gEngine.Cvar_Get( "r_infotool", "0", FCVAR_CHEAT, "DEBUG: print entity info under crosshair" );
	rt_force_disable = gEngine.Cvar_Get( "rt_force_disable", "0", FCVAR_GLCONFIG, "Force disable Ray Tracing" );
	vk_device_target_id = gEngine.Cvar_Get( "vk_device_target_id", "", FCVAR_GLCONFIG, "Selected video device id" );

	vk_debug_log = gEngine.Cvar_Get("vk_debug_log_", "", FCVAR_GLCONFIG | FCVAR_READ_ONLY, "");
	R_LogSetVerboseModules( vk_debug_log->string );

	gEngine.Cmd_AddCommand("vk_debug_log", setDebugLog, "Set modules to enable debug logs for");
}

void VK_LoadCvarsAfterInit( void )
{
	rt_capable = gEngine.Cvar_Get( "rt_capable", vk_core.rtx ? "1" : "0", FCVAR_READ_ONLY, "" );

	if (vk_core.rtx) {
		rt_enable = gEngine.Cvar_Get( "rt_enable", "1", FCVAR_GLCONFIG, "Enable or disable Ray Tracing mode" );
		rt_bounces = gEngine.Cvar_Get( "rt_bounces", "3", FCVAR_GLCONFIG, "Path tracing ray bounces" );
		rt_only_diffuse_gi = gEngine.Cvar_Get("rt_only_diffuse_gi", "", FCVAR_GLCONFIG, "Make global illumination only diffuse");
		rt_separated_reflection = gEngine.Cvar_Get("rt_separated_reflection", "1", FCVAR_GLCONFIG, "Add separated high quality reflection pass");
		rt_denoise_gi_by_sh = gEngine.Cvar_Get("rt_denoise_gi_by_sh", "1", FCVAR_GLCONFIG, "Denoise global illumination by spherical harmonics");
		rt_disable_gi = gEngine.Cvar_Get("rt_disable_gi", "", FCVAR_GLCONFIG, "Disable global illumination calculation");
		rt_spatial_reconstruction = gEngine.Cvar_Get("rt_spatial_reconstruction", "1", FCVAR_GLCONFIG, "Apply spatial reconstruction to specular");
		rt_post = gEngine.Cvar_Get( "rt_post", "1", FCVAR_GLCONFIG, "Enable post-processing: exposure, bloom, tone mapping, etc" );
		rt_post_auto_exposure = gEngine.Cvar_Get( "rt_post_auto_exposure", "1", FCVAR_GLCONFIG, "Adapt exposure to the scene brightness" );
		rt_post_exposure = gEngine.Cvar_Get( "rt_post_exposure", "1", FCVAR_GLCONFIG, "Exposure multiplier" );
		rt_post_exposure_min = gEngine.Cvar_Get( "rt_post_exposure_min", "0.5", FCVAR_GLCONFIG, "Minimum automatic exposure" );
		rt_post_exposure_max = gEngine.Cvar_Get( "rt_post_exposure_max", "8", FCVAR_GLCONFIG, "Maximum automatic exposure" );
		rt_post_bloom = gEngine.Cvar_Get( "rt_post_bloom", "0.06", FCVAR_GLCONFIG, "Bloom amount, 0..1" );
		rt_post_vignette = gEngine.Cvar_Get( "rt_post_vignette", "0.25", FCVAR_GLCONFIG, "Vignette amount, 0..1" );
		rt_post_grain = gEngine.Cvar_Get( "rt_post_grain", "0", FCVAR_GLCONFIG, "Film grain amount" );
		rt_post_sharpness = gEngine.Cvar_Get( "rt_post_sharpness", "0.4", FCVAR_GLCONFIG, "Sharpening after upscaling, 0..1. Only used without FSR when rt_scale is below 1" );
		rt_post_shadows = gEngine.Cvar_Get( "rt_post_shadows", "0.4", FCVAR_GLCONFIG, "How much dark areas are brightened, 0..1" );
		rt_scale = gEngine.Cvar_Get( "rt_scale", "0.75", FCVAR_GLCONFIG, "Internal resolution, 0.25..1. Lower is faster" );
		rt_fsr = gEngine.Cvar_Get( "rt_fsr", "1", FCVAR_GLCONFIG, "Upscale from the internal resolution with AMD FSR 3.1, sharper and smoother than the simple upscaler" );
		rt_fsr_sharpness = gEngine.Cvar_Get( "rt_fsr_sharpness", "0.4", FCVAR_GLCONFIG, "Sharpening done by FSR, 0..1" );
		rt_max_megapixels = gEngine.Cvar_Get( "rt_max_megapixels", "1.2", FCVAR_GLCONFIG, "Limit of internally rendered pixels, in millions, keeps large windows fast. 0 is no limit" );
		rt_post_fxaa = gEngine.Cvar_Get( "rt_post_fxaa", "1", FCVAR_GLCONFIG, "Enable FXAA anti-aliasing" );
		rt_volumetric = gEngine.Cvar_Get( "rt_volumetric", "1", FCVAR_GLCONFIG, "Brightness of light beams in dust and fog, 0 turns them off" );
		rt_volumetric_dust = gEngine.Cvar_Get( "rt_volumetric_dust", "3", FCVAR_GLCONFIG, "How dusty the air is, multiplied by dust from fog.lst" );
		r_fog = gEngine.Cvar_Get( "r_fog", "1", FCVAR_GLCONFIG, "Enable fog set by maps, by the game and by water" );
		picture_live = gEngine.Cvar_Get( "picture_live", "0", 0, "Reread picture.txt and fog.lst when they change, for making a mod" );
		rt_default_materials = gEngine.Cvar_Get( "rt_default_materials", "1", FCVAR_GLCONFIG, "Guess roughness and metalness of surfaces without PBR materials by their game sound type. Applied on map load" );
	} else {
		rt_enable = gEngine.Cvar_Get( "rt_enable", "0", FCVAR_READ_ONLY, "DISABLED: Ray tracing is not supported by your hardware/drivers" );
	}
}
