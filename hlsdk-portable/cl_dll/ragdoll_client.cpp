/*
ragdoll_client.cpp: the server simulates ragdolls (dlls/ragdoll.cpp) and sends the position of every part. A part is a bone,
all other bones keep the pose they have in the animation relative to the closest part
*/
#include <string.h>
#include <math.h>
#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "com_model.h"
#include "studio.h"
#include "parsemsg.h"
#include "ragdoll_client.h"

#define MAX_PARTS	32
#define MAX_RAGDOLLS	96

struct pose_t
{
	float	time;
	float	pos[MAX_PARTS][3], quat[MAX_PARTS][4];
};

struct clragdoll_t
{
	int	entindex, modelindex;	// 0: not used
	int	numparts;
	byte	bones[MAX_PARTS];
	pose_t	now, before;
};

static clragdoll_t g_ragdolls[MAX_RAGDOLLS];

static int __MsgFunc_Ragdoll( const char *pszName, int iSize, void *pbuf )
{
	clragdoll_t *r = NULL, *oldest = &g_ragdolls[0];
	const float time = gEngfuncs.GetClientTime();
	float origin[3];

	BEGIN_READ( pbuf, iSize );
	const int entindex = READ_SHORT(), modelindex = READ_SHORT();
	for( int i = 0; i < 3; i++ )
		origin[i] = READ_COORD();
	const int count = READ_BYTE();

	if( count < 1 || count > MAX_PARTS )
		return 1;

	for( int i = 0; i < MAX_RAGDOLLS && !r; i++ )
	{
		if( g_ragdolls[i].entindex == entindex )
			r = &g_ragdolls[i];
		if( g_ragdolls[i].now.time < oldest->now.time )
			oldest = &g_ragdolls[i];
	}

	const bool isnew = !r || r->modelindex != modelindex || r->numparts != count || r->now.time > time || time - r->now.time > 3.0f;
	if( !r )
		r = oldest;

	r->before = r->now;
	r->entindex = entindex;
	r->modelindex = modelindex;
	r->numparts = count;
	r->now.time = time;
	for( int i = 0; i < count; i++ )
	{
		r->bones[i] = READ_BYTE();
		for( int j = 0; j < 3; j++ )
			r->now.pos[i][j] = origin[j] + READ_SHORT() / 32.0f;
		for( int j = 0; j < 4; j++ )
			r->now.quat[i][j] = READ_SHORT() / 32767.0f;
	}
	if( isnew )
		r->before = r->now;
	return 1;
}

void Ragdoll_Init( void )
{
	HOOK_MESSAGE( Ragdoll );
}

void Ragdoll_VidInit( void )
{
	memset( g_ragdolls, 0, sizeof( g_ragdolls ));
}

static void Concat( const float a[3][4], const float b[3][4], float out[3][4] )
{
	for( int i = 0; i < 3; i++ )
	{
		for( int j = 0; j < 4; j++ )
			out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + ( j == 3 ? a[i][3] : 0.0f );
	}
}

static void Invert( const float m[3][4], float out[3][4] )
{
	for( int i = 0; i < 3; i++ )
	{
		for( int j = 0; j < 3; j++ )
			out[i][j] = m[j][i];
		out[i][3] = -( m[0][i] * m[0][3] + m[1][i] * m[1][3] + m[2][i] * m[2][3] );
	}
}

static void PartMatrix( const clragdoll_t *r, int part, float f, float m[3][4] )
{
	const float *a = r->before.quat[part], *b = r->now.quat[part];
	const float sign = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0.0f ? -1.0f : 1.0f;
	float q[4], len = 0.0f;

	for( int i = 0; i < 4; i++ )
	{
		q[i] = a[i] * ( 1.0f - f ) + b[i] * sign * f;
		len += q[i] * q[i];
	}
	len = len > 0.0f ? 1.0f / sqrt( len ) : 1.0f;
	for( int i = 0; i < 4; i++ )
		q[i] *= len;

	m[0][0] = 1.0f - 2.0f * ( q[1] * q[1] + q[2] * q[2] ); m[0][1] = 2.0f * ( q[0] * q[1] - q[3] * q[2] ); m[0][2] = 2.0f * ( q[0] * q[2] + q[3] * q[1] );
	m[1][0] = 2.0f * ( q[0] * q[1] + q[3] * q[2] ); m[1][1] = 1.0f - 2.0f * ( q[0] * q[0] + q[2] * q[2] ); m[1][2] = 2.0f * ( q[1] * q[2] - q[3] * q[0] );
	m[2][0] = 2.0f * ( q[0] * q[2] - q[3] * q[1] ); m[2][1] = 2.0f * ( q[1] * q[2] + q[3] * q[0] ); m[2][2] = 1.0f - 2.0f * ( q[0] * q[0] + q[1] * q[1] );
	for( int i = 0; i < 3; i++ )
		m[i][3] = r->before.pos[part][i] * ( 1.0f - f ) + r->now.pos[part][i] * f;
}

bool Ragdoll_SetupBones( int entindex, int modelindex, const studiohdr_t *hdr, float time, float (*bones)[3][4], float (*light)[3][4] )
{
	static float anim[MAXSTUDIOBONES][3][4];
	const clragdoll_t *r = NULL;

	if( entindex <= 0 )
		return false;
	for( int i = 0; i < MAX_RAGDOLLS && !r; i++ )
	{
		if( g_ragdolls[i].entindex == entindex )
			r = &g_ragdolls[i];
	}

	// the server repeats it every second, so an old one belongs to something that is gone
	if( !r || r->modelindex != modelindex || fabs( time - r->now.time ) > 3.0f )
		return false;

	const float step = r->now.time - r->before.time;
	float f = step > 0.0f && step < 0.3f ? ( time - r->now.time ) / step : 1.0f;
	f = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
	const mstudiobone_t *pbones = (const mstudiobone_t *)( (const byte *)hdr + hdr->boneindex );
	bool placed[MAXSTUDIOBONES];
	float inverse[3][4], local[3][4];

	memcpy( anim, bones, hdr->numbones * sizeof( anim[0] ));
	memset( placed, 0, sizeof( placed ));

	for( int i = 0; i < r->numparts; i++ )
	{
		if( r->bones[i] >= hdr->numbones )
			return false;
		PartMatrix( r, i, f, bones[r->bones[i]] );
		placed[r->bones[i]] = true;
	}

	for( int i = 0; i < hdr->numbones; i++ )
	{
		if( !placed[i] )
		{
			// bones above the first part follow it
			const int from = pbones[i].parent >= 0 && placed[pbones[i].parent] ? pbones[i].parent : r->bones[0];

			Invert( anim[from], inverse );
			Concat( inverse, anim[i], local );
			Concat( bones[from], local, bones[i] );
			placed[i] = pbones[i].parent >= 0 && placed[pbones[i].parent];
		}
		memcpy( light[i], bones[i], sizeof( light[i] ));
	}
	return true;
}
