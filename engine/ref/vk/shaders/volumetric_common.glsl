#ifndef VOLUMETRIC_COMMON_GLSL_INCLUDED
#define VOLUMETRIC_COMMON_GLSL_INCLUDED
// Eyetek: light beams in dusty air, and fog. Needs ubo to be declared.
// Dust only scatters light towards the camera. Fog set by the game, by fog.lst or by water also hides things behind it.

const int VOLUMETRIC_SCALE = 2;
const float kVolumetricFar = 2048.; // Beams further than this are not traced

float volumetricDistance(float t) {
	return t > 0. ? min(t, kVolumetricFar) : kVolumetricFar;
}

// How much of what is at this distance is still visible
float fogTransmittance(float t) {
	const float density = ubo.ubo.fog_color_density.w;
	switch (ubo.ubo.fog_mode) {
		case FOG_MODE_EXP: return exp(-t * density);
		case FOG_MODE_EXP2: return exp(-t * t * density * density);
		case FOG_MODE_LINEAR: return clamp((ubo.ubo.fog_end - t) / max(1e-3, ubo.ubo.fog_end - ubo.ubo.fog_start), 0., 1.);
	}
	return 1.;
}

// Light that the fog scatters at this distance, already dimmed by the fog in front of it. Is -d(transmittance)/dt
float fogScattering(float t) {
	const float density = ubo.ubo.fog_color_density.w;
	switch (ubo.ubo.fog_mode) {
		case FOG_MODE_EXP: return density * exp(-t * density);
		case FOG_MODE_EXP2: return 2. * t * density * density * exp(-t * t * density * density);
		case FOG_MODE_LINEAR: return t > ubo.ubo.fog_start && t < ubo.ubo.fog_end ? 1. / max(1e-3, ubo.ubo.fog_end - ubo.ubo.fog_start) : 0.;
	}
	return 0.;
}

#endif
