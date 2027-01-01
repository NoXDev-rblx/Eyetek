#ifndef DN_COMMON_GLSL_INCLUDED
#define DN_COMMON_GLSL_INCLUDED
// Eyetek: shared parts of the variance guided temporal + spatial denoiser.
// 1. dn_temporal: accumulates lighting over time, estimates how noisy every pixel still is
// 2. dn_atrous1..4: blurs only as much as that noise requires
// Everything operates on lighting without surface colors, so that textures stay sharp.

#include "debug.glsl"
#include "utils.glsl"
#include "color_spaces.glsl"

// Specular color of the surface. Rougher surfaces have weaker reflections at grazing angles
vec3 dnSpecularColor(vec3 base_color, float metalness, float roughness, float ndotv) {
	const float kDielectric = .04;
	const float dielectric = kDielectric + max(0., 1. - roughness - kDielectric) * pow(1. - ndotv, 5.);
	return max(mix(vec3(dielectric), base_color, metalness), vec3(.01));
}

float dnLuma(vec3 c) { return dot(c, vec3(.2126, .7152, .0722)); }

vec3 dnSanitize(vec3 c) { return IS_INVALIDV(c) ? vec3(0.) : max(c, vec3(0.)); }

#endif
