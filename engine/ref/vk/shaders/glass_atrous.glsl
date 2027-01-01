// Edge-stopping blur of what's reflected by glass and water
#include "dn_common.glsl"

#define GLSL
#include "ray_interop.h"
#undef GLSL

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform UBO { UniformBuffer ubo; } ubo;
layout(set = 0, binding = 1, rgba16f) uniform readonly image2D IN_COLOR; // w = variance
layout(set = 0, binding = 2, rgba16f) uniform writeonly image2D OUT_COLOR;
layout(set = 0, binding = 3, rgba32f) uniform readonly image2D glass_position;
layout(set = 0, binding = 4, rgba16f) uniform readonly image2D glass_normal;

void main() {
	const ivec2 res = ubo.ubo.res;
	const ivec2 pix = ivec2(gl_GlobalInvocationID);
	if (any(greaterThanEqual(pix, res)))
		return;

	const vec4 glass = imageLoad(glass_position, pix);
	if (glass.w <= 0.) {
		imageStore(OUT_COLOR, pix, vec4(0.));
		return;
	}

	const vec4 center = imageLoad(IN_COLOR, pix);
	const vec3 N = imageLoad(glass_normal, pix).xyz;
	const float lum = dnLuma(center.rgb);
	// Pixels that haven't met any light yet look noiseless, but their neighbors know better
	vec4 colors[9];
	float variance = 0.;
	for (int i = 0; i < 9; ++i) {
		colors[i] = imageLoad(IN_COLOR, clamp(pix + (ivec2(i % 3, i / 3) - 1) * STEP, ivec2(0), res - 1));
		variance += max(colors[i].w, 0.) * (i == 4 ? .2 : .1);
	}
	const float inv_phi = 1. / (4. * sqrt(variance) + .01 * lum + 1e-4);
	const float inv_plane = 1. / (glass.w * .005 + .25);

	vec4 sum = center;
	float total = 1.;
	for (int y = -1; y <= 1; ++y)
		for (int x = -1; x <= 1; ++x) {
			if (x == 0 && y == 0)
				continue;
			const ivec2 p = pix + ivec2(x, y) * STEP;
			if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, res)))
				continue;
			const vec4 q = imageLoad(glass_position, p);
			if (q.w <= 0.)
				continue;
			const vec4 c = colors[(y + 1) * 3 + x + 1];
			const float w = ((x == 0 || y == 0) ? .5 : .25)
				* exp(-abs(dot(q.xyz - glass.xyz, N)) * inv_plane)
				* pow(max(0., dot(N, imageLoad(glass_normal, p).xyz)), 64.)
				* exp(-abs(dnLuma(c.rgb) - lum) * inv_phi);
			sum += vec4(c.rgb * w, c.w * w * w);
			total += w;
		}

	imageStore(OUT_COLOR, pix, sum / vec4(vec3(total), total * total));
}
