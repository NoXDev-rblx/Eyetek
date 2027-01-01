// ragdoll_client.h: puts the skeletons of dead monsters where the physics of the server says, see ragdoll_client.cpp
#pragma once
void Ragdoll_Init( void );
void Ragdoll_VidInit( void );
// replaces the bones of the animation. False if this entity isn't a ragdoll
bool Ragdoll_SetupBones( int entindex, int modelindex, const studiohdr_t *hdr, float time, float (*bones)[3][4], float (*light)[3][4] );
