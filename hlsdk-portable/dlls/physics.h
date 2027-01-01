// physics.h: rigid body physics for func_pushable, see physics.cpp
#pragma once
#ifndef PHYSICS_H
#define PHYSICS_H

class CBasePlayer;

extern cvar_t phys_pushables;

// can this entity be physical? False on engines without the needed extensions
bool Phys_Available( void );

// offset to add to the origin of a brush model that the engine has moved to its own center
bool Phys_ModelOffset( int modelindex, Vector &offset );

void Phys_LevelShutdown( void );
void Phys_Touch( CBaseEntity *pObject, CBaseEntity *pOther );
void Phys_Damage( CBaseEntity *pObject, entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType );
void Phys_Grab( CBasePlayer *pPlayer, CBaseEntity *pObject );

// player hooks. Phys_PlayerUse returns true if the use key was handled
bool Phys_PlayerUse( CBasePlayer *pPlayer );
void Phys_PlayerPreThink( CBasePlayer *pPlayer );

// implemented by the entities
struct physparams_t
{
	float	maxspeed;	// how fast it can be pushed
	float	buoyancy;	// velocity gained per second and unit of depth
	bool	wood;
};
bool Pushable_GetParams( edict_t *pent, physparams_t *params );	// false if it's not a physical pushable
void Pushable_ImpactSound( edict_t *pent, float volume );
void Pushable_ScrapeSound( edict_t *pent );
#endif
