#include "vk_picture.h"
#include "vk_common.h"
#include "vk_cvar.h"
#include "vk_fog.h"
#include "vk_logs.h"

#include "xash3d_mathlib.h"
#include "crtlib.h"

#include <stddef.h>
#include <stdio.h>

#define LOG_MODULE rt

#define PICTURE_FILE "picture.txt"
#define FOG_FILE "fog.lst"

#define FIELDS(X) \
	X(auto_exposure, 1, 0.f, 1.f) \
	X(exposure, 1, 0.f, 20.f) \
	X(exposure_min, 1, .01f, 100.f) \
	X(exposure_max, 1, .01f, 100.f) \
	X(bloom, 1, 0.f, 1.f) \
	X(vignette, 1, 0.f, 1.f) \
	X(grain, 1, 0.f, 1.f) \
	X(shadows, 1, 0.f, 1.f) \
	X(beams, 1, 0.f, 20.f) \
	X(dust, 1, 0.f, 100.f) \
	X(contrast, 1, 0.f, 3.f) \
	X(saturation, 1, 0.f, 3.f) \
	X(temperature, 1, -1.f, 1.f) \
	X(lens, 1, 0.f, 1.f) \
	X(tint, 3, 0.f, 255.f) \
	X(shadow_tint, 3, 0.f, 255.f)

static const struct {
	const char *name;
	int offset, count;
	float min, max;
} g_fields[] = {
#define X(name_, count_, min_, max_) { #name_, offsetof(r_picture_t, name_) / sizeof(float), count_, min_, max_ },
	FIELDS(X)
#undef X
};

static struct {
	char map[64];
	float values[sizeof(r_picture_t) / sizeof(float)];
	qboolean set[COUNTOF(g_fields)];
	r_picture_t current;

	int picture_time, fog_time;
	double next_check;
} g_picture;

static void parseLine( const char *line, qboolean *section_active, int number ) {
	char key[64], value[64];
	float v[3] = {0};
	const int n = sscanf(line, "%63s", key);
	if (n < 1 || !Q_strncmp(key, "//", 2))
		return;

	if (!Q_stricmp(key, "map")) {
		if (sscanf(line, "%*s %63s", value) != 1) {
			WARN(PICTURE_FILE ", line %d: map needs a name", number);
			return;
		}
		*section_active = !Q_stricmp(value, "default") || !Q_stricmp(value, g_picture.map);
		return;
	}

	for (int i = 0; i < COUNTOF(g_fields); ++i) {
		if (Q_stricmp(key, g_fields[i].name))
			continue;
		if (sscanf(line, "%*s %f %f %f", v, v + 1, v + 2) < g_fields[i].count) {
			WARN(PICTURE_FILE ", line %d: %s needs %d number(s)", number, key, g_fields[i].count);
			return;
		}
		if (!*section_active)
			return;
		for (int j = 0; j < g_fields[i].count; ++j)
			g_picture.values[g_fields[i].offset + j] = bound(g_fields[i].min, v[j], g_fields[i].max);
		g_picture.set[i] = true;
		return;
	}
	WARN(PICTURE_FILE ", line %d: \"%s\" is not known", number, key);
}

static void loadPicture( void ) {
	memset(g_picture.set, 0, sizeof(g_picture.set));
	g_picture.picture_time = gEngine.fsapi->FileTime( PICTURE_FILE, false );

	byte *const file = gEngine.fsapi->LoadFile( PICTURE_FILE, NULL, false );
	if (!file)
		return;

	// Lines before the first "map" are for all maps
	qboolean active = true;
	int number = 1;
	for (char *line = (char*)file; line && *line; ++number) {
		char *const end = Q_strchr(line, '\n');
		if (end)
			*end = '\0';
		parseLine(line, &active, number);
		line = end ? end + 1 : NULL;
	}

	Mem_Free(file);
}

void R_PictureNewMap( const char *map_name ) {
	const char *const name = Q_strnicmp(map_name, "maps/", 5) ? map_name : map_name + 5;
	Q_strncpy(g_picture.map, name, sizeof(g_picture.map));
	const int length = Q_strlen(g_picture.map);
	if (length > 4 && !Q_stricmp(g_picture.map + length - 4, ".bsp"))
		g_picture.map[length - 4] = '\0';

	loadPicture();
	g_picture.fog_time = gEngine.fsapi->FileTime( FOG_FILE, false );
}

const r_picture_t *R_PictureGetCurrent( void ) {
	r_picture_t *const p = &g_picture.current;

	if (picture_live->value) {
		const double now = gEngine.pfnTime();
		if (now >= g_picture.next_check || now < g_picture.next_check - 10.) {
			g_picture.next_check = now + .25;
			if (gEngine.fsapi->FileTime( PICTURE_FILE, false ) != g_picture.picture_time)
				loadPicture();

			const int fog_time = gEngine.fsapi->FileTime( FOG_FILE, false );
			if (fog_time != g_picture.fog_time) {
				g_picture.fog_time = fog_time;
				R_FogReload( g_picture.map );
			}
		}
	}

	*p = (r_picture_t) {
		.auto_exposure = rt_post_auto_exposure->value != 0,
		.exposure = rt_post_exposure->value,
		.exposure_min = rt_post_exposure_min->value,
		.exposure_max = rt_post_exposure_max->value,
		.bloom = rt_post_bloom->value,
		.vignette = rt_post_vignette->value,
		.grain = rt_post_grain->value,
		.shadows = rt_post_shadows->value,
		.beams = rt_volumetric->value,
		.dust = rt_volumetric_dust->value,
		.contrast = 1.f,
		.saturation = 1.f,
		.tint = { 255.f, 255.f, 255.f },
	};

	for (int i = 0; i < COUNTOF(g_fields); ++i) {
		if (g_picture.set[i])
			memcpy((float*)p + g_fields[i].offset, g_picture.values + g_fields[i].offset, sizeof(float) * g_fields[i].count);
	}

	// These cost frame rate, so the player can always turn them off
	if (rt_volumetric->value <= 0.f)
		p->beams = 0.f;
	return p;
}
