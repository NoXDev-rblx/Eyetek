// phys_jolt.h: thin wrapper around Jolt Physics. Everything here is in Half-Life units and degrees,
// and no Jolt or Half-Life headers are needed, because they can't be included together.
#pragma once
#ifndef PHYS_JOLT_H
#define PHYS_JOLT_H

#define PJ_NONE 0xffffffffu

typedef unsigned int pjbody_t;

enum pjkind_t
{
	PJ_WORLD = 0,	// never moves
	PJ_MOVER,	// doors, trains: moved by the game, pushes objects
	PJ_CHARACTER,	// players and monsters: moved by the game
	PJ_OBJECT,	// moved by physics
	PJ_DEBRIS,	// bodies and pieces: moved by physics, don't touch characters
	PJ_KINDS
};

struct pjcontact_t
{
	int	a, b;	// user values of bodies
	float	speed;	// approach speed for new contacts
	float	depth;	// penetration
};

bool PJ_Init( void );
void PJ_Shutdown( void );
void PJ_SetGravity( float gravity );

pjbody_t PJ_CreateMesh( pjkind_t kind, int user, const float *tris, int numtris, const float *pos, const float *ang );
pjbody_t PJ_CreateHull( pjkind_t kind, int user, const float *points, int numpoints, const float *pos, const float *ang, float mass );
void PJ_Remove( pjbody_t body );

void PJ_Move( pjbody_t body, const float *pos, const float *ang, float dt );	// reach this position in dt, pushing objects
void PJ_Teleport( pjbody_t body, const float *pos, const float *ang );
void PJ_SetSurfaceVelocity( pjbody_t body, const float *vel );	// conveyors
void PJ_Get( pjbody_t body, float *pos, float *ang, float *vel, float *angvel );
void PJ_GetCenter( pjbody_t body, float *center );
void PJ_SetVelocity( pjbody_t body, const float *vel );
void PJ_SetAngularVelocity( pjbody_t body, const float *angvel );	// radians per second
void PJ_Impulse( pjbody_t body, const float *impulse, const float *point );	// point can be NULL
void PJ_Push( pjbody_t body, const float *impulse, const float *point );	// like PJ_Impulse, but never tips the body over
void PJ_Damp( pjbody_t body, float linear, float angular );
void PJ_TurnTowards( pjbody_t body, const float *ang, float rate, float maxspeed );
void PJ_SetHeld( pjbody_t body, bool held );
bool PJ_IsActive( pjbody_t body );
void PJ_Activate( pjbody_t body );
void PJ_ActivateBox( const float *mins, const float *maxs );
// parts of ragdolls and pieces of broken things. Rotations are quaternions (x y z w)
int PJ_CreateGroup( void );	// a ragdoll: its parts, and the joints between them
void PJ_RemoveGroup( int group );	// with all parts
pjbody_t PJ_CreatePart( int group, int user, const float *hulls, const int *counts, int numhulls, const float *pos, const float *quat, float mass );	// group can be -1
void PJ_NoCollide( int group, int part1, int part2 );	// parts in the order of creation
// the child can turn around the axes (in its own space) by these angles in radians, starting from the neutral rotation (in the space of the parent)
void PJ_Join( int group, int parent, int child, const float *neutral, const float *twist, const float *swing, float maxtwist, float maxswing, float maxside, float friction );
void PJ_GetQuat( pjbody_t body, float *pos, float *quat );
void PJ_SetQuat( pjbody_t body, const float *pos, const float *quat );
void PJ_GetVelocity( pjbody_t body, float *vel, float *angvel );
void PJ_GetBounds( pjbody_t body, float *mins, float *maxs );
void PJ_Sleep( pjbody_t body );
bool PJ_Ray( pjbody_t body, const float *start, const float *end, float *fraction, float *normal );
void PJ_ClearIgnored( void );
void PJ_Ignore( int user1, int user2 );	// these two don't collide, valid until PJ_ClearIgnored

void PJ_Step( float dt );
int PJ_GetContacts( const pjcontact_t **contacts );	// since the last call of PJ_ClearContacts
void PJ_ClearContacts( void );
#endif
