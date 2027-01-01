#pragma once

#include "xash3d_types.h"

typedef struct {
	int mode; // FOG_MODE_*
	float color[3]; // linear
	float density;
	float start, end;
	qboolean skybox; // is the sky behind the fog too
	float dust; // how much light the clear air scatters, per unit of distance
} r_fog_t;

// Reads settings of this map from fog.lst
void R_FogNewMap( const char *map_name );

// The same after the file has changed, keeps what the game has set
void R_FogReload( const char *map_name );

// What's in front of the camera now
r_fog_t R_FogGetCurrent( void );

// TriAPI
void R_TriFog( float color[3], float start, float end, int on );
void R_TriFogParams( float density, int skybox );
