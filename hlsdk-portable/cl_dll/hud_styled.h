//
// hud_styled.h - see hud_styled.cpp
//
#pragma once
#if !defined(HUD_STYLED_H)
#define HUD_STYLED_H

#include "hud_style.h"

extern float g_flHudSpeed;

bool HudStyle_Hides( int part );
int HudStyle_ClassicColor( int low, int color );
void HudStyle_Draw( float flTime );

#endif
