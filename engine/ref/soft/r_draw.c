/*
gl_draw.c - orthogonal drawing stuff
Copyright (C) 2010 Uncle Mike

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/

#include "r_local.h"

/*
=============
R_GetImageParms
=============
*/
void R_GetTextureParms( int *w, int *h, int texnum )
{
	image_t *glt = R_GetTexture( texnum );

	if( w )
		*w = glt->srcWidth;
	if( h )
		*h = glt->srcHeight;
}

// screen pixels are scrambled 565, these convert them so 2D can be blended without losing colors
static unsigned short r_pix_to_565[65536];
static pixel_t        r_565_to_pix[65536];

#define PIX_R( c ) (( c ) >> 11 )
#define PIX_G( c ) ((( c ) >> 5 ) & MASK( 6 ))
#define PIX_B( c ) (( c ) & MASK( 5 ))
#define PIX_PACK( r, g, b ) r_565_to_pix[( r ) << 11 | ( g ) << 5 | ( b )]

void R_Build2DBlendTables( void )
{
	for( uint i = 0; i < 65536; i++ )
	{
		uint r = PIX_R( i ), g = PIX_G( i ), b = PIX_B( i );
		uint major = ((( r >> 2 ) & MASK( 3 )) << 5 ) | ((( g >> 3 ) & MASK( 3 )) << 2 ) | (( b >> 3 ) & MASK( 2 ));
		// save minor GBRGBRGB
		uint minor = MOVE_BIT( r, 1, 5 ) | MOVE_BIT( r, 0, 2 ) | MOVE_BIT( g, 2, 7 ) | MOVE_BIT( g, 1, 4 ) | MOVE_BIT( g, 0, 1 ) | MOVE_BIT( b, 2, 6 ) | MOVE_BIT( b, 1, 3 ) | MOVE_BIT( b, 0, 0 );
		pixel_t pix = major << 8 | minor;

		r_565_to_pix[i] = pix;
		r_pix_to_565[pix] = i;
	}
}

static inline pixel_t R_Blend2D( pixel_t src, pixel_t dst, uint alpha )
{
	const uint s = r_pix_to_565[src], d = r_pix_to_565[dst], inv = 255 - alpha;

	return PIX_PACK(( PIX_R( s ) * alpha + PIX_R( d ) * inv + 127 ) / 255,
		( PIX_G( s ) * alpha + PIX_G( d ) * inv + 127 ) / 255,
		( PIX_B( s ) * alpha + PIX_B( d ) * inv + 127 ) / 255 );
}

static inline pixel_t R_Add2D( pixel_t src, pixel_t dst, uint alpha )
{
	const uint s = r_pix_to_565[src], d = r_pix_to_565[dst];
	const uint r = PIX_R( d ) + PIX_R( s ) * alpha / 255;
	const uint g = PIX_G( d ) + PIX_G( s ) * alpha / 255;
	const uint b = PIX_B( d ) + PIX_B( s ) * alpha / 255;

	return PIX_PACK( Q_min( r, MASK( 5 )), Q_min( g, MASK( 6 )), Q_min( b, MASK( 5 )));
}

static inline pixel_t R_Modulate2D( pixel_t src, pixel_t color )
{
	const uint s = r_pix_to_565[src], c = r_pix_to_565[color];

	return PIX_PACK( PIX_R( s ) * PIX_R( c ) / MASK( 5 ), PIX_G( s ) * PIX_G( c ) / MASK( 6 ), PIX_B( s ) * PIX_B( c ) / MASK( 5 ));
}

/*
=============
Draw_StretchPicImplementation
=============
*/
static void R_DrawStretchPicImplementation( int x, int y, int w, int h, int s1, int t1, int s2, int t2, image_t *pic )
{
	int      skip;
	pixel_t  *buffer;

	if( x < 0 )
	{
		s1 += ( -x ) * ( s2 - s1 ) / w;
		x = 0;
	}
	if( x + w > vid.width )
	{
		s2 -= ( x + w - vid.width ) * ( s2 - s1 ) / w;
		w = vid.width - x;
	}
	if( y + h > vid.height )
	{
		t2 -= ( y + h - vid.height ) * ( t2 - t1 ) / h;
		h = vid.height - y;
	}

	if( !pic->pixels[0] || s1 >= s2 || t1 >= t2 )
		return;

	// gEngfuncs.Con_Printf ("pixels is %p\n", pic->pixels[0] );

	unsigned int height = h;

	if( y < -h ) // out of display, out of bounds
		return;

	if( y < 0 )
	{
		skip = -y;
		height += y;
		y = 0;
	}
	else
		skip = 0;

	buffer = pic->pixels[0];

#pragma omp parallel for schedule(static)
	for( int v = 0; v < height; v++ )
	{
		pixel_t    *dest = vid.buffer + ( y + v ) * vid.rowbytes + x;
		const uint sofs = (( skip + v ) * ( t2 - t1 ) / h + t1 ) * pic->width + s1;
		const uint fstep = (( s2 - s1 ) << 16 ) / w;
		uint       f = 0;

		for( uint u = 0; u < w; u++, f += fstep )
		{
			const uint sp = sofs + ( f >> 16 );
			uint       texalpha = pic->alpha8 ? pic->alpha8[sp] : 255;
			uint       alpha = texalpha * vid.alpha8 / 255;
			pixel_t    src = buffer[sp];

			if( alpha == 0 )
				continue;

			if( vid.color != COLOR_WHITE )
				src = R_Modulate2D( src, vid.color );

			// color is already multiplied by vid.alpha8 in the additive modes
			if( vid.rendermode == kRenderTransAdd || vid.rendermode == kRenderGlow )
				dest[u] = R_Add2D( src, dest[u], texalpha );
			else if( vid.rendermode == kRenderScreenFadeModulate )
				dest[u] = R_Modulate2D( dest[u], vid.color );
			else if( alpha < 255 )
				dest[u] = R_Blend2D( src, dest[u], alpha );
			else
				dest[u] = src;
		}
	}
}


/*
=============
R_DrawStretchPic
=============
*/
void GAME_EXPORT R_DrawStretchPic( float x, float y, float w, float h, float s1, float t1, float s2, float t2, int texnum )
{
	image_t *pic = R_GetTexture( texnum );
	int     width = pic->width, height = pic->height;
//	GL_Bind( XASH_TEXTURE0, texnum );
	if( s2 > 1.0f || t2 > 1.0f )
		return;
	if( s1 < 0.0f || t1 < 0.0f )
		return;
	if( w < 1.0f || h < 1.0f )
		return;
	R_DrawStretchPicImplementation( x + vid.offset2d[0], y + vid.offset2d[1], w, h, width * s1, height * t1, width * s2, height * t2, pic );
}

void Draw_Fill( int x, int y, int w, int h )
{
	pixel_t src = vid.color;
	uint    alpha = vid.alpha8;

	if( alpha == 0 )
		return;

	if( x < 0 )
		x = 0;

	if( x + w > vid.width )
		w = vid.width - x;

	if( w <= 0 )
		return;

	if( y + h > vid.height )
		h = vid.height - y;

	if( h <= 0 )
		return;

	unsigned int height = h;
	if( y < 0 )
	{
		if( h <= -y )
			return;
		height += y;
		y = 0;
	}

#pragma omp parallel for schedule(static)
	for( int v = 0; v < height; v++ )
	{
		pixel_t *dest = vid.buffer + ( y + v ) * vid.rowbytes + x;

		for( uint u = 0; u < w; u++ )
		{
			if( vid.rendermode == kRenderTransAdd )
				dest[u] = R_Add2D( src, dest[u], 255 );
			else if( alpha < 255 )
				dest[u] = R_Blend2D( src, dest[u], alpha );
			else
				dest[u] = src;
		}
	}
}

/*
=============
GL_UpdateTexture
=============
*/
void GAME_EXPORT GL_UpdateTexture( int texnum, int cols, int rows, int width, int height, const byte *buffer, pixformat_t fmt )
{
}

/*
===============
R_Set2DMode
===============
*/
void GAME_EXPORT R_Set2DMode( qboolean enable )
{
	vid.color = COLOR_WHITE;
	vid.is2d = enable;
	vid.alpha = 7;
	vid.alpha8 = 255;

	if( enable )
	{
		RI.currententity = NULL;
		RI.currentmodel = NULL;
	}
}

/*
===============
R_Set2DOffset
===============
*/
void GAME_EXPORT R_Set2DOffset( float x, float y )
{
	Vector2Set( vid.offset2d, x, y );
}
