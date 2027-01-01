/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*	
*	This product contains software technology licensed from Id 
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc. 
*	All Rights Reserved.
*
*   Use, distribution, and modification of this source code and/or resulting
*   object code is restricted to non-commercial enhancements to products from
*   Valve LLC.  All other use, distribution, or modification is prohibited
*   without written permission from Valve LLC.
*
****/
//
// hud_styled.cpp
//
// A HUD described by huds/<name>.txt. The menu library draws it, here it gets the health, weapons and so on.
// Without a style, or with an engine that doesn't know styles, the original HUD is used.
//
#include "hud.h"
#include "cl_util.h"
#include "ammohistory.h"
#include "hud_style.h"
#include "hud_styled.h"

#include <string.h>
#include <stdio.h>
#include <math.h>

// the macro in cl_util.h leads here
#undef SetCrosshair

extern WEAPON *gpActiveSel;
int HUD_WeaponMaxClip( int id ); // hl_weapons.cpp

float g_flHudSpeed;

static HSPRITE s_hCross;
static wrect_t s_rcCross;
static int s_iCrossColor[3];
static bool s_bCrossHidden;

static const hudStyle_t *Style( void )
{
	static bool looked;
	static const void **slot;

	if( !looked )
	{
		looked = true;
		if( gMobileEngfuncs )
			slot = (const void **)gMobileEngfuncs->pfnGetNativeObject( "HudStyle" );
	}

	const hudStyle_t *style = slot ? (const hudStyle_t *)*slot : NULL;
	return style && style->version == HUDSTYLE_VERSION ? style : NULL;
}

bool HudStyle_Hides( int part )
{
	const hudStyle_t *style = Style();
	const int parts = style ? style->Parts() : -1;

	return parts != -1 && ( parts & part );
}

int HudStyle_ClassicColor( int low, int color )
{
	const hudStyle_t *style = Style();
	const int c = style ? style->Color( low ) : -1;

	return c == -1 ? color : c;
}

static void ApplyCrosshair( void )
{
	const wrect_t none = { 0, 0, 0, 0 };

	s_bCrossHidden = HudStyle_Hides( HUDPART_CROSSHAIR );
	if( s_bCrossHidden ) gEngfuncs.pfnSetCrosshair( 0, none, 0, 0, 0 );
	else gEngfuncs.pfnSetCrosshair( s_hCross, s_rcCross, s_iCrossColor[0], s_iCrossColor[1], s_iCrossColor[2] );
}

void HudStyle_SetCrosshair( HSPRITE spr, wrect_t rc, int r, int g, int b )
{
	s_hCross = spr;
	s_rcCross = rc;
	s_iCrossColor[0] = r;
	s_iCrossColor[1] = g;
	s_iCrossColor[2] = b;
	ApplyCrosshair();
}

static hudSprite_t MakeSprite( HSPRITE spr, const wrect_t &rc )
{
	hudSprite_t s;

	s.handle = rc.right > rc.left && rc.bottom > rc.top ? spr : 0;
	s.left = rc.left;
	s.top = rc.top;
	s.right = rc.right;
	s.bottom = rc.bottom;
	return s;
}

static WEAPON *s_pCurrent;
static HSPRITE s_hPain;

static int GetSpriteByName( const char *name, hudSprite_t *out )
{
	out->handle = 0;

	if( !strncmp( name, "pain_", 5 ))
	{
		const int frame = atoi( name + 5 ) & 3;
		wrect_t rc;

		// the arrows are frames of their own sprite, the frame number is packed into the handle
		if( !s_hPain ) return 0;
		rc.left = rc.top = 0;
		rc.right = SPR_Width( s_hPain, frame );
		rc.bottom = SPR_Height( s_hPain, frame );
		*out = MakeSprite( s_hPain, rc );
		out->handle |= frame << 16;
		return 1;
	}

	if( s_pCurrent )
	{
		if( !strcmp( name, "weapon" )) *out = MakeSprite( s_pCurrent->hInactive, s_pCurrent->rcInactive );
		else if( !strcmp( name, "weapon_active" )) *out = MakeSprite( s_pCurrent->hActive, s_pCurrent->rcActive );
		else if( !strcmp( name, "ammo" )) *out = MakeSprite( s_pCurrent->hAmmo, s_pCurrent->rcAmmo );
		else if( !strcmp( name, "ammo2" )) *out = MakeSprite( s_pCurrent->hAmmo2, s_pCurrent->rcAmmo2 );
		if( out->handle ) return 1;
	}

	const int i = gHUD.GetSpriteIndex( name );
	if( i < 0 )
		return 0;
	*out = MakeSprite( gHUD.GetSprite( i ), gHUD.GetSpriteRect( i ));
	return out->handle != 0;
}

static void FillWeapon( hudWeapon_t &w, WEAPON *p )
{
	static int seenClip[MAX_WEAPONS];

	strlcpy( w.name, p->szName, sizeof( w.name ));
	w.slot = p->iSlot;
	w.clip = p->iClip;
	w.maxClip = HUD_WeaponMaxClip( p->iId );

	// a weapon of a mod may not be known here, then the fullest clip so far has to do
	seenClip[p->iId] = Q_max( seenClip[p->iId], p->iClip );
	if( w.maxClip < seenClip[p->iId] )
		w.maxClip = seenClip[p->iId];

	w.ammo = p->iAmmoType > 0 ? gWR.CountAmmo( p->iAmmoType ) : -1;
	w.maxAmmo = p->iMax1;
	w.ammo2 = p->iAmmo2Type > 0 ? gWR.CountAmmo( p->iAmmo2Type ) : -1;
	w.maxAmmo2 = p->iMax2;
	w.empty = !gWR.HasAmmo( p );
	w.selected = gpActiveSel == p;
	w.current = s_pCurrent == p;
	w.icon = MakeSprite( p->hInactive, p->rcInactive );
	w.activeIcon = MakeSprite( p->hActive, p->rcActive );
	w.ammoIcon = MakeSprite( p->hAmmo, p->rcAmmo );
	w.ammo2Icon = MakeSprite( p->hAmmo2, p->rcAmmo2 );
}

void HudStyle_Draw( float flTime )
{
	static hudState_t st;
	const hudStyle_t *style = Style();

	// the player can change the HUD at any time
	if( HudStyle_Hides( HUDPART_CROSSHAIR ) != s_bCrossHidden )
		ApplyCrosshair();

	if( !style || style->Parts() == -1 || gHUD.m_iIntermission || ( gHUD.m_iHideHUDDisplay & HIDEHUD_ALL ) || gEngfuncs.IsSpectateOnly())
		return;

	memset( &st, 0, sizeof( st ));
	st.size = sizeof( st );
	st.time = flTime;
	st.frametime = gHUD.m_flTimeDelta;
	gEngfuncs.GetViewAngles( st.viewangles );
	st.speed = g_flHudSpeed;
	st.hidden = gHUD.m_iHideHUDDisplay;
	st.suit = ( gHUD.m_iWeaponBits & ( 1 << WEAPON_SUIT )) != 0;
	st.dead = gHUD.m_Health.m_iHealth <= 0;
	st.zoomed = gHUD.m_inScope;
	st.multiplayer = gEngfuncs.GetMaxClients() > 1;

	CHudHealth &health = gHUD.m_Health;
	st.health = Q_max( 0, health.m_iHealth );
	st.pain[0] = health.m_fAttackFront;
	st.pain[1] = health.m_fAttackRight;
	st.pain[2] = health.m_fAttackRear;
	st.pain[3] = health.m_fAttackLeft;
	for( int i = 0; i < 8; i++ )
	{
		if( health.m_bitsDamage & giDmgFlags[i] )
			st.damage |= 1 << i;
	}
	s_hPain = health.m_hSprite;

	st.armor = gHUD.m_Battery.m_iBat;
	st.flashlight = gHUD.m_Flash.m_iBat;
	st.flashlightOn = gHUD.m_Flash.m_fOn;
	st.train = gHUD.m_Train.m_iPos;

	s_pCurrent = gHUD.m_Ammo.m_pWeapon;
	st.selecting = gpActiveSel != NULL;
	st.onTarget = s_pCurrent && s_hCross && s_pCurrent->hAutoaim != s_pCurrent->hCrosshair && s_hCross == s_pCurrent->hAutoaim;
	st.crosshair = MakeSprite( s_hCross, s_rcCross );

	bool found = false;
	for( int slot = 0; slot < MAX_WEAPON_SLOTS; slot++ )
	{
		for( int pos = 0; pos < MAX_WEAPON_POSITIONS && st.numWeapons < HUDSTYLE_MAX_WEAPONS; pos++ )
		{
			WEAPON *p = gWR.GetWeaponSlot( slot, pos );

			if( !p || !p->iId ) continue;
			found = found || p == s_pCurrent;
			FillWeapon( st.weapons[st.numWeapons++], p );
		}
	}
	if( !found ) s_pCurrent = NULL;

	st.numPickups = gHR.GetPickups( st.pickups, HUDSTYLE_MAX_PICKUPS, flTime );
	st.GetSprite = GetSpriteByName;

	style->Draw( &st );
}
