#pragma once
#include "xash3d_types.h"

struct vk_combuf_s;
struct r_vk_image_s;

// AMD FidelityFX Super Resolution 3.1, lives in a separate optional library
qboolean R_FsrInit( void );
void R_FsrShutdown( void );

qboolean R_FsrIsAvailable( void );

// Offset of this frame's samples in pixels
void R_FsrGetJitter( unsigned frame, int width, int out_width, float out_jitter[2] );

typedef struct {
	struct vk_combuf_s *combuf;
	struct r_vk_image_s *color, *depth, *motion, *reactive, *composition;
	struct r_vk_image_s *output;
	int width, height;
	int out_width, out_height;
	float jitter[2];
	float frame_time; // seconds
	float fov_y; // radians
	float sharpness;
	qboolean reset;
} r_fsr_dispatch_t;

qboolean R_FsrDispatch( const r_fsr_dispatch_t *args );
