// ragdoll.h: dead monsters and broken things as physical bodies, see ragdoll.cpp
#pragma once
#ifndef RAGDOLL_H
#define RAGDOLL_H

#define RAGDOLL_MAXPARTS	24
#define RAGDOLL_POSE		( RAGDOLL_MAXPARTS * 7 )	// floats: position relative to the entity, quaternion

extern cvar_t phys_ragdolls, phys_debris;
extern int gmsgRagdoll;

typedef int (*pfnStudioBones_t)( int modelindex, const edict_t *e, int sequence, float frame, float (*out)[3][4], int maxbones );
extern pfnStudioBones_t g_pfnStudioBones;

// for the game
bool Rag_Possible( CBaseEntity *pEntity );	// has a skeleton that can become a ragdoll
void Rag_Hit( CBaseEntity *pEntity, entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType );
void Rag_TraceHit( CBaseEntity *pEntity, const Vector &point, const Vector &dir );	// where the next damage comes from
void Rag_Explosion( const Vector &src, float damage, float radius );
bool Rag_AddPiece( CBaseEntity *pEntity, float density );	// moves with its velocity from now on
bool Rag_Break( CBaseEntity *pBreakable, const char *model, int material, const Vector &velocity );

// for physics.cpp
bool Phys_ObjectBox( const edict_t *pent, Vector &mins, Vector &maxs );
void Rag_RegisterCvars( void );
void Rag_Shutdown( void );
void Rag_Print( void );
void Rag_Sync( void );
void Rag_Forces( float gravity, float dt );
void Rag_WriteBack( float dt );
void Rag_Kick( const Vector &mins, const Vector &maxs, const Vector &velocity, float dt );
bool Rag_Contact( int entindex, float speed );	// false if it isn't a ragdoll or a piece
bool Rag_IsRagdoll( int entindex );
bool Rag_Trace( int entindex, const Vector &start, const Vector &end, float *fraction, Vector &normal );
#endif
