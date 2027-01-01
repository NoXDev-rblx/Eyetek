#pragma once

#include "xash3d_types.h"

// Look of the picture, chosen by the author of the mod in picture.txt.
// What the file doesn't mention comes from the settings of the player.
typedef struct {
	float auto_exposure, exposure, exposure_min, exposure_max;
	float bloom, vignette, grain, shadows;
	float beams, dust;
	float contrast, saturation, temperature, lens;
	float tint[3], shadow_tint[3];
} r_picture_t;

void R_PictureNewMap( const char *map_name );

// Also rereads the files when they change while picture_live is on
const r_picture_t *R_PictureGetCurrent( void );
