/*
physics.cpp: rigid body physics for func_pushable

Objects are simulated with Jolt at the end of every server frame, after doors, trains and monsters have moved.
The world is a static triangle mesh, other solid brush entities are moving meshes, players and monsters are boxes.
Everything else in the game sees an object through SOLID_CUSTOM: traces against it end up in Phys_ClipMove below,
where it is an oriented box.
*/
#include <chrono>
#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "player.h"
#include "gamerules.h"
#include "enginefeatures_ext.h"
#include "pm_defs.h"
#include "physint.h"
#include "physics.h"
#include "phys_jolt.h"
#include "ragdoll.h"

cvar_t phys_pushables = { "phys_pushables", "1", FCVAR_SERVER };	// 0 is the original sliding code, for new levels
static cvar_t phys_pickup_size = { "phys_pickup_size", "44", FCVAR_SERVER };	// longest side of an object that can be carried
static cvar_t phys_pickup_mass = { "phys_pickup_mass", "35", FCVAR_SERVER };	// kg
static cvar_t phys_push_force = { "phys_push_force", "60000", FCVAR_SERVER };	// kg * units / s^2
static cvar_t phys_throw_speed = { "phys_throw_speed", "550", FCVAR_SERVER };
static cvar_t phys_debug = { "phys_debug", "0", FCVAR_SERVER };

#define DIST_EPS	( 1.0f / 32.0f )
#define FRICTION_ACCEL	0.65f	// of gravity, needed to start moving an object on the floor

typedef int (*pfnBrushModelTriangles_t)( int modelindex, float *out, int maxtris );
typedef int (*pfnBrushModelOffset_t)( int modelindex, float *offset );

static server_physics_api_t g_api;
static bool g_haveapi;
static pfnBrushModelTriangles_t g_pfnTriangles;
static pfnBrushModelOffset_t g_pfnOffset;

struct physent_rec_t
{
	bool	used;
	int	serial;
	int	modelindex;
	pjkind_t	kind;
	pjbody_t	body;
	bool	settled;	// kinematic bodies: velocity is already zero
	Vector	origin, angles, velocity;	// what was written to the entity the last time
	Vector	mins, maxs;	// local box

	// objects only
	float	mass, maxspeed, buoyancy;
	Vector	pushdir, pushpoint;
	float	pushspeed, pushtime;
	float	wet;		// submerged fraction
	float	nextcheck, nextsound, nextscrape;
	float	stuck;
	Vector	goodorigin, goodangles;
	edict_t	*letgo;		// just released by this player, doesn't collide until they are apart
};

enum { HOLD_NONE = 0, HOLD_CARRY, HOLD_DRAG };

struct hold_t
{
	int	mode;
	EHANDLE	object;
	float	distance;
	float	yaw;		// player yaw when grabbed
	Vector	angles;		// object angles when grabbed
	Vector	offset;		// from the player to the object
	float	bad;		// seconds since the object got too far away
	float	maxspeed;	// to restore
};

static physent_rec_t *g_recs;
static int g_numrecs;
static bool g_active;
static bool g_steppedonce;
static hold_t g_hold[33];

/*
=================================================================
	ENTITY RECORDS
=================================================================
*/
static physent_rec_t *Rec( const edict_t *pent )
{
	if( !g_active || !pent )
		return NULL;

	const int i = ENTINDEX( (edict_t *)pent );
	if( i <= 0 || i >= g_numrecs || !g_recs[i].used || g_recs[i].serial != pent->serialnumber )
		return NULL;
	return &g_recs[i];
}

static physent_rec_t *ObjectRec( const edict_t *pent )
{
	physent_rec_t *r = Rec( pent );
	return r && r->kind == PJ_OBJECT ? r : NULL;
}

struct basis_t { Vector x, y, z; };

static void AnglesToBasis( const float *a, basis_t &b )
{
	const float d = M_PI_F / 180.0f;
	const float sp = sin( a[0] * d ), cp = cos( a[0] * d ), sy = sin( a[1] * d ), cy = cos( a[1] * d ), sr = sin( a[2] * d ), cr = cos( a[2] * d );

	b.x = Vector( cp * cy, cp * sy, -sp );
	b.y = Vector( sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, sr * cp );
	b.z = Vector( cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp );
}

static Vector Rotate( const basis_t &b, const Vector &v ) { return b.x * v.x + b.y * v.y + b.z * v.z; }

static void SetBounds( edict_t *pent, const physent_rec_t *r )
{
	basis_t b;
	AnglesToBasis( r->angles, b );

	const Vector center = Rotate( b, ( r->mins + r->maxs ) * 0.5f ), half = ( r->maxs - r->mins ) * 0.5f;
	const Vector ext( fabs( b.x.x ) * half.x + fabs( b.y.x ) * half.y + fabs( b.z.x ) * half.z,
		fabs( b.x.y ) * half.x + fabs( b.y.y ) * half.y + fabs( b.z.y ) * half.z,
		fabs( b.x.z ) * half.x + fabs( b.y.z ) * half.y + fabs( b.z.z ) * half.z );

	pent->v.mins = center - ext;
	pent->v.maxs = center + ext;
	pent->v.size = ext * 2.0f;
}

/*
=================================================================
	TRACES
=================================================================
*/
struct sweep_t
{
	bool	hit;
	bool	inside;		// started inside
	float	depth;		// how deep
	float	fraction;
	Vector	normal;
};

// sweeps an axis aligned box against an oriented one
static void SweepBox( const Vector &boxorg, const Vector &boxang, const Vector &bmins, const Vector &bmaxs,
	const Vector &start, const Vector &end, const Vector &mins, const Vector &maxs, sweep_t &out )
{
	basis_t b;
	AnglesToBasis( boxang, b );

	const Vector hb = ( bmaxs - bmins ) * 0.5f, ha = ( maxs - mins ) * 0.5f;
	const Vector p = start + ( mins + maxs ) * 0.5f - ( boxorg + Rotate( b, ( bmins + bmaxs ) * 0.5f ));
	const Vector d = end - start;
	const Vector world[3] = { Vector( 1, 0, 0 ), Vector( 0, 1, 0 ), Vector( 0, 0, 1 ) };
	const Vector box[3] = { b.x, b.y, b.z };
	const bool point = ha.x == 0.0f && ha.y == 0.0f && ha.z == 0.0f;

	float enter = -1e30f, leave = 1e30f, mindepth = 1e30f;
	Vector enternormal, depthnormal;
	bool inside = true;

	out.hit = out.inside = false;
	out.fraction = 1.0f;
	out.depth = 0.0f;

	for( int i = 0; i < 15; i++ )
	{
		Vector n;

		if( i < 3 ) n = box[i];
		else if( point ) break;	// axes of the box are enough for a line
		else if( i < 6 ) n = world[i - 3];
		else
		{
			n = CrossProduct( world[( i - 6 ) / 3], box[( i - 6 ) % 3] );
			const float len = n.Length();
			if( len < 0.01f )
				continue; // parallel, already checked
			n = n * ( 1.0f / len );
		}

		const float r = fabs( n.x ) * ha.x + fabs( n.y ) * ha.y + fabs( n.z ) * ha.z
			+ fabs( DotProduct( n, b.x )) * hb.x + fabs( DotProduct( n, b.y )) * hb.y + fabs( DotProduct( n, b.z )) * hb.z;
		const float s = DotProduct( p, n ), v = DotProduct( d, n );
		const float sign = s < 0.0f ? -1.0f : 1.0f;
		const float gap = fabs( s ) - r;

		if( gap < 0.0f )
		{
			// prefer face normals over edges when it's about the same
			if( -gap < mindepth - ( i >= 6 ? 0.05f : 0.0f ))
			{
				mindepth = -gap;
				depthnormal = n * sign;
			}
		}
		else
		{
			inside = false;
			if( v * sign >= 0.0f )
				return; // separated and not getting closer

			const float t = ( gap - DIST_EPS ) / ( -v * sign );
			if( t > enter + ( i >= 6 ? 0.0001f : 0.0f ))
			{
				enter = t;
				enternormal = n * sign;
			}
			if( gap / ( -v * sign ) > 1.0f )
				return; // too far
		}

		if( v != 0.0f )
		{
			const float t = ( v > 0.0f ? r - s : -r - s ) / v;
			if( t < leave )
				leave = t;
		}
	}

	if( inside )
	{
		out.inside = true;
		out.depth = mindepth;

		// let it move out, but not deeper
		if( DotProduct( d, depthnormal ) < 0.0f )
		{
			out.hit = true;
			out.fraction = 0.0f;
			out.normal = depthnormal;
		}
		return;
	}

	if( enter > leave || enter >= 1.0f )
		return;

	out.hit = true;
	out.fraction = enter < 0.0f ? 0.0f : enter;
	out.normal = enternormal;
}

static void ObjectBox( int entindex, const Vector &mins, const Vector &maxs, const Vector &angles, Vector &bmins, Vector &bmaxs, Vector &bangles )
{
	if( g_active && entindex > 0 && entindex < g_numrecs && g_recs[entindex].used && g_recs[entindex].kind == PJ_OBJECT )
	{
		bmins = g_recs[entindex].mins;
		bmaxs = g_recs[entindex].maxs;
		bangles = angles;
		return;
	}

	// not simulated yet, bounds already include the rotation
	bmins = mins;
	bmaxs = maxs;
	bangles = g_vecZero;
}

static void Phys_ClipMove( edict_t *ent, const float *start, float *mins, float *maxs, const float *end, trace_t *trace )
{
	Vector bmins, bmaxs, bangles;
	sweep_t s;

	ObjectBox( ENTINDEX( ent ), ent->v.mins, ent->v.maxs, ent->v.angles, bmins, bmaxs, bangles );
	SweepBox( ent->v.origin, bangles, bmins, bmaxs, Vector( (float *)start ), Vector( (float *)end ), Vector( mins ), Vector( maxs ), s );

	trace->allsolid = trace->startsolid = false;
	trace->inopen = true;

	// a corpse can be shot, but nobody bumps into it
	if( ent->v.flags & FL_MONSTER )
	{
		float fraction;
		Vector normal;

		if( Vector( mins ) == Vector( maxs ) && Rag_Trace( ENTINDEX( ent ), Vector( (float *)start ), Vector( (float *)end ), &fraction, normal ))
		{
			trace->fraction = fraction;
			trace->endpos = Vector( (float *)start ) + ( Vector( (float *)end ) - Vector( (float *)start )) * fraction;
			trace->plane.normal = normal;
			trace->plane.dist = DotProduct( trace->endpos, normal );
			trace->ent = ent;
		}
		return;
	}

	if( s.inside && s.depth > 1.0f && Vector( (float *)start ) == Vector( (float *)end ))
	{
		trace->allsolid = trace->startsolid = true;
		trace->fraction = 0.0f;
		trace->ent = ent;
	}
	else if( s.hit )
	{
		trace->fraction = s.fraction;
		trace->endpos = Vector( (float *)start ) + ( Vector( (float *)end ) - Vector( (float *)start )) * s.fraction;
		trace->plane.normal = s.normal;
		trace->plane.dist = DotProduct( trace->endpos, s.normal );
		trace->ent = ent;
	}
}

static void Phys_ClipPMove( struct physent_s *pe, const float *start, float *mins, float *maxs, const float *end, struct pmtrace_s *tr )
{
	Vector bmins, bmaxs, bangles;
	sweep_t s;

	ObjectBox( pe->info, pe->mins, pe->maxs, pe->angles, bmins, bmaxs, bangles );
	SweepBox( pe->origin, bangles, bmins, bmaxs, Vector( (float *)start ), Vector( (float *)end ), Vector( mins ), Vector( maxs ), s );

	tr->allsolid = tr->startsolid = false;
	tr->inopen = true;

	if( Rag_IsRagdoll( pe->info ))
		return;

	// a player that is touched by an object must not get stuck, physics will push it out
	if( s.inside && s.depth > 4.0f && Vector( (float *)start ) == Vector( (float *)end ))
	{
		tr->allsolid = tr->startsolid = true;
		tr->fraction = 0.0f;
	}
	else if( s.hit )
	{
		tr->fraction = s.fraction;
		tr->plane.normal = s.normal;
	}
}

static bool Overlaps( const physent_rec_t *r, edict_t *other )
{
	sweep_t s;
	SweepBox( r->origin, r->angles, r->mins, r->maxs, other->v.origin, other->v.origin, other->v.mins, other->v.maxs, s );
	return s.inside;
}

/*
=================================================================
	BODIES
=================================================================
*/
static float *GetTriangles( int modelindex, int *count )
{
	*count = g_pfnTriangles( modelindex, NULL, 0 );
	if( *count <= 0 )
		return NULL;

	float *tris = (float *)malloc( *count * 9 * sizeof( float ));
	if( tris )
		g_pfnTriangles( modelindex, tris, *count );
	return tris;
}

static void RemoveRec( physent_rec_t *r )
{
	// things that were resting on it have to fall
	if( r->kind != PJ_CHARACTER )
	{
		const Vector ext = Vector( 1, 1, 1 ) * ( Q_max( r->mins.Length(), r->maxs.Length() ) + 8.0f );
		PJ_ActivateBox( r->origin - ext, r->origin + ext );
	}

	PJ_Remove( r->body );
	memset( r, 0, sizeof( *r ));
}

static bool WantedKind( edict_t *pent, pjkind_t *kind )
{
	const entvars_t *v = &pent->v;

	if( v->flags & FL_KILLME )
		return false;

	if( v->solid == SOLID_CUSTOM )
	{
		*kind = PJ_OBJECT;
		return !( v->flags & FL_MONSTER );	// ragdolls are in ragdoll.cpp
	}

	if( v->solid == SOLID_BSP )
	{
		*kind = PJ_MOVER;
		return v->modelindex > 1 && !( v->flags & FL_MONSTERCLIP );
	}

	if(( v->flags & ( FL_CLIENT | FL_MONSTER )) && ( v->solid == SOLID_SLIDEBOX || v->solid == SOLID_BBOX ))
	{
		*kind = PJ_CHARACTER;
		return v->deadflag == DEAD_NO && v->movetype != MOVETYPE_NOCLIP && v->size.x > 1.0f && v->size.z > 1.0f;
	}

	return false;
}

static void CreateRec( edict_t *pent, int index, pjkind_t kind )
{
	physent_rec_t *r = &g_recs[index];
	physparams_t params;

	memset( r, 0, sizeof( *r ));
	r->serial = pent->serialnumber;
	r->modelindex = pent->v.modelindex;
	r->kind = kind;
	r->origin = r->goodorigin = pent->v.origin;
	r->angles = r->goodangles = pent->v.angles;
	r->body = PJ_NONE;

	if( kind == PJ_CHARACTER )
	{
		float p[8][3];

		r->mins = pent->v.mins;
		r->maxs = pent->v.maxs;
		for( int i = 0; i < 8; i++ )
		{
			p[i][0] = ( i & 1 ) ? r->maxs.x : r->mins.x;
			p[i][1] = ( i & 2 ) ? r->maxs.y : r->mins.y;
			p[i][2] = ( i & 4 ) ? r->maxs.z : r->mins.z;
		}
		r->angles = g_vecZero;
		r->body = PJ_CreateHull( kind, index, p[0], 8, r->origin, r->angles, 0.0f );
	}
	else
	{
		int count;
		float *tris;

		if( kind == PJ_OBJECT && !Pushable_GetParams( pent, &params ))
			return;
		if(( tris = GetTriangles( r->modelindex, &count )) == NULL )
			return;

		r->mins = r->maxs = Vector( tris );
		for( int i = 1; i < count * 3; i++ )
		{
			for( int j = 0; j < 3; j++ )
			{
				r->mins[j] = Q_min( r->mins[j], tris[i * 3 + j] );
				r->maxs[j] = Q_max( r->maxs[j], tris[i * 3 + j] );
			}
		}

		if( kind == PJ_MOVER )
			r->body = PJ_CreateMesh( kind, index, tris, count, r->origin, r->angles );
		else
		{
			const Vector size = r->maxs - r->mins;

			// boxes are hollow: a crate of 64 units is about 60 kg, a metal barrel is 40 kg
			r->mass = size.x * size.y * size.z / 64000.0f * ( params.wood ? 15.0f : 25.0f );
			r->mass = Q_min( Q_max( r->mass, 2.0f ), 400.0f );
			r->maxspeed = params.maxspeed;
			r->buoyancy = params.buoyancy;
			r->body = PJ_CreateHull( kind, index, tris, count * 3, r->origin, r->angles, r->mass );

			if( r->body == PJ_NONE )
			{
				ALERT( at_console, "physics: bad shape of %s\n", STRING( pent->v.model ));
				float p[8][3];
				for( int i = 0; i < 8; i++ )
				{
					p[i][0] = ( i & 1 ) ? r->maxs.x : r->mins.x;
					p[i][1] = ( i & 2 ) ? r->maxs.y : r->mins.y;
					p[i][2] = ( i & 4 ) ? r->maxs.z : r->mins.z;
				}
				r->body = PJ_CreateHull( kind, index, p[0], 8, r->origin, r->angles, r->mass );
			}
		}
		free( tris );
	}

	if( r->body == PJ_NONE )
		return;

	r->used = true;

	if( kind == PJ_OBJECT )
	{
		r->velocity = pent->v.velocity;
		PJ_SetVelocity( r->body, r->velocity );
		SetBounds( pent, r );

		// saved while somebody was holding it
		if( pent->v.owner )
		{
			if( pent->v.owner->v.flags & FL_CLIENT )
				r->letgo = pent->v.owner;
			else
				pent->v.owner = NULL;
		}
		g_api.pfnLinkEdict( pent, false );
	}
}

static bool StartWorld( void )
{
	int count;
	float *tris;

	if( !Phys_Available() )
		return false;

	if( !g_recs || g_numrecs != gpGlobals->maxEntities )
	{
		free( g_recs );
		g_numrecs = gpGlobals->maxEntities;
		g_recs = (physent_rec_t *)calloc( g_numrecs, sizeof( *g_recs ));
		if( !g_recs )
			return false;
	}
	memset( g_recs, 0, g_numrecs * sizeof( *g_recs ));

	if(( tris = GetTriangles( 1, &count )) == NULL )
		return false;

	PJ_Init();
	const bool ok = PJ_CreateMesh( PJ_WORLD, 0, tris, count, g_vecZero, g_vecZero ) != PJ_NONE;
	free( tris );

	if( !ok )
	{
		PJ_Shutdown();
		return false;
	}

	g_active = true;
	g_steppedonce = false;
	return true;
}

/*
=================================================================
	HOLDING
=================================================================
*/
static hold_t *Hold( CBasePlayer *pPlayer )
{
	const int i = pPlayer->entindex();
	return &g_hold[i > 0 && i <= 32 ? i : 0];
}

static void Release( CBasePlayer *pPlayer )
{
	hold_t *h = Hold( pPlayer );
	CBaseEntity *pObject = h->object;

	if( h->mode == HOLD_DRAG )
		g_engfuncs.pfnSetClientMaxspeed( pPlayer->edict(), h->maxspeed );

	if( h->mode && pObject )
	{
		physent_rec_t *r = ObjectRec( pObject->edict() );
		if( r )
		{
			PJ_SetHeld( r->body, false );
			if( h->mode == HOLD_CARRY )
				r->letgo = pPlayer->edict();
		}
	}

	h->mode = HOLD_NONE;
	h->object = NULL;
}

static Vector HoldPoint( CBasePlayer *pPlayer, const hold_t *h, const physent_rec_t *r )
{
	Vector ang = pPlayer->pev->v_angle;

	ang.x = Q_min( Q_max( ang.x, -70.0f ), 70.0f );
	ang.z = 0.0f;
	UTIL_MakeVectors( ang );

	Vector pos = pPlayer->EyePosition() + gpGlobals->v_forward * h->distance - Vector( 0, 0, 4 );

	// not into the floor
	const float floor = pPlayer->pev->absmin.z + 2.0f + ( r->maxs.z - r->mins.z ) * 0.5f;
	if( pos.z < floor )
		pos.z = floor;
	return pos;
}

void Phys_Grab( CBasePlayer *pPlayer, CBaseEntity *pObject )
{
	hold_t *h = Hold( pPlayer );
	physent_rec_t *r = ObjectRec( pObject->edict() );

	if( !r || h->mode || !pPlayer->IsAlive() )
		return;

	// can't lift what you're standing on, or what somebody else has
	if( pPlayer->pev->groundentity == pObject->edict() || pObject->pev->owner )
		return;

	const Vector size = r->maxs - r->mins;
	const float longest = Q_max( size.x, Q_max( size.y, size.z ));
	Vector center;

	PJ_GetCenter( r->body, center );
	h->object = pObject;
	h->yaw = pPlayer->pev->v_angle.y;
	h->angles = r->angles;
	h->offset = center - pPlayer->pev->origin;
	h->bad = 0.0f;
	h->maxspeed = pPlayer->pev->maxspeed;

	if( longest <= phys_pickup_size.value && r->mass <= phys_pickup_mass.value )
	{
		h->mode = HOLD_CARRY;
		h->distance = 30.0f + longest * 0.75f;
		pObject->pev->owner = pPlayer->edict();	// the player doesn't collide with it
		r->letgo = NULL;
	}
	else
	{
		h->mode = HOLD_DRAG;
		// +use slows down to a third
		g_engfuncs.pfnSetClientMaxspeed( pPlayer->edict(), Q_max( 60.0f, Q_min( r->maxspeed, 107.0f )) * 3.0f );
		Pushable_ScrapeSound( pObject->edict() );
	}
	PJ_SetHeld( r->body, h->mode == HOLD_CARRY );
}

bool Phys_PlayerUse( CBasePlayer *pPlayer )
{
	hold_t *h = Hold( pPlayer );

	if( !g_active )
		return false;

	if( h->mode == HOLD_DRAG )
		return ( pPlayer->pev->button & IN_USE ) != 0;

	if( !( pPlayer->m_afButtonPressed & IN_USE ))
		return h->mode == HOLD_CARRY;

	if( h->mode == HOLD_CARRY )
	{
		Release( pPlayer );
		return true;
	}

	// what is exactly under the crosshair goes first
	TraceResult tr;
	UTIL_MakeVectors( pPlayer->pev->v_angle );
	const Vector eye = pPlayer->EyePosition();
	UTIL_TraceLine( eye, eye + gpGlobals->v_forward * 80.0f, dont_ignore_monsters, pPlayer->edict(), &tr );

	if( tr.flFraction < 1.0f && ObjectRec( tr.pHit ))
	{
		Phys_Grab( pPlayer, CBaseEntity::Instance( tr.pHit ));
		if( h->mode )
		{
			EMIT_SOUND( pPlayer->edict(), CHAN_ITEM, "common/wpn_select.wav", 0.4, ATTN_NORM );
			return true;
		}
	}
	return false;
}

void Phys_PlayerPreThink( CBasePlayer *pPlayer )
{
	hold_t *h = Hold( pPlayer );

	if( !h->mode )
		return;

	CBaseEntity *pObject = h->object;
	physent_rec_t *r = pObject ? ObjectRec( pObject->edict() ) : NULL;

	if( !r || !pPlayer->IsAlive() || pPlayer->m_pTank != 0 || pPlayer->pev->groundentity == pObject->edict() || h->bad > 0.35f
		|| ( h->mode == HOLD_DRAG && !( pPlayer->pev->button & IN_USE )))
	{
		Release( pPlayer );
		return;
	}

	if( h->mode != HOLD_CARRY )
		return;

	if( pPlayer->m_afButtonPressed & ( IN_ATTACK | IN_ATTACK2 ))
	{
		const bool toss = ( pPlayer->m_afButtonPressed & IN_ATTACK ) != 0;

		Release( pPlayer );
		if( toss )
		{
			UTIL_MakeVectors( pPlayer->pev->v_angle );
			// heavy things don't fly as far
			const float speed = phys_throw_speed.value * Q_min( 1.0f, 0.4f + 6.0f / r->mass );
			PJ_SetVelocity( r->body, pPlayer->pev->velocity + gpGlobals->v_forward * speed );
		}
		pPlayer->m_flNextAttack = 0.5f;
		return;
	}

	// both hands are busy. The use key and the flashlight normally wait for the weapon, so handle them here
	pPlayer->m_flNextAttack = Q_max( pPlayer->m_flNextAttack, 0.2f );
	pPlayer->ImpulseCommands();
}

/*
=================================================================
	FORCES
=================================================================
*/
static Vector WishDir( CBasePlayer *pPlayer )
{
	const int b = pPlayer->pev->button;
	UTIL_MakeVectors( Vector( 0, pPlayer->pev->v_angle.y, 0 ));

	Vector dir = gpGlobals->v_forward * (float)((( b & IN_FORWARD ) != 0 ) - (( b & IN_BACK ) != 0 ))
		+ gpGlobals->v_right * (float)((( b & IN_MOVERIGHT ) != 0 ) - (( b & IN_MOVELEFT ) != 0 ));
	dir.z = 0;
	return dir.Length() > 0.0f ? dir.Normalize() : g_vecZero;
}

void Phys_Touch( CBaseEntity *pObject, CBaseEntity *pOther )
{
	physent_rec_t *r = ObjectRec( pObject->edict() );

	if( !r || pOther->pev->groundentity == pObject->edict() )
		return;

	Vector dir;
	float speed;

	if( pOther->IsPlayer() )
	{
		CBasePlayer *pPlayer = (CBasePlayer *)pOther;

		if( Hold( pPlayer )->mode && (CBaseEntity *)Hold( pPlayer )->object == pObject )
			return;
		dir = WishDir( pPlayer );
		speed = Q_min( r->maxspeed, 200.0f );

		if( !( pPlayer->pev->flags & FL_ONGROUND ) && pPlayer->pev->waterlevel < 1 )
			speed *= 0.5f;
	}
	else if( pOther->pev->flags & FL_MONSTER )
	{
		dir = pOther->pev->velocity;
		dir.z = 0;
		speed = Q_min( dir.Length() * 0.5f, r->maxspeed );
		dir = dir.Length() > 1.0f ? dir.Normalize() : g_vecZero;
	}
	else return;

	if( dir == g_vecZero || speed < 1.0f )
		return;

	// push straight into the touched side
	const Vector center = pObject->Center();
	const Vector to = center - pOther->pev->origin;
	Vector n = gpGlobals->trace_plane_normal;

	n.z = 0;
	if( n.Length() > 0.3f )
	{
		n = n.Normalize();
		if( DotProduct( n, to ) > 0.0f )
			n = n * -1.0f;
		n = n * -1.0f;
	}
	else n = dir;

	const float d = DotProduct( n, dir );
	if( d < 0.2f )
		return;

	// where it is touched, for turning
	Vector side( -n.y, n.x, 0 );
	const float half = 0.5f * Q_min( pObject->pev->size.x, pObject->pev->size.y );
	const float off = Q_min( Q_max( DotProduct( to * -1.0f, side ), -half ), half );

	r->pushdir = n;
	r->pushspeed = speed * d;
	r->pushpoint = side * ( off * 0.35f );
	r->pushtime = 0.06f;
	PJ_Activate( r->body );
}

void Phys_Damage( CBaseEntity *pObject, entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType )
{
	physent_rec_t *r = ObjectRec( pObject->edict() );
	const entvars_t *from = pevInflictor ? pevInflictor : pevAttacker;

	if( !r || !from || ( bitsDamageType & ( DMG_DROWN | DMG_POISON | DMG_NERVEGAS | DMG_RADIATION | DMG_CRUSH )))
		return;

	const bool blast = ( bitsDamageType & DMG_BLAST ) != 0;
	Vector dir = pObject->Center() - ( from->flags & FL_CLIENT ? from->origin + from->view_ofs : from->origin );

	if( dir.Length() < 1.0f )
		return;
	dir = dir.Normalize();
	if( blast )
		dir = ( dir + Vector( 0, 0, 0.4f )).Normalize();

	const float speed = Q_min( flDamage * ( blast ? 300.0f : 120.0f ) / r->mass, 500.0f );
	PJ_Activate( r->body );

	// off center, so it spins a little
	PJ_Impulse( r->body, dir * ( speed * r->mass ), pObject->Center() + Vector( RANDOM_FLOAT( -4, 4 ), RANDOM_FLOAT( -4, 4 ), RANDOM_FLOAT( -4, 4 )));
}

// accelerates horizontally towards a velocity, with a limited force
static void DriveTo( physent_rec_t *r, const Vector &want, const Vector &vel, const Vector &offset, float gravity, float dt )
{
	Vector dv( want.x - vel.x, want.y - vel.y, 0 );
	const float limit = ( gravity * FRICTION_ACCEL * 1.1f + phys_push_force.value / r->mass ) * dt;
	const float len = dv.Length();
	Vector center;

	if( len < 0.01f )
		return;
	if( len > limit )
		dv = dv * ( limit / len );

	PJ_GetCenter( r->body, center );
	PJ_Push( r->body, dv * r->mass, center + offset );
}

static float WaterSurface( const Vector &pos, float bottom, float top )
{
	if( UTIL_PointContents( Vector( pos.x, pos.y, bottom )) > CONTENTS_WATER || UTIL_PointContents( Vector( pos.x, pos.y, bottom )) < CONTENTS_LAVA )
		return bottom;

	const int c = UTIL_PointContents( Vector( pos.x, pos.y, top ));
	if( c <= CONTENTS_WATER && c >= CONTENTS_LAVA )
		return top + 1000.0f;

	for( int i = 0; i < 7; i++ )
	{
		const float mid = ( bottom + top ) * 0.5f;
		const int m = UTIL_PointContents( Vector( pos.x, pos.y, mid ));

		if( m <= CONTENTS_WATER && m >= CONTENTS_LAVA ) bottom = mid;
		else top = mid;
	}
	return bottom;
}

// returns the submerged fraction. Applies forces if dt isn't zero
static float Buoyancy( physent_rec_t *r, const Vector &pos, const Vector &ang, float gravity, float dt )
{
	basis_t b;
	AnglesToBasis( ang, b );

	const Vector half = ( r->maxs - r->mins ) * 0.5f;
	const Vector center = pos + Rotate( b, ( r->mins + r->maxs ) * 0.5f );
	const float ext = fabs( b.x.z ) * half.x + fabs( b.y.z ) * half.y + fabs( b.z.z ) * half.z;
	const float surface = WaterSurface( center, center.z - ext, center.z + ext );
	const float s = Q_max( ext * 0.5f, 1.0f );
	float total = 0.0f;

	if( surface <= center.z - ext )
		return 0.0f;

	// the same depth as with the original code, where velocity grew by this value for every unit under water
	const float up = Q_min( r->buoyancy * ext * 2.0f, gravity * 2.0f );

	for( int i = 0; i < 8; i++ )
	{
		const Vector local(( i & 1 ) ? half.x : -half.x, ( i & 2 ) ? half.y : -half.y, ( i & 4 ) ? half.z : -half.z );
		const Vector p = center + Rotate( b, local * 0.5f );
		const float f = Q_min( Q_max(( surface - ( p.z - s )) / ( 2.0f * s ), 0.0f ), 1.0f );

		total += f / 8.0f;
		if( dt > 0.0f && f > 0.0f && up > 0.0f )
			PJ_Impulse( r->body, Vector( 0, 0, r->mass * up * f / 8.0f * dt ), p );
	}

	if( dt > 0.0f )
		PJ_Damp( r->body, 1.0f - Q_min( 5.0f * total * dt, 0.5f ), 1.0f - Q_min( 5.0f * total * dt, 0.5f ));
	return total;
}

static void ObjectForces( edict_t *pent, physent_rec_t *r, float gravity, float dt )
{
	Vector pos, ang, vel, angvel;

	if( !PJ_IsActive( r->body ))
		return;

	PJ_Get( r->body, pos, ang, vel, angvel );
	r->wet = Buoyancy( r, pos, ang, gravity, dt );

	if( r->pushtime > 0.0f )
	{
		r->pushtime -= dt;

		// only along the push
		const float along = DotProduct( vel, r->pushdir );
		if( along < r->pushspeed )
			DriveTo( r, vel + r->pushdir * ( r->pushspeed - along ), vel, r->pushpoint, gravity, dt );
	}

	// trigger_push and others
	if( pent->v.basevelocity != g_vecZero )
	{
		const Vector base = pent->v.basevelocity;
		const Vector dir = base.Normalize();
		const float along = DotProduct( vel, dir ), want = base.Length();

		if( along < want )
			PJ_Impulse( r->body, dir * ( Q_min( want - along, 2000.0f * dt ) * r->mass ), NULL );
	}
}

static void HoldForces( CBasePlayer *pPlayer, hold_t *h, float gravity, float dt )
{
	CBaseEntity *pObject = h->object;
	physent_rec_t *r = pObject ? ObjectRec( pObject->edict() ) : NULL;
	Vector pos, ang, vel, angvel, center;

	if( !r )
		return;

	const float turn = UTIL_AngleDiff( pPlayer->pev->v_angle.y, h->yaw );
	Vector wantang = h->angles;
	wantang.y += turn;

	PJ_Activate( r->body );
	PJ_Get( r->body, pos, ang, vel, angvel );
	PJ_GetCenter( r->body, center );

	if( h->mode == HOLD_CARRY )
	{
		const Vector delta = HoldPoint( pPlayer, h, r ) - center;
		const float dist = delta.Length();
		Vector want = delta * Q_min( 1.0f / dt, 22.0f );

		if( want.Length() > 700.0f )
			want = want.Normalize() * 700.0f;

		// with limited strength, otherwise it shakes when pressed against a wall
		want = want + pPlayer->pev->velocity - vel;
		if( want.Length() > 7000.0f * dt )
			want = want.Normalize() * ( 7000.0f * dt );
		PJ_SetVelocity( r->body, vel + want );
		PJ_TurnTowards( r->body, wantang, 14.0f, 12.0f );

		h->bad = dist > h->distance ? h->bad + dt : 0.0f;
	}
	else
	{
		const float rad = turn * M_PI_F / 180.0f;
		const Vector offset( h->offset.x * cos( rad ) - h->offset.y * sin( rad ), h->offset.x * sin( rad ) + h->offset.y * cos( rad ), 0 );
		Vector delta = pPlayer->pev->origin + offset - center;
		const float top = Q_max( 60.0f, Q_min( r->maxspeed, 200.0f ));

		delta.z = 0;
		Vector want = delta * 7.0f + WishDir( pPlayer ) * Q_min( top, 100.0f );
		if( want.Length() > top * 1.2f )
			want = want.Normalize() * ( top * 1.2f );
		DriveTo( r, want, vel, g_vecZero, gravity, dt );

		// turn with the player
		const float yawdiff = UTIL_AngleDiff( wantang.y, ang.y );
		const float limit = ( 25.0f + phys_push_force.value / ( r->mass * 100.0f )) * dt; // friction alone takes about 15
		if( fabs( ang.x ) < 60.0f )
		{
			const float w = Q_min( Q_max( yawdiff * 0.1f, -1.5f ), 1.5f ) - angvel.z;
			angvel.z += Q_min( Q_max( w, -limit ), limit );
			PJ_SetAngularVelocity( r->body, angvel );
		}

		h->bad = ( delta.Length() > 48.0f || fabs( center.z - pPlayer->pev->origin.z ) > 90.0f ) ? h->bad + dt : 0.0f;
	}
}

// weight of players and monsters that stand on an object
static void RiderForces( edict_t *rider, float gravity, float dt )
{
	physent_rec_t *r = ObjectRec( rider->v.groundentity );
	Vector center;

	if( !r || !PJ_IsActive( r->body ))
		return;

	// closer to the middle than it really is, otherwise it's hard to stand on small crates
	PJ_GetCenter( r->body, center );
	Vector p = center + ( rider->v.origin - center ) * 0.4f;
	p.z = center.z;
	PJ_Impulse( r->body, Vector( 0, 0, -Q_min( 80.0f, r->mass ) * gravity * dt ), p );
}

/*
=================================================================
	FRAME
=================================================================
*/
static void SyncEntities( float dt )
{
	for( int i = 1; i < g_numrecs; i++ )
	{
		edict_t *pent = INDEXENT( i );
		physent_rec_t *r = &g_recs[i];
		pjkind_t kind;

		const bool wanted = pent && !pent->free && WantedKind( pent, &kind );

		if( r->used )
		{
			if( !wanted || kind != r->kind || r->serial != pent->serialnumber || r->modelindex != pent->v.modelindex
				|| ( kind == PJ_CHARACTER && ( r->mins != pent->v.mins || r->maxs != pent->v.maxs )))
				RemoveRec( r );
		}

		if( !wanted )
			continue;

		if( !r->used )
		{
			// don't try again and again if the model can't have a body
			if( r->serial == pent->serialnumber && r->modelindex == pent->v.modelindex && r->modelindex && r->kind == kind && kind != PJ_CHARACTER )
				continue;
			CreateRec( pent, i, kind );
			if( !r->used )
				continue;
		}

		if( kind == PJ_OBJECT )
		{
			// moved by something else, for example by a teleport
			if( pent->v.origin != r->origin || pent->v.angles != r->angles )
			{
				r->origin = pent->v.origin;
				r->angles = pent->v.angles;
				PJ_Teleport( r->body, r->origin, r->angles );
				SetBounds( pent, r );
			}
			if( pent->v.velocity != r->velocity )
			{
				PJ_Activate( r->body );
				PJ_SetVelocity( r->body, pent->v.velocity );
			}

			// water level can change, and triggers can be turned on
			if( gpGlobals->time >= r->nextcheck || r->nextcheck > gpGlobals->time + 1.0f )
			{
				r->nextcheck = gpGlobals->time + 0.2f;
				if( !PJ_IsActive( r->body ))
				{
					if( fabs( Buoyancy( r, r->origin, r->angles, 800.0f, 0.0f ) - r->wet ) > 0.03f )
						PJ_Activate( r->body );
					g_api.pfnLinkEdict( pent, true );
				}
			}
			if( pent->v.basevelocity != g_vecZero )
				PJ_Activate( r->body );
			continue;
		}

		const Vector angles = kind == PJ_CHARACTER ? g_vecZero : pent->v.angles;
		if( pent->v.origin != r->origin || angles != r->angles )
		{
			if( kind == PJ_CHARACTER && dt > 0.0f )
				Rag_Kick( pent->v.origin + r->mins, pent->v.origin + r->maxs, ( pent->v.origin - r->origin ) * ( 1.0f / dt ), dt );
			if(( pent->v.origin - r->origin ).Length() > 100.0f )
				PJ_Teleport( r->body, pent->v.origin, angles );
			else
				PJ_Move( r->body, pent->v.origin, angles, dt );
			r->origin = pent->v.origin;
			r->angles = angles;
			r->settled = false;
		}
		else if( !r->settled )
		{
			PJ_Move( r->body, r->origin, r->angles, dt );
			r->settled = true;
		}

		if( kind == PJ_MOVER && ( pent->v.flags & FL_CONVEYOR ))
			PJ_SetSurfaceVelocity( r->body, pent->v.movedir * pent->v.speed );
	}
}

static void MoveRider( edict_t *rider, edict_t *pent, const Vector &delta )
{
	if( !( rider->v.flags & FL_CLIENT ))
	{
		// it will land again
		if( delta.Length() > 0.5f )
			rider->v.flags &= ~FL_ONGROUND;
		return;
	}

	TraceResult tr;
	const int solid = pent->v.solid;

	pent->v.solid = SOLID_NOT;
	UTIL_TraceHull( rider->v.origin, rider->v.origin + delta, dont_ignore_monsters, ( rider->v.flags & FL_DUCKING ) ? head_hull : human_hull, rider, &tr );
	pent->v.solid = solid;

	if( !tr.fStartSolid && !tr.fAllSolid )
	{
		rider->v.origin = tr.vecEndPos;
		g_api.pfnLinkEdict( rider, false );
	}
}

static void WriteBack( edict_t *pent, int index, physent_rec_t *r, float dt )
{
	Vector pos, ang, vel, angvel, center;

	if( !PJ_IsActive( r->body ) && r->origin == pent->v.origin && r->velocity == g_vecZero )
		return;

	PJ_Get( r->body, pos, ang, vel, angvel );
	PJ_GetCenter( r->body, center );

	if( ( pos.x != pos.x ) || ( ang.x != ang.x ) || UTIL_PointContents( center ) == CONTENTS_SOLID )
	{
		// went through a wall somehow
		r->stuck += dt;
		if( r->stuck > 0.5f || ( pos.x != pos.x ) || ( ang.x != ang.x ))
		{
			ALERT( at_console, "physics: object %d got out of the world, moved back\n", index );
			PJ_Teleport( r->body, r->goodorigin, r->goodangles );
			PJ_SetVelocity( r->body, g_vecZero );
			PJ_SetAngularVelocity( r->body, g_vecZero );
			PJ_Get( r->body, pos, ang, vel, angvel );
			r->stuck = 0.0f;
		}
	}
	else
	{
		r->stuck = 0.0f;
		r->goodorigin = pos;
		r->goodangles = ang;
	}

	if( !PJ_IsActive( r->body ))
		vel = angvel = g_vecZero;

	const Vector old = r->origin;
	r->origin = pos;
	r->angles = ang;
	r->velocity = vel;

	pent->v.origin = pos;
	pent->v.angles = ang;
	pent->v.velocity = vel;
	pent->v.avelocity = g_vecZero;
	pent->v.basevelocity = g_vecZero;
	pent->v.flags &= ~FL_BASEVELOCITY;
	pent->v.waterlevel = r->wet > 0.9f ? 3 : r->wet > 0.4f ? 2 : r->wet > 0.0f ? 1 : 0;
	SetBounds( pent, r );

	if( pos != old )
	{
		for( int i = 1; i < g_numrecs; i++ )
		{
			if( g_recs[i].used && g_recs[i].kind == PJ_CHARACTER )
			{
				edict_t *rider = INDEXENT( i );
				if( rider->v.groundentity == pent && ( rider->v.flags & FL_ONGROUND ))
					MoveRider( rider, pent, pos - old );
			}
		}
	}

	// dragged or pushed over the floor
	if(( r->pushtime > 0.0f || vel.Length2D() > 30.0f ) && fabs( vel.z ) < 30.0f && vel.Length2D() > 20.0f && r->wet == 0.0f && gpGlobals->time >= r->nextscrape && !pent->v.owner )
	{
		r->nextscrape = gpGlobals->time + 0.7f;
		Pushable_ScrapeSound( pent );
	}

	g_api.pfnLinkEdict( pent, true );
}

static void HandleContacts( void )
{
	const pjcontact_t *c;
	const int count = PJ_GetContacts( &c );

	for( int i = 0; i < count; i++, c++ )
	{
		for( int side = 0; side < 2; side++ )
		{
			const int self = side ? c->b : c->a, other = side ? c->a : c->b;
			if( self <= 0 || Rag_Contact( self, c->speed ))
				continue;

			physent_rec_t *r = &g_recs[self];
			if( !r->used || r->kind != PJ_OBJECT )
				continue;

			edict_t *pent = INDEXENT( self );

			if( c->speed > 70.0f && ( gpGlobals->time >= r->nextsound || r->nextsound > gpGlobals->time + 1.0f ))
			{
				r->nextsound = gpGlobals->time + 0.15f;
				Pushable_ImpactSound( pent, Q_min( 0.2f + c->speed / 600.0f, 1.0f ));
			}

			// a door that closes on an object has to know about it
			if( c->depth > 3.0f && other > 0 && g_recs[other].used && g_recs[other].kind == PJ_MOVER && !g_recs[other].settled )
			{
				DispatchBlocked( INDEXENT( other ), pent );
				g_recs[other].settled = false;
			}
		}
	}
	PJ_ClearContacts();
}

static void EndFrame( void )
{
	float dt = (float)g_api.pfnGetFrameTime();

	if( dt <= 0.0f )
		return;
	if( !g_active && !StartWorld() )
		return;

	dt = Q_min( dt, 0.1f );

	const float gravity = CVAR_GET_FLOAT( "sv_gravity" );
	PJ_SetGravity( gravity );
	SyncEntities( dt );
	Rag_Sync();

	// who doesn't collide with whom
	PJ_ClearIgnored();
	for( int i = 1; i < g_numrecs; i++ )
	{
		physent_rec_t *r = &g_recs[i];

		if( !r->used )
			continue;

		edict_t *pent = INDEXENT( i );

		if( r->kind == PJ_CHARACTER && ( pent->v.flags & FL_ONGROUND ) && ObjectRec( pent->v.groundentity ))
			PJ_Ignore( i, ENTINDEX( pent->v.groundentity ));
		else if( r->kind == PJ_OBJECT && pent->v.owner )
		{
			if( r->letgo && !Overlaps( r, r->letgo ))
			{
				r->letgo = NULL;
				pent->v.owner = NULL;
			}
			else PJ_Ignore( i, ENTINDEX( pent->v.owner ));
		}
	}

	const int steps = Q_min( Q_max( (int)ceil( dt * 90.0f ), 1 ), 9 );
	const float step = dt / steps;

	for( int s = 0; s < steps; s++ )
	{
		for( int i = 1; i < g_numrecs; i++ )
		{
			physent_rec_t *r = &g_recs[i];

			if( !r->used )
				continue;
			if( r->kind == PJ_OBJECT )
				ObjectForces( INDEXENT( i ), r, gravity, step );
			else if( r->kind == PJ_CHARACTER && ( INDEXENT( i )->v.flags & FL_ONGROUND ))
				RiderForces( INDEXENT( i ), gravity, step );
		}

		for( int i = 1; i <= gpGlobals->maxClients && i <= 32; i++ )
		{
			if( !g_hold[i].mode )
				continue;
			CBasePlayer *pPlayer = (CBasePlayer *)UTIL_PlayerByIndex( i );
			if( pPlayer )
				HoldForces( pPlayer, &g_hold[i], gravity, step );
		}

		Rag_Forces( gravity, step );
		PJ_Step( step );
	}

	int active = 0, objects = 0;
	for( int i = 1; i < g_numrecs; i++ )
	{
		if( !g_recs[i].used || g_recs[i].kind != PJ_OBJECT )
			continue;
		objects++;
		active += PJ_IsActive( g_recs[i].body );
		WriteBack( INDEXENT( i ), i, &g_recs[i], dt );
	}

	Rag_WriteBack( dt );
	HandleContacts();

	if( !g_steppedonce )
	{
		g_steppedonce = true;
		ALERT( at_console, "physics: %d objects\n", objects );
	}

	if( phys_debug.value )
	{
		static float next;
		if( gpGlobals->time >= next || next > gpGlobals->time + 1.0f )
		{
			next = gpGlobals->time + phys_debug.value; Rag_Print();
			CBaseEntity *pPlayer = UTIL_PlayerByIndex( 1 );
			if( pPlayer )
			{
				hold_t *h = &g_hold[1];
				CBaseEntity *pHeld = h->object;
				ALERT( at_console, "phys %.2f 1 *0 player org %.1f %.1f %.1f eye %.1f %.1f ground %s hold %d %s\n", gpGlobals->time, pPlayer->pev->origin.x, pPlayer->pev->origin.y, pPlayer->pev->origin.z,
					pPlayer->pev->v_angle.x, pPlayer->pev->v_angle.y, !( pPlayer->pev->flags & FL_ONGROUND ) ? "none" : pPlayer->pev->groundentity ? STRING( pPlayer->pev->groundentity->v.model ) : "world",
					h->mode, h->mode && pHeld ? STRING( pHeld->pev->model ) : "" );
			}
			for( int i = 1; i < g_numrecs; i++ )
			{
				physent_rec_t *r = &g_recs[i];
				if( r->used && r->kind == PJ_OBJECT && ( phys_debug.value < 1.0f || PJ_IsActive( r->body )))
					ALERT( at_console, "phys %.2f %d %s mass %.0f org %.1f %.1f %.1f ang %.1f %.1f %.1f vel %.0f wet %.2f active %d\n", gpGlobals->time, i, STRING( INDEXENT( i )->v.model ),
						r->mass, r->origin.x, r->origin.y, r->origin.z, r->angles.x, r->angles.y, r->angles.z, r->velocity.Length(), r->wet, PJ_IsActive( r->body ));
			}
		}
	}
}

static void Phys_EndFrame( void )
{
	static double total, worst;
	static int frames;

	if( !phys_debug.value )
	{
		EndFrame();
		return;
	}

	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	EndFrame();
	const double ms = std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now() - start ).count();

	total += ms;
	worst = Q_max( worst, ms );
	if( ++frames == 60 )
	{
		ALERT( at_console, "rag time: average %.2f ms, worst %.2f ms\n", total / frames, worst );
		total = worst = 0.0;
		frames = 0;
	}
}

// objects only think here, they are moved at the end of the frame
static int Phys_PhysicsEntity( edict_t *pent )
{
	if( pent->v.solid != SOLID_CUSTOM || !g_active )
		return 0;

	const float now = gpGlobals->time, dt = (float)g_api.pfnGetFrameTime();
	const float think = pent->v.nextthink;

	if( think > 0.0f && think <= now + dt )
	{
		pent->v.nextthink = 0.0f;
		gpGlobals->time = Q_max( think, now );
		DispatchThink( pent );
		gpGlobals->time = now;
	}
	return 1;
}

static unsigned int Phys_CheckFeatures( void )
{
	return ENGINE_RECENTER_PUSHABLES;
}

/*
=================================================================
	INTERFACE
=================================================================
*/
bool Phys_Available( void )
{
	return g_haveapi && ( phys_pushables.value || phys_ragdolls.value || phys_debris.value );
}

bool Phys_ObjectBox( const edict_t *pent, Vector &mins, Vector &maxs )
{
	const physent_rec_t *r = ObjectRec( pent );

	if( !r )
		return false;
	mins = r->mins;
	maxs = r->maxs;
	return true;
}

bool Phys_ModelOffset( int modelindex, Vector &offset )
{
	return g_pfnOffset && g_pfnOffset( modelindex, offset );
}

void Phys_LevelShutdown( void )
{
	memset( g_hold, 0, sizeof( g_hold ));

	if( !g_active )
		return;

	g_active = false;
	Rag_Shutdown();
	PJ_Shutdown();
	free( g_recs );
	g_recs = NULL;
	g_numrecs = 0;
}

void Phys_RegisterCvars( void )
{
	CVAR_REGISTER( &phys_pushables );
	CVAR_REGISTER( &phys_pickup_size );
	CVAR_REGISTER( &phys_pickup_mass );
	CVAR_REGISTER( &phys_push_force );
	CVAR_REGISTER( &phys_throw_speed );
	CVAR_REGISTER( &phys_debug );
	Rag_RegisterCvars();
}

int Server_GetPhysicsInterface( int version, server_physics_api_t *api, physics_interface_t *iface )
{
	g_fIsXash3D = true;

	if( version != SV_PHYSICS_INTERFACE_VERSION || !api || !iface )
		return FALSE;

	// other builds of the engine don't have these
	if( !api->pfnGetNativeObject )
		return FALSE;

	g_pfnTriangles = (pfnBrushModelTriangles_t)api->pfnGetNativeObject( "BrushModelTriangles" );
	g_pfnOffset = (pfnBrushModelOffset_t)api->pfnGetNativeObject( "BrushModelOffset" );
	g_pfnStudioBones = (pfnStudioBones_t)api->pfnGetNativeObject( "StudioBones" );	// optional
	if( !g_pfnTriangles || !g_pfnOffset )
		return FALSE;

	g_api = *api;
	g_haveapi = true;

	iface->version = SV_PHYSICS_INTERFACE_VERSION;
	iface->SV_CheckFeatures = Phys_CheckFeatures;
	iface->SV_PhysicsEntity = Phys_PhysicsEntity;
	iface->ClipMoveToEntity = Phys_ClipMove;
	iface->ClipPMoveToEntity = Phys_ClipPMove;
	iface->SV_EndFrame = Phys_EndFrame;
	return TRUE;
}
