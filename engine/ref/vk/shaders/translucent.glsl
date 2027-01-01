#ifndef TRANSLUCENT_GLSL_INCLUDED
#define TRANSLUCENT_GLSL_INCLUDED

// Eyetek: refraction and reflection helpers for glass and water.

const float kIorWater = 1.33;
const float kIorGlass = 1.5;
const float kF0Water = .02;
const float kF0Glass = .04;

// Panes thicker than this are treated as if they had no back face
const float kMaxGlassThickness = 64.;

// Sum of a few travelling sine waves. Returns the gradient of the height field, so the normal is exact.
// Waves that are finer than what a pixel covers (footprint) are faded out, they would only be seen as noise.
vec2 waterWaveGradient(vec2 p, float time, float footprint) {
	const vec4 waves[5] = vec4[5]( // xy: direction * frequency, z: angular speed, w: slope
		vec4( .080,  .031, 1.10, .020),
		vec4(-.047,  .109, 1.47, .018),
		vec4( .170, -.121, 2.05, .014),
		vec4(-.260, -.205, 2.90, .010),
		vec4( .110,  .410, 3.60, .008)
	);
	vec2 gradient = vec2(0.);
	for (int i = 0; i < 5; ++i) {
		const float phase_step = length(waves[i].xy) * footprint;
		gradient += normalize(waves[i].xy) * waves[i].w * exp(-phase_step * phase_step) * cos(dot(waves[i].xy, p) + waves[i].z * time);
	}
	return gradient;
}

// Horizontal water gets ripples, vertical sides stay flat
vec3 waterNormal(vec3 pos, vec3 geometry_normal, float time, float footprint) {
	if (abs(geometry_normal.z) < .7)
		return geometry_normal;
	const vec2 g = waterWaveGradient(pos.xy, time, footprint);
	return normalize(vec3(-g, 1.)) * sign(geometry_normal.z);
}

float fresnelDielectric(float cos_theta, float f0) {
	return f0 + (1. - f0) * pow(clamp(1. - cos_theta, 0., 1.), 5.);
}

// Legacy blending is composited in sRGB-gamma space, attenuation is linear
vec3 linearAttenuationToSrgb(vec3 a) { return pow(clamp(a, 0., 1.), vec3(1. / 2.2)); }

#endif
