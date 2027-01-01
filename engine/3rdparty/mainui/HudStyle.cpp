/*
HudStyle.cpp - HUD described by a text file (huds/<name>.txt)
Copyright (C) 2026 Eyetek contributors

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/
#include "MenuStyle.h"
#include "FontManager.h"
#include "Utils.h"
#include "hud_style.h"
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SAME_COLOR 0x00010203 // invisible, nobody will write it by hand

static cvar_t *hud_style_live;
static char s_szTryHud[64]; // from the console, only until the game is closed

// given by the engine
static const void **s_ppHudStyle;
static void (*s_pfnDrawSprite)( int sprite, int frame, const int *rect, float x, float y, float w, float h, int r, int g, int b, int a, int additive );

/*
=======================================================================

Values that a HUD can show

=======================================================================
*/
enum
{
	HV_HEALTH = 0, HV_MAXHEALTH, HV_ARMOR, HV_MAXARMOR, HV_CLIP, HV_MAXCLIP, HV_AMMO, HV_MAXAMMO, HV_AMMO2, HV_MAXAMMO2,
	HV_USESCLIP, HV_USESAMMO, HV_USESAMMO2, HV_FLASHLIGHT, HV_FLASHLIGHTON, HV_SUIT, HV_WEAPON, HV_SLOT, HV_SPEED, HV_TRAIN,
	HV_ZOOMED, HV_ONTARGET, HV_SELECTING, HV_HURT, HV_DEAD, HV_SINGLEPLAYER, HV_MULTIPLAYER, HV_TIME, HV_COUNT
};

#define HIDE_WEAPONS    ( 1 << 0 )
#define HIDE_FLASHLIGHT ( 1 << 1 )
#define HIDE_HEALTH     ( 1 << 3 )

static const struct { const char *name; int hide; int max; float maxValue; } s_values[HV_COUNT] =
{
{ "health",        HIDE_HEALTH,     HV_MAXHEALTH, 100 },
{ "max_health",    HIDE_HEALTH,     -1, 100 },
{ "armor",         HIDE_HEALTH,     HV_MAXARMOR, 100 },
{ "max_armor",     HIDE_HEALTH,     -1, 100 },
{ "clip",          HIDE_WEAPONS,    HV_MAXCLIP, 1 },
{ "max_clip",      HIDE_WEAPONS,    -1, 1 },
{ "ammo",          HIDE_WEAPONS,    HV_MAXAMMO, 1 },
{ "max_ammo",      HIDE_WEAPONS,    -1, 1 },
{ "ammo2",         HIDE_WEAPONS,    HV_MAXAMMO2, 1 },
{ "max_ammo2",     HIDE_WEAPONS,    -1, 1 },
{ "uses_clip",     0,               -1, 1 },
{ "uses_ammo",     0,               -1, 1 },
{ "uses_ammo2",    0,               -1, 1 },
{ "flashlight",    HIDE_FLASHLIGHT, -1, 100 },
{ "flashlight_on", 0,               -1, 1 },
{ "suit",          0,               -1, 1 },
{ "weapon",        HIDE_WEAPONS,    -1, 1 },
{ "slot",          HIDE_WEAPONS,    -1, 5 },
{ "speed",         0,               -1, 320 },
{ "train",         0,               -1, 5 },
{ "zoomed",        0,               -1, 1 },
{ "on_target",     0,               -1, 1 },
{ "selecting",     0,               -1, 1 },
{ "hurt",          0,               -1, 1 },
{ "dead",          0,               -1, 1 },
{ "singleplayer",  0,               -1, 1 },
{ "multiplayer",   0,               -1, 1 },
{ "time",          0,               -1, 60 },
};

static const char *s_weaponNames[][2] =
{
{ "weapon_crowbar", "Crowbar" }, { "weapon_9mmhandgun", "9mm pistol" }, { "weapon_357", ".357 magnum" }, { "weapon_9mmAR", "MP5" },
{ "weapon_shotgun", "Shotgun" }, { "weapon_crossbow", "Crossbow" }, { "weapon_rpg", "Rocket launcher" }, { "weapon_gauss", "Tau cannon" },
{ "weapon_egon", "Gluon gun" }, { "weapon_hornetgun", "Hivehand" }, { "weapon_handgrenade", "Grenade" }, { "weapon_tripmine", "Laser mine" },
{ "weapon_satchel", "Satchel charge" }, { "weapon_snark", "Snark" },
{ "item_healthkit", "Medkit" }, { "item_battery", "Battery" }, { "item_longjump", "Long jump module" },
};

// what the client told us in this frame
static const hudState_t *s_pState;
static float s_flValues[HV_COUNT];
static bool s_bValues[HV_COUNT]; // false when there is nothing to show, like the clip of a crowbar
static const hudWeapon_t *s_pWeapon;

// values set by hand to see how something looks
static bool s_bTest[HV_COUNT];
static float s_flTest[HV_COUNT];

static int FindValue( const char *name )
{
	for( int i = 0; i < HV_COUNT; i++ )
	{
		if( !stricmp( name, s_values[i].name ))
			return i;
	}
	return -1;
}

static float MaxOf( int value )
{
	if( s_values[value].max >= 0 && s_flValues[s_values[value].max] > 0 )
		return s_flValues[s_values[value].max];
	return s_values[value].maxValue;
}

/*
=======================================================================

A style

=======================================================================
*/
enum { OP_IS = 0, OP_NOT, OP_LESS, OP_LESSEQ, OP_MORE, OP_MOREEQ, OP_EQUAL, OP_NOTEQUAL };

struct hudCond_t
{
	int count;
	struct { int value, op; float number; } c[6];

	bool Check() const
	{
		for( int i = 0; i < count; i++ )
		{
			const float v = s_flValues[c[i].value], n = c[i].number;
			bool ok = true;

			switch( c[i].op )
			{
			case OP_IS: ok = v > 0; break;
			case OP_NOT: ok = v <= 0; break;
			case OP_LESS: ok = v < n; break;
			case OP_LESSEQ: ok = v <= n; break;
			case OP_MORE: ok = v > n; break;
			case OP_MOREEQ: ok = v >= n; break;
			case OP_EQUAL: ok = v == n; break;
			case OP_NOTEQUAL: ok = v != n; break;
			}
			if( !ok ) return false;
		}
		return true;
	}
};

enum EHudElement { HE_GROUP = 0, HE_TEXT, HE_NUMBER, HE_BOX, HE_IMAGE, HE_BAR, HE_VIGNETTE };
static const char *s_elementNames[] = { "group", "text", "number", "box", "image", "bar", "vignette" };

struct hudLook_t
{
	hudCond_t when;
	unsigned int color, backColor, borderColor;
	float pulse;
};

struct hudElement_t
{
	EHudElement type;
	char name[32];
	int anchor;
	styleLen_t x, y, w, h;
	unsigned int color, backColor, borderColor, trailColor, flashColor;
	char text[256]; // or a path to the image
	char sprite[64];
	char backImage[128];
	char font[32];
	int letterCase, digits, direction, segments, value;
	float gap, border, round, max, pulse, flashTime, hideAfter, fade, sway;
	bool shadow, additive;
	hudCond_t when, stayWhen;
	int numWatch, watch[6];
	CUtlVector<hudLook_t> looks;
	CUtlVector<hudElement_t *> children;

	// changes while playing
	bool started;
	float last[6], changed, shown, trail, alpha;

	~hudElement_t() { FOR_EACH_VEC( children, i ) delete children[i]; }
};

struct hudWeaponList_t
{
	bool set, list, down, names, icons, bars, always, hideEmpty;
	int anchor, letterCase;
	styleLen_t x, y;
	float slotW, slotH, weaponW, weaponH, spacing, round, fade, sway;
	unsigned int color, activeColor, emptyColor, boxColor, activeBoxColor, numberColor, barColor;
	char font[32], nameFont[32];
	hudCond_t when;
};

struct hudPickups_t
{
	bool set, down, names;
	int anchor, letterCase, most;
	styleLen_t x, y;
	float spacing, height, padding, round, sway;
	unsigned int color, emptyColor, boxColor;
	char font[32];
};

struct hudCrosshair_t
{
	bool set, dot, always;
	int style; // 0 - from the weapon, 1 - cross, 2 - image, 3 - only a dot
	float size, gap, thickness, spread, scale;
	unsigned int color, targetColor, outline;
	char file[128];
	hudCond_t when;
};

struct hudDamage_t
{
	bool set, down;
	int anchor;
	styleLen_t x, y;
	float size, spacing, pulse;
	unsigned int color;
};

struct hudPain_t
{
	bool set, sprites;
	float size, distance;
	styleLen_t edgeSize;
	unsigned int color, edgeColor;
};

class CHudStyle : public CMenuStyle
{
public:
	CHudStyle();
	~CHudStyle();

	bool Load( const char *name );
	void Draw();
	void PrepareFonts() { InitFonts(); }

	int m_iHide, m_iShow;
	int m_iClassicColor[2];
	bool m_bNeedSuit;
	hudWeaponList_t m_Weapons;
	hudPickups_t m_Pickups;
	hudCrosshair_t m_Cross;
	hudDamage_t m_Damage;
	hudPain_t m_Pain;
private:
	void Apply( styleNode_t *root ) override;
	hudElement_t *ParseHudElement( styleNode_t *node, EHudElement type );
	void ParseCond( hudCond_t &cond, const char *str, int line );
	int ParseValue( const char *name, int line );
	int ParseParts( styleNode_t *node );
	bool ParseDown( styleNode_t *node );
	void ParseFontName( char *out, size_t size, styleNode_t *node );
	void ParseWeapons( styleNode_t *node );
	void ParsePickups( styleNode_t *node );
	void ParseCrosshair( styleNode_t *node );
	void ParseDamage( styleNode_t *node );
	void ParsePain( styleNode_t *node );
	void ParseClassic( styleNode_t *node );
	bool RemoveFrom( CUtlVector<hudElement_t *> &list, const char *name );

	bool Expand( const char *in, char *out, size_t size );
	const char *NiceName( const char *name );
	void DrawElement( hudElement_t *e, int px, int py, int pw, int ph, float alpha, float sway );
	void DrawBar( const hudElement_t *e, int x, int y, int w, int h, unsigned int color, unsigned int back, float alpha );
	void DrawWeapons();
	void DrawPickups();
	void DrawCrosshair();
	void DrawDamage();
	void DrawPain();
	void UpdateSway();

	CUtlVector<hudElement_t *> m_Hud;
	struct niceName_t { char name[64], text[64]; };
	CUtlVector<niceName_t> m_Names;

	float m_flSway, m_flSwaySpeed, m_flSwayPos[2], m_flLastAngles[2];
	float m_flWeaponAlpha;
	bool m_bAngles;
};

static CHudStyle *s_pHud;

CHudStyle::CHudStyle()
{
	m_szFolder = "huds";
	m_iHide = m_iShow = 0;
	m_iClassicColor[0] = m_iClassicColor[1] = -1;
	m_bNeedSuit = true;
	memset( &m_Weapons, 0, sizeof( m_Weapons ));
	memset( &m_Pickups, 0, sizeof( m_Pickups ));
	memset( &m_Cross, 0, sizeof( m_Cross ));
	memset( &m_Damage, 0, sizeof( m_Damage ));
	memset( &m_Pain, 0, sizeof( m_Pain ));
	m_flSway = 0;
	m_flSwaySpeed = 8;
	m_flSwayPos[0] = m_flSwayPos[1] = m_flLastAngles[0] = m_flLastAngles[1] = 0;
	m_flWeaponAlpha = 0;
	m_bAngles = false;
}

CHudStyle::~CHudStyle()
{
	FOR_EACH_VEC( m_Hud, i ) delete m_Hud[i];
}

static styleLen_t Units( float v )
{
	styleLen_t l;
	l.value = v;
	l.percent = false;
	return l;
}

#define COPY_VALUE( dst, node ) Q_strncpy( dst, (node)->value, sizeof( dst ))

int CHudStyle::ParseValue( const char *name, int line )
{
	int v = FindValue( name );

	if( v < 0 )
		Error( line, "there is no value called \"%s\"", name );
	return v;
}

// "suit !zoomed health<=25"
void CHudStyle::ParseCond( hudCond_t &cond, const char *str, int line )
{
	char buf[256];

	cond.count = 0;
	Q_strncpy( buf, str, sizeof( buf ));

	for( char *w = strtok( buf, " ,\t" ); w; w = strtok( NULL, " ,\t" ))
	{
		int op = OP_IS;
		float number = 0;

		if( !stricmp( w, "always" ))
			continue;

		if( *w == '!' )
		{
			op = OP_NOT;
			w++;
		}

		char *o = strpbrk( w, "<>=!" );
		if( o )
		{
			char c = o[0];
			bool eq = c != '=' && o[1] == '=';

			*o = 0;
			o += eq || ( c == '=' && o[1] == '=' ) ? 2 : 1;
			op = c == '<' ? ( eq ? OP_LESSEQ : OP_LESS ) : c == '>' ? ( eq ? OP_MOREEQ : OP_MORE ) : c == '!' ? OP_NOTEQUAL : OP_EQUAL;

			char *end;
			number = strtod( o, &end );
			if( end == o || *end )
				Error( line, "\"%s\" needs a number after it, without spaces, like health<=25", w );
		}

		int v = ParseValue( w, line );
		if( v < 0 )
			continue;

		if( cond.count >= 6 )
		{
			Error( line, "too many conditions, 6 is the most" );
			return;
		}
		cond.c[cond.count].value = v;
		cond.c[cond.count].op = op;
		cond.c[cond.count++].number = number;
	}
}

int CHudStyle::ParseParts( styleNode_t *node )
{
	static const char *names[] = { "health", "armor", "ammo", "flashlight", "weapons", "pickups", "damage", "pain", "crosshair", "train" };
	char buf[256];
	int parts = 0;

	Q_strncpy( buf, node->value, sizeof( buf ));
	for( char *w = strtok( buf, " ,\t" ); w; w = strtok( NULL, " ,\t" ))
	{
		int i;

		for( i = 0; i < 10 && stricmp( w, names[i] ); i++ );
		if( i < 10 ) parts |= 1 << i;
		else if( !stricmp( w, "all" )) parts |= 1023;
		else Error( node->line, "\"%s\" is not a part. Use health, armor, ammo, flashlight, weapons, pickups, damage, pain, crosshair, train or all", w );
	}
	return parts;
}

bool CHudStyle::ParseDown( styleNode_t *node )
{
	if( stricmp( node->value, "down" ) && stricmp( node->value, "across" ))
		Error( node->line, "direction must be down or across" );
	return !stricmp( node->value, "down" );
}

void CHudStyle::ParseFontName( char *out, size_t size, styleNode_t *node )
{
	if( !FindFont( node->value ))
		Error( node->line, "there is no font called \"%s\". Fonts must be above the place that uses them", node->value );
	else Q_strncpy( out, node->value, size );
}

hudElement_t *CHudStyle::ParseHudElement( styleNode_t *node, EHudElement type )
{
	hudElement_t *e = new hudElement_t();

	e->type = type;
	COPY_VALUE( e->name, node );
	e->anchor = QM_TOPLEFT;
	e->color = 0xFFFFFFFF;
	e->direction = QM_RIGHT;
	e->value = -1;
	e->flashTime = 0.6f;
	e->fade = 0.2f;
	e->sway = 1.0f;

	for( styleNode_t *n = node->child; n; n = n->next )
	{
		const bool isText = type == HE_TEXT, isBar = type == HE_BAR, isBox = type == HE_BOX, isNumber = type == HE_NUMBER, isImage = type == HE_IMAGE;
		int child;

		if( n->Is( "anchor" )) e->anchor = ParseAnchor( n );
		else if( n->Is( "x" )) e->x = ParseLen( n );
		else if( n->Is( "y" )) e->y = ParseLen( n );
		else if( n->Is( "width" ) && !isText && !isNumber ) e->w = ParseLen( n );
		else if( n->Is( "height" ) && !isText ) e->h = ParseLen( n );
		else if( n->Is( "color" ) && type != HE_GROUP ) e->color = ParseColor( n );
		else if( n->Is( "when" )) ParseCond( e->when, n->value, n->line );
		else if( n->Is( "stay_when" )) ParseCond( e->stayWhen, n->value, n->line );
		else if( n->Is( "hide_after" )) e->hideAfter = n->Float();
		else if( n->Is( "fade" )) e->fade = n->Float();
		else if( n->Is( "sway" )) e->sway = n->Float();
		else if( n->Is( "pulse" )) e->pulse = n->Float();
		else if( n->Is( "flash_color" )) e->flashColor = ParseColor( n );
		else if( n->Is( "flash_time" )) e->flashTime = Q_max( 0.05f, n->Float());
		else if( n->Is( "watch" ))
		{
			char buf[256];

			e->numWatch = 0;
			COPY_VALUE( buf, n );
			for( char *w = strtok( buf, " ,\t" ); w; w = strtok( NULL, " ,\t" ))
			{
				int v = ParseValue( w, n->line );
				if( v >= 0 && e->numWatch < 6 )
					e->watch[e->numWatch++] = v;
			}
		}
		else if( n->Is( "text" ) && isText ) COPY_VALUE( e->text, n );
		else if( n->Is( "font" ) && isText ) ParseFontName( e->font, sizeof( e->font ), n );
		else if( n->Is( "case" ) && isText ) e->letterCase = ParseCase( n );
		else if( n->Is( "shadow" ) && isText ) e->shadow = n->Bool();
		else if( n->Is( "value" ) && ( isBar || isNumber )) e->value = ParseValue( n->value, n->line );
		else if( n->Is( "digits" ) && isNumber ) e->digits = bound( 0, atoi( n->value ), 6 );
		else if( n->Is( "max" ) && isBar ) e->max = n->Float();
		else if( n->Is( "direction" ) && isBar )
		{
			if( !stricmp( n->value, "up" )) e->direction = QM_TOP;
			else if( !stricmp( n->value, "down" )) e->direction = QM_BOTTOM;
			else if( !stricmp( n->value, "left" )) e->direction = QM_LEFT;
			else if( !stricmp( n->value, "right" )) e->direction = QM_RIGHT;
			else Error( n->line, "direction of a bar must be left, right, up or down" );
		}
		else if( n->Is( "segments" ) && isBar ) e->segments = bound( 0, atoi( n->value ), 200 );
		else if( n->Is( "gap" ) && isBar ) e->gap = n->Float();
		else if( n->Is( "back_color" ) && isBar ) e->backColor = ParseColor( n );
		else if( n->Is( "trail_color" ) && isBar ) e->trailColor = ParseColor( n );
		else if( n->Is( "border" ) && isBox ) e->border = n->Float();
		else if( n->Is( "border_color" ) && isBox ) e->borderColor = ParseColor( n );
		else if( n->Is( "round" ) && isBox ) e->round = n->Float();
		else if( n->Is( "additive" ) && isImage ) e->additive = n->Bool();
		else if( n->Is( "sprite" ) && isImage ) COPY_VALUE( e->sprite, n );
		else if(( n->Is( "file" ) && isImage ) || ( n->Is( "image" ) && isBar ))
		{
			COPY_VALUE( e->text, n );
			if( !strchr( e->text, '%' )) CheckImage( e->text, n->line );
		}
		else if( n->Is( "back_image" ) && isBar )
		{
			COPY_VALUE( e->backImage, n );
			CheckImage( e->backImage, n->line );
		}
		else if( n->Is( "state" ))
		{
			hudLook_t look;

			ParseCond( look.when, n->value, n->line );
			look.color = look.backColor = look.borderColor = SAME_COLOR;
			look.pulse = 0;
			for( styleNode_t *c = n->child; c; c = c->next )
			{
				if( c->Is( "color" )) look.color = ParseColor( c );
				else if( c->Is( "back_color" )) look.backColor = ParseColor( c );
				else if( c->Is( "border_color" )) look.borderColor = ParseColor( c );
				else if( c->Is( "pulse" )) look.pulse = c->Float();
				else Unknown( c, "a state" );
			}
			e->looks.AddToTail( look );
		}
		else if( type == HE_GROUP )
		{
			for( child = 0; child < 7 && !n->Is( s_elementNames[child] ); child++ );
			if( child < 7 ) e->children.AddToTail( ParseHudElement( n, (EHudElement)child ));
			else Unknown( n, "a group" );
		}
		else
		{
			char where[32];
			snprintf( where, sizeof( where ), "a %s", s_elementNames[type] );
			Unknown( n, where );
		}
	}

	if(( type == HE_BAR || type == HE_NUMBER ) && e->value < 0 )
		Error( node->line, "this %s needs a value, such as: value health", s_elementNames[type] );
	if( type == HE_IMAGE && !e->text[0] && !e->sprite[0] )
		Error( node->line, "this image has no file and no sprite" );
	if( e->hideAfter > 0 && !e->numWatch && e->value < 0 )
		Error( node->line, "hide_after needs a watch, such as: watch \"health armor\"" );

	// something that shows a value flashes when the value changes
	if( !e->numWatch && e->value >= 0 )
		e->watch[e->numWatch++] = e->value;
	if( !e->numWatch && type == HE_TEXT && e->flashColor )
	{
		for( int i = 0; i < HV_COUNT && !e->numWatch; i++ )
		{
			char var[40];
			snprintf( var, sizeof( var ), "%%%s", s_values[i].name );
			const char *p = strstr( e->text, var );
			if( p && ( p[strlen( var )] == '%' || p[strlen( var )] == ':' ))
				e->watch[e->numWatch++] = i;
		}
	}
	return e;
}

void CHudStyle::ParseWeapons( styleNode_t *node )
{
	hudWeaponList_t &w = m_Weapons;

	if( !w.set )
	{
		w.set = w.icons = true;
		w.anchor = QM_TOP;
		w.y = Units( 24 );
		w.slotW = w.slotH = 44;
		w.weaponW = 150;
		w.weaponH = 60;
		w.spacing = 6;
		w.fade = 0.15f;
		w.sway = 1.0f;
		w.color = PackRGBA( 255, 255, 255, 190 );
		w.activeColor = 0xFFFFFFFF;
		w.emptyColor = PackRGBA( 255, 60, 40, 200 );
		w.boxColor = PackRGBA( 0, 0, 0, 110 );
		w.activeBoxColor = PackRGBA( 0, 0, 0, 170 );
		w.numberColor = 0xFFFFFFFF;
		w.barColor = PackRGBA( 255, 255, 255, 120 );
	}

	for( styleNode_t *n = node->child; n; n = n->next )
	{
		if( n->Is( "anchor" )) w.anchor = ParseAnchor( n );
		else if( n->Is( "x" )) w.x = ParseLen( n );
		else if( n->Is( "y" )) w.y = ParseLen( n );
		else if( n->Is( "layout" ))
		{
			w.list = !stricmp( n->value, "list" );
			if( !w.list && stricmp( n->value, "slots" ))
				Error( n->line, "layout must be slots or list" );
		}
		else if( n->Is( "direction" )) w.down = ParseDown( n );
		else if( n->Is( "names" )) w.names = n->Bool();
		else if( n->Is( "icons" )) w.icons = n->Bool();
		else if( n->Is( "ammo_bars" )) w.bars = n->Bool();
		else if( n->Is( "always" )) w.always = n->Bool();
		else if( n->Is( "hide_empty_slots" )) w.hideEmpty = n->Bool();
		else if( n->Is( "slot_width" )) w.slotW = n->Float();
		else if( n->Is( "slot_height" )) w.slotH = n->Float();
		else if( n->Is( "weapon_width" )) w.weaponW = n->Float();
		else if( n->Is( "weapon_height" )) w.weaponH = n->Float();
		else if( n->Is( "spacing" )) w.spacing = n->Float();
		else if( n->Is( "round" )) w.round = n->Float();
		else if( n->Is( "fade" )) w.fade = n->Float();
		else if( n->Is( "sway" )) w.sway = n->Float();
		else if( n->Is( "color" )) w.color = ParseColor( n );
		else if( n->Is( "active_color" )) w.activeColor = ParseColor( n );
		else if( n->Is( "empty_color" )) w.emptyColor = ParseColor( n );
		else if( n->Is( "box_color" )) w.boxColor = ParseColor( n );
		else if( n->Is( "active_box_color" )) w.activeBoxColor = ParseColor( n );
		else if( n->Is( "number_color" )) w.numberColor = ParseColor( n );
		else if( n->Is( "bar_color" )) w.barColor = ParseColor( n );
		else if( n->Is( "number_font" )) ParseFontName( w.font, sizeof( w.font ), n );
		else if( n->Is( "name_font" )) ParseFontName( w.nameFont, sizeof( w.nameFont ), n );
		else if( n->Is( "case" )) w.letterCase = ParseCase( n );
		else if( n->Is( "when" )) ParseCond( w.when, n->value, n->line );
		else Unknown( n, "weapons" );
	}
}

void CHudStyle::ParsePickups( styleNode_t *node )
{
	hudPickups_t &p = m_Pickups;

	if( !p.set )
	{
		p.set = true;
		p.anchor = QM_RIGHT;
		p.x = Units( 30 );
		p.most = 8;
		p.spacing = 6;
		p.height = 28;
		p.sway = 1.0f;
		p.color = 0xFFFFFFFF;
		p.emptyColor = PackRGBA( 255, 60, 40, 255 );
	}

	for( styleNode_t *n = node->child; n; n = n->next )
	{
		if( n->Is( "anchor" )) p.anchor = ParseAnchor( n );
		else if( n->Is( "x" )) p.x = ParseLen( n );
		else if( n->Is( "y" )) p.y = ParseLen( n );
		else if( n->Is( "direction" ))
		{
			p.down = !stricmp( n->value, "down" );
			if( !p.down && stricmp( n->value, "up" ))
				Error( n->line, "direction of pickups must be up or down" );
		}
		else if( n->Is( "names" )) p.names = n->Bool();
		else if( n->Is( "max" )) p.most = bound( 1, atoi( n->value ), HUDSTYLE_MAX_PICKUPS );
		else if( n->Is( "spacing" )) p.spacing = n->Float();
		else if( n->Is( "height" )) p.height = n->Float();
		else if( n->Is( "padding" )) p.padding = n->Float();
		else if( n->Is( "round" )) p.round = n->Float();
		else if( n->Is( "sway" )) p.sway = n->Float();
		else if( n->Is( "color" )) p.color = ParseColor( n );
		else if( n->Is( "empty_color" )) p.emptyColor = ParseColor( n );
		else if( n->Is( "box_color" )) p.boxColor = ParseColor( n );
		else if( n->Is( "font" )) ParseFontName( p.font, sizeof( p.font ), n );
		else if( n->Is( "case" )) p.letterCase = ParseCase( n );
		else Unknown( n, "pickups" );
	}
}

void CHudStyle::ParseCrosshair( styleNode_t *node )
{
	hudCrosshair_t &c = m_Cross;

	if( !c.set )
	{
		c.set = true;
		c.style = 1;
		c.size = 8;
		c.gap = 5;
		c.thickness = 2;
		c.scale = 1;
		c.color = 0xFFFFFFFF;
		c.targetColor = SAME_COLOR;
	}

	for( styleNode_t *n = node->child; n; n = n->next )
	{
		if( n->Is( "style" ))
		{
			if( !stricmp( n->value, "weapon" )) c.style = 0;
			else if( !stricmp( n->value, "cross" )) c.style = 1;
			else if( !stricmp( n->value, "image" )) c.style = 2;
			else if( !stricmp( n->value, "dot" )) c.style = 3;
			else Error( n->line, "style of a crosshair must be weapon, cross, image or dot" );
		}
		else if( n->Is( "size" )) c.size = n->Float();
		else if( n->Is( "gap" )) c.gap = n->Float();
		else if( n->Is( "thickness" )) c.thickness = n->Float();
		else if( n->Is( "spread" )) c.spread = n->Float();
		else if( n->Is( "scale" )) c.scale = bound( 0.1f, n->Float(), 10.0f );
		else if( n->Is( "dot" )) c.dot = n->Bool();
		else if( n->Is( "always" )) c.always = n->Bool();
		else if( n->Is( "color" )) c.color = ParseColor( n );
		else if( n->Is( "target_color" )) c.targetColor = ParseColor( n );
		else if( n->Is( "outline_color" )) c.outline = ParseColor( n );
		else if( n->Is( "when" )) ParseCond( c.when, n->value, n->line );
		else if( n->Is( "file" ))
		{
			COPY_VALUE( c.file, n );
			c.style = 2;
			if( !strchr( c.file, '%' )) CheckImage( c.file, n->line );
		}
		else Unknown( n, "crosshair" );
	}
}

void CHudStyle::ParseDamage( styleNode_t *node )
{
	hudDamage_t &d = m_Damage;

	if( !d.set )
	{
		d.set = d.down = true;
		d.anchor = QM_LEFT;
		d.x = Units( 30 );
		d.size = 48;
		d.spacing = 6;
		d.pulse = 1.5f;
		d.color = 0xFFFFFFFF;
	}

	for( styleNode_t *n = node->child; n; n = n->next )
	{
		if( n->Is( "anchor" )) d.anchor = ParseAnchor( n );
		else if( n->Is( "x" )) d.x = ParseLen( n );
		else if( n->Is( "y" )) d.y = ParseLen( n );
		else if( n->Is( "direction" )) d.down = ParseDown( n );
		else if( n->Is( "size" )) d.size = n->Float();
		else if( n->Is( "spacing" )) d.spacing = n->Float();
		else if( n->Is( "pulse" )) d.pulse = n->Float();
		else if( n->Is( "color" )) d.color = ParseColor( n );
		else Unknown( n, "damage" );
	}
}

void CHudStyle::ParsePain( styleNode_t *node )
{
	hudPain_t &p = m_Pain;

	if( !p.set )
	{
		p.set = p.sprites = true;
		p.size = 64;
		p.distance = 120;
		p.edgeSize.value = 25;
		p.edgeSize.percent = true;
		p.color = PackRGBA( 255, 40, 20, 255 );
	}

	for( styleNode_t *n = node->child; n; n = n->next )
	{
		if( n->Is( "arrows" )) p.sprites = n->Bool();
		else if( n->Is( "size" )) p.size = n->Float();
		else if( n->Is( "distance" )) p.distance = n->Float();
		else if( n->Is( "color" )) p.color = ParseColor( n );
		else if( n->Is( "edge_color" )) p.edgeColor = ParseColor( n );
		else if( n->Is( "edge_size" )) p.edgeSize = ParseLen( n );
		else Unknown( n, "pain" );
	}
}

void CHudStyle::ParseClassic( styleNode_t *node )
{
	for( styleNode_t *n = node->child; n; n = n->next )
	{
		if( n->Is( "color" )) m_iClassicColor[0] = ParseColor( n ) & 0xFFFFFF;
		else if( n->Is( "low_color" )) m_iClassicColor[1] = ParseColor( n ) & 0xFFFFFF;
		else if( n->Is( "show" )) m_iShow = ParseParts( n );
		else if( n->Is( "hide" )) m_iHide = ParseParts( n );
		else Unknown( n, "classic" );
	}
}

bool CHudStyle::RemoveFrom( CUtlVector<hudElement_t *> &list, const char *name )
{
	if( !name[0] )
		return false;

	FOR_EACH_VEC_BACK( list, i )
	{
		if( !stricmp( list[i]->name, name ))
		{
			delete list[i];
			list.Remove( i );
			return true;
		}
		if( RemoveFrom( list[i]->children, name ))
			return true;
	}
	return false;
}

void CHudStyle::Apply( styleNode_t *root )
{
	for( styleNode_t *n = root; n; n = n->next )
	{
		int type;

		for( type = 0; type < 7 && !n->Is( s_elementNames[type] ); type++ );

		if( type < 7 )
		{
			// the same name replaces an element of the base at its place
			int at = -1;
			FOR_EACH_VEC( m_Hud, i )
			{
				if( n->value[0] && !stricmp( m_Hud[i]->name, n->value ))
					at = i;
			}

			hudElement_t *e = ParseHudElement( n, (EHudElement)type );
			if( at >= 0 )
			{
				delete m_Hud[at];
				m_Hud[at] = e;
			}
			else m_Hud.AddToTail( e );
		}
		else if( n->Is( "remove" ))
		{
			if( !stricmp( n->value, "weapons" )) m_Weapons.set = false;
			else if( !stricmp( n->value, "pickups" )) m_Pickups.set = false;
			else if( !stricmp( n->value, "crosshair" )) m_Cross.set = false;
			else if( !stricmp( n->value, "damage" )) m_Damage.set = false;
			else if( !stricmp( n->value, "pain" )) m_Pain.set = false;
			else if( !RemoveFrom( m_Hud, n->value ))
				Error( n->line, "there is nothing called \"%s\" to remove", n->value );
		}
		else if( n->Is( "weapons" )) ParseWeapons( n );
		else if( n->Is( "pickups" )) ParsePickups( n );
		else if( n->Is( "crosshair" )) ParseCrosshair( n );
		else if( n->Is( "damage" )) ParseDamage( n );
		else if( n->Is( "pain" )) ParsePain( n );
		else if( n->Is( "classic" )) ParseClassic( n );
		else if( n->Is( "need_suit" )) m_bNeedSuit = n->Bool();
		else if( n->Is( "sway" )) m_flSway = n->Float();
		else if( n->Is( "sway_speed" )) m_flSwaySpeed = Q_max( 0.5f, n->Float());
		else if( n->Is( "names" ))
		{
			for( styleNode_t *c = n->child; c; c = c->next )
			{
				niceName_t nice;
				Q_strncpy( nice.name, c->key, sizeof( nice.name ));
				Q_strncpy( nice.text, c->value, sizeof( nice.text ));
				m_Names.AddToHead( nice );
			}
		}
		else if( n->Is( "title" ) || n->Is( "description" ) || n->Is( "palette" ) || n->Is( "font" ) || n->Is( "base" ))
		{
			// the same as in a menu
			styleNode_t *next = n->next;
			n->next = NULL;
			CMenuStyle::Apply( n );
			n->next = next;
		}
		else Unknown( n, "a HUD file" );
	}
}

bool CHudStyle::Load( const char *name )
{
	Q_strncpy( m_szName, name, sizeof( m_szName ));

	if( !LoadFile( name, 0 ))
		return false;

	if( !m_szTitle[0] )
		Q_strncpy( m_szTitle, name, sizeof( m_szTitle ));

	// health, armor, ammo and flashlight are made of free elements, the rest stays until the style has its own
	int hide = HUDPART_HEALTH|HUDPART_ARMOR|HUDPART_AMMO|HUDPART_FLASHLIGHT;

	if( !m_Hud.Count()) hide = 0; // only new colors or a new crosshair
	if( m_Weapons.set ) hide |= HUDPART_WEAPONS;
	if( m_Pickups.set ) hide |= HUDPART_PICKUPS;
	if( m_Damage.set ) hide |= HUDPART_DAMAGE;
	if( m_Pain.set ) hide |= HUDPART_PAIN;
	if( m_Cross.set ) hide |= HUDPART_CROSSHAIR;
	m_iHide = ( hide | m_iHide ) & ~m_iShow;

	UI_GetShade( SHADE_GRADIENT );
	UI_GetShade( SHADE_VIGNETTE );
	UI_GetShade( SHADE_ROUND );
	return true;
}

/*
=======================================================================

Drawing

=======================================================================
*/
static void AnchorBox( int anchor, int &x, int &y, int w, int h, int px, int py, int pw, int ph )
{
	if( anchor & QM_RIGHT ) x = px + pw - w - x;
	else if( !( anchor & QM_LEFT )) x += px + ( pw - w ) / 2;
	else x += px;
	if( anchor & QM_BOTTOM ) y = py + ph - h - y;
	else if( !( anchor & QM_TOP )) y += py + ( ph - h ) / 2;
	else y += py;
}

static void DrawBox( int x, int y, int w, int h, int round, unsigned int color )
{
	if( w <= 0 || h <= 0 || !UnpackAlpha( color ))
		return;

	round = Q_min( round, Q_min( w, h ) / 2 );
	if( round < 2 )
	{
		UI_FillRect( x, y, w, h, color );
		return;
	}

	UI_FillRect( x + round, y, w - round * 2, h, color );
	UI_FillRect( x, y + round, round, h - round * 2, color );
	UI_FillRect( x + w - round, y + round, round, h - round * 2, color );

	for( int i = 0; i < 4; i++ )
	{
		wrect_t rc;
		rc.left = i & 1 ? 128 : 0;
		rc.right = rc.left + 128;
		rc.top = i & 2 ? 128 : 0;
		rc.bottom = rc.top + 128;
		UI_DrawPart( UI_GetShade( SHADE_ROUND ), i & 1 ? x + w - round : x, i & 2 ? y + h - round : y, round, round, color, false, &rc );
	}
}

static void DrawSprite( const hudSprite_t &s, int x, int y, int w, int h, unsigned int color, bool additive = true )
{
	int r, g, b, a;

	if( !s.handle || !s_pfnDrawSprite || !UnpackAlpha( color ) || w <= 0 || h <= 0 )
		return;

	UnpackRGBA( r, g, b, a, color );
	s_pfnDrawSprite( s.handle & 0xFFFF, s.handle >> 16, &s.left, x, y, w, h, r, g, b, a, additive );
}

// the biggest size that fits, in the middle
static void DrawSpriteFit( const hudSprite_t &s, int x, int y, int w, int h, unsigned int color )
{
	float sw = Q_max( 1, s.right - s.left ), sh = Q_max( 1, s.bottom - s.top );
	float scale = Q_min( w / sw, h / sh );

	DrawSprite( s, x + ( w - sw * scale ) / 2, y + ( h - sh * scale ) / 2, sw * scale, sh * scale, color );
}

const char *CHudStyle::NiceName( const char *name )
{
	FOR_EACH_VEC( m_Names, i )
	{
		if( !stricmp( m_Names[i].name, name ))
			return m_Names[i].text;
	}

	for( size_t i = 0; i < sizeof( s_weaponNames ) / sizeof( s_weaponNames[0] ); i++ )
	{
		if( !stricmp( s_weaponNames[i][0], name ))
			return s_weaponNames[i][1];
	}

	const char *p = strchr( name, '_' );
	return p && p[1] ? p + 1 : name;
}

// false when it shows something that isn't there
bool CHudStyle::Expand( const char *in, char *out, size_t size )
{
	size_t len = 0;

	while( *in && len + 1 < size )
	{
		const char *end = *in == '%' ? strchr( in + 1, '%' ) : NULL;

		if( end && end > in + 1 && end - in < 64 )
		{
			char name[64], number[32];
			const char *value = NULL;

			memcpy( name, in + 1, end - in - 1 );
			name[end - in - 1] = 0;

			if( !strnicmp( name, "cvar:", 5 )) value = EngFuncs::GetCvarString( name + 5 );
			else if( !stricmp( name, "game" )) value = gMenu.m_gameinfo.title;
			else if( !stricmp( name, "style" )) value = m_szTitle;
			else if( !stricmp( name, "weapon" ) || !stricmp( name, "weapon_id" ))
			{
				if( !s_pWeapon || !s_bValues[HV_WEAPON] ) return false;
				value = name[6] ? s_pWeapon->name : L( NiceName( s_pWeapon->name ));
			}
			else
			{
				char *colon = strchr( name, ':' );
				int digits = 0;

				if( colon )
				{
					*colon = 0;
					digits = bound( 0, atoi( colon + 1 ), 9 );
				}

				int v = FindValue( name );
				if( v >= 0 )
				{
					if( !s_bValues[v] ) return false;
					if( v == HV_TIME && !digits )
						snprintf( number, sizeof( number ), "%d:%02d", (int)s_flValues[v] / 60, (int)s_flValues[v] % 60 );
					else snprintf( number, sizeof( number ), "%0*d", digits, (int)s_flValues[v] );
					value = number;
				}
			}

			if( value )
			{
				for( ; *value && len + 1 < size; value++ )
					out[len++] = *value;
				in = end + 1;
				continue;
			}
		}
		out[len++] = *in++;
	}
	out[len] = 0;
	return true;
}

void CHudStyle::DrawBar( const hudElement_t *e, int x, int y, int w, int h, unsigned int color, unsigned int back, float alpha )
{
	const bool across = e->direction == QM_LEFT || e->direction == QM_RIGHT;
	const bool flip = e->direction == QM_LEFT || e->direction == QM_TOP;
	const float parts[3] = { 1.0f, e->trail, e->shown };
	const unsigned int colors[3] = { back, e->trailColor, color };
	const char *images[3] = { e->backImage, "", e->text };
	const int length = across ? w : h;

	for( int i = 0; i < 3; i++ )
	{
		const unsigned int col = UI_ScaleAlpha( i == 0 && images[0][0] && !back ? 0xFFFFFFFF : colors[i], i == 2 ? 1.0f : alpha );
		int size = length * bound( 0.0f, parts[i], 1.0f ) + 0.5f;

		// a bit of something is never shown as nothing
		if( i == 2 && s_flValues[e->value] > 0 ) size = Q_max( size, 1 );
		if( size <= 0 || !UnpackAlpha( col )) continue;

		if( images[i][0] )
		{
			HIMAGE pic = LoadPic( images[i] );
			if( !pic ) continue;

			int pw = EngFuncs::PIC_Width( pic ), ph = EngFuncs::PIC_Height( pic );
			int cut = ( across ? pw : ph ) * size / length;
			wrect_t rc;

			rc.left = rc.top = 0;
			rc.right = pw;
			rc.bottom = ph;
			if( across && flip ) rc.left = pw - cut;
			else if( across ) rc.right = cut;
			else if( flip ) rc.top = ph - cut;
			else rc.bottom = cut;
			UI_DrawPart( pic, across && flip ? x + w - size : x, !across && flip ? y + h - size : y, across ? size : w, across ? h : size, col, false, &rc );
			continue;
		}

		const int count = Q_max( 1, e->segments ), gap = count > 1 ? Q_max( 1, (int)( e->gap * uiStatic.scaleY )) : 0;
		const float one = ( length - gap * ( count - 1 )) / (float)count;

		for( int j = 0; j < count; j++ )
		{
			int a = j * ( one + gap ) + 0.5f, b = j * ( one + gap ) + one + 0.5f;

			// segments fill up one after another, the gaps don't count
			if( count > 1 )
				b = a + ( b - a ) * bound( 0.0f, parts[i] * count - j, 1.0f );
			else b = size;
			if( b <= a ) continue;

			if( across ) UI_FillRect( flip ? x + w - b : x + a, y, b - a, h, col );
			else UI_FillRect( x, flip ? y + h - b : y + a, w, b - a, col );
		}
	}
}

void CHudStyle::DrawElement( hudElement_t *e, int px, int py, int pw, int ph, float alpha, float sway )
{
	const float now = s_pState->time, dt = s_pState->frametime;
	const unsigned int classicColor = e->color;
	int w = e->w.Pixels( pw ), h = e->h.Pixels( ph );
	char text[512];
	hudSprite_t sprite;
	HIMAGE pic = 0;
	styleFont_t *font = NULL;

	sprite.handle = 0;

	// has something changed?
	bool changed = false;
	for( int i = 0; i < e->numWatch; i++ )
	{
		if( e->started && e->last[i] != s_flValues[e->watch[i]] )
			changed = true;
		e->last[i] = s_flValues[e->watch[i]];
	}
	if( changed || !e->started || e->changed > now )
		e->changed = changed ? now : now - 1000;

	if( e->value >= 0 )
	{
		float max = e->max > 0 ? e->max : MaxOf( e->value );
		float target = bound( 0.0f, s_flValues[e->value] / max, 1.0f );

		if( !e->started ) e->shown = e->trail = target;
		e->shown += ( target - e->shown ) * ( 1.0f - expf( -14.0f * dt ));
		if( fabsf( target - e->shown ) < 0.002f ) e->shown = target;
		if( e->trail < e->shown ) e->trail = e->shown;
		else if( now - e->changed > 0.4f ) e->trail += ( e->shown - e->trail ) * ( 1.0f - expf( -5.0f * dt ));
	}

	bool visible = e->when.Check();
	if( visible && e->hideAfter > 0 && now - e->changed > e->hideAfter && !( e->stayWhen.count && e->stayWhen.Check()))
		visible = false;

	if( !e->started || e->fade <= 0 ) e->alpha = visible;
	else e->alpha = bound( 0.0f, e->alpha + ( visible ? dt : -dt ) / e->fade, 1.0f );
	e->started = true;

	alpha *= e->alpha;
	sway *= e->sway;
	if( alpha <= 0.0f || ( e->value >= 0 && !s_bValues[e->value] ))
		return;

	// size
	switch( e->type )
	{
	case HE_GROUP:
	case HE_VIGNETTE:
		if( !w ) w = pw;
		if( !h ) h = ph;
		break;
	case HE_TEXT:
	{
		font = FindFont( e->font );
		if( !font || !Expand( L( e->text ), text, sizeof( text )) || !text[0] )
			return;

		ApplyCase( text, sizeof( text ), e->letterCase );
		int lines = 1;
		for( const char *s = text; *s; s++ )
			lines += *s == '\n';
		w = TextWidth( font, text );
		h = g_FontMgr->GetFontTall( font->handle ) * lines;
		break;
	}
	case HE_NUMBER:
	{
		snprintf( text, sizeof( text ), "%0*d", e->digits, Q_max( 0, (int)s_flValues[e->value] ));
		if( !s_pState->GetSprite( "number_0", &sprite ))
			return;
		if( !h ) h = 32 * uiStatic.scaleY;
		w = strlen( text ) * h * ( sprite.right - sprite.left ) / Q_max( 1, sprite.bottom - sprite.top );
		break;
	}
	case HE_IMAGE:
	{
		float iw, ih;

		if( e->sprite[0] )
		{
			if( !s_pState->GetSprite( e->sprite, &sprite ) || !sprite.handle )
				return;
			iw = sprite.right - sprite.left;
			ih = sprite.bottom - sprite.top;
		}
		else
		{
			if( !Expand( e->text, text, sizeof( text ))) return;
			pic = LoadPic( text );
			if( !pic ) return;
			iw = EngFuncs::PIC_Width( pic );
			ih = EngFuncs::PIC_Height( pic );
		}
		iw = Q_max( 1.0f, iw );
		ih = Q_max( 1.0f, ih );

		if( !w && !h )
		{
			w = iw * uiStatic.scaleY;
			h = ih * uiStatic.scaleY;
		}
		else if( !w ) w = h * iw / ih;
		else if( !h ) h = w * ih / iw;
		else
		{
			// both given: keep the shape and stay inside
			float scale = Q_min( w / iw, h / ih );
			w = iw * scale;
			h = ih * scale;
		}
		break;
	}
	default:
		if( !w ) w = pw;
		if( !h ) h = ph;
		break;
	}

	int x = e->x.Pixels( pw ), y = e->y.Pixels( ph );
	AnchorBox( e->anchor, x, y, w, h, px, py, pw, ph );

	// colors
	unsigned int color = classicColor, back = e->backColor, border = e->borderColor;
	float pulse = e->pulse;

	FOR_EACH_VEC( e->looks, i )
	{
		const hudLook_t &look = e->looks[i];

		if( !look.when.Check()) continue;
		if( look.color != SAME_COLOR ) color = look.color;
		if( look.backColor != SAME_COLOR ) back = look.backColor;
		if( look.borderColor != SAME_COLOR ) border = look.borderColor;
		if( look.pulse > 0 ) pulse = look.pulse;
	}

	if( e->flashColor && now - e->changed < e->flashTime )
	{
		const float f = 1.0f - ( now - e->changed ) / e->flashTime;
		int a[4], b[4];

		UnpackRGBA( a[0], a[1], a[2], a[3], color );
		UnpackRGBA( b[0], b[1], b[2], b[3], e->flashColor );
		for( int i = 0; i < 4; i++ )
			a[i] += ( b[i] - a[i] ) * f;
		color = PackRGBA( a[0], a[1], a[2], a[3] );
	}

	if( pulse > 0 )
		alpha *= 0.625f + 0.375f * cosf( now * 2 * (float)M_PI / pulse );
	color = UI_ScaleAlpha( color, alpha );

	// only what is drawn moves, so the children don't move twice
	const int sx = x + m_flSwayPos[0] * sway, sy = y + m_flSwayPos[1] * sway;

	switch( e->type )
	{
	case HE_GROUP:
		FOR_EACH_VEC( e->children, i )
			DrawElement( e->children[i], x, y, w, h, alpha, sway );
		break;
	case HE_VIGNETTE:
		UI_DrawPart( UI_GetShade( SHADE_VIGNETTE ), x, y, w, h, color, false );
		break;
	case HE_TEXT:
		DrawText( font, sx, sy, text, color, e->shadow, font->glowHandle > 0 ? 1.0f : 0.0f, color );
		break;
	case HE_NUMBER:
	{
		const int dw = w / strlen( text );
		for( int i = 0; text[i]; i++ )
		{
			char name[16];
			snprintf( name, sizeof( name ), "number_%c", text[i] );
			if( s_pState->GetSprite( name, &sprite ))
				DrawSprite( sprite, sx + i * dw, sy, dw, h, color );
		}
		break;
	}
	case HE_BOX:
	{
		const int b = e->border > 0 ? Q_max( 1, (int)( e->border * uiStatic.scaleY + 0.5f )) : 0;

		DrawBox( sx, sy, w, h, e->round * uiStatic.scaleY, color );
		if( b )
		{
			border = UI_ScaleAlpha( border, alpha );
			const int r = Q_min((int)( e->round * uiStatic.scaleY ), Q_min( w, h ) / 2 );
			UI_FillRect( sx + r, sy, w - r * 2, b, border );
			UI_FillRect( sx + r, sy + h - b, w - r * 2, b, border );
			UI_FillRect( sx, sy + Q_max( r, b ), b, h - Q_max( r, b ) * 2, border );
			UI_FillRect( sx + w - b, sy + Q_max( r, b ), b, h - Q_max( r, b ) * 2, border );

			// round corners, row by row
			for( int i = 0; i < r; i++ )
			{
				const float dy = r - i - 0.5f, in = Q_max( 0, r - b );
				const int from = r - sqrtf( r * r - dy * dy ) + 0.5f, to = dy < in ? (int)( r - sqrtf( in * in - dy * dy ) + 0.5f ) : r;

				UI_FillRect( sx + from, sy + i, to - from, 1, border );
				UI_FillRect( sx + w - to, sy + i, to - from, 1, border );
				UI_FillRect( sx + from, sy + h - 1 - i, to - from, 1, border );
				UI_FillRect( sx + w - to, sy + h - 1 - i, to - from, 1, border );
			}
		}
		break;
	}
	case HE_IMAGE:
		if( sprite.handle ) DrawSprite( sprite, sx, sy, w, h, color );
		else UI_DrawPart( pic, sx, sy, w, h, color, e->additive );
		break;
	case HE_BAR:
		DrawBar( e, sx, sy, w, h, color, back, alpha );
		break;
	}
}

void CHudStyle::DrawWeapons()
{
	const hudWeaponList_t &l = m_Weapons;
	const float s = uiStatic.scaleY, dt = s_pState->frametime;
	const bool open = ( l.always || s_pState->selecting ) && l.when.Check() && !( s_pState->hidden & HIDE_WEAPONS );
	const int count = s_pState->numWeapons;

	m_flWeaponAlpha = l.fade > 0 ? bound( 0.0f, m_flWeaponAlpha + ( open ? dt : -dt ) / l.fade, 1.0f ) : open;
	if( m_flWeaponAlpha <= 0 || !count )
		return;

	const float alpha = m_flWeaponAlpha;
	styleFont_t *font = FindFont( l.font ), *nameFont = FindFont( l.nameFont );
	const int slotW = l.slotW * s, slotH = l.slotH * s, weaponW = l.weaponW * s, weaponH = l.weaponH * s, gap = l.spacing * s, round = l.round * s;
	int active = -1;

	for( int i = 0; i < count; i++ )
	{
		if( s_pState->weapons[i].selected ) active = i;
	}
	for( int i = 0; i < count && active < 0; i++ )
	{
		if( s_pState->weapons[i].current ) active = i;
	}

	const int activeSlot = active >= 0 ? s_pState->weapons[active].slot : -1;
	int slots[16], perSlot[16] = { 0 }, numSlots = 0, most = 0;

	for( int i = 0; i < count; i++ )
		perSlot[s_pState->weapons[i].slot & 15]++;
	for( int i = 0; i < 16; i++ )
	{
		if( perSlot[i] || ( i < 5 && !l.hideEmpty )) slots[numSlots++] = i;
		if( i == activeSlot ) most = perSlot[i];
	}

	int w, h;
	const int numbers = l.list ? 0 : 1;

	if( l.list )
	{
		w = l.down ? weaponW : count * ( weaponW + gap ) - gap;
		h = l.down ? count * ( weaponH + gap ) - gap : weaponH;
	}
	else if( l.down )
	{
		w = slotW + gap + weaponW;
		h = numSlots * ( slotH + gap ) - gap;
	}
	else
	{
		w = ( numSlots - ( activeSlot >= 0 )) * ( slotW + gap ) + ( activeSlot >= 0 ? weaponW + gap : 0 ) - gap;
		h = slotH + most * ( weaponH + gap );
	}

	int x = l.x.Pixels( ScreenWidth ) , y = l.y.Pixels( ScreenHeight );
	AnchorBox( l.anchor, x, y, w, h, 0, 0, ScreenWidth, ScreenHeight );
	x += m_flSwayPos[0] * l.sway;
	y += m_flSwayPos[1] * l.sway;

	const bool right = l.down && ( l.anchor & QM_RIGHT );

	for( int pass = 0; pass < ( numbers ? numSlots : 1 ); pass++ )
	{
		const int slot = numbers ? slots[pass] : -1;
		int wx = x, wy = y;

		if( numbers )
		{
			const bool on = slot == activeSlot;
			const int bw = on && !l.down ? weaponW : slotW, bx = right ? x + weaponW + gap : x;
			char num[8];

			DrawBox( bx, y, bw, slotH, round, UI_ScaleAlpha( on ? l.activeBoxColor : l.boxColor, alpha ));
			snprintf( num, sizeof( num ), "%d", slot + 1 );
			if( font )
				DrawText( font, bx + ( slotW - TextWidth( font, num )) / 2, y + ( slotH - g_FontMgr->GetFontTall( font->handle )) / 2, num, UI_ScaleAlpha( l.numberColor, alpha * ( on ? 1.0f : perSlot[slot] ? 0.75f : 0.3f )), false );

			wx = l.down ? ( right ? x : x + slotW + gap ) : x;
			wy = l.down ? y : y + slotH + gap;
			if( l.down ) y += slotH + gap;
			else x += bw + gap;
			if( !on ) continue;

			// open upwards if there is no room below
			if( l.down ) wy = Q_max( 0, Q_min( wy, ScreenHeight - most * ( weaponH + gap )));
		}

		for( int i = 0; i < count; i++ )
		{
			const hudWeapon_t &wp = s_pState->weapons[i];
			if( numbers && wp.slot != slot ) continue;

			const bool on = i == active;
			const unsigned int color = UI_ScaleAlpha( wp.empty ? l.emptyColor : on ? l.activeColor : l.color, alpha );
			const int nameH = l.names && nameFont ? g_FontMgr->GetFontTall( nameFont->handle ) : 0, pad = Q_max( 1, weaponH / 12 );

			DrawBox( wx, wy, weaponW, weaponH, round, UI_ScaleAlpha( on ? l.activeBoxColor : l.boxColor, alpha ));
			if( l.icons )
				DrawSpriteFit( on ? wp.activeIcon : wp.icon, wx + pad, wy + pad, weaponW - pad * 2, weaponH - pad * 2 - nameH, color );
			if( nameH )
			{
				char name[64];
				Q_strncpy( name, L( NiceName( wp.name )), sizeof( name ));
				ApplyCase( name, sizeof( name ), l.letterCase );

				// without icons the names line up with the side of the screen
				int nx = ( weaponW - TextWidth( nameFont, name )) / 2;
				if( !l.icons && ( l.anchor & QM_RIGHT )) nx = nx * 2 - pad * 3;
				else if( !l.icons && ( l.anchor & QM_LEFT )) nx = pad * 3;
				DrawText( nameFont, wx + nx, l.icons ? wy + weaponH - nameH - pad / 2 : wy + ( weaponH - nameH ) / 2, name, color, false );
			}
			if( l.bars && wp.maxAmmo > 0 )
			{
				const int bh = Q_max( 1, (int)( 3 * s )), bw = weaponW - round * 2;
				UI_FillRect( wx + round, wy + weaponH - bh, bw, bh, UI_ScaleAlpha( l.barColor, alpha * 0.3f ));
				UI_FillRect( wx + round, wy + weaponH - bh, bw * bound( 0, wp.ammo, wp.maxAmmo ) / wp.maxAmmo, bh, UI_ScaleAlpha( l.barColor, alpha ));
			}

			if( l.list && !l.down ) wx += weaponW + gap;
			else wy += weaponH + gap;
		}
	}
}

void CHudStyle::DrawPickups()
{
	const hudPickups_t &p = m_Pickups;
	const float s = uiStatic.scaleY;
	styleFont_t *font = FindFont( p.font );
	const int h = p.height * s, pad = p.padding * s, tall = font ? g_FontMgr->GetFontTall( font->handle ) : 0;
	const int rowH = Q_max( h, tall ) + pad * 2, step = rowH + p.spacing * s;
	int row = 0;

	// the newest ones when there are too many
	for( int i = Q_max( 0, s_pState->numPickups - p.most ); i < s_pState->numPickups; i++ )
	{
		const hudPickup_t &it = s_pState->pickups[i];
		const float alpha = bound( 0.0f, it.left * 2.0f, 1.0f );
		const unsigned int color = UI_ScaleAlpha( it.empty ? p.emptyColor : p.color, alpha );
		const float iw = Q_max( 1, it.icon.right - it.icon.left ), ih = Q_max( 1, it.icon.bottom - it.icon.top );
		const int w = it.icon.handle ? h * iw / ih : 0;
		char text[80] = "";

		if( it.count > 0 ) snprintf( text, sizeof( text ), "+%d", it.count );
		else if( p.names || !it.icon.handle ) Q_strncpy( text, L( NiceName( it.name )), sizeof( text ));
		ApplyCase( text, sizeof( text ), p.letterCase );

		const int tw = text[0] && font ? TextWidth( font, text ) : 0, space = tw && w ? 8 * s : 0;
		const int all = w + space + tw + pad * 2;
		int x = p.x.Pixels( ScreenWidth ), y = p.y.Pixels( ScreenHeight );

		AnchorBox( p.anchor, x, y, all, rowH, 0, 0, ScreenWidth, ScreenHeight );
		x += m_flSwayPos[0] * p.sway;
		y += m_flSwayPos[1] * p.sway + ( p.down ? row : -row ) * step;

		DrawBox( x, y, all, rowH, p.round * s, UI_ScaleAlpha( p.boxColor, alpha ));
		if( tw ) DrawText( font, x + pad, y + ( rowH - tall ) / 2, text, color, false );
		if( w ) DrawSprite( it.icon, x + pad + tw + space, y + ( rowH - h ) / 2, w, h, color );
		row++;
	}
}

void CHudStyle::DrawCrosshair()
{
	const hudCrosshair_t &c = m_Cross;
	const float s = uiStatic.scaleY;
	const int cx = ScreenWidth / 2, cy = ScreenHeight / 2;

	if( s_pState->dead || !c.when.Check() || ( s_pState->hidden & HIDE_WEAPONS ))
		return;
	if( !s_pState->crosshair.handle && !c.always )
		return;

	unsigned int color = s_flValues[HV_ONTARGET] > 0 && c.targetColor != SAME_COLOR ? c.targetColor : c.color;

	// a scope is part of the weapon
	if( c.style == 0 || s_pState->zoomed )
	{
		const hudSprite_t &sp = s_pState->crosshair;
		const float scale = s_pState->zoomed && c.style != 0 ? Q_max( 1.0f, s ) : c.scale;
		const int w = ( sp.right - sp.left ) * scale, h = ( sp.bottom - sp.top ) * scale;

		DrawSprite( sp, cx - w / 2, cy - h / 2, w, h, color, true );
		return;
	}

	if( c.style == 2 )
	{
		char file[256];
		if( !Expand( c.file, file, sizeof( file ))) return;
		HIMAGE pic = LoadPic( file );
		const int h = c.size * s;
		if( pic )
			UI_DrawPart( pic, cx - h / 2, cy - h / 2, h, h, color, false );
		return;
	}

	const int t = Q_max( 1, (int)( c.thickness * s + 0.5f )), size = c.size * s;
	const int gap = ( c.gap + c.spread * bound( 0.0f, s_pState->speed / 320.0f, 1.5f )) * s;
	const int x = cx - t / 2, y = cy - t / 2;

	for( int pass = UnpackAlpha( c.outline ) ? 0 : 1; pass < 2; pass++ )
	{
		const int o = pass ? 0 : 1;
		const unsigned int col = pass ? color : c.outline;

		if( c.style == 1 )
		{
			UI_FillRect( x - gap - size - o, y - o, size + o * 2, t + o * 2, col );
			UI_FillRect( x + t + gap - o, y - o, size + o * 2, t + o * 2, col );
			UI_FillRect( x - o, y - gap - size - o, t + o * 2, size + o * 2, col );
			UI_FillRect( x - o, y + t + gap - o, t + o * 2, size + o * 2, col );
		}
		if( c.style == 3 )
			DrawBox( cx - size / 2 - o, cy - size / 2 - o, size + o * 2, size + o * 2, size / 2 + o, col );
		else if( c.dot )
			UI_FillRect( x - o, y - o, t + o * 2, t + o * 2, col );
	}
}

void CHudStyle::DrawDamage()
{
	static const char *names[] = { "dmg_poison", "dmg_chem", "dmg_cold", "dmg_drown", "dmg_heat", "dmg_gas", "dmg_rad", "dmg_shock" };
	const hudDamage_t &d = m_Damage;
	const int size = d.size * uiStatic.scaleY, step = size + d.spacing * uiStatic.scaleY;
	int count = 0, at = 0;

	for( int i = 0; i < 8; i++ )
		count += s_pState->damage >> i & 1;
	if( !count || ( s_pState->hidden & HIDE_HEALTH ))
		return;

	int x = d.x.Pixels( ScreenWidth ), y = d.y.Pixels( ScreenHeight );
	const int all = count * step - ( step - size );
	AnchorBox( d.anchor, x, y, d.down ? size : all, d.down ? all : size, 0, 0, ScreenWidth, ScreenHeight );

	unsigned int color = d.color;
	if( d.pulse > 0 )
		color = UI_ScaleAlpha( color, 0.65f + 0.35f * cosf( s_pState->time * 2 * (float)M_PI / d.pulse ));

	for( int i = 0; i < 8; i++ )
	{
		hudSprite_t sprite;

		if( !( s_pState->damage >> i & 1 )) continue;
		if( s_pState->GetSprite( names[i], &sprite ))
			DrawSpriteFit( sprite, d.down ? x : x + at, d.down ? y + at : y, size, size, color );
		at += step;
	}
}

void CHudStyle::DrawPain()
{
	static const int sides[4] = { QM_TOP, QM_RIGHT, QM_BOTTOM, QM_LEFT };
	const hudPain_t &p = m_Pain;
	const float s = uiStatic.scaleY;

	for( int i = 0; i < 4; i++ )
	{
		const float f = bound( 0.0f, s_pState->pain[i], 1.0f );
		if( f <= 0 ) continue;

		if( UnpackAlpha( p.edgeColor ))
		{
			styleGradient_t g;
			g.side = sides[i];
			g.size = p.edgeSize;
			g.color = UI_ScaleAlpha( p.edgeColor, f );
			UI_DrawGradient( g );
		}

		hudSprite_t sprite;
		char name[16];
		snprintf( name, sizeof( name ), "pain_%d", i );
		if( !p.sprites || !s_pState->GetSprite( name, &sprite ))
			continue;

		// the arrows are wide at the top and bottom and tall at the sides, keep them so
		const float iw = Q_max( 1, sprite.right - sprite.left ), ih = Q_max( 1, sprite.bottom - sprite.top );
		const float scale = p.size * s / Q_max( iw, ih );
		const int w = iw * scale, h = ih * scale, dist = p.distance * s;
		int x = ScreenWidth / 2 - w / 2, y = ScreenHeight / 2 - h / 2;

		if( i == 0 ) y -= dist;
		else if( i == 1 ) x += dist;
		else if( i == 2 ) y += dist;
		else x -= dist;
		DrawSprite( sprite, x, y, w, h, UI_ScaleAlpha( p.color, Q_max( f, 0.5f )));
	}
}

void CHudStyle::UpdateSway()
{
	const float dt = s_pState->frametime;
	const float *ang = s_pState->viewangles;

	if( m_flSway <= 0 )
	{
		m_flSwayPos[0] = m_flSwayPos[1] = 0;
		return;
	}

	if( dt <= 0 ) return; // paused

	float yaw = m_bAngles ? remainderf( ang[1] - m_flLastAngles[1], 360.0f ) : 0, pitch = m_bAngles ? ang[0] - m_flLastAngles[0] : 0;
	const float most = m_flSway * uiStatic.scaleY;

	m_flLastAngles[0] = ang[0];
	m_flLastAngles[1] = ang[1];
	m_bAngles = true;
	if( fabsf( yaw ) > 60 ) yaw = 0; // a teleport

	// 300 degrees per second is a full turn of the hand
	const float tx = bound( -1.0f, yaw / dt / 300.0f, 1.0f ) * most, ty = bound( -1.0f, -pitch / dt / 300.0f, 1.0f ) * most;
	const float k = 1.0f - expf( -m_flSwaySpeed * dt );
	m_flSwayPos[0] += ( tx - m_flSwayPos[0] ) * k;
	m_flSwayPos[1] += ( ty - m_flSwayPos[1] ) * k;
}

void CHudStyle::Draw()
{
	InitFonts(); // does nothing unless the resolution has changed
	UpdateSway();

	if( !m_bNeedSuit || s_flValues[HV_SUIT] > 0 )
	{
		FOR_EACH_VEC( m_Hud, i )
			DrawElement( m_Hud[i], 0, 0, ScreenWidth, ScreenHeight, 1.0f, 1.0f );
		if( m_Weapons.set ) DrawWeapons();
		if( m_Pickups.set && !( s_pState->hidden & HIDE_WEAPONS )) DrawPickups();
	}

	if( m_Pain.set ) DrawPain();
	if( m_Damage.set ) DrawDamage();
	if( m_Cross.set ) DrawCrosshair();
	DrawErrors();
}

/*
=======================================================================

What the client library calls

=======================================================================
*/
static int Hud_Parts( void )
{
	return s_pHud ? s_pHud->m_iHide : -1;
}

static int Hud_Color( int low )
{
	return s_pHud ? s_pHud->m_iClassicColor[low ? 1 : 0] : -1;
}

static void Hud_Draw( const hudState_t *st )
{
	static float hurtTime = -10;
	static int lastHealth;

	if( !s_pHud || !uiStatic.initialized || st->size != (int)sizeof( *st ))
		return;

	s_pState = st;
	s_pWeapon = NULL;
	for( int i = 0; i < st->numWeapons; i++ )
	{
		if( st->weapons[i].current ) s_pWeapon = &st->weapons[i];
	}

	const hudWeapon_t *w = s_pWeapon;
	float *v = s_flValues;

	for( int i = 0; i < HV_COUNT; i++ )
		s_bValues[i] = true;

	if( hurtTime > st->time ) hurtTime = -10;
	if( st->health < lastHealth ) hurtTime = st->time;
	lastHealth = st->health;

	v[HV_HEALTH] = st->health;
	v[HV_MAXHEALTH] = v[HV_MAXARMOR] = 100;
	v[HV_ARMOR] = st->armor;
	v[HV_USESCLIP] = w && w->clip >= 0 && w->ammo >= 0;
	v[HV_USESAMMO] = w && w->ammo >= 0;
	v[HV_USESAMMO2] = w && w->ammo2 >= 0;
	v[HV_CLIP] = v[HV_USESCLIP] ? w->clip : 0;
	v[HV_MAXCLIP] = v[HV_USESCLIP] ? w->maxClip : 0;
	v[HV_AMMO] = v[HV_USESAMMO] ? w->ammo : 0;
	v[HV_MAXAMMO] = v[HV_USESAMMO] ? w->maxAmmo : 0;
	v[HV_AMMO2] = v[HV_USESAMMO2] ? w->ammo2 : 0;
	v[HV_MAXAMMO2] = v[HV_USESAMMO2] ? w->maxAmmo2 : 0;
	v[HV_FLASHLIGHT] = st->flashlight;
	v[HV_FLASHLIGHTON] = st->flashlightOn;
	v[HV_SUIT] = st->suit;
	v[HV_WEAPON] = w != NULL;
	v[HV_SLOT] = w ? w->slot + 1 : 0;
	v[HV_SPEED] = st->speed;
	v[HV_TRAIN] = st->train;
	v[HV_ZOOMED] = st->zoomed;
	v[HV_ONTARGET] = st->onTarget;
	v[HV_SELECTING] = st->selecting;
	v[HV_HURT] = bound( 0.0f, 1.0f - ( st->time - hurtTime ), 1.0f );
	v[HV_DEAD] = st->dead;
	v[HV_MULTIPLAYER] = st->multiplayer;
	v[HV_SINGLEPLAYER] = !st->multiplayer;
	v[HV_TIME] = st->time;

	s_bValues[HV_CLIP] = s_bValues[HV_MAXCLIP] = v[HV_USESCLIP] > 0;
	s_bValues[HV_AMMO] = s_bValues[HV_MAXAMMO] = v[HV_USESAMMO] > 0;
	s_bValues[HV_AMMO2] = s_bValues[HV_MAXAMMO2] = v[HV_USESAMMO2] > 0;
	s_bValues[HV_WEAPON] = s_bValues[HV_SLOT] = w != NULL;

	for( int i = 0; i < HV_COUNT; i++ )
	{
		if( s_bTest[i] )
		{
			v[i] = s_flTest[i];
			s_bValues[i] = true;
		}

		// the game can hide a part, for example while the player rides or watches something
		if( s_values[i].hide & st->hidden )
			s_bValues[i] = false;
	}

	s_pHud->Draw();
	s_pState = NULL;
}

static const hudStyle_t s_interface = { HUDSTYLE_VERSION, Hud_Parts, Hud_Color, Hud_Draw };

/*
=======================================================================

Choosing a HUD

=======================================================================
*/
static void LoadHud( void )
{
	char name[64];

	delete s_pHud;
	s_pHud = NULL;
	UI_ChosenStyle( "huds", s_szTryHud, name, sizeof( name ));

	if( !name[0] || !stricmp( name, "classic" ))
		return;

	if( !UI_ValidStyleName( name ))
	{
		Con_Printf( "^1HUD: \"%s\" can't be a name of a HUD\n", name );
		return;
	}

	CHudStyle *hud = new CHudStyle();
	if( hud->Load( name ))
	{
		s_pHud = hud;
		hud->PrepareFonts();
	}
	else delete hud;
}

static void UI_HudStyle_f( void )
{
	if( EngFuncs::CmdArgc() < 2 )
	{
		char name[64];
		int count = 0;
		char **files = EngFuncs::GetFilesList( "huds/*.txt", &count, false );

		UI_ChosenStyle( "huds", s_szTryHud, name, sizeof( name ));
		Con_Printf( "HUD is \"%s\"\nHUDs: classic", name[0] ? name : "classic" );
		for( int i = 0; i < count; i++ )
		{
			COM_FileBase( files[i], name, sizeof( name ));
			Con_Printf( ", %s", name );
		}
		Con_Printf( "\n" );
		return;
	}

	Q_strncpy( s_szTryHud, EngFuncs::CmdArgv( 1 ), sizeof( s_szTryHud ));
	LoadHud();
}
ADD_COMMAND( hud_choose, UI_HudStyle_f );

static void UI_HudReload_f( void )
{
	LoadHud();
}
ADD_COMMAND( hud_reload, UI_HudReload_f );

/*
hud_test health 20 - shows the HUD as if this was the health
hud_test           - back to normal
*/
static void UI_HudTest_f( void )
{
	if( EngFuncs::CmdArgc() < 3 )
	{
		memset( s_bTest, 0, sizeof( s_bTest ));
		return;
	}

	int v = FindValue( EngFuncs::CmdArgv( 1 ));
	if( v < 0 )
	{
		Con_Printf( "there is no value called \"%s\". Values:", EngFuncs::CmdArgv( 1 ));
		for( int i = 0; i < HV_COUNT; i++ )
			Con_Printf( " %s", s_values[i].name );
		Con_Printf( "\n" );
		return;
	}
	s_bTest[v] = true;
	s_flTest[v] = atof( EngFuncs::CmdArgv( 2 ));
}
ADD_COMMAND( hud_test, UI_HudTest_f );

void UI_InitHud( void )
{
	hud_style_live = EngFuncs::CvarRegister( "hud_style_live", "0", FCVAR_ARCHIVE );

	if( EngFuncs::textfuncs.pfnGetNativeObject )
	{
		s_ppHudStyle = (const void **)EngFuncs::textfuncs.pfnGetNativeObject( "HudStyle" );
		*(void **)&s_pfnDrawSprite = EngFuncs::textfuncs.pfnGetNativeObject( "DrawHudSprite" );
	}
	if( s_ppHudStyle )
		*s_ppHudStyle = &s_interface;
}

void UI_ShutdownHud( void )
{
	if( s_ppHudStyle )
		*s_ppHudStyle = NULL;
	delete s_pHud;
	s_pHud = NULL;
}

// Called every frame, also while the menu is closed
void UI_CheckHud( void )
{
	static bool first = true;
	static int nextCheck;
	static unsigned int lastHash;

	if( first )
	{
		first = false;
		LoadHud();
	}

	if( hud_style_live->value && uiStatic.realTime >= nextCheck )
	{
		char name[64];
		unsigned int hash;

		nextCheck = uiStatic.realTime + 500;
		UI_ChosenStyle( "huds", s_szTryHud, name, sizeof( name ));
		if( UI_ValidStyleName( name ))
		{
			CMenuStyle::GetHash( "huds", name, hash );
			if( lastHash && hash != lastHash )
				LoadHud();
			lastHash = hash;
		}
	}
}
