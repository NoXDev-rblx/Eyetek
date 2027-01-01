/*
ragdoll.cpp: dead monsters and pieces of broken things, simulated with Jolt together with the objects in physics.cpp

A ragdoll is made of the hitboxes of the model, so it works with every monster that has some. How far a joint can bend is
measured: all animations of the model are sampled once, and the ranges found there become the limits. No tables with names of
bones are needed, and a knee never bends the wrong way because it never does so in an animation.

The entity of the monster stays, it follows the ragdoll and is still what gets hurt, gibbed, faded and saved. The client gets
the position of every part in a message and puts the skeleton there, see cl_dll/ragdoll_client.cpp.
*/
#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "studio.h"
#include "func_break.h"
#include "gamerules.h"
#include "physics.h"
#include "ragdoll.h"
#include "phys_jolt.h"

cvar_t phys_ragdolls = { "phys_ragdolls", "1", FCVAR_SERVER };	// 0: monsters die with their animations
cvar_t phys_debris = { "phys_debris", "1", FCVAR_SERVER };		// 0: the original gibs and shards
static cvar_t phys_debris_time = { "phys_debris_time", "40", FCVAR_SERVER };	// seconds before pieces fade out
static cvar_t phys_debris_max = { "phys_debris_max", "80", FCVAR_SERVER };
static cvar_t phys_ragdoll_force = { "phys_ragdoll_force", "1", FCVAR_SERVER };	// how hard shots and explosions push

pfnStudioBones_t g_pfnStudioBones;

typedef float bones_t[MAXSTUDIOBONES][3][4];
#define SAMPLES		600

/*
=================================================================
	ROTATIONS
=================================================================
*/
struct quat_t { float x, y, z, w; };

static quat_t Mul( const quat_t &a, const quat_t &b )
{
	quat_t r;
	r.x = a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y;
	r.y = a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x;
	r.z = a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w;
	r.w = a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z;
	return r;
}

static quat_t Inv( const quat_t &q ) { quat_t r = { -q.x, -q.y, -q.z, q.w }; return r; }

static quat_t FromMatrix( const float m[3][4] )
{
	quat_t q;
	const float t = m[0][0] + m[1][1] + m[2][2];

	if( t > 0.0f )
	{
		const float s = sqrt( t + 1.0f ) * 2.0f;
		q.w = s * 0.25f; q.x = ( m[2][1] - m[1][2] ) / s; q.y = ( m[0][2] - m[2][0] ) / s; q.z = ( m[1][0] - m[0][1] ) / s;
	}
	else if( m[0][0] > m[1][1] && m[0][0] > m[2][2] )
	{
		const float s = sqrt( 1.0f + m[0][0] - m[1][1] - m[2][2] ) * 2.0f;
		q.w = ( m[2][1] - m[1][2] ) / s; q.x = s * 0.25f; q.y = ( m[0][1] + m[1][0] ) / s; q.z = ( m[0][2] + m[2][0] ) / s;
	}
	else if( m[1][1] > m[2][2] )
	{
		const float s = sqrt( 1.0f + m[1][1] - m[0][0] - m[2][2] ) * 2.0f;
		q.w = ( m[0][2] - m[2][0] ) / s; q.x = ( m[0][1] + m[1][0] ) / s; q.y = s * 0.25f; q.z = ( m[1][2] + m[2][1] ) / s;
	}
	else
	{
		const float s = sqrt( 1.0f + m[2][2] - m[0][0] - m[1][1] ) * 2.0f;
		q.w = ( m[1][0] - m[0][1] ) / s; q.x = ( m[0][2] + m[2][0] ) / s; q.y = ( m[1][2] + m[2][1] ) / s; q.z = s * 0.25f;
	}

	const float l = 1.0f / sqrt( q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w );
	q.x *= l; q.y *= l; q.z *= l; q.w *= l;
	return q;
}

// axis * angle
static Vector ToTurn( quat_t q )
{
	if( q.w < 0.0f ) { q.x = -q.x; q.y = -q.y; q.z = -q.z; q.w = -q.w; }
	const float s = sqrt( q.x * q.x + q.y * q.y + q.z * q.z );
	const float f = s < 1e-5f ? 2.0f : 2.0f * atan2( s, q.w ) / s;
	return Vector( q.x * f, q.y * f, q.z * f );
}

static quat_t FromTurn( const Vector &v )
{
	const float a = v.Length(), f = a < 1e-5f ? 0.5f : sin( a * 0.5f ) / a;
	quat_t q = { v.x * f, v.y * f, v.z * f, (float)cos( a * 0.5f ) };
	return q;
}

static Vector Origin( const float m[3][4] ) { return Vector( m[0][3], m[1][3], m[2][3] ); }

static Vector Transform( const float m[3][4], const Vector &v )
{
	return Vector( m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z + m[0][3], m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z + m[1][3],
		m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z + m[2][3] );
}

static Vector InvTransform( const float m[3][4], const Vector &p )
{
	const Vector v = p - Origin( m );
	return Vector( m[0][0] * v.x + m[1][0] * v.y + m[2][0] * v.z, m[0][1] * v.x + m[1][1] * v.y + m[2][1] * v.z, m[0][2] * v.x + m[1][2] * v.y + m[2][2] * v.z );
}

/*
=================================================================
	SKELETONS
=================================================================
*/
struct ragpart_t
{
	int	bone, parent;	// parent is a part
	float	volume, mass;
	quat_t	neutral;	// relative to the parent
	Vector	twist, swing;	// axes in the space of this bone
	float	maxtwist, maxswing, maxside;
};

struct ragmodel_t
{
	char	name[64];
	int	numparts;	// 0: can't be a ragdoll
	float	scale;		// 1 is a human
	float	mass;
	ragpart_t	parts[RAGDOLL_MAXPARTS];
	signed char	owner[MAXSTUDIOBONES];	// part that moves the hitboxes of this bone
	ragmodel_t	*next;
};

static ragmodel_t *g_models;

static int SortFloats( const void *a, const void *b )
{
	const float d = *(const float *)a - *(const float *)b;
	return d < 0.0f ? -1 : d > 0.0f ? 1 : 0;
}

// range of the turns around an axis, without the rarest ones
static void Range( const Vector *turns, int count, const Vector &axis, float &lo, float &hi )
{
	static float v[SAMPLES];

	for( int i = 0; i < count; i++ )
		v[i] = DotProduct( turns[i], axis );
	qsort( v, count, sizeof( v[0] ), SortFloats );
	lo = v[count * 3 / 100];
	hi = v[count - 1 - count * 3 / 100];
}

static void MeasureJoint( ragpart_t *p, const quat_t *samples, int count, const Vector &limb )
{
	static Vector turns[SAMPLES];
	int axis = 0;

	// the bone usually points along one of its axes
	for( int i = 1; i < 3; i++ )
	{
		if( fabs( limb[i] ) > fabs( limb[axis] ))
			axis = i;
	}
	p->twist = g_vecZero;
	p->twist[axis] = limb[axis] < 0.0f ? -1.0f : 1.0f;

	Vector u = g_vecZero, w;
	u[( axis + 1 ) % 3] = 1.0f;
	w = CrossProduct( p->twist, u );

	p->neutral = samples[0];
	for( int pass = 0; pass < 6; pass++ )
	{
		Vector sum = g_vecZero;

		for( int i = 0; i < count; i++ )
		{
			turns[i] = ToTurn( Mul( Inv( p->neutral ), samples[i] ));
			sum = sum + turns[i];
		}
		if( pass < 4 )
		{
			p->neutral = Mul( p->neutral, FromTurn( sum * ( 1.0f / count )));
			continue;
		}

		// the main direction of bending
		float uu = 0.0f, uw = 0.0f, ww = 0.0f;
		for( int i = 0; i < count; i++ )
		{
			const float a = DotProduct( turns[i], u ), b = DotProduct( turns[i], w );
			uu += a * a; uw += a * b; ww += b * b;
		}
		const float ang = 0.5f * atan2( 2.0f * uw, uu - ww );
		p->swing = ( u * cos( ang ) + w * sin( ang )).Normalize();

		const Vector side = CrossProduct( p->twist, p->swing );
		float lo[3], hi[3];

		Range( turns, count, p->twist, lo[0], hi[0] );
		Range( turns, count, p->swing, lo[1], hi[1] );
		Range( turns, count, side, lo[2], hi[2] );

		p->maxtwist = Q_min( Q_max(( hi[0] - lo[0] ) * 0.5f + 0.1f, 0.12f ), 1.2f );
		p->maxswing = Q_min( Q_max(( hi[1] - lo[1] ) * 0.5f + 0.15f, 0.2f ), 1.5f );
		p->maxside = Q_min( Q_max(( hi[2] - lo[2] ) * 0.5f + 0.12f, 0.15f ), 1.4f );

		// limits are symmetric, so start from the middle
		if( pass == 4 )
			p->neutral = Mul( p->neutral, FromTurn( p->twist * (( lo[0] + hi[0] ) * 0.5f ) + p->swing * (( lo[1] + hi[1] ) * 0.5f ) + side * (( lo[2] + hi[2] ) * 0.5f )));
	}
}

static void BuildModel( ragmodel_t *m, int modelindex, const studiohdr_t *hdr )
{
	static bones_t bones;
	const mstudiobone_t *pbones = (const mstudiobone_t *)( (const byte *)hdr + hdr->boneindex );
	const mstudiobbox_t *boxes = (const mstudiobbox_t *)( (const byte *)hdr + hdr->hitboxindex );
	float volume[MAXSTUDIOBONES], extent[MAXSTUDIOBONES], total = 0.0f;
	Vector lo( 9999, 9999, 9999 ), hi( -9999, -9999, -9999 );

	memset( volume, 0, sizeof( volume ));
	memset( extent, 0, sizeof( extent ));
	memset( m->owner, -1, sizeof( m->owner ));

	if( hdr->numhitboxes <= 0 || g_pfnStudioBones( modelindex, NULL, 0, 0.0f, bones, MAXSTUDIOBONES ) != hdr->numbones )
		return;

	for( int i = 0; i < hdr->numhitboxes; i++ )
	{
		const mstudiobbox_t *b = &boxes[i];
		const Vector size = b->bbmax - b->bbmin;
		const float v = size.x * size.y * size.z;

		if( b->bone < 0 || b->bone >= hdr->numbones )
			return;
		volume[b->bone] += v;
		total += v;
		for( int c = 0; c < 8; c++ )
		{
			const Vector corner(( c & 1 ) ? b->bbmax.x : b->bbmin.x, ( c & 2 ) ? b->bbmax.y : b->bbmin.y, ( c & 4 ) ? b->bbmax.z : b->bbmin.z );
			const Vector p = Transform( bones[b->bone], corner );
			for( int j = 0; j < 3; j++ )
			{
				lo[j] = Q_min( lo[j], p[j] );
				hi[j] = Q_max( hi[j], p[j] );
				extent[b->bone] = Q_max( extent[b->bone], (float)fabs( corner[j] ));
			}
		}
	}
	if( total <= 0.0f )
		return;

	const Vector size = hi - lo;
	m->scale = Q_min( Q_max( Q_max( size.x, Q_max( size.y, size.z )) / 72.0f, 0.2f ), 3.0f );
	m->mass = Q_min( Q_max( 75.0f * m->scale * m->scale * m->scale, 3.0f ), 400.0f );

	// which bones get their own part. Short ones are moved together with their parent
	for( int i = 0; i < hdr->numbones; i++ )
	{
		int parent = pbones[i].parent >= 0 ? m->owner[pbones[i].parent] : -1;

		m->owner[i] = parent;
		if( volume[i] <= 0.0f )
			continue;

		if( parent < 0 && m->numparts )
			parent = 0;

		if( parent >= 0 )
		{
			const float dist = ( Origin( bones[i] ) - Origin( bones[m->parts[parent].bone] )).Length();

			if( volume[i] < total * 0.006f || ( dist < 6.5f * m->scale && extent[i] < 12.0f * m->scale ) || m->numparts == RAGDOLL_MAXPARTS )
			{
				m->owner[i] = parent;
				m->parts[parent].volume += volume[i];
				continue;
			}
		}

		ragpart_t *p = &m->parts[m->numparts];
		p->bone = i;
		p->parent = parent;
		p->volume = volume[i];
		m->owner[i] = m->numparts++;
	}

	for( int i = 0; i < m->numparts; i++ )
		m->parts[i].mass = m->mass * Q_max( m->parts[i].volume / total, i ? 0.025f : 0.1f );

	if( m->numparts < 2 )
		return;

	// look at all animations
	quat_t *samples = (quat_t *)malloc( SAMPLES * m->numparts * sizeof( quat_t ));
	int count = 0;
	const int perseq = Q_min( Q_max( SAMPLES / Q_max( hdr->numseq, 1 ), 1 ), 8 );
	const float step = Q_max( (float)hdr->numseq * perseq / SAMPLES, 1.0f );

	if( !samples )
	{
		m->numparts = 0;
		return;
	}

	for( float f = 0.0f; count < SAMPLES && (int)f < hdr->numseq * perseq; f += step )
	{
		const int s = (int)f;

		if( !g_pfnStudioBones( modelindex, NULL, s / perseq, 255.0f * ( s % perseq ) / Q_max( perseq - 1, 1 ), bones, MAXSTUDIOBONES ))
			continue;
		for( int i = 1; i < m->numparts; i++ )
			samples[i * SAMPLES + count] = Mul( Inv( FromMatrix( bones[m->parts[m->parts[i].parent].bone] )), FromMatrix( bones[m->parts[i].bone] ));
		count++;
	}

	for( int i = 1; i < m->numparts; i++ )
	{
		// where the limb goes
		Vector limb = g_vecZero;
		for( int j = 0; j < hdr->numhitboxes; j++ )
		{
			if( boxes[j].bone == m->parts[i].bone )
				limb = limb + boxes[j].bbmin + boxes[j].bbmax;
		}
		if( limb.Length() < 0.1f )
			limb.x = 1.0f;
		MeasureJoint( &m->parts[i], samples + i * SAMPLES, count, limb );
	}
	free( samples );
}

static ragmodel_t *GetModel( edict_t *pent )
{
	const char *name = STRING( pent->v.model );
	ragmodel_t *m;

	if( !g_pfnStudioBones || !*name || *name == '*' )
		return NULL;

	for( m = g_models; m; m = m->next )
	{
		if( !strcmp( m->name, name ))
			return m->numparts ? m : NULL;
	}

	const studiohdr_t *hdr = (const studiohdr_t *)GET_MODEL_PTR( pent );
	if( !hdr || strlen( name ) >= sizeof( m->name ) || ( m = (ragmodel_t *)calloc( 1, sizeof( *m ))) == NULL )
		return NULL;

	strcpy( m->name, name );
	m->next = g_models;
	g_models = m;
	BuildModel( m, pent->v.modelindex, hdr );

	ALERT( at_aiconsole, "ragdoll: %s has %d parts, scale %.2f\n", name, m->numparts, m->scale );
	for( int i = 0; i < m->numparts; i++ )
	{
		const ragpart_t *p = &m->parts[i];
		ALERT( at_aiconsole, "ragdoll:  %2d %s (%d) %.1f kg, bends %.0f %.0f twists %.0f\n", i, ( (const mstudiobone_t *)( (const byte *)hdr + hdr->boneindex ))[p->bone].name,
			p->parent, p->mass, p->maxswing * 57.3f, p->maxside * 57.3f, p->maxtwist * 57.3f );
	}
	return m->numparts ? m : NULL;
}

/*
=================================================================
	STATE
=================================================================
*/
#define MAX_RAGDOLLS	64
#define MAX_PIECES	256
#define MAX_EVENTS	32

struct ragdoll_t
{
	edict_t	*pent;		// NULL: not used
	int	serial, modelindex;
	const ragmodel_t	*model;
	int	group;
	pjbody_t	bodies[RAGDOLL_MAXPARTS];
	bool	wet[RAGDOLL_MAXPARTS];
	float	born, nextsend, nextsound, nextwater;
	float	calm, stuck;
	bool	asleep, toppled;
	float	good[RAGDOLL_POSE];
};

struct piece_t
{
	edict_t	*pent;
	int	serial;
	float	density;
	pjbody_t	body;	// PJ_NONE: not created yet
	bool	wet, asleep;
	float	nextsound, nextwater, calm;
	int	number;		// for finding the oldest
};

struct hit_t { edict_t *pent; Vector point, dir; float impulse; };
struct blast_t { Vector src; float damage, radius; };

static ragdoll_t g_ragdolls[MAX_RAGDOLLS];
static piece_t g_pieces[MAX_PIECES];
static hit_t g_hits[MAX_EVENTS];
static blast_t g_blasts[MAX_EVENTS];
static int g_numhits, g_numblasts, g_piecenumber;

static struct { edict_t *pent; Vector point, dir; float time; } g_lasttrace;

static ragdoll_t *FindRagdoll( int entindex )
{
	for( int i = 0; i < MAX_RAGDOLLS; i++ )
	{
		if( g_ragdolls[i].pent && ENTINDEX( g_ragdolls[i].pent ) == entindex )
			return &g_ragdolls[i];
	}
	return NULL;
}

static CBaseMonster *Monster( edict_t *pent )
{
	CBaseEntity *pEntity = CBaseEntity::Instance( pent );
	return pEntity ? pEntity->MyMonsterPointer() : NULL;
}

bool Rag_IsRagdoll( int entindex ) { return FindRagdoll( entindex ) != NULL; }

bool Rag_Possible( CBaseEntity *pEntity )
{
	return phys_ragdolls.value && Phys_Available() && GetModel( pEntity->edict() ) != NULL;
}

/*
=================================================================
	RAGDOLLS
=================================================================
*/
static void RemoveRagdoll( ragdoll_t *r )
{
	PJ_RemoveGroup( r->group );
	memset( r, 0, sizeof( *r ));
}

static bool CreateRagdoll( edict_t *pent, CBaseMonster *pMonster )
{
	static bones_t bones;
	const ragmodel_t *m = GetModel( pent );
	ragdoll_t *r = NULL, *oldest = NULL;
	const studiohdr_t *hdr = (const studiohdr_t *)GET_MODEL_PTR( pent );

	if( !m || !hdr || g_pfnStudioBones( pent->v.modelindex, pent, 0, 0.0f, bones, MAXSTUDIOBONES ) != hdr->numbones )
		return false;

	for( int i = 0; i < MAX_RAGDOLLS; i++ )
	{
		if( !g_ragdolls[i].pent )
		{
			r = &g_ragdolls[i];
			break;
		}
		if( !oldest || g_ragdolls[i].born < oldest->born )
			oldest = &g_ragdolls[i];
	}
	if( !r )
	{
		UTIL_Remove( CBaseEntity::Instance( oldest->pent ));
		RemoveRagdoll( oldest );
		r = oldest;
	}

	memset( r, 0, sizeof( *r ));
	r->model = m;
	r->group = PJ_CreateGroup();

	const bool saved = pMonster->m_fRagdoll == 2;
	const Vector root = Origin( bones[m->parts[0].bone] );
	Vector shift = g_vecZero;

	// limbs can be in a wall, start with the whole body a bit further away from it
	if( !saved )
	{
		for( int pass = 0; pass < 2; pass++ )
		{
			for( int i = 1; i < m->numparts; i++ )
			{
				const Vector start = root + shift, end = Origin( bones[m->parts[i].bone] ) + shift;
				TraceResult tr;

				UTIL_TraceLine( start, end, ignore_monsters, pent, &tr );
				if( tr.flFraction < 1.0f && !tr.fStartSolid )
				{
					const float depth = DotProduct( tr.vecEndPos - end, tr.vecPlaneNormal ) + 3.0f;
					TraceResult tr2;

					UTIL_TraceLine( start, start + tr.vecPlaneNormal * depth, ignore_monsters, pent, &tr2 );
					if( tr2.flFraction == 1.0f )
						shift = shift + tr.vecPlaneNormal * depth;
				}
			}
		}
	}

	const mstudiobbox_t *boxes = (const mstudiobbox_t *)( (const byte *)hdr + hdr->hitboxindex );

	for( int i = 0; i < m->numparts; i++ )
	{
		static float points[MAXSTUDIOBONES * 8][3];
		int counts[MAXSTUDIOBONES], hulls = 0;
		const float (*bone)[4] = bones[m->parts[i].bone];
		quat_t q = FromMatrix( bone );
		Vector pos = Origin( bone ) + shift;

		for( int j = 0; j < hdr->numhitboxes && hulls < MAXSTUDIOBONES; j++ )
		{
			const mstudiobbox_t *b = &boxes[j];
			if( m->owner[b->bone] != i )
				continue;

			// hitboxes are a bit larger than what is drawn
			const Vector center = ( b->bbmin + b->bbmax ) * 0.5f;
			Vector half = ( b->bbmax - b->bbmin ) * 0.43f;

			for( int c = 0; c < 3; c++ )
				half[c] = Q_max( half[c], 0.8f );
			for( int c = 0; c < 8; c++ )
			{
				const Vector corner(( c & 1 ) ? half.x : -half.x, ( c & 2 ) ? half.y : -half.y, ( c & 4 ) ? half.z : -half.z );
				const Vector p = InvTransform( bone, Transform( bones[b->bone], center + corner ));
				p.CopyToArray( points[hulls * 8 + c] );
			}
			counts[hulls++] = 8;
		}

		if( saved )
		{
			const float *pose = &pMonster->m_flRagdoll[i * 7];
			pos = pent->v.origin + Vector( pose[0], pose[1], pose[2] );
			q.x = pose[3]; q.y = pose[4]; q.z = pose[5]; q.w = pose[6];
			if( q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w < 0.5f )
				q = FromMatrix( bone );
		}

		r->bodies[i] = PJ_CreatePart( r->group, ENTINDEX( pent ), points[0], counts, hulls, pos, &q.x, m->parts[i].mass );
		if( r->bodies[i] == PJ_NONE )
		{
			PJ_RemoveGroup( r->group );
			memset( r, 0, sizeof( *r ));
			ALERT( at_console, "ragdoll: bad shape in %s\n", m->name );
			return false;
		}
	}

	for( int i = 1; i < m->numparts; i++ )
	{
		const ragpart_t *p = &m->parts[i];

		PJ_NoCollide( r->group, i, p->parent );
		PJ_Join( r->group, p->parent, i, &p->neutral.x, p->twist, p->swing, p->maxtwist, p->maxswing, p->maxside, p->mass * 0.1f * m->scale );
	}

	// hitboxes of neighbours overlap
	for( int i = 0; i < m->numparts; i++ )
	{
		Vector mins, maxs, mins2, maxs2;
		PJ_GetBounds( r->bodies[i], mins, maxs );
		for( int j = i + 1; j < m->numparts; j++ )
		{
			const ragpart_t *a = &m->parts[i], *b = &m->parts[j];
			PJ_GetBounds( r->bodies[j], mins2, maxs2 );
			if( a->parent == b->parent || b->parent == i || ( b->parent > 0 && m->parts[b->parent].parent == i )
				|| ( mins.x < maxs2.x && maxs.x > mins2.x && mins.y < maxs2.y && maxs.y > mins2.y && mins.z < maxs2.z && maxs.z > mins2.z ))
				PJ_NoCollide( r->group, i, j );
		}

		if( !saved )
			PJ_SetVelocity( r->bodies[i], pent->v.velocity );
		else PJ_Sleep( r->bodies[i] );
	}

	r->pent = pent;
	r->serial = pent->serialnumber;
	r->modelindex = pent->v.modelindex;
	r->born = gpGlobals->time;
	pMonster->m_fRagdoll = 2;
	return true;
}

static int NearestPart( const ragdoll_t *r, const Vector &point )
{
	float best = 1e30f;
	int part = 0;

	for( int i = 0; i < r->model->numparts; i++ )
	{
		Vector center;
		PJ_GetCenter( r->bodies[i], center );
		const float d = ( center - point ).Length();
		if( d < best )
		{
			best = d;
			part = i;
		}
	}
	return part;
}

void Rag_TraceHit( CBaseEntity *pEntity, const Vector &point, const Vector &dir )
{
	g_lasttrace.pent = pEntity->edict();
	g_lasttrace.point = point;
	g_lasttrace.dir = dir;
	g_lasttrace.time = gpGlobals->time;
}

void Rag_Hit( CBaseEntity *pEntity, entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType )
{
	const entvars_t *from = pevInflictor ? pevInflictor : pevAttacker;

	// explosions push everything around them, see Rag_Explosion
	if( !from || g_numhits == MAX_EVENTS || ( bitsDamageType & ( DMG_BLAST | DMG_SONIC | DMG_DROWN | DMG_POISON | DMG_NERVEGAS | DMG_RADIATION | DMG_CRUSH | DMG_FALL | DMG_BURN | DMG_ACID | DMG_PARALYZE )))
		return;

	hit_t *h = &g_hits[g_numhits];
	h->pent = pEntity->edict();

	if( g_lasttrace.pent == h->pent && g_lasttrace.time == gpGlobals->time )
	{
		h->point = g_lasttrace.point;
		h->dir = g_lasttrace.dir;
	}
	else
	{
		h->point = pEntity->Center();
		h->dir = h->point - ( from->flags & FL_CLIENT ? from->origin + from->view_ofs : from->origin );
		if( h->dir.Length() < 1.0f )
			return;
		h->dir = h->dir.Normalize();
	}

	h->dir = ( h->dir + Vector( 0, 0, 0.12f )).Normalize();
	h->impulse = Q_min( flDamage * (( bitsDamageType & ( DMG_CLUB | DMG_SLASH )) ? 500.0f : 330.0f ), 18000.0f ) * phys_ragdoll_force.value;
	g_numhits++;
}

void Rag_Explosion( const Vector &src, float damage, float radius )
{
	if( g_numblasts < MAX_EVENTS )
	{
		blast_t *b = &g_blasts[g_numblasts++];
		b->src = src;
		b->damage = damage;
		b->radius = radius;
	}
}

static void BlastBody( const blast_t *b, pjbody_t body, float mass, float factor )
{
	Vector center;
	PJ_GetCenter( body, center );

	Vector dir = center - b->src;
	const float dist = dir.Length();
	if( dist >= b->radius )
		return;

	dir = dist > 1.0f ? dir * ( 1.0f / dist ) : Vector( 0, 0, 1 );
	dir = ( dir + Vector( 0, 0, 0.4f )).Normalize();

	const float speed = Q_min( b->damage * 6.0f * ( 1.0f - dist / b->radius ), 900.0f ) * factor * phys_ragdoll_force.value;
	PJ_Impulse( body, dir * ( speed * mass ), center + Vector( RANDOM_FLOAT( -3, 3 ), RANDOM_FLOAT( -3, 3 ), RANDOM_FLOAT( -3, 3 )));
}

static bool BlastReaches( const blast_t *b, edict_t *pent )
{
	const Vector center = ( pent->v.absmin + pent->v.absmax ) * 0.5f;
	TraceResult tr;

	if(( center - b->src ).Length() > b->radius + pent->v.size.Length() * 0.5f )
		return false;
	UTIL_TraceLine( b->src, center + Vector( 0, 0, 4 ), ignore_monsters, pent, &tr );
	return tr.flFraction == 1.0f || tr.fStartSolid;
}

static float PieceMass( const piece_t *p );

// the upper body falls away from the shot, instead of collapsing on the spot
static void Topple( ragdoll_t *r, Vector dir, float speed )
{
	const float low = r->pent->v.absmin.z, height = Q_max( r->pent->v.size.z, 1.0f );

	dir.z = 0.0f;
	if( r->toppled || dir.Length() < 0.1f )
		return;
	r->toppled = true;
	dir = dir.Normalize();

	for( int i = 0; i < r->model->numparts; i++ )
	{
		Vector center;
		PJ_GetCenter( r->bodies[i], center );
		const float f = Q_min( Q_max(( center.z - low ) / height, 0.0f ), 1.0f );
		PJ_Impulse( r->bodies[i], dir * ( speed * f * f * r->model->parts[i].mass ), NULL );
	}
}

static void ApplyEvents( void )
{
	for( int i = 0; i < g_numhits; i++ )
	{
		const hit_t *h = &g_hits[i];
		ragdoll_t *r = FindRagdoll( ENTINDEX( h->pent ));

		if( !r )
			continue;

		const int part = NearestPart( r, h->point );
		const float mass = r->model->parts[part].mass;
		const float impulse = Q_min( h->impulse, r->model->mass * 400.0f );
		const float direct = Q_min( impulse, mass * 700.0f );	// the rest is for the whole body

		PJ_Impulse( r->bodies[part], h->dir * direct, h->point );
		if( impulse > direct )
		{
			for( int j = 0; j < r->model->numparts; j++ )
				PJ_Impulse( r->bodies[j], h->dir * (( impulse - direct ) * r->model->parts[j].mass / r->model->mass ), NULL );
		}
		r->asleep = false;
		r->calm = 0.0f;
		if( r->born == gpGlobals->time )
			Topple( r, h->dir, 170.0f );
	}
	g_numhits = 0;

	for( int i = 0; i < g_numblasts; i++ )
	{
		const blast_t *b = &g_blasts[i];

		for( int j = 0; j < MAX_RAGDOLLS; j++ )
		{
			ragdoll_t *r = &g_ragdolls[j];
			if( !r->pent || !BlastReaches( b, r->pent ))
				continue;
			for( int k = 0; k < r->model->numparts; k++ )
				BlastBody( b, r->bodies[k], r->model->parts[k].mass, 1.0f );
			r->asleep = false;
			r->calm = 0.0f;
		}
		for( int j = 0; j < MAX_PIECES; j++ )
		{
			piece_t *p = &g_pieces[j];
			if( !p->pent || p->body == PJ_NONE || !BlastReaches( b, p->pent ))
				continue;
			BlastBody( b, p->body, PieceMass( p ), 0.8f );
			p->asleep = false;
			p->calm = 0.0f;
		}
	}
	g_numblasts = 0;
}

static void SendRagdoll( ragdoll_t *r, const float *pose )
{
	const entvars_t *v = &r->pent->v;

	if( gpGlobals->maxClients > 1 )
		MESSAGE_BEGIN( MSG_PVS, gmsgRagdoll, ( v->absmin + v->absmax ) * 0.5f + Vector( 0, 0, 4 ));
	else
		MESSAGE_BEGIN( MSG_BROADCAST, gmsgRagdoll );

	WRITE_SHORT( ENTINDEX( r->pent ));
	WRITE_SHORT( r->modelindex );
	WRITE_COORD( v->origin.x );
	WRITE_COORD( v->origin.y );
	WRITE_COORD( v->origin.z );
	WRITE_BYTE( r->model->numparts );
	for( int i = 0; i < r->model->numparts; i++, pose += 7 )
	{
		WRITE_BYTE( r->model->parts[i].bone );
		for( int j = 0; j < 3; j++ )
			WRITE_SHORT( (int)( Q_min( Q_max( pose[j], -1000.0f ), 1000.0f ) * 32.0f ));
		for( int j = 3; j < 7; j++ )
			WRITE_SHORT( (int)( Q_min( Q_max( pose[j], -1.0f ), 1.0f ) * 32767.0f ));
	}
	MESSAGE_END();
}

static bool InWater( const Vector &p )
{
	const int c = UTIL_PointContents( p );
	return c <= CONTENTS_WATER && c >= CONTENTS_LAVA;
}

static void UpdateRagdoll( ragdoll_t *r, float dt )
{
	entvars_t *v = &r->pent->v;
	CBaseMonster *pMonster = Monster( r->pent );
	const int n = r->model->numparts;
	bool active = false;

	for( int i = 0; i < n && !active; i++ )
		active = PJ_IsActive( r->bodies[i] );

	if( active || !r->asleep )
	{
		Vector mins( 1e9f, 1e9f, 1e9f ), maxs( -1e9f, -1e9f, -1e9f ), pos[RAGDOLL_MAXPARTS], total = g_vecZero;
		quat_t q[RAGDOLL_MAXPARTS];
		float fastest = 0.0f;
		bool bad = false;

		for( int i = 0; i < n; i++ )
		{
			Vector lo, hi, vel, turn;

			PJ_GetQuat( r->bodies[i], pos[i], &q[i].x );
			PJ_GetVelocity( r->bodies[i], vel, turn );
			PJ_GetBounds( r->bodies[i], lo, hi );
			total = total + vel * ( r->model->parts[i].mass / r->model->mass );
			fastest = Q_max( fastest, Q_max( vel.Length(), turn.Length() * 10.0f ));
			for( int j = 0; j < 3; j++ )
			{
				mins[j] = Q_min( mins[j], lo[j] );
				maxs[j] = Q_max( maxs[j], hi[j] );
			}
			if( pos[i].x != pos[i].x || ( pos[i] - pos[0] ).Length() > 150.0f * Q_max( r->model->scale, 0.5f ))
				bad = true;
		}

		// it may never become completely still
		r->calm = fastest < 9.0f || ( gpGlobals->time - r->born > 12.0f && fastest < 30.0f ) ? r->calm + dt : 0.0f;
		if( active && r->calm > 0.7f )
		{
			for( int i = 0; i < n; i++ )
				PJ_Sleep( r->bodies[i] );
			active = false;
		}

		Vector center;
		PJ_GetCenter( r->bodies[0], center );
		r->stuck = bad || UTIL_PointContents( center ) == CONTENTS_SOLID ? r->stuck + dt : 0.0f;
		if(( bad || r->stuck > 1.0f ) && r->good[6] + r->good[5] + r->good[4] + r->good[3] != 0.0f )
		{
			ALERT( at_console, "ragdoll: %s got out of the world, moved back\n", STRING( v->classname ));
			for( int i = 0; i < n; i++ )
			{
				const float *g = &r->good[i * 7];
				PJ_SetQuat( r->bodies[i], g, g + 3 );
				PJ_Sleep( r->bodies[i] );
				pos[i] = Vector( g[0], g[1], g[2] );
				memcpy( &q[i], g + 3, sizeof( quat_t ));
			}
			r->stuck = 0.0f;
			active = false;
		}
		else if( r->stuck == 0.0f )
		{
			for( int i = 0; i < n; i++ )
			{
				pos[i].CopyToArray( &r->good[i * 7] );
				memcpy( &r->good[i * 7 + 3], &q[i], sizeof( quat_t ));
			}
		}

		// the entity follows
		v->origin = pos[0];
		v->velocity = g_vecZero;
		v->mins = mins - v->origin;
		v->maxs = maxs - v->origin;
		v->size = maxs - mins;
		for( int i = 0; i < n; i++ )
		{
			const Vector rel = pos[i] - v->origin;
			rel.CopyToArray( &pMonster->m_flRagdoll[i * 7] );
			memcpy( &pMonster->m_flRagdoll[i * 7 + 3], &q[i], sizeof( quat_t ));
		}
		g_engfuncs.pfnSetOrigin( r->pent, v->origin );
		v->waterlevel = r->wet[0] ? 3 : 0;

		if( r->asleep == active )
		{
			r->asleep = !active;
			r->nextsend = 0.0f;
		}
		else if( active && gpGlobals->maxClients == 1 )
			r->nextsend = 0.0f;
	}

	// unreliable, and somebody could have joined or loaded a game, so repeat it from time to time
	if( gpGlobals->time >= r->nextsend || r->nextsend > gpGlobals->time + 2.0f )
	{
		SendRagdoll( r, pMonster->m_flRagdoll );
		r->nextsend = gpGlobals->time + ( !r->asleep ? 0.045f : gpGlobals->time - r->born < 3.0f ? 0.1f : 1.0f );
	}
}

/*
=================================================================
	PIECES
=================================================================
*/
struct piecemodel_t
{
	char	name[64];
	int	body;
	Vector	mins, maxs;
	int	numpoints;
	float	(*points)[3];
	piecemodel_t	*next;
};

static piecemodel_t *g_piecemodels;

static int NumBodies( const studiohdr_t *hdr )
{
	const mstudiobodyparts_t *part = (const mstudiobodyparts_t *)( (const byte *)hdr + hdr->bodypartindex );
	return hdr->numbodyparts > 0 ? part->nummodels : 0;
}

// the shape of one body of a model
static piecemodel_t *GetPieceModel( edict_t *pent, int body )
{
	static bones_t bones;
	const char *name = STRING( pent->v.model );
	piecemodel_t *m;

	for( m = g_piecemodels; m; m = m->next )
	{
		if( m->body == body && !strcmp( m->name, name ))
			return m->numpoints ? m : NULL;
	}

	const studiohdr_t *hdr = (const studiohdr_t *)GET_MODEL_PTR( pent );
	if( !hdr || !g_pfnStudioBones || strlen( name ) >= sizeof( m->name ) || !g_pfnStudioBones( pent->v.modelindex, NULL, 0, 0.0f, bones, MAXSTUDIOBONES )
		|| ( m = (piecemodel_t *)calloc( 1, sizeof( *m ))) == NULL )
		return NULL;

	strcpy( m->name, name );
	m->body = body;
	m->next = g_piecemodels;
	g_piecemodels = m;
	m->mins = Vector( 9999, 9999, 9999 );
	m->maxs = Vector( -9999, -9999, -9999 );

	for( int i = 0; i < hdr->numbodyparts; i++ )
	{
		const mstudiobodyparts_t *part = (const mstudiobodyparts_t *)( (const byte *)hdr + hdr->bodypartindex ) + i;
		const mstudiomodel_t *sub = (const mstudiomodel_t *)( (const byte *)hdr + part->modelindex ) + ( body / Q_max( part->base, 1 )) % Q_max( part->nummodels, 1 );
		const vec3_t *verts = (const vec3_t *)( (const byte *)hdr + sub->vertindex );
		const byte *vertbone = (const byte *)hdr + sub->vertinfoindex;
		float (*points)[3] = (float (*)[3])realloc( m->points, ( m->numpoints + sub->numverts * 2 + 1 ) * sizeof( points[0] ));

		if( !points )
			break;
		m->points = points;
		for( int j = 0; j < sub->numverts; j++ )
		{
			const Vector p = Transform( bones[vertbone[j]], Vector( (float *)&verts[j] ));
			for( int k = 0; k < 3; k++ )
			{
				m->mins[k] = Q_min( m->mins[k], p[k] );
				m->maxs[k] = Q_max( m->maxs[k], p[k] );
			}
			p.CopyToArray( m->points[m->numpoints++] );
		}
	}

	// flat ones need some thickness
	for( int k = 0; k < 3 && m->numpoints; k++ )
	{
		if( m->maxs[k] - m->mins[k] >= 1.0f )
			continue;
		const float add = 1.0f - ( m->maxs[k] - m->mins[k] );
		const int count = m->numpoints;
		float (*points)[3] = (float (*)[3])realloc( m->points, count * 2 * sizeof( points[0] ));
		if( !points )
			break;
		m->points = points;
		for( int j = 0; j < count; j++ )
		{
			memcpy( m->points[count + j], m->points[j], sizeof( m->points[0] ));
			m->points[count + j][k] += add;
		}
		m->numpoints = count * 2;
		m->maxs[k] += add;
	}
	return m->numpoints ? m : NULL;
}

static float PieceMass( const piece_t *p )
{
	const piecemodel_t *m = GetPieceModel( p->pent, p->pent->v.body );
	if( !m )
		return 1.0f;
	const Vector size = m->maxs - m->mins;
	return Q_min( Q_max( size.x * size.y * size.z / 64000.0f * p->density, 0.7f ), 60.0f );
}

static void RemovePiece( piece_t *p )
{
	if( p->body != PJ_NONE )
		PJ_Remove( p->body );
	memset( p, 0, sizeof( *p ));
}

static bool DebrisEnabled( void )
{
	return phys_debris.value && g_pfnStudioBones && Phys_Available();
}

// density: kg for a crate of 64 units
bool Rag_AddPiece( CBaseEntity *pEntity, float density )
{
	piece_t *p = NULL, *oldest = NULL;
	int count = 0;

	if( !DebrisEnabled() || !GetPieceModel( pEntity->edict(), pEntity->pev->body ))
		return false;

	for( int i = 0; i < MAX_PIECES; i++ )
	{
		if( !g_pieces[i].pent )
		{
			if( !p )
				p = &g_pieces[i];
			continue;
		}
		if( g_pieces[i].pent->v.rendermode != kRenderNormal || ( g_pieces[i].pent->v.flags & FL_KILLME ))
			continue; // already fading
		count++;
		if( !oldest || g_pieces[i].number < oldest->number )
			oldest = &g_pieces[i];
	}
	if( !p )
		return false;

	if( oldest && count >= phys_debris_max.value )
	{
		CBaseEntity *pOld = CBaseEntity::Instance( oldest->pent );
		if( pOld )
			pOld->SUB_StartFadeOut();
	}

	memset( p, 0, sizeof( *p ));
	p->pent = pEntity->edict();
	p->serial = p->pent->serialnumber;
	p->density = density;
	p->body = PJ_NONE;
	p->number = ++g_piecenumber;

	pEntity->pev->movetype = MOVETYPE_NONE;
	pEntity->pev->solid = SOLID_NOT;
	pEntity->pev->gravity = 0.0f;
	return true;
}

static quat_t EntityQuat( const Vector &ang )
{
	const float d = M_PI_F / 360.0f;
	const quat_t z = { 0, 0, (float)sin( ang.y * d ), (float)cos( ang.y * d ) }, y = { 0, (float)sin( -ang.x * d ), 0, (float)cos( ang.x * d ) }, x = { (float)sin( ang.z * d ), 0, 0, (float)cos( ang.z * d ) };
	return Mul( Mul( z, y ), x );
}

static void CreatePiece( piece_t *p )
{
	entvars_t *v = &p->pent->v;
	const piecemodel_t *m = GetPieceModel( p->pent, v->body );
	const quat_t q = EntityQuat( v->angles );

	if( m )
		p->body = PJ_CreatePart( -1, ENTINDEX( p->pent ), m->points[0], &m->numpoints, 1, v->origin, &q.x, PieceMass( p ));

	if( p->body == PJ_NONE )
	{
		// fall like before
		v->movetype = MOVETYPE_BOUNCE;
		v->solid = SOLID_BBOX;
		memset( p, 0, sizeof( *p ));
		return;
	}

	const Vector turn = v->avelocity * ( M_PI_F / 180.0f );
	PJ_SetVelocity( p->body, v->velocity );
	PJ_SetAngularVelocity( p->body, Vector( turn.z, turn.x, turn.y ));
	v->avelocity = g_vecZero;
}

static void UpdatePiece( piece_t *p, float dt )
{
	entvars_t *v = &p->pent->v;
	const bool active = PJ_IsActive( p->body );
	Vector pos, ang, vel, turn;

	if( !active && p->asleep )
		return;

	PJ_Get( p->body, pos, ang, vel, turn );
	if( pos.x != pos.x || pos.z < -9000.0f )
	{
		UTIL_Remove( CBaseEntity::Instance( p->pent ));
		return;
	}

	p->calm = vel.Length() < 8.0f && turn.Length() < 0.6f ? p->calm + dt : 0.0f;
	if( active && p->calm > 0.6f )
		PJ_Sleep( p->body );
	p->asleep = !active || p->calm > 0.6f;

	v->origin = pos;
	v->angles = Vector( -ang.x, ang.y, ang.z );	// the other way round for studio models
	v->velocity = p->asleep ? g_vecZero : vel;
	v->avelocity = g_vecZero;
	g_engfuncs.pfnSetOrigin( p->pent, v->origin );
}

// breaks a brush model into pieces of a gib model. False: use the original effect
bool Rag_Break( CBaseEntity *pBreakable, const char *model, int material, const Vector &velocity )
{
	entvars_t *pev = pBreakable->pev;

	if( !DebrisEnabled() || material == matGlass || material == matUnbreakableGlass || material == matNone || !model || !*model )
		return false;
	if( NUMBER_OF_ENTITIES() > gpGlobals->maxEntities - 150 )
		return false;

	Vector mins = pev->mins, maxs = pev->maxs, angles = g_vecZero;
	if( Phys_ObjectBox( pBreakable->edict(), mins, maxs ))
		angles = pev->angles;

	const Vector size = maxs - mins;
	const float longest = Q_max( size.x, Q_max( size.y, size.z ));
	const float surface = 2.0f * ( size.x * size.y + size.y * size.z + size.x * size.z );
	const int count = Q_min( Q_max( (int)( surface / 2000.0f ), 3 ), 14 );
	int made = 0;

	UTIL_MakeVectors( angles );
	const Vector ax = gpGlobals->v_forward, ay = gpGlobals->v_right * -1.0f, az = gpGlobals->v_up;

	for( int i = 0; i < count; i++ )
	{
		CGib *pGib = GetClassPtr( (CGib *)NULL );
		const piecemodel_t *best = NULL;

		pGib->Spawn( model );

		const studiohdr_t *hdr = (const studiohdr_t *)GET_MODEL_PTR( pGib->edict() );
		const int bodies = hdr ? NumBodies( hdr ) : 0;

		// a random one, but not longer than what has been broken
		for( int attempt = 0; attempt < 6 && bodies > 0; attempt++ )
		{
			const piecemodel_t *m = GetPieceModel( pGib->edict(), RANDOM_LONG( 0, bodies - 1 ));
			if( !m )
				continue;
			const Vector s = m->maxs - m->mins;
			const float len = Q_max( s.x, Q_max( s.y, s.z ));
			if( len < 5.0f && attempt < 5 )
				continue;
			best = m;
			if( len <= longest * 1.15f )
				break;
		}
		if( !best )
		{
			UTIL_Remove( pGib );
			continue;
		}
		pGib->pev->body = best->body;

		// somewhere inside
		Vector spot;
		for( int j = 0; j < 3; j++ )
		{
			const float room = Q_max( size[j] * 0.5f - 7.0f, 0.0f );
			spot[j] = ( mins[j] + maxs[j] ) * 0.5f + RANDOM_FLOAT( -room, room );
		}
		const Vector out = spot - ( mins + maxs ) * 0.5f;
		const Vector push = ax * out.x + ay * out.y + az * out.z;

		pGib->pev->origin = pev->origin + ax * spot.x + ay * spot.y + az * spot.z;
		pGib->pev->angles = Vector( RANDOM_FLOAT( -180, 180 ), RANDOM_FLOAT( -180, 180 ), RANDOM_FLOAT( -180, 180 ));
		pGib->pev->velocity = velocity + push.Normalize() * RANDOM_FLOAT( 30, 110 ) + Vector( 0, 0, RANDOM_FLOAT( 20, 90 ));
		pGib->pev->avelocity = Vector( RANDOM_FLOAT( -300, 300 ), RANDOM_FLOAT( -300, 300 ), RANDOM_FLOAT( -300, 300 ));
		pGib->m_material = material;
		pGib->m_bloodColor = DONT_BLEED;
		pGib->m_lifeTime = phys_debris_time.value;

		const float density = material == matMetal ? 60.0f : material == matCinderBlock || material == matRocks ? 180.0f : 40.0f;
		if( !Rag_AddPiece( pGib, density ))
		{
			UTIL_Remove( pGib );
			continue;
		}
		UTIL_SetOrigin( pGib->pev, pGib->pev->origin );
		made++;
	}
	return made > 0;
}

/*
=================================================================
	FRAME
=================================================================
*/
void Rag_Sync( void )
{
	for( int i = 0; i < MAX_RAGDOLLS; i++ )
	{
		ragdoll_t *r = &g_ragdolls[i];
		if( r->pent && ( r->pent->free || r->pent->serialnumber != r->serial || r->pent->v.modelindex != r->modelindex || ( r->pent->v.flags & FL_KILLME ) || ( r->pent->v.effects & EF_NODRAW )))
			RemoveRagdoll( r );
	}

	for( int i = 0; i < MAX_PIECES; i++ )
	{
		piece_t *p = &g_pieces[i];
		if( !p->pent )
			continue;
		if( p->pent->free || p->pent->serialnumber != p->serial || ( p->pent->v.flags & FL_KILLME ))
			RemovePiece( p );
		else if( p->body == PJ_NONE )
			CreatePiece( p );
	}

	// new ones, and those from a saved game
	for( int i = gpGlobals->maxClients + 1; i < gpGlobals->maxEntities; i++ )
	{
		edict_t *pent = INDEXENT( i );

		if( !pent || pent->free || !( pent->v.flags & FL_MONSTER ) || pent->v.deadflag != DEAD_DEAD || ( pent->v.flags & FL_KILLME ) || ( pent->v.effects & EF_NODRAW ))
			continue;

		CBaseMonster *pMonster = Monster( pent );
		if( pMonster && pMonster->m_fRagdoll && !FindRagdoll( i ) && !CreateRagdoll( pent, pMonster ))
		{
			// lie there like the original corpse
			pMonster->m_fRagdoll = 0;
			pent->v.solid = SOLID_NOT;
		}
	}

	ApplyEvents();
}

static void WaterForce( pjbody_t body, float mass, float gravity, float dt )
{
	PJ_Impulse( body, Vector( 0, 0, mass * gravity * 1.12f * dt ), NULL );
	PJ_Damp( body, 1.0f - Q_min( 3.0f * dt, 0.5f ), 1.0f - Q_min( 3.0f * dt, 0.5f ));
}

void Rag_Forces( float gravity, float dt )
{
	for( int i = 0; i < MAX_RAGDOLLS; i++ )
	{
		ragdoll_t *r = &g_ragdolls[i];

		if( !r->pent || r->asleep )
			continue;

		const bool check = gpGlobals->time >= r->nextwater || r->nextwater > gpGlobals->time + 1.0f;
		if( check )
			r->nextwater = gpGlobals->time + 0.08f;
		for( int j = 0; j < r->model->numparts; j++ )
		{
			if( check )
			{
				Vector center;
				PJ_GetCenter( r->bodies[j], center );
				r->wet[j] = InWater( center );
			}
			if( r->wet[j] )
				WaterForce( r->bodies[j], r->model->parts[j].mass, gravity, dt );
		}
	}

	for( int i = 0; i < MAX_PIECES; i++ )
	{
		piece_t *p = &g_pieces[i];

		if( !p->pent || p->body == PJ_NONE || p->asleep )
			continue;
		if( gpGlobals->time >= p->nextwater || p->nextwater > gpGlobals->time + 1.0f )
		{
			p->nextwater = gpGlobals->time + 0.08f;
			p->wet = InWater( p->pent->v.origin );
		}
		if( p->wet )
		{
			// only wood floats
			const bool light = p->density < 50.0f;
			WaterForce( p->body, light ? PieceMass( p ) : 0.0f, gravity, dt );
		}
	}
}

void Rag_WriteBack( float dt )
{
	for( int i = 0; i < MAX_RAGDOLLS; i++ )
	{
		if( g_ragdolls[i].pent )
			UpdateRagdoll( &g_ragdolls[i], dt );
	}
	for( int i = 0; i < MAX_PIECES; i++ )
	{
		if( g_pieces[i].pent && g_pieces[i].body != PJ_NONE )
			UpdatePiece( &g_pieces[i], dt );
	}
}

static bool Inside( const Vector &p, const Vector &mins, const Vector &maxs, float add )
{
	return p.x > mins.x - add && p.x < maxs.x + add && p.y > mins.y - add && p.y < maxs.y + add && p.z > mins.z - add && p.z < maxs.z + add;
}

static bool KickBody( pjbody_t body, float mass, float want, float accel, const Vector &mins, const Vector &maxs, const Vector &dir, float dt )
{
	Vector center, vel, turn;

	PJ_GetCenter( body, center );
	if( !Inside( center, mins, maxs, 3.0f ))
		return false;

	PJ_GetVelocity( body, vel, turn );
	const float along = DotProduct( vel, dir );
	if( along >= want )
		return false;
	PJ_Impulse( body, dir * ( Q_min( want - along, accel * dt ) * mass ), NULL );
	return true;
}

// somebody walks through
void Rag_Kick( const Vector &mins, const Vector &maxs, const Vector &velocity, float dt )
{
	Vector dir = velocity;
	dir.z = 0.0f;
	const float speed = dir.Length();

	if( speed < 40.0f || speed > 1500.0f )
		return;
	dir = dir * ( 1.0f / speed );

	for( int i = 0; i < MAX_RAGDOLLS; i++ )
	{
		ragdoll_t *r = &g_ragdolls[i];

		if( !r->pent || !( r->pent->v.absmin.x < maxs.x && r->pent->v.absmax.x > mins.x && r->pent->v.absmin.y < maxs.y && r->pent->v.absmax.y > mins.y && r->pent->v.absmin.z < maxs.z && r->pent->v.absmax.z > mins.z ))
			continue;
		for( int j = 0; j < r->model->numparts; j++ )
		{
			if( KickBody( r->bodies[j], r->model->parts[j].mass, speed * 0.3f, 1500.0f, mins, maxs, dir, dt ))
			{
				r->asleep = false;
				r->calm = 0.0f;
			}
		}
	}

	for( int i = 0; i < MAX_PIECES; i++ )
	{
		piece_t *p = &g_pieces[i];

		if( p->pent && p->body != PJ_NONE && Inside( p->pent->v.origin, mins, maxs, 24.0f )
			&& KickBody( p->body, PieceMass( p ), speed * 0.8f, 4000.0f, mins, maxs, ( dir + Vector( 0, 0, 0.25f )).Normalize(), dt ))
		{
			p->asleep = false;
			p->calm = 0.0f;
		}
	}
}

bool Rag_Contact( int entindex, float speed )
{
	ragdoll_t *r = FindRagdoll( entindex );

	if( r )
	{
		if( speed > 130.0f && ( gpGlobals->time >= r->nextsound || r->nextsound > gpGlobals->time + 1.0f ))
		{
			r->nextsound = gpGlobals->time + 0.35f;
			EMIT_SOUND_DYN( r->pent, CHAN_BODY, RANDOM_LONG( 0, 1 ) ? "common/bodydrop3.wav" : "common/bodydrop4.wav",
				Q_min( speed / 500.0f, 1.0f ) * ( r->model->mass < 15.0f ? 0.4f : 1.0f ), ATTN_NORM, 0, r->model->mass < 15.0f ? 130 : 95 );
		}
		return true;
	}

	for( int i = 0; i < MAX_PIECES; i++ )
	{
		piece_t *p = &g_pieces[i];

		if( !p->pent || ENTINDEX( p->pent ) != entindex )
			continue;
		if( speed > 90.0f && ( gpGlobals->time >= p->nextsound || p->nextsound > gpGlobals->time + 1.0f ))
		{
			p->nextsound = gpGlobals->time + 0.25f;
			( (CGib *)CBaseEntity::Instance( p->pent ))->PhysImpact( speed );
		}
		return true;
	}
	return false;
}

bool Rag_Trace( int entindex, const Vector &start, const Vector &end, float *fraction, Vector &normal )
{
	const ragdoll_t *r = FindRagdoll( entindex );
	bool hit = false;

	*fraction = 1.0f;
	for( int i = 0; r && i < r->model->numparts; i++ )
	{
		float f;
		Vector n;

		if( PJ_Ray( r->bodies[i], start, end, &f, n ) && f < *fraction )
		{
			*fraction = f;
			normal = n;
			hit = true;
		}
	}
	return hit;
}

// for phys_debug
void Rag_Print( void )
{
	int pieces = 0, awake = 0;

	for( int i = 0; i < MAX_RAGDOLLS; i++ )
	{
		const ragdoll_t *r = &g_ragdolls[i];
		if( !r->pent )
			continue;
		float worst = 0.0f, fastest = 0.0f;
		for( int j = 0; j < r->model->numparts; j++ )
		{
			Vector pos, vel, turn;
			quat_t q;
			PJ_GetQuat( r->bodies[j], pos, &q.x );
			PJ_GetVelocity( r->bodies[j], vel, turn );
			fastest = Q_max( fastest, vel.Length() );
			worst = Q_max( worst, ( pos - r->pent->v.origin ).Length() );
		}
		ALERT( at_console, "rag %.2f %d %s org %.0f %.0f %.0f size %.0f %.0f %.0f reach %.0f speed %.0f %s health %.0f\n", gpGlobals->time, ENTINDEX( r->pent ), STRING( r->pent->v.classname ),
			r->pent->v.origin.x, r->pent->v.origin.y, r->pent->v.origin.z, r->pent->v.size.x, r->pent->v.size.y, r->pent->v.size.z, worst, fastest, r->asleep ? "asleep" : "awake", r->pent->v.health );
	}
	for( int i = 0; i < MAX_PIECES; i++ )
	{
		if( g_pieces[i].pent )
		{
			pieces++;
			awake += !g_pieces[i].asleep;
		}
	}
	if( pieces )
		ALERT( at_console, "rag %.2f pieces %d awake %d\n", gpGlobals->time, pieces, awake );
}

void Rag_RegisterCvars( void )
{
	CVAR_REGISTER( &phys_ragdolls );
	CVAR_REGISTER( &phys_debris );
	CVAR_REGISTER( &phys_debris_time );
	CVAR_REGISTER( &phys_debris_max );
	CVAR_REGISTER( &phys_ragdoll_force );
}

// the simulation is gone, the bodies with it
void Rag_Shutdown( void )
{
	memset( g_ragdolls, 0, sizeof( g_ragdolls ));
	memset( g_pieces, 0, sizeof( g_pieces ));
	memset( &g_lasttrace, 0, sizeof( g_lasttrace ));
	g_numhits = g_numblasts = 0;
}
