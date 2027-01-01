// One direction of a blur that doesn't cross edges of objects
#define GLSL
#include "ray_interop.h"
#undef GLSL

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform UBO { UniformBuffer ubo; } ubo;
layout(set = 0, binding = 1, rgba16f) uniform readonly image2D IN_COLOR;
layout(set = 0, binding = 2, rgba16f) uniform writeonly image2D OUT_COLOR;
layout(set = 0, binding = 3, rgba32f) uniform readonly image2D position_t;

#include "volumetric_common.glsl"

void main() {
	const ivec2 res = ubo.ubo.res / VOLUMETRIC_SCALE;
	const ivec2 pix = ivec2(gl_GlobalInvocationID);
	if (any(greaterThanEqual(pix, res)))
		return;

	if (ubo.ubo.volumetric <= 0.) {
		imageStore(OUT_COLOR, pix, vec4(0.));
		return;
	}

	const float center = volumetricDistance(imageLoad(position_t, pix * VOLUMETRIC_SCALE).w);
	vec3 sum = vec3(0.);
	float total = 0.;
	for (int i = -RADIUS; i <= RADIUS; ++i) {
		const ivec2 p = pix + DIRECTION * i;
		if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, res)))
			continue;
		const float t = volumetricDistance(imageLoad(position_t, p * VOLUMETRIC_SCALE).w);
		const float w = exp(-float(i * i) * (2. / float(RADIUS * RADIUS)) - abs(t - center) / (center * .1 + 1.));
		sum += imageLoad(IN_COLOR, p).rgb * w;
		total += w;
	}
	imageStore(OUT_COLOR, pix, vec4(sum / total, 0.));
}
