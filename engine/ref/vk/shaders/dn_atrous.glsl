// Edge-stopping blur, see dn_common.glsl
#include "dn_common.glsl"

#define GLSL
#include "ray_interop.h"
#undef GLSL

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform UBO { UniformBuffer ubo; } ubo;
layout(set = 0, binding = 1, rgba16f) uniform readonly image2D IN_DIFFUSE;
layout(set = 0, binding = 2, rgba16f) uniform readonly image2D IN_SPECULAR;
layout(set = 0, binding = 3, rgba16f) uniform writeonly image2D OUT_DIFFUSE;
layout(set = 0, binding = 4, rgba16f) uniform writeonly image2D OUT_SPECULAR;
layout(set = 0, binding = 5, rgba32f) uniform readonly image2D position_t;
layout(set = 0, binding = 6, rgba16f) uniform readonly image2D normals_gs;
layout(set = 0, binding = 7, rgba8) uniform readonly image2D material_rmxx;

void main() {
	const ivec2 res = ubo.ubo.res;
	const ivec2 pix = ivec2(gl_GlobalInvocationID);
	if (any(greaterThanEqual(pix, res)))
		return;

	const vec4 cd = imageLoad(IN_DIFFUSE, pix), cs = imageLoad(IN_SPECULAR, pix);
	const vec4 pos_t = imageLoad(position_t, pix);
	if (pos_t.w <= 0.) {
		imageStore(OUT_DIFFUSE, pix, cd);
		imageStore(OUT_SPECULAR, pix, cs);
		return;
	}

	const vec3 N = normalDecode(imageLoad(normals_gs, pix).zw);
	const float roughness = imageLoad(material_rmxx, pix).r;

	const float ld = dnLuma(cd.rgb), ls = dnLuma(cs.rgb);
	// Pixels that haven't met any light yet look noiseless, but their neighbors know better
	vec4 nd[9], ns[9];
	float vd = 0., vs = 0., vn = 0.;
	for (int i = 0; i < 9; ++i) {
		const ivec2 p = clamp(pix + (ivec2(i % 3, i / 3) - 1) * STEP, ivec2(0), res - 1);
		nd[i] = imageLoad(IN_DIFFUSE, p);
		ns[i] = imageLoad(IN_SPECULAR, p);
		const float k = i == 4 ? 2. : 1.;
		vd += max(nd[i].w, 0.) * k;
		vs += max(ns[i].w, 0.) * k;
		vn += k;
	}
	const float inv_phi_d = 1. / (4. * sqrt(vd / vn) + .01 * ld + 1e-4);
	const float inv_phi_s = 1. / (4. * sqrt(vs / vn) + .01 * ls + 1e-4);
	const float inv_plane = 1. / (pos_t.w * .003 + .1);
	// Mirror-like surfaces only tolerate small blur
	const float spread = clamp(roughness * 8. / float(STEP), 0., 1.);
	const float normal_power = mix(256., 32., roughness);

	vec4 sd = cd, ss = cs; // variance is accumulated with squared weights
	float wd = 1., ws = 1.;
	for (int y = -1; y <= 1; ++y)
		for (int x = -1; x <= 1; ++x) {
			if (x == 0 && y == 0)
				continue;
			const ivec2 p = pix + ivec2(x, y) * STEP;
			if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, res)))
				continue;
			const vec4 q = imageLoad(position_t, p);
			if (q.w <= 0.)
				continue;

			const float ndot = max(0., dot(N, normalDecode(imageLoad(normals_gs, p).zw)));
			const float kernel = (x == 0 || y == 0) ? .5 : .25;
			const float geometry = kernel * exp(-abs(dot(q.xyz - pos_t.xyz, N)) * inv_plane);

			const int i = (y + 1) * 3 + x + 1;
			const vec4 d = nd[i], s = ns[i];
			const float w_d = geometry * pow(ndot, 32.) * exp(-abs(dnLuma(d.rgb) - ld) * inv_phi_d);
			const float w_s = geometry * spread * pow(ndot, normal_power) * exp(-abs(dnLuma(s.rgb) - ls) * inv_phi_s);
			sd += vec4(d.rgb * w_d, d.w * w_d * w_d);
			ss += vec4(s.rgb * w_s, s.w * w_s * w_s);
			wd += w_d;
			ws += w_s;
		}

	imageStore(OUT_DIFFUSE, pix, sd / vec4(vec3(wd), wd * wd));
	imageStore(OUT_SPECULAR, pix, ss / vec4(vec3(ws), ws * ws));
}
