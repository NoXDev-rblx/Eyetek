#include "vk_fog.h"
#include "vk_picture.h"
#include "vk_common.h"
#include "vk_cvar.h"
#include "vk_logs.h"
#include "vk_textures.h"
#include "camera.h"
#include "shaders/ray_interop.h"

#include "xash3d_mathlib.h"
#include "crtlib.h"

#include <math.h>
#include <stdio.h>

#define LOG_MODULE rt

#define FOG_FILE "fog.lst"
#define DUST_SCALE 1e-4f

static struct {
	// Set by the game with TriAPI
	struct {
		qboolean on;
		float color[3];
		float start, end, density;
		qboolean skybox;
	} game;

	// Set by the author of the mod in fog.lst
	struct {
		float dust; // < 0 if not set
		float color[3];
		float density;
	} map;

	struct {
		qboolean inside;
		int contents;
		byte params[4];
	} water;
} g_fog = { .map.dust = -1.f };

static float toLinear( float c ) {
	c = bound(0.f, c, 1.f);
	return c <= .04045f ? c / 12.92f : powf((c + .055f) / 1.055f, 2.4f);
}

void R_FogNewMap( const char *map_name ) {
	memset(&g_fog, 0, sizeof(g_fog));
	R_FogReload( map_name );
}

void R_FogReload( const char *map_name ) {
	memset(&g_fog.map, 0, sizeof(g_fog.map));
	g_fog.map.dust = -1.f;

	byte *const file = gEngine.fsapi->LoadFile( FOG_FILE, NULL, false );
	if (!file)
		return;

	char name[64];
	Q_strncpy(name, map_name, sizeof(name));
	{
		const int length = Q_strlen(name);
		if (length > 4 && !Q_stricmp(name + length - 4, ".bsp"))
			name[length - 4] = '\0';
	}
	const char *const short_name = Q_strnicmp(name, "maps/", 5) ? name : name + 5;

	// The line of the map wins over "default", wherever they are
	qboolean found_map = false;
	for (const char *line = (const char*)file; line && *line; ) {
		char key[64];
		float dust = 0.f, r = 0.f, g = 0.f, b = 0.f, density = 0.f;
		const int n = sscanf(line, "%63s %f %f %f %f %f", key, &dust, &r, &g, &b, &density);
		if (n >= 1 && Q_strncmp(key, "//", 2)) {
			const qboolean is_map = !Q_stricmp(key, short_name);
			if (is_map || (!found_map && !Q_stricmp(key, "default"))) {
				if (n == 2 || n == 6) {
					found_map |= is_map;
					g_fog.map.dust = Q_max(0.f, dust);
					g_fog.map.color[0] = toLinear(r / 255.f);
					g_fog.map.color[1] = toLinear(g / 255.f);
					g_fog.map.color[2] = toLinear(b / 255.f);
					g_fog.map.density = Q_max(0.f, density) * DUST_SCALE;
				} else {
					WARN(FOG_FILE ": \"%s\" needs either dust, or dust red green blue density", key);
				}
			}
		}
		line = Q_strchr(line, '\n');
		if (line)
			++line;
	}

	Mem_Free(file);
}

void R_TriFog( float color[3], float start, float end, int on ) {
	g_fog.game.on = on && end > start;
	if (!g_fog.game.on)
		return;
	for (int i = 0; i < 3; ++i)
		g_fog.game.color[i] = toLinear(color[i] / 255.f);
	g_fog.game.start = start;
	g_fog.game.end = end;
	if (g_fog.game.density <= 0.f)
		g_fog.game.skybox = true;
}

void R_TriFogParams( float density, int skybox ) {
	g_fog.game.density = density;
	g_fog.game.skybox = skybox;
}

static qboolean isLiquid( int contents ) {
	return contents == CONTENTS_WATER || contents == CONTENTS_SLIME || contents == CONTENTS_LAVA;
}

static const vk_texture_t *findWaterTexture( const model_t *model, int contents ) {
	if (model == WORLDMODEL) {
		// The leaf of the camera might not touch the surface, so take any leaf with the same liquid, closest first
		const mleaf_t *best = NULL;
		float best_dist = 0.f;
		for (int i = 1; i <= model->numleafs; ++i) {
			const mleaf_t *const leaf = model->leafs + i;
			if (leaf->contents != contents)
				continue;
			qboolean has_surface = false;
			for (int j = 0; j < leaf->nummarksurfaces && !has_surface; ++j) {
				const msurface_t *const surf = leaf->firstmarksurface[j];
				has_surface = FBitSet(surf->flags, SURF_DRAWTURB) && surf->texinfo && surf->texinfo->texture;
			}
			if (!has_surface)
				continue;
			float dist = 0.f;
			for (int j = 0; j < 3; ++j) {
				const float d = Q_max(0.f, Q_max(leaf->minmaxs[j] - g_camera.vieworg[j], g_camera.vieworg[j] - leaf->minmaxs[j + 3]));
				dist += d * d;
			}
			if (!best || dist < best_dist) {
				best = leaf;
				best_dist = dist;
			}
		}
		for (int j = 0; best && j < best->nummarksurfaces; ++j) {
			const msurface_t *const surf = best->firstmarksurface[j];
			if (FBitSet(surf->flags, SURF_DRAWTURB) && surf->texinfo && surf->texinfo->texture)
				return R_TextureGetByIndex(surf->texinfo->texture->gl_texturenum);
		}
		return NULL;
	}

	for (int i = 0; i < model->nummodelsurfaces; ++i) {
		const msurface_t *const surf = model->surfaces + model->firstmodelsurface + i;
		if (FBitSet(surf->flags, SURF_DRAWTURB) && surf->texinfo && surf->texinfo->texture)
			return R_TextureGetByIndex(surf->texinfo->texture->gl_texturenum);
	}
	return NULL;
}

static qboolean updateWater( void ) {
	const model_t *const world = WORLDMODEL;
	if (!world || gEngine.EngineGetParm( PARM_WATER_LEVEL, 0 ) < 3) {
		g_fog.water.inside = false;
		return false;
	}

	const model_t *model = world;
	int contents = CONTENTS_EMPTY;
	const cl_entity_t *const ent = gEngine.CL_GetWaterEntity( g_camera.vieworg );
	if (ent && ent->model && ent->model->type == mod_brush && ent->curstate.skin < 0) {
		model = ent->model;
		contents = ent->curstate.skin;
	} else {
		const mleaf_t *const leaf = gEngine.Mod_PointInLeaf( g_camera.vieworg, world->nodes, (model_t*)world );
		if (leaf)
			contents = leaf->contents;
	}

	// The camera is out already, while the player is still considered to be under water
	if (!isLiquid(contents)) {
		g_fog.water.inside = false;
		return false;
	}

	// Only once after diving in
	if (!g_fog.water.inside || g_fog.water.contents != contents) {
		const vk_texture_t *const tex = findWaterTexture( model, contents );
		memset(g_fog.water.params, 0, sizeof(g_fog.water.params));
		if (tex)
			memcpy(g_fog.water.params, tex->fog_params, sizeof(g_fog.water.params));
		g_fog.water.inside = true;
		g_fog.water.contents = contents;
	}
	return g_fog.water.params[3] > 0;
}

r_fog_t R_FogGetCurrent( void ) {
	r_fog_t ret = {0};

	ret.dust = Q_max(0.f, R_PictureGetCurrent()->dust);
	if (g_fog.map.dust >= 0.f)
		ret.dust *= g_fog.map.dust;
	ret.dust *= DUST_SCALE;

	if (r_fog && !r_fog->value)
		return ret;

	if (updateWater()) {
		ret.mode = FOG_MODE_EXP;
		ret.density = g_fog.water.params[3] * .000025f; // same as in OpenGL
		ret.skybox = true;
		for (int i = 0; i < 3; ++i)
			ret.color[i] = toLinear(g_fog.water.params[i] / 255.f);
	} else if (g_fog.game.on) {
		ret.mode = g_fog.game.density > 0.f ? FOG_MODE_EXP2 : FOG_MODE_LINEAR;
		ret.density = g_fog.game.density;
		ret.start = g_fog.game.start;
		ret.end = g_fog.game.end;
		ret.skybox = g_fog.game.skybox;
		VectorCopy(g_fog.game.color, ret.color);
	} else if (g_fog.map.density > 0.f) {
		ret.mode = FOG_MODE_EXP;
		ret.density = g_fog.map.density;
		ret.skybox = true;
		VectorCopy(g_fog.map.color, ret.color);
	}
	return ret;
}
