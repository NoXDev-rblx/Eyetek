/*
MenuStyle.cpp - main menu described by a text file (menus/<name>.txt)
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
#include "utflib.h"
#include "keydefs.h"
#include <stdarg.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define UNSET_COLOR 0x00010203 // invisible, nobody will write it by hand

CMenuStyle *g_pMenuStyle;

static cvar_t *ui_style_live;
static char s_szTryStyle[64]; // from the console, only until the game is closed

// functions the engine gives to styles. An older engine doesn't have them, then the camera stays where the player starts
static void (*s_pfnSetCamera)( const float *origin, const float *angles, float fov );
static int *s_pRenderWorld;

// survives a reload, so the same map doesn't have to be loaded again
static char s_szLoadedMap[64];

/*
=======================================================================

File parsing

key value
key value { ... }
key { ... }

A value must be on the same line as its key.

=======================================================================
*/
struct styleLexer_t
{
	const char *p;
	int line;

	char token[256];
	int tokenLine;
	bool quoted;

	bool Next()
	{
		int len = 0;

		while( true )
		{
			while( *p && (byte)*p <= ' ' )
			{
				if( *p == '\n' ) line++;
				p++;
			}

			if( p[0] != '/' || p[1] != '/' )
				break;

			while( *p && *p != '\n' ) p++;
		}

		tokenLine = line;
		quoted = false;
		token[0] = 0;

		if( !*p )
			return false;

		if( *p == '{' || *p == '}' )
		{
			token[0] = *p++;
			token[1] = 0;
			return true;
		}

		if( *p == '"' )
		{
			quoted = true;
			p++;

			// a string can't be longer than its line, so a missing quote doesn't eat the rest of the file
			while( *p && *p != '"' && *p != '\n' )
			{
				char c = *p++;

				if( c == '\\' && *p == 'n' )
				{
					c = '\n';
					p++;
				}

				if( c != '\r' && len < (int)sizeof( token ) - 1 )
					token[len++] = c;
			}
			if( *p == '"' ) p++;
		}
		else
		{
			while( (byte)*p > ' ' && *p != '{' && *p != '}' && *p != '"' )
			{
				if( len < (int)sizeof( token ) - 1 )
					token[len++] = *p;
				p++;
			}
		}

		token[len] = 0;
		return true;
	}

	bool IsOpen() const { return !quoted && token[0] == '{'; }
	bool IsClose() const { return !quoted && token[0] == '}'; }
};

// returns an error message or NULL
static const char *ParseNodes( styleLexer_t &lex, styleNode_t **out, int depth, int &errorLine )
{
	int openLine = lex.tokenLine;

	while( lex.Next())
	{
		if( lex.IsClose())
		{
			if( depth > 0 )
				return NULL;
			errorLine = lex.tokenLine;
			return "there is a } without a {";
		}

		if( lex.IsOpen())
		{
			errorLine = lex.tokenLine;
			return "expected a name before {";
		}

		styleNode_t *node = new styleNode_t();
		Q_strncpy( node->key, lex.token, sizeof( node->key ));
		node->line = lex.tokenLine;
		*out = node;
		out = &node->next;

		styleLexer_t save = lex;
		if( !lex.Next())
			return depth > 0 ? ( errorLine = openLine, "this { is never closed" ) : NULL;

		if( !lex.IsOpen() && !lex.IsClose() && lex.tokenLine == node->line )
		{
			Q_strncpy( node->value, lex.token, sizeof( node->value ));
			save = lex;
			if( !lex.Next())
				return depth > 0 ? ( errorLine = openLine, "this { is never closed" ) : NULL;
		}

		if( !lex.IsOpen())
		{
			lex = save;
			continue;
		}

		if( depth > 8 )
		{
			errorLine = lex.tokenLine;
			return "too many { inside each other";
		}

		node->block = true;
		const char *error = ParseNodes( lex, &node->child, depth + 1, errorLine );
		if( error )
			return error;
	}

	if( depth > 0 )
	{
		errorLine = openLine;
		return "this { is never closed";
	}

	return NULL;
}

/*
=======================================================================

Helpers

=======================================================================
*/
int styleLen_t::Pixels( int screen ) const
{
	return percent ? (int)( value * 0.01f * screen + 0.5f ) : (int)( value * uiStatic.scaleY + ( value < 0 ? -0.5f : 0.5f ));
}

static styleLen_t Len( float v, bool percent = false )
{
	styleLen_t l;
	l.value = v;
	l.percent = percent;
	return l;
}

float UI_SmoothStep( float f )
{
	f = bound( 0.0f, f, 1.0f );
	return f * f * ( 3.0f - 2.0f * f );
}

unsigned int UI_ScaleAlpha( unsigned int color, float f )
{
	return PackAlpha( color, (unsigned int)( UnpackAlpha( color ) * bound( 0.0f, f, 1.0f )));
}

bool UI_ValidStyleName( const char *name )
{
	if( !*name )
		return false;

	for( ; *name; name++ )
	{
		if( !isalnum( (byte)*name ) && *name != '_' && *name != '-' )
			return false;
	}
	return true;
}

int CMenuStyle::CurrentState()
{
	int state = CL_IsActive() ? WHEN_GAME : WHEN_MENU;

	state |= ( gpGlobals->maxClients < 2 ) ? WHEN_SINGLEPLAYER : WHEN_MULTIPLAYER;
	if( gpGlobals->developer )
		state |= WHEN_DEVELOPER;

	return state;
}

bool CMenuStyle::Matches( int when, int state )
{
	return ( when & state ) == when;
}

void CMenuStyle::ApplyCase( char *text, size_t size, int letterCase )
{
	// ASCII only, other letters are left as they are
	for( ; *text; text++ )
	{
		if( letterCase == QM_UPPERCASE && *text >= 'a' && *text <= 'z' ) *text -= 32;
		else if( letterCase == QM_LOWERCASE && *text >= 'A' && *text <= 'Z' ) *text += 32;
	}
}

int CMenuStyle::TextWidth( const styleFont_t *font, const char *text )
{
	utfstate_t state;
	int width = 0, widest = 0, spacing = font->spacing * uiStatic.scaleY;

	for( ; *text; text++ )
	{
		int ch = state.Decode( (uint8_t)*text );

		if( ch == '\n' )
			width = 0;
		else if( ch )
			width += g_FontMgr->GetCharacterWidthScaled( font->handle, ch, 0 ) + spacing;
		widest = Q_max( widest, width - spacing );
	}
	return widest;
}

void CMenuStyle::DrawText( const styleFont_t *font, int x, int y, const char *text, unsigned int color, bool shadow, float glow, unsigned int glowColor )
{
	const int spacing = font->spacing * uiStatic.scaleY;
	const int tall = g_FontMgr->GetFontTall( font->handle );
	const int offset = Q_max( 1, (int)( uiStatic.scaleY * 2 ));

	for( int pass = 0; pass < 3; pass++ )
	{
		HFont handle = font->handle;
		unsigned int col = color;
		int px = x, py = y;

		if( pass == 0 )
		{
			if( !shadow ) continue;
			col = PackRGBA( 0, 0, 0, UnpackAlpha( color ) * 3 / 4 );
			px += offset;
			py += offset;
		}
		else if( pass == 1 )
		{
			if( glow <= 0.0f || font->glowHandle <= 0 ) continue;
			handle = font->glowHandle;
			col = UI_ScaleAlpha( glowColor, glow );
		}

		utfstate_t state;
		const int startx = px;

		for( const char *s = text; *s; s++ )
		{
			int ch = state.Decode( (uint8_t)*s );

			if( ch == '\n' )
			{
				px = startx;
				py += tall;
			}
			else if( ch )
			{
				g_FontMgr->DrawCharacter( handle, ch, Point( px, py ), tall, col, pass == 1 );
				px += g_FontMgr->GetCharacterWidthScaled( font->handle, ch, 0 ) + spacing;
			}
		}
	}
}

// path with the extension of the file that exists, or NULL
static const char *FindPic( const char *path )
{
	static char found[160];
	static const char *exts[] = { "", ".png", ".tga", ".bmp", ".dds" };

	for( int i = 0; i < (int)( sizeof( exts ) / sizeof( exts[0] )); i++ )
	{
		snprintf( found, sizeof( found ), "%s%s", path, exts[i] );
		if( strrchr( found, '.' ) && EngFuncs::FileExists( found ))
			return found;
	}
	return NULL;
}

HIMAGE CMenuStyle::LoadPic( const char *path )
{
	const char *found = path[0] ? FindPic( path ) : NULL;
	return found ? EngFuncs::PIC_Load( found ) : 0;
}

/*
White pictures with a changing alpha. They are made here so that styles don't need image files for simple shading
*/
static HIMAGE ShadePic( int which )
{
	static const char *names[SHADE_COUNT] = { "#style_gradient.tga", "#style_vignette.tga", "#style_grain.tga", "#style_round.tga" };
	const int w = which == SHADE_GRADIENT ? 256 : 256, h = which == SHADE_GRADIENT ? 4 : 256;
	const int size = 18 + w * h * 4;

	byte *tga = new byte[size];
	memset( tga, 0, 18 );
	tga[2] = 2;
	tga[12] = w & 255; tga[13] = w >> 8;
	tga[14] = h & 255; tga[15] = h >> 8;
	tga[16] = 32;
	tga[17] = 0x28;

	unsigned int seed = 12345;
	byte *p = tga + 18;
	for( int y = 0; y < h; y++ )
	{
		for( int x = 0; x < w; x++, p += 4 )
		{
			float a;

			p[0] = p[1] = p[2] = 255;
			seed = seed * 1664525 + 1013904223;

			if( which == SHADE_GRADIENT )
				a = 1.0f - UI_SmoothStep( x / ( w - 1.0f ));
			else if( which == SHADE_VIGNETTE )
			{
				float dx = ( x + 0.5f ) / w * 2 - 1, dy = ( y + 0.5f ) / h * 2 - 1;
				a = UI_SmoothStep(( sqrt( dx * dx + dy * dy ) - 0.45f ) / 0.95f );
			}
			else if( which == SHADE_ROUND )
			{
				float dx = x + 0.5f - w * 0.5f, dy = y + 0.5f - h * 0.5f;
				a = bound( 0.0f, ( w * 0.5f - 1.0f - sqrtf( dx * dx + dy * dy )) * 0.5f + 0.5f, 1.0f );
			}
			else
			{
				a = ( seed >> 16 & 255 ) / 255.0f;
				p[0] = p[1] = p[2] = ( seed >> 24 & 1 ) ? 255 : 0;
			}

			// a bit of noise hides the steps of 8 bit alpha
			if( which != SHADE_GRAIN && which != SHADE_ROUND )
				a += (( seed >> 16 & 255 ) / 255.0f - 0.5f ) / 128.0f * ( a > 0.01f && a < 0.99f );
			p[3] = bound( 0, (int)( a * 255.0f + 0.5f ), 255 );
		}
	}

	HIMAGE pic = EngFuncs::PIC_Load( names[which], tga, size );
	delete[] tga;
	return pic;
}

static HIMAGE s_hShade[SHADE_COUNT];

HIMAGE UI_GetShade( int which )
{
	if( !s_hShade[which] )
		s_hShade[which] = ShadePic( which );
	return s_hShade[which];
}

void UI_DrawPart( HIMAGE pic, int x, int y, int w, int h, unsigned int color, bool additive, const wrect_t *part )
{
	int r, g, b, a;

	if( !pic || w <= 0 || h <= 0 || !UnpackAlpha( color ))
		return;

	UnpackRGBA( r, g, b, a, color );
	EngFuncs::PIC_Set( pic, r, g, b, a );
	if( additive )
		EngFuncs::PIC_DrawAdditive( x, y, w, h, part );
	else EngFuncs::PIC_DrawTrans( x, y, w, h, part );
}

/*
=======================================================================

Reading a style

=======================================================================
*/
CMenuStyle::CMenuStyle()
{
	m_szName[0] = m_szTitle[0] = m_szDescription[0] = 0;
	m_szSubFont[0] = m_szSubFontFile[0] = 0;
	m_iSubWeight = 500;
	m_bTextButtons = m_bHideBanners = false;
	m_iSubmenuDim = 0;
	m_iErrors = 0;
	m_szFile = "";
	m_szFolder = "menus";

	memset( &m_Look, 0, sizeof( m_Look ));
	m_Look.color = 0xFFFFFFFF;
	m_Look.focusColor = m_Look.glowColor = m_Look.barColor = UNSET_COLOR;
	m_Look.disabledColor = UNSET_COLOR;
	m_Look.barSide = QM_LEFT;
	m_Look.align = QM_LEFT;
	m_Look.time = 0.15f;

	m_iMap = -1;
	m_iFontGeneration = -1;
	m_bMapTried = m_bMusicStarted = m_bWasInMap = false;
	m_iMapTime = m_iLeftGame = 0;
	m_flMouse[0] = m_flMouse[1] = 0;
	m_iLastFrame = 0;

	m_iColor = 0xFF000000;
	m_iTint = m_iVignette = 0;
	m_iIngameTint = PackRGBA( 0, 0, 0, 128 );
	m_bIngameWorld = true;
	m_flGrain = m_flLetterbox = 0;
	m_flFade = 1.0f;
	m_flSlideTime = 8.0f;
	m_flSlideFade = 1.5f;
	m_flPictureParallax = m_flPictureZoom = 0;
	m_szMusic[0] = m_szMusicIntro[0] = 0;
	memset( m_szSounds, 0, sizeof( m_szSounds ));
	memset( m_bSounds, 0, sizeof( m_bSounds ));
	memset( m_SubColors, 0, sizeof( m_SubColors ));
}

CMenuStyle::~CMenuStyle()
{
	FOR_EACH_VEC( m_Lists, i ) delete m_Lists[i];
	FOR_EACH_VEC( m_Elements, i ) delete m_Elements[i];
	FOR_EACH_VEC( m_Fonts, i ) delete m_Fonts[i];
	FOR_EACH_VEC( m_Maps, i ) delete m_Maps[i];
}

void CMenuStyle::Error( int line, const char *fmt, ... )
{
	char msg[192];
	va_list args;

	va_start( args, fmt );
	vsnprintf( msg, sizeof( msg ), fmt, args );
	va_end( args );

	Con_Printf( "^1%s line %d: %s\n", m_szFile, line, msg );
	if( m_iErrors < 4 )
		snprintf( m_szErrors[m_iErrors], sizeof( m_szErrors[0] ), "%s line %d: %s", m_szFile, line, msg );
	m_iErrors++;
}

void CMenuStyle::Unknown( styleNode_t *node, const char *where )
{
	Error( node->line, "\"%s\" is not known in %s", node->key, where );
}

unsigned int CMenuStyle::ParseColor( const char *str, int line )
{
	int c[4] = { 0, 0, 0, 255 };

	if( !stricmp( str, "none" ))
		return 0;

	FOR_EACH_VEC( m_Palette, i )
	{
		size_t len = strlen( m_Palette[i].name );

		if( strnicmp( str, m_Palette[i].name, len ))
			continue;

		if( !str[len] )
			return m_Palette[i].color;

		// "accent 120" is the color with another opacity
		if( str[len] == ' ' )
			return PackAlpha( m_Palette[i].color, bound( 0, atoi( str + len + 1 ), 255 ));
	}

	if( str[0] == '#' )
	{
		size_t len = strlen( str + 1 );
		unsigned long v = strtoul( str + 1, NULL, 16 );

		if( len == 6 )
			return 0xFF000000 | v;
		if( len == 8 )
			return ( v >> 8 & 0xFFFFFF ) | ( v & 0xFF ) << 24;
	}
	else if( sscanf( str, "%d %d %d %d", &c[0], &c[1], &c[2], &c[3] ) >= 3 )
	{
		for( int i = 0; i < 4; i++ )
			c[i] = bound( 0, c[i], 255 );
		return PackRGBA( c[0], c[1], c[2], c[3] );
	}

	Error( line, "\"%s\" is not a color. Write \"red green blue\", \"red green blue opacity\", \"#rrggbb\" or a palette name", str );
	return 0xFFFF00FF;
}

unsigned int CMenuStyle::ParseColor( styleNode_t *node )
{
	return ParseColor( node->value, node->line );
}

styleLen_t CMenuStyle::ParseLen( styleNode_t *node )
{
	char *end;
	styleLen_t len = Len( strtod( node->value, &end ), false );

	if( *end == '%' )
	{
		len.percent = true;
		end++;
	}

	if( end == node->value || *end )
		Error( node->line, "\"%s\" needs a number or a percentage, not \"%s\"", node->key, node->value );
	return len;
}

// calls word for every word of the value
#define FOR_EACH_WORD( node, word ) \
	char word##_buf[256]; \
	Q_strncpy( word##_buf, (node)->value, sizeof( word##_buf )); \
	for( char *word = strtok( word##_buf, " ,\t" ); word; word = strtok( NULL, " ,\t" ))

int CMenuStyle::ParseAnchor( styleNode_t *node )
{
	int anchor = 0;

	FOR_EACH_WORD( node, w )
	{
		if( !stricmp( w, "left" )) anchor |= QM_LEFT;
		else if( !stricmp( w, "right" )) anchor |= QM_RIGHT;
		else if( !stricmp( w, "top" )) anchor |= QM_TOP;
		else if( !stricmp( w, "bottom" )) anchor |= QM_BOTTOM;
		else if( stricmp( w, "center" ))
			Error( node->line, "\"%s\" is not a place. Use left, right, top, bottom and center", w );
	}
	return anchor;
}

int CMenuStyle::ParseWhen( styleNode_t *node )
{
	int when = 0;

	FOR_EACH_WORD( node, w )
	{
		if( !stricmp( w, "menu" )) when |= WHEN_MENU;
		else if( !stricmp( w, "game" )) when |= WHEN_GAME;
		else if( !stricmp( w, "singleplayer" )) when |= WHEN_SINGLEPLAYER;
		else if( !stricmp( w, "multiplayer" )) when |= WHEN_MULTIPLAYER;
		else if( !stricmp( w, "developer" )) when |= WHEN_DEVELOPER;
		else if( stricmp( w, "always" ))
			Error( node->line, "\"%s\" is not known. Use menu, game, singleplayer, multiplayer, developer or always", w );
	}
	return when;
}

int CMenuStyle::ParseCase( styleNode_t *node )
{
	if( !stricmp( node->value, "upper" )) return QM_UPPERCASE;
	if( !stricmp( node->value, "lower" )) return QM_LOWERCASE;
	if( stricmp( node->value, "normal" ))
		Error( node->line, "case must be upper, lower or normal" );
	return QM_NOLETTERCASE;
}

void CMenuStyle::CheckImage( const char *path, int line )
{
	if( path[0] && !FindPic( path ))
		Error( line, "there is no picture \"%s\" (png, tga, bmp or dds)", path );
}

#define COPY_VALUE( dst, node ) Q_strncpy( dst, (node)->value, sizeof( dst ))

void CMenuStyle::ParseLook( styleLook_t &look, styleNode_t *n, bool &known )
{
	known = true;

	if( n->Is( "font" ) || n->Is( "focus_font" ))
	{
		if( !FindFont( n->value ))
			Error( n->line, "there is no font called \"%s\". Fonts must be above the place that uses them", n->value );
		else if( n->Is( "font" )) COPY_VALUE( look.font, n );
		else COPY_VALUE( look.focusFont, n );
	}
	else if( n->Is( "color" )) look.color = ParseColor( n );
	else if( n->Is( "focus_color" )) look.focusColor = ParseColor( n );
	else if( n->Is( "disabled_color" )) look.disabledColor = ParseColor( n );
	else if( n->Is( "box_color" )) look.boxColor = ParseColor( n );
	else if( n->Is( "box_focus_color" )) look.boxFocusColor = ParseColor( n );
	else if( n->Is( "glow_color" )) look.glowColor = ParseColor( n );
	else if( n->Is( "bar_color" )) look.barColor = ParseColor( n );
	else if( n->Is( "bar_size" )) look.barSize = n->Float();
	else if( n->Is( "bar_side" )) look.barSide = ParseAnchor( n );
	else if( n->Is( "case" )) look.letterCase = ParseCase( n );
	else if( n->Is( "align" )) look.align = ParseAnchor( n ) & ( QM_LEFT|QM_RIGHT );
	else if( n->Is( "shadow" )) look.shadow = n->Bool();
	else if( n->Is( "focus_move" )) look.move = n->Float();
	else if( n->Is( "focus_time" )) look.time = n->Float();
	else if( n->Is( "focus_marker" )) COPY_VALUE( look.marker, n );
	else if( n->Is( "padding" )) look.padding = n->Float();
	else if( n->Is( "width" )) look.width = ParseLen( n );
	else if( n->Is( "height" )) look.height = n->Float();
	else if( n->Is( "image" ) || n->Is( "focus_image" ))
	{
		CheckImage( n->value, n->line );
		if( n->Is( "image" )) COPY_VALUE( look.image, n );
		else COPY_VALUE( look.focusImage, n );
	}
	else known = false;
}

static const struct { const char *name; EStyleAction action; int when; } s_actions[] =
{
{ "newgame",      SA_NEWGAME,     0 },
{ "load",         SA_LOAD,        0 },
{ "save",         SA_SAVE,        WHEN_GAME|WHEN_SINGLEPLAYER },
{ "saveload",     SA_SAVELOAD,    0 },
{ "multiplayer",  SA_MULTIPLAYER, 0 },
{ "options",      SA_OPTIONS,     0 },
{ "controls",     SA_CONTROLS,    0 },
{ "audio",        SA_AUDIO,       0 },
{ "video",        SA_VIDEO,       0 },
{ "gamepad",      SA_GAMEPAD,     0 },
{ "touch",        SA_TOUCH,       0 },
{ "customgame",   SA_CUSTOMGAME,  0 },
{ "training",     SA_TRAINING,    0 },
{ "resume",       SA_RESUME,      WHEN_GAME },
{ "disconnect",   SA_DISCONNECT,  WHEN_GAME },
{ "console",      SA_CONSOLE,     WHEN_DEVELOPER },
{ "quit",         SA_QUIT,        0 },
{ "quit_now",     SA_QUITNOW,     0 },
{ "back",         SA_BACK,        0 },
};

styleButton_t *CMenuStyle::ParseButton( styleNode_t *node, const styleLook_t &look )
{
	styleButton_t *b = new styleButton_t();

	b->text[0] = b->status[0] = b->command[0] = b->page[0] = 0;
	b->action = SA_NONE;
	b->when = 0;
	b->look = look;
	COPY_VALUE( b->text, node );

	bool hasWhen = false;
	int actionWhen = 0;

	for( styleNode_t *n = node->child; n; n = n->next )
	{
		bool known;

		if( n->Is( "action" ))
		{
			size_t i, count = sizeof( s_actions ) / sizeof( s_actions[0] );

			for( i = 0; i < count && stricmp( n->value, s_actions[i].name ); i++ );

			if( i < count )
			{
				b->action = s_actions[i].action;
				actionWhen = s_actions[i].when;
			}
			else Error( n->line, "there is no action called \"%s\"", n->value );
		}
		else if( n->Is( "command" ))
		{
			b->action = SA_COMMAND;
			COPY_VALUE( b->command, n );
		}
		else if( n->Is( "page" ))
		{
			b->action = SA_PAGE;
			COPY_VALUE( b->page, n );
		}
		else if( n->Is( "status" )) COPY_VALUE( b->status, n );
		else if( n->Is( "when" ))
		{
			b->when = ParseWhen( n );
			hasWhen = true;
		}
		else
		{
			ParseLook( b->look, n, known );
			if( !known ) Unknown( n, "a button" );
		}
	}

	if( !hasWhen )
		b->when = actionWhen;
	if( b->action == SA_NONE )
		Error( node->line, "the button \"%s\" does nothing. Give it an action, a page or a command", b->text );

	return b;
}

void CMenuStyle::Remove( const char *name )
{
	if( !name[0] )
		return;

	FOR_EACH_VEC_BACK( m_Lists, i )
	{
		if( !stricmp( m_Lists[i]->name, name ))
		{
			delete m_Lists[i];
			m_Lists.Remove( i );
		}
	}

	FOR_EACH_VEC_BACK( m_Elements, i )
	{
		if( !stricmp( m_Elements[i]->name, name ))
		{
			delete m_Elements[i];
			m_Elements.Remove( i );
		}
	}
}

void CMenuStyle::ParseList( styleNode_t *node )
{
	Remove( node->value );

	styleList_t *l = new styleList_t();
	COPY_VALUE( l->name, node );
	l->page[0] = 0;
	l->when = 0;
	l->anchor = QM_TOPLEFT;
	l->x = l->y = Len( 0 );
	l->spacing = 0;
	l->horizontal = false;
	l->look = m_Look;

	// the look has to be known before the buttons are read
	for( styleNode_t *n = node->child; n; n = n->next )
	{
		bool known;

		if( n->Is( "button" )) continue;
		else if( n->Is( "anchor" )) l->anchor = ParseAnchor( n );
		else if( n->Is( "x" )) l->x = ParseLen( n );
		else if( n->Is( "y" )) l->y = ParseLen( n );
		else if( n->Is( "spacing" )) l->spacing = n->Float();
		else if( n->Is( "on_page" )) COPY_VALUE( l->page, n );
		else if( n->Is( "when" )) l->when = ParseWhen( n );
		else if( n->Is( "direction" ))
		{
			l->horizontal = !stricmp( n->value, "across" );
			if( !l->horizontal && stricmp( n->value, "down" ))
				Error( n->line, "direction must be down or across" );
		}
		else
		{
			ParseLook( l->look, n, known );
			if( !known ) Unknown( n, "a list" );
		}
	}

	for( styleNode_t *n = node->child; n; n = n->next )
	{
		if( n->Is( "button" ))
			l->buttons.AddToTail( ParseButton( n, l->look ));
	}

	m_Lists.AddToTail( l );
}

void CMenuStyle::ParseElement( styleNode_t *node, EStyleElement type )
{
	static const char *where[] = { "an image", "a text", "a box", "a status line" };

	Remove( node->value );

	styleElement_t *e = new styleElement_t();
	memset( e, 0, sizeof( *e ));
	e->type = type;
	COPY_VALUE( e->name, node );
	e->anchor = QM_TOPLEFT;
	e->color = 0xFFFFFFFF;

	for( styleNode_t *n = node->child; n; n = n->next )
	{
		if( n->Is( "anchor" )) e->anchor = ParseAnchor( n );
		else if( n->Is( "x" )) e->x = ParseLen( n );
		else if( n->Is( "y" )) e->y = ParseLen( n );
		else if( n->Is( "width" ) && ( type == SE_IMAGE || type == SE_BOX )) e->w = ParseLen( n );
		else if( n->Is( "height" ) && ( type == SE_IMAGE || type == SE_BOX )) e->h = ParseLen( n );
		else if( n->Is( "color" )) e->color = ParseColor( n );
		else if( n->Is( "on_page" )) COPY_VALUE( e->page, n );
		else if( n->Is( "when" )) e->when = ParseWhen( n );
		else if( n->Is( "front" )) e->front = n->Bool();
		else if( n->Is( "pulse" )) e->pulse = n->Float();
		else if( n->Is( "delay" )) e->delay = n->Float();
		else if( n->Is( "fade" )) e->fade = n->Float();
		else if( n->Is( "parallax" )) e->parallax = n->Float();
		else if( n->Is( "file" ) && type == SE_IMAGE )
		{
			COPY_VALUE( e->text, n );
			CheckImage( e->text, n->line );
		}
		else if( n->Is( "additive" ) && type == SE_IMAGE ) e->additive = n->Bool();
		else if( n->Is( "text" ) && type == SE_TEXT ) COPY_VALUE( e->text, n );
		else if( n->Is( "case" ) && ( type == SE_TEXT || type == SE_STATUS )) e->letterCase = ParseCase( n );
		else if( n->Is( "shadow" ) && ( type == SE_TEXT || type == SE_STATUS )) e->shadow = n->Bool();
		else if( n->Is( "font" ) && ( type == SE_TEXT || type == SE_STATUS ))
		{
			if( !FindFont( n->value ))
				Error( n->line, "there is no font called \"%s\". Fonts must be above the place that uses them", n->value );
			else COPY_VALUE( e->font, n );
		}
		else Unknown( n, where[type] );
	}

	if( type == SE_IMAGE && !e->text[0] )
		Error( node->line, "this image has no file" );

	m_Elements.AddToTail( e );
}

void CMenuStyle::ParseMap( styleNode_t *node )
{
	char path[96];
	styleMap_t *m = new styleMap_t();

	COPY_VALUE( m->name, node );
	m->loop = 2;
	m->sway = m->parallax = 0;
	m->swaySpeed = 1.0f;

	if( !UI_ValidStyleName( m->name ))
	{
		Error( node->line, "map needs the name of a map without .bsp" );
		delete m;
		return;
	}

	snprintf( path, sizeof( path ), "maps/%s.bsp", m->name );
	if( !EngFuncs::FileExists( path ))
		Error( node->line, "there is no map \"%s\"", m->name );

	for( styleNode_t *n = node->child; n; n = n->next )
	{
		if( n->Is( "point" ))
		{
			styleCameraPoint_t p;
			memset( &p, 0, sizeof( p ));
			p.fov = 75;
			p.time = 10;

			for( styleNode_t *c = n->child; c; c = c->next )
			{
				if( c->Is( "pos" ))
				{
					if( sscanf( c->value, "%f %f %f", &p.pos[0], &p.pos[1], &p.pos[2] ) != 3 )
						Error( c->line, "pos needs three numbers in quotes" );
				}
				else if( c->Is( "angles" ))
				{
					if( sscanf( c->value, "%f %f %f", &p.angles[0], &p.angles[1], &p.angles[2] ) < 2 )
						Error( c->line, "angles needs two or three numbers in quotes" );
				}
				else if( c->Is( "fov" )) p.fov = c->Float();
				else if( c->Is( "time" )) p.time = Q_max( 0.05f, c->Float());
				else Unknown( c, "a camera point" );
			}
			m->points.AddToTail( p );
		}
		else if( n->Is( "path" ))
		{
			if( !stricmp( n->value, "once" )) m->loop = 0;
			else if( !stricmp( n->value, "around" )) m->loop = 1;
			else if( !stricmp( n->value, "back_and_forth" )) m->loop = 2;
			else Error( n->line, "path must be once, around or back_and_forth" );
		}
		else if( n->Is( "sway" )) m->sway = n->Float();
		else if( n->Is( "sway_speed" )) m->swaySpeed = n->Float();
		else if( n->Is( "parallax" )) m->parallax = n->Float();
		else Unknown( n, "a map" );
	}

	if( EngFuncs::FileExists( path ))
		m_Maps.AddToTail( m );
	else delete m;
}

void CMenuStyle::ParseBackground( styleNode_t *node )
{
	// a background is replaced as a whole
	FOR_EACH_VEC( m_Maps, i ) delete m_Maps[i];
	m_Maps.RemoveAll();
	m_Pictures.RemoveAll();
	m_Gradients.RemoveAll();
	m_iColor = 0xFF000000;
	m_iTint = m_iVignette = 0;
	m_flGrain = m_flLetterbox = m_flPictureParallax = m_flPictureZoom = 0;

	for( styleNode_t *n = node->child; n; n = n->next )
	{
		if( n->Is( "map" )) ParseMap( n );
		else if( n->Is( "image" ))
		{
			picture_t pic;
			COPY_VALUE( pic.path, n );
			CheckImage( pic.path, n->line );
			if( FindPic( pic.path ))
				m_Pictures.AddToTail( pic );
		}
		else if( n->Is( "image_time" )) m_flSlideTime = Q_max( 0.5f, n->Float());
		else if( n->Is( "image_fade" )) m_flSlideFade = Q_max( 0.0f, n->Float());
		else if( n->Is( "image_parallax" )) m_flPictureParallax = n->Float();
		else if( n->Is( "image_zoom" )) m_flPictureZoom = n->Float();
		else if( n->Is( "color" )) m_iColor = PackAlpha( ParseColor( n ), 255 );
		else if( n->Is( "tint" )) m_iTint = ParseColor( n );
		else if( n->Is( "vignette" )) m_iVignette = ParseColor( n );
		else if( n->Is( "grain" )) m_flGrain = n->Float();
		else if( n->Is( "letterbox" )) m_flLetterbox = n->Float();
		else if( n->Is( "fade" )) m_flFade = n->Float();
		else if( n->Is( "ingame_tint" )) m_iIngameTint = ParseColor( n );
		else if( n->Is( "ingame_world" )) m_bIngameWorld = n->Bool();
		else if( n->Is( "gradient" ))
		{
			styleGradient_t g;
			g.side = ParseAnchor( n );
			g.color = PackRGBA( 0, 0, 0, 200 );
			g.size = Len( 50, true );

			for( styleNode_t *c = n->child; c; c = c->next )
			{
				if( c->Is( "color" )) g.color = ParseColor( c );
				else if( c->Is( "size" )) g.size = ParseLen( c );
				else Unknown( c, "a gradient" );
			}
			m_Gradients.AddToTail( g );
		}
		else Unknown( n, "background" );
	}
}

void CMenuStyle::ParseFont( styleNode_t *node )
{
	styleFont_t *f = FindFont( node->value );

	if( !f || stricmp( f->name, node->value ))
	{
		f = new styleFont_t();
		memset( f, 0, sizeof( *f ));
		COPY_VALUE( f->name, node );
		Q_strncpy( f->face, "Trebuchet MS", sizeof( f->face ));
		f->size = 26;
		f->weight = 500;
		m_Fonts.AddToTail( f );
	}

	for( styleNode_t *n = node->child; n; n = n->next )
	{
		if( n->Is( "face" ))
		{
			COPY_VALUE( f->face, n );
			f->file[0] = 0;
		}
		else if( n->Is( "file" ))
		{
			COPY_VALUE( f->file, n );
			if( !EngFuncs::FileExists( f->file ))
			{
				Error( n->line, "there is no font file \"%s\"", f->file );
				f->file[0] = 0;
			}
		}
		else if( n->Is( "size" )) f->size = bound( 6.0f, n->Float(), 200.0f );
		else if( n->Is( "weight" )) f->weight = bound( 100, atoi( n->value ), 1000 );
		else if( n->Is( "spacing" )) f->spacing = n->Float();
		else if( n->Is( "glow" )) f->glow = bound( 0.0f, n->Float(), 16.0f );
		else if( n->Is( "outline" )) f->outline = bound( 0, atoi( n->value ), 4 );
		else if( n->Is( "italic" )) f->flags = n->Bool() ? f->flags | FONT_ITALIC : f->flags & ~FONT_ITALIC;
		else if( n->Is( "underline" )) f->flags = n->Bool() ? f->flags | FONT_UNDERLINE : f->flags & ~FONT_UNDERLINE;
		else Unknown( n, "a font" );
	}
}

static const char *s_subColors[8] = { "color", "focus_color", "help_color", "window_color", "field_text_color", "field_color", "field_border_color", "table_color" };

void CMenuStyle::ParseSubmenus( styleNode_t *node )
{
	for( styleNode_t *n = node->child; n; n = n->next )
	{
		int i;

		for( i = 0; i < 8 && !n->Is( s_subColors[i] ); i++ );

		if( i < 8 )
		{
			m_SubColors[i].set = true;
			m_SubColors[i].color = ParseColor( n );
		}
		else if( n->Is( "font" ))
		{
			styleFont_t *f = FindFont( n->value );
			if( f && !stricmp( f->name, n->value ))
			{
				Q_strncpy( m_szSubFont, f->face, sizeof( m_szSubFont ));
				Q_strncpy( m_szSubFontFile, f->file, sizeof( m_szSubFontFile ));
				m_iSubWeight = f->weight;
			}
			else Error( n->line, "there is no font called \"%s\". Fonts must be above the place that uses them", n->value );
		}
		else if( n->Is( "text_buttons" )) m_bTextButtons = n->Bool();
		else if( n->Is( "banners" )) m_bHideBanners = !n->Bool();
		else if( n->Is( "dim" )) m_iSubmenuDim = ParseColor( n );
		else Unknown( n, "submenus" );
	}
}

static const char *s_soundNames[4] = { "move", "select", "open", "back" };
static const EUISounds s_soundIds[4] = { SND_MOVE, SND_LAUNCH, SND_IN, SND_OUT };

void CMenuStyle::ParseSounds( styleNode_t *node )
{
	for( styleNode_t *n = node->child; n; n = n->next )
	{
		int i;

		for( i = 0; i < 4 && !n->Is( s_soundNames[i] ); i++ );

		if( i == 4 )
		{
			Unknown( n, "sounds" );
			continue;
		}

		m_bSounds[i] = true;
		COPY_VALUE( m_szSounds[i], n );
		if( !stricmp( n->value, "none" ))
			m_szSounds[i][0] = 0;
		else if( !EngFuncs::FileExists( n->value ))
			Error( n->line, "there is no sound \"%s\"", n->value );
	}
}

void CMenuStyle::Apply( styleNode_t *root )
{
	for( styleNode_t *n = root; n; n = n->next )
	{
		if( n->Is( "base" )) continue; // done already
		else if( n->Is( "title" )) COPY_VALUE( m_szTitle, n );
		else if( n->Is( "description" )) COPY_VALUE( m_szDescription, n );
		else if( n->Is( "palette" ))
		{
			for( styleNode_t *c = n->child; c; c = c->next )
			{
				color_t col;
				int j;

				Q_strncpy( col.name, c->key, sizeof( col.name ));
				col.color = ParseColor( c );
				for( j = 0; j < m_Palette.Count() && stricmp( m_Palette[j].name, col.name ); j++ );
				if( j < m_Palette.Count()) m_Palette[j] = col;
				else m_Palette.AddToTail( col );
			}
		}
		else if( n->Is( "font" )) ParseFont( n );
		else if( n->Is( "buttons" ))
		{
			for( styleNode_t *c = n->child; c; c = c->next )
			{
				bool known;
				ParseLook( m_Look, c, known );
				if( !known ) Unknown( c, "buttons" );
			}
		}
		else if( n->Is( "list" )) ParseList( n );
		else if( n->Is( "image" )) ParseElement( n, SE_IMAGE );
		else if( n->Is( "text" )) ParseElement( n, SE_TEXT );
		else if( n->Is( "box" )) ParseElement( n, SE_BOX );
		else if( n->Is( "status" )) ParseElement( n, SE_STATUS );
		else if( n->Is( "background" )) ParseBackground( n );
		else if( n->Is( "submenus" )) ParseSubmenus( n );
		else if( n->Is( "sounds" )) ParseSounds( n );
		else if( n->Is( "remove" )) Remove( n->value );
		else if( n->Is( "music" ) || n->Is( "music_intro" ))
		{
			if( n->value[0] && !EngFuncs::FileExists( n->value ))
				Error( n->line, "there is no music \"%s\"", n->value );
			else if( n->Is( "music" )) COPY_VALUE( m_szMusic, n );
			else COPY_VALUE( m_szMusicIntro, n );
		}
		else Unknown( n, "a menu file" );
	}
}

bool CMenuStyle::LoadFile( const char *name, int depth )
{
	char path[96];

	snprintf( path, sizeof( path ), "%s/%s.txt", m_szFolder, name );
	char *data = (char *)EngFuncs::COM_LoadFile( path );

	if( !data )
	{
		Con_Printf( "^1Style: there is no file %s\n", path );
		return false;
	}

	styleLexer_t lex;
	lex.p = data;
	lex.line = 1;
	lex.tokenLine = 1;
	if( !strncmp( lex.p, "\xEF\xBB\xBF", 3 )) // some editors put this mark at the start
		lex.p += 3;

	styleNode_t *root = NULL;
	int line = 0;
	const char *error = ParseNodes( lex, &root, 0, line );
	const char *oldFile = m_szFile;

	m_szFile = path;
	if( error )
		Error( line, "%s", error );

	for( styleNode_t *n = root; n; n = n->next )
	{
		if( !n->Is( "base" ))
			continue;

		if( depth > 4 || !UI_ValidStyleName( n->value ) || !stricmp( n->value, name ))
			Error( n->line, "can't use \"%s\" as a base", n->value );
		else if( !LoadFile( n->value, depth + 1 ))
			Error( n->line, "there is no style \"%s\"", n->value );
	}

	Apply( root );
	m_szFile = oldFile;

	delete root;
	EngFuncs::COM_FreeFile( data );
	return true;
}

bool CMenuStyle::Load( const char *name )
{
	Q_strncpy( m_szName, name, sizeof( m_szName ));

	if( !LoadFile( name, 0 ))
		return false;

	if( !m_szTitle[0] )
		Q_strncpy( m_szTitle, name, sizeof( m_szTitle ));

	int buttons = 0;
	FOR_EACH_VEC( m_Lists, i )
		buttons += m_Lists[i]->buttons.Count();

	if( !buttons )
	{
		Con_Printf( "^1menus/%s.txt has no buttons, using the classic menu\n", name );
		return false;
	}

	if( m_Maps.Count() > 0 && EngFuncs::CheckGameDll())
		m_iMap = EngFuncs::RandomLong( 0, m_Maps.Count() - 1 );

	// make them now, not in the middle of the first frame
	for( int i = 0; i < SHADE_COUNT; i++ )
		UI_GetShade( i );

	return true;
}

void CMenuStyle::GetHash( const char *folder, const char *name, unsigned int &hash )
{
	char path[96];
	int len = 0;

	snprintf( path, sizeof( path ), "%s/%s.txt", folder, name );
	byte *data = EngFuncs::COM_LoadFile( path, &len );

	hash = 2166136261u;
	for( int i = 0; data && i < len; i++ )
		hash = ( hash ^ data[i] ) * 16777619u;
	if( data )
		EngFuncs::COM_FreeFile( data );
}

/*
=======================================================================

Drawing

=======================================================================
*/
styleFont_t *CMenuStyle::FindFont( const char *name )
{
	FOR_EACH_VEC( m_Fonts, i )
	{
		if( !stricmp( m_Fonts[i]->name, name ))
			return m_Fonts[i];
	}

	// nothing asked for, take the first one
	if( !name[0] && m_Fonts.Count() > 0 )
		return m_Fonts[0];
	return NULL;
}

void CMenuStyle::VidInit()
{
	// colors and sounds of the other pages
	unsigned int *colors[8] = { &uiPromptTextColor, &uiPromptFocusColor, &uiColorHelp, &uiPromptBgColor, &uiInputTextColor, &uiInputBgColor, &uiInputFgColor, &uiColorBlack };

	for( int i = 0; i < 8; i++ )
	{
		if( m_SubColors[i].set )
			*colors[i] = m_SubColors[i].color;
	}

	for( int i = 0; i < 4; i++ )
	{
		if( m_bSounds[i] )
			Q_strncpy( uiStatic.sounds[s_soundIds[i]], m_szSounds[i], sizeof( uiStatic.sounds[0] ));
	}

	InitFonts();
}

void CMenuStyle::InitFonts()
{
	// a style without fonts still needs one
	if( !m_Fonts.Count())
	{
		styleFont_t *f = new styleFont_t();
		memset( f, 0, sizeof( *f ));
		Q_strncpy( f->face, "Trebuchet MS", sizeof( f->face ));
		f->size = 26;
		f->weight = 500;
		m_Fonts.AddToTail( f );
	}

	if( m_iFontGeneration == g_FontMgr->Generation())
		return;
	m_iFontGeneration = g_FontMgr->Generation();

	FOR_EACH_VEC( m_Fonts, i )
	{
		styleFont_t *f = m_Fonts[i];
		const char *face = f->file[0] ? g_FontMgr->AddFontFile( f->file ) : f->face;

		if( !face )
			face = "Trebuchet MS";

		// the renderer adds 6 pixels to every font
		int tall = Q_max( 4, (int)( f->size * uiStatic.scaleY ) - 6 );

		f->handle = CFontBuilder( face, tall, f->weight ).SetFlags( f->flags ).SetOutlineSize( f->outline ).Create();
		f->glowHandle = 0;
		if( f->glow > 0.0f && !uiStatic.lowmemory )
			f->glowHandle = CFontBuilder( face, tall, f->weight ).SetFlags( f->flags ).SetBlurParams( Q_max( 1, (int)( f->glow * uiStatic.scaleY )), 1.6f ).Create();
	}
}

void CMenuStyle::KeepMapFrom( const CMenuStyle *old )
{
	if( !old || !s_szLoadedMap[0] )
		return;

	// don't load another map when the one that is running is also in this style
	FOR_EACH_VEC( m_Maps, i )
	{
		if( !stricmp( m_Maps[i]->name, s_szLoadedMap ))
		{
			m_iMap = i;
			m_iMapTime = old->m_iMapTime;
			m_bWasInMap = old->m_bWasInMap;
		}
	}

	if( !strcmp( m_szMusic, old->m_szMusic ) && !strcmp( m_szMusicIntro, old->m_szMusicIntro ))
		m_bMusicStarted = old->m_bMusicStarted;
}

static void SplinePoint( const styleMap_t *map, int segment, float f, styleCameraPoint_t &out )
{
	const int count = map->points.Count();
	int idx[4];

	for( int i = 0; i < 4; i++ )
	{
		int j = segment + i - 1;
		idx[i] = map->loop == 1 ? ( j + count ) % count : bound( 0, j, count - 1 );
	}

	const styleCameraPoint_t &p0 = map->points[idx[0]], &p1 = map->points[idx[1]], &p2 = map->points[idx[2]], &p3 = map->points[idx[3]];

	for( int i = 0; i < 3; i++ )
	{
		float a = p0.pos[i], b = p1.pos[i], c = p2.pos[i], d = p3.pos[i];
		out.pos[i] = 0.5f * ( 2 * b + ( c - a ) * f + ( 2 * a - 5 * b + 4 * c - d ) * f * f + ( 3 * b - a - 3 * c + d ) * f * f * f );

		// turn the short way
		b = p1.angles[i];
		a = b + remainderf( p0.angles[i] - b, 360.0f );
		c = b + remainderf( p2.angles[i] - b, 360.0f );
		d = c + remainderf( p3.angles[i] - c, 360.0f );
		out.angles[i] = 0.5f * ( 2 * b + ( c - a ) * f + ( 2 * a - 5 * b + 4 * c - d ) * f * f + ( 3 * b - a - 3 * c + d ) * f * f * f );
	}
	out.fov = p1.fov + ( p2.fov - p1.fov ) * f;
}

void CMenuStyle::MoveCamera()
{
	const styleMap_t *map = Map();

	if( !s_pfnSetCamera || !map || !map->points.Count())
	{
		if( s_pfnSetCamera ) s_pfnSetCamera( NULL, NULL, 0 );
		return;
	}

	const int count = map->points.Count();
	const int segments = map->loop == 1 ? count : count - 1;
	const float now = ( uiStatic.realTime - m_iMapTime ) * 0.001f;
	styleCameraPoint_t view = map->points[0];

	if( segments > 0 )
	{
		float total = 0, t = now;

		for( int i = 0; i < segments; i++ )
			total += map->points[i].time;

		if( map->loop == 1 ) t = fmodf( t, total );
		else if( map->loop == 0 ) t = UI_SmoothStep( t / total ) * total;
		else
		{
			// slow down at both ends
			t = fmodf( t, total * 2 );
			t = 0.5f * ( 1.0f - cosf( t / total * (float)M_PI )) * total;
		}

		int seg = 0;
		while( seg < segments - 1 && t >= map->points[seg].time )
			t -= map->points[seg++].time;

		SplinePoint( map, seg, bound( 0.0f, t / map->points[seg].time, 1.0f ), view );
	}

	float s = now * map->swaySpeed;
	view.angles[0] += map->sway * ( sinf( s * 0.61f ) * 0.7f + sinf( s * 1.27f ) * 0.3f ) + map->parallax * m_flMouse[1];
	view.angles[1] += map->sway * ( sinf( s * 0.43f + 1.0f ) * 0.8f + sinf( s * 0.97f ) * 0.2f ) - map->parallax * m_flMouse[0];
	view.angles[2] += map->sway * sinf( s * 0.37f + 2.0f ) * 0.3f;

	s_pfnSetCamera( view.pos, view.angles, view.fov );
}

void CMenuStyle::Frame()
{
	const bool background = EngFuncs::GetCvarFloat( "cl_background" ) != 0.0f;
	const bool inMap = EngFuncs::ClientInGame() && background;
	const bool playing = CL_IsActive() != 0;

	// follow the mouse softly
	float dt = bound( 0, uiStatic.realTime - m_iLastFrame, 100 ) * 0.001f;
	m_iLastFrame = uiStatic.realTime;
	float k = 1.0f - expf( -5.0f * dt );
	m_flMouse[0] += (( uiStatic.cursorX / ScreenWidth * 2 - 1 ) - m_flMouse[0] ) * k;
	m_flMouse[1] += (( uiStatic.cursorY / ScreenHeight * 2 - 1 ) - m_flMouse[1] ) * k;

	if( s_pRenderWorld )
		*s_pRenderWorld = playing && m_bIngameWorld;

	if( playing || gpGlobals->demoplayback )
	{
		// come back to the scene after the game
		m_bMapTried = m_bMusicStarted = m_bWasInMap = false;
		m_iLeftGame = uiStatic.realTime;
		s_szLoadedMap[0] = 0;
		return;
	}

	if( inMap )
	{
		if( !m_bWasInMap )
		{
			m_bWasInMap = true;
			m_iMapTime = uiStatic.realTime;
		}
		MoveCamera();
	}
	else if( Map() && !background && !m_bMapTried )
	{
		// the client is also out of the game while it connects to a server or loads a save
		if( !UI_StyledMenuOnTop() || EngFuncs::GetCvarFloat( "host_serverstate" ) != 0.0f )
			return;
		if( m_iLeftGame && uiStatic.realTime - m_iLeftGame < 300 )
			return;

		m_bMapTried = true;
		m_bWasInMap = false;
		Q_strncpy( s_szLoadedMap, Map()->name, sizeof( s_szLoadedMap ));
		MoveCamera();
		EngFuncs::ClientCmdF( false, "map_background %s\n", Map()->name );
		return;
	}

	// a starting map stops the music, so wait for it
	if( !m_bMusicStarted && ( inMap || !background ))
	{
		m_bMusicStarted = true;
		if( m_szMusic[0] )
			EngFuncs::PlayBackgroundTrack( m_szMusicIntro[0] ? m_szMusicIntro : m_szMusic, m_szMusic );
		else if( !Map())
			EngFuncs::PlayBackgroundTrack( "media/gamestartup", "media/gamestartup" );
	}
}

void CMenuStyle::DrawPictures()
{
	const int count = m_Pictures.Count();
	const float now = uiStatic.realTime * 0.001f;

	UI_FillRect( 0, 0, ScreenWidth, ScreenHeight, m_iColor );
	if( !count )
		return;

	const int slide = (int)( now / m_flSlideTime );
	const float t = now - slide * m_flSlideTime;
	const float fade = ( count > 1 && m_flSlideFade > 0 ) ? bound( 0.0f, t / m_flSlideFade, 1.0f ) : 1.0f;

	for( int i = fade < 1.0f ? 1 : 0; i >= 0; i-- )
	{
		int index = slide - i;
		if( index < 0 )
			continue;

		HIMAGE pic = LoadPic( m_Pictures[index % count].path );
		if( !pic )
			continue;

		// cover the whole screen, cut what doesn't fit
		float w = Q_max( 1, EngFuncs::PIC_Width( pic )), h = Q_max( 1, EngFuncs::PIC_Height( pic ));
		float scale = Q_max(( ScreenWidth + 2 * fabsf( m_flPictureParallax ) * uiStatic.scaleY ) / w, ( ScreenHeight + 2 * fabsf( m_flPictureParallax ) * uiStatic.scaleY ) / h );
		scale *= 1.0f + m_flPictureZoom * 0.01f * ( count > 1 ? ( t + i * m_flSlideTime ) / m_flSlideTime : 0.5f - 0.5f * cosf( now * 0.1f ));
		w *= scale;
		h *= scale;

		int x = ( ScreenWidth - w ) * 0.5f - m_flMouse[0] * m_flPictureParallax * uiStatic.scaleY;
		int y = ( ScreenHeight - h ) * 0.5f - m_flMouse[1] * m_flPictureParallax * uiStatic.scaleY;
		UI_DrawPart( pic, x, y, w, h, PackRGBA( 255, 255, 255, i ? 255 : 255 * fade ), false );
	}
}

void UI_DrawGradient( const styleGradient_t &g )
{
	const int sw = ScreenWidth, sh = ScreenHeight;
	const bool across = ( g.side & ( QM_TOP|QM_BOTTOM )) == 0;
	const int size = g.size.Pixels( across ? sw : sh );

	// the picture fades from left to right, the other sides are made of thin strips
	if( across && g.side == QM_LEFT )
	{
		UI_DrawPart( UI_GetShade( SHADE_GRADIENT ), 0, 0, size, sh, g.color, false );
		return;
	}

	const int steps = 64;
	for( int j = 0; j < steps; j++ )
	{
		int a = size * j / steps, b = size * ( j + 1 ) / steps;
		unsigned int color = UI_ScaleAlpha( g.color, 1.0f - UI_SmoothStep(( j + 0.5f ) / steps ));

		if( b <= a ) continue;
		if( g.side & QM_RIGHT ) UI_FillRect( sw - b, 0, b - a, sh, color );
		else if( g.side & QM_TOP ) UI_FillRect( 0, a, sw, b - a, color );
		else UI_FillRect( 0, sh - b, sw, b - a, color );
	}
}

void CMenuStyle::DrawShade( bool ingame )
{
	const int sw = ScreenWidth, sh = ScreenHeight;

	if( UnpackAlpha( ingame ? m_iIngameTint : m_iTint ))
		UI_FillRect( 0, 0, sw, sh, ingame ? m_iIngameTint : m_iTint );

	FOR_EACH_VEC( m_Gradients, i )
		UI_DrawGradient( m_Gradients[i] );

	UI_DrawPart( UI_GetShade( SHADE_VIGNETTE ), 0, 0, sw, sh, m_iVignette, false );

	if( m_flGrain > 0 )
	{
		// new noise 24 times per second
		static int last, ox, oy;
		int tick = uiStatic.realTime / 42;
		if( tick != last )
		{
			last = tick;
			ox = EngFuncs::RandomLong( 0, 255 );
			oy = EngFuncs::RandomLong( 0, 255 );
		}

		int tile = Q_max( 256, (int)( 320 * uiStatic.scaleY ));
		unsigned int color = PackRGBA( 255, 255, 255, bound( 0, (int)m_flGrain, 255 ));
		for( int y = -tile * oy / 256; y < sh; y += tile )
		{
			for( int x = -tile * ox / 256; x < sw; x += tile )
				UI_DrawPart( UI_GetShade( SHADE_GRAIN ), x, y, tile, tile, color, false );
		}
	}

	if( m_flLetterbox > 0 && !ingame )
	{
		int h = m_flLetterbox * uiStatic.scaleY;
		UI_FillRect( 0, 0, sw, h, 0xFF000000 );
		UI_FillRect( 0, sh - h, sw, h, 0xFF000000 );
	}
}

void CMenuStyle::DrawBackground( bool submenu )
{
	const bool ingame = CL_IsActive() != 0;
	const bool inMap = EngFuncs::ClientInGame() && !ingame;

	if( ingame ? !m_bIngameWorld || !s_pRenderWorld : !inMap )
		DrawPictures();

	DrawShade( ingame );

	if( submenu && UnpackAlpha( m_iSubmenuDim ))
		UI_FillRect( 0, 0, ScreenWidth, ScreenHeight, m_iSubmenuDim );

	if( inMap && m_flFade > 0 )
	{
		float f = ( uiStatic.realTime - m_iMapTime ) * 0.001f / m_flFade;
		if( f < 1.0f )
			UI_FillRect( 0, 0, ScreenWidth, ScreenHeight, PackRGBA( 0, 0, 0, 255 * ( 1.0f - UI_SmoothStep( f ))));
	}
}

void CMenuStyle::ExpandText( const char *in, char *out, size_t size )
{
	size_t len = 0;

	while( *in && len + 1 < size )
	{
		const char *end = *in == '%' ? strchr( in + 1, '%' ) : NULL;

		if( end && end - in < 64 )
		{
			char name[64];
			const char *value = NULL;

			Q_strncpy( name, in + 1, end - in );
			if( !stricmp( name, "game" )) value = gMenu.m_gameinfo.title;
			else if( !stricmp( name, "style" )) value = m_szTitle;
			else if( !strnicmp( name, "cvar:", 5 )) value = EngFuncs::GetCvarString( name + 5 );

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
}

void CMenuStyle::DrawElements( const char *page, bool front, const char *status, int openTime )
{
	const int state = CurrentState();
	const float now = ( uiStatic.realTime - openTime ) * 0.001f;

	FOR_EACH_VEC( m_Elements, i )
	{
		const styleElement_t *e = m_Elements[i];
		char text[512];
		HIMAGE pic = 0;
		styleFont_t *font = NULL;
		int w = e->w.Pixels( ScreenWidth ), h = e->h.Pixels( ScreenHeight );

		if( e->front != front || !Matches( e->when, state ) || ( stricmp( e->page, page ) && stricmp( e->page, "all" )))
			continue;

		if( e->type == SE_IMAGE )
		{
			pic = LoadPic( e->text );
			if( !pic ) continue;

			float pw = Q_max( 1, EngFuncs::PIC_Width( pic )), ph = Q_max( 1, EngFuncs::PIC_Height( pic ));
			if( !w && !h )
			{
				w = pw * uiStatic.scaleY;
				h = ph * uiStatic.scaleY;
			}
			else if( !w ) w = h * pw / ph;
			else if( !h ) h = w * ph / pw;
		}
		else if( e->type != SE_BOX )
		{
			font = FindFont( e->font );
			if( e->type == SE_STATUS )
				Q_strncpy( text, status ? L( status ) : "", sizeof( text ));
			else ExpandText( L( e->text ), text, sizeof( text ));

			if( !font || !text[0] ) continue;

			ApplyCase( text, sizeof( text ), e->letterCase );
			int lines = 1;
			for( const char *s = text; *s; s++ )
				lines += *s == '\n';
			w = TextWidth( font, text );
			h = g_FontMgr->GetFontTall( font->handle ) * lines;
		}

		int x = e->x.Pixels( ScreenWidth ), y = e->y.Pixels( ScreenHeight );

		if( e->anchor & QM_RIGHT ) x = ScreenWidth - w - x;
		else if( !( e->anchor & QM_LEFT )) x += ( ScreenWidth - w ) / 2;
		if( e->anchor & QM_BOTTOM ) y = ScreenHeight - h - y;
		else if( !( e->anchor & QM_TOP )) y += ( ScreenHeight - h ) / 2;

		x -= m_flMouse[0] * e->parallax * uiStatic.scaleY;
		y -= m_flMouse[1] * e->parallax * uiStatic.scaleY;

		unsigned int color = e->color;
		if( e->delay > 0 || e->fade > 0 )
			color = UI_ScaleAlpha( color, UI_SmoothStep(( now - e->delay ) / Q_max( 0.01f, e->fade )));
		if( e->pulse > 0 )
			color = UI_ScaleAlpha( color, 0.675f + 0.325f * cosf( now * 2 * (float)M_PI / e->pulse ));

		if( e->type == SE_IMAGE )
			UI_DrawPart( pic, x, y, w, h, color, e->additive );
		else if( e->type == SE_BOX )
			UI_FillRect( x, y, w, h, color );
		else
			DrawText( font, x, y, text, color, e->shadow, font->glowHandle > 0 ? 1.0f : 0.0f, color );
	}
}

void CMenuStyle::DrawErrors()
{
	if( !m_iErrors )
		return;

	int h = UI_SMALL_CHAR_HEIGHT * uiStatic.scaleY * 1.25f;
	int lines = Q_min( m_iErrors, 4 );
	char more[64];

	UI_FillRect( 0, 0, ScreenWidth, h * ( lines + ( m_iErrors > 4 )) + h / 2, PackRGBA( 60, 0, 0, 220 ));
	for( int i = 0; i < lines; i++ )
		UI_DrawString( uiStatic.hSmallFont, h / 2, h / 4 + i * h, ScreenWidth - h, h, m_szErrors[i], 0xFFFFB0A0, h * 4 / 5, QM_LEFT, ETF_FORCECOL|ETF_NO_WRAP );

	if( m_iErrors > 4 )
	{
		snprintf( more, sizeof( more ), "and %d more, see the console", m_iErrors - 4 );
		UI_DrawString( uiStatic.hSmallFont, h / 2, h / 4 + 4 * h, ScreenWidth - h, h, more, 0xFFFFB0A0, h * 4 / 5, QM_LEFT, ETF_FORCECOL|ETF_NO_WRAP );
	}
}

/*
=======================================================================

Choosing a style

=======================================================================
*/

// The creator of a mod chooses the style in the files of the mod. The choice of Half-Life itself doesn't count for a mod
void UI_ChosenStyle( const char *folder, const char *tryStyle, char *out, size_t size )
{
	char path[64];

	Q_strncpy( out, tryStyle, size );
	snprintf( path, sizeof( path ), "%s/default.lst", folder );

	if( out[0] || !EngFuncs::FileExists( path, true ))
		return;

	char *data = (char *)EngFuncs::COM_LoadFile( path );
	if( data )
	{
		EngFuncs::COM_ParseFile( data, out, size );
		EngFuncs::COM_FreeFile( data );
	}
}

static void LoadStyle( void )
{
	char name[64];
	CMenuStyle *old = g_pMenuStyle;

	g_pMenuStyle = NULL;
	UI_ChosenStyle( "menus", s_szTryStyle, name, sizeof( name ));

	if( name[0] && stricmp( name, "classic" ))
	{
		if( !UI_ValidStyleName( name ))
			Con_Printf( "^1Menu style: \"%s\" can't be a name of a style\n", name );
		else
		{
			g_pMenuStyle = new CMenuStyle();
			if( !g_pMenuStyle->Load( name ))
			{
				delete g_pMenuStyle;
				g_pMenuStyle = NULL;
			}
		}
	}

	if( g_pMenuStyle )
		g_pMenuStyle->KeepMapFrom( old );
	else
	{
		if( s_pfnSetCamera ) s_pfnSetCamera( NULL, NULL, 0 );
		if( s_pRenderWorld ) *s_pRenderWorld = 0;
	}

	// another scene is running
	if( s_szLoadedMap[0] && EngFuncs::GetCvarFloat( "cl_background" ) != 0.0f )
	{
		const styleMap_t *map = g_pMenuStyle ? g_pMenuStyle->Map() : NULL;

		if( !map || stricmp( map->name, s_szLoadedMap ))
		{
			s_szLoadedMap[0] = 0;
			EngFuncs::ClientCmd( false, "disconnect\n" );
		}
	}

	g_FontMgr->SetMenuFont( g_pMenuStyle ? g_pMenuStyle->m_szSubFont : "", g_pMenuStyle ? g_pMenuStyle->m_szSubFontFile : "", g_pMenuStyle ? g_pMenuStyle->m_iSubWeight : 500 );
	delete old;
}

static void Reload( void )
{
	if( !uiStatic.initialized || !uiStatic.background )
		return;

	LoadStyle();
	UI_ReloadMenus();
}

static void UI_Style_f( void )
{
	if( EngFuncs::CmdArgc() < 2 )
	{
		char name[64];
		int count = 0;
		char **files = EngFuncs::GetFilesList( "menus/*.txt", &count, false );

		UI_ChosenStyle( "menus", s_szTryStyle, name, sizeof( name ));
		Con_Printf( "menu style is \"%s\"\nstyles: classic", name[0] ? name : "classic" );
		for( int i = 0; i < count; i++ )
		{
			COM_FileBase( files[i], name, sizeof( name ));
			Con_Printf( ", %s", name );
		}
		Con_Printf( "\n" );
		return;
	}

	Q_strncpy( s_szTryStyle, EngFuncs::CmdArgv( 1 ), sizeof( s_szTryStyle ));
	Reload();
}
ADD_COMMAND( menu_style, UI_Style_f );

static void UI_StyleReload_f( void )
{
	Reload();
}
ADD_COMMAND( menu_style_reload, UI_StyleReload_f );

void UI_InitStyles( void )
{
	ui_style_live = EngFuncs::CvarRegister( "ui_style_live", "0", FCVAR_ARCHIVE );

	if( EngFuncs::textfuncs.pfnGetNativeObject )
	{
		s_pfnSetCamera = (void (*)( const float *, const float *, float ))EngFuncs::textfuncs.pfnGetNativeObject( "SetMenuCamera" );
		s_pRenderWorld = (int *)EngFuncs::textfuncs.pfnGetNativeObject( "MenuRenderWorld" );
	}
}

/*
Called every frame before the menu is drawn
*/
void UI_CheckStyle( void )
{
	static bool first = true;
	static int nextCheck;
	static unsigned int lastHash;

	if( first )
	{
		char name[64];

		first = false;
		UI_ChosenStyle( "menus", s_szTryStyle, name, sizeof( name ));
		if( name[0] && stricmp( name, "classic" ))
			Reload();
	}

	// reload when the file has been saved
	if( ui_style_live->value && uiStatic.realTime >= nextCheck )
	{
		char name[64];
		unsigned int hash;

		nextCheck = uiStatic.realTime + 500;
		UI_ChosenStyle( "menus", s_szTryStyle, name, sizeof( name ));
		if( UI_ValidStyleName( name ))
		{
			CMenuStyle::GetHash( "menus", name, hash );
			if( lastHash && hash != lastHash )
				EngFuncs::ClientCmd( false, "menu_style_reload\n" );
			lastHash = hash;
		}
	}

	if( g_pMenuStyle )
		g_pMenuStyle->Frame();
}

/*
For tests without a real keyboard and mouse:
menu_test_key ENTER
menu_test_mouse 100 200
*/
static void UI_TestKey_f( void )
{
	static const struct { const char *name; int key; } keys[] =
	{
	{ "ENTER", K_ENTER }, { "ESCAPE", K_ESCAPE }, { "UP", K_UPARROW }, { "DOWN", K_DOWNARROW },
	{ "LEFT", K_LEFTARROW }, { "RIGHT", K_RIGHTARROW }, { "MOUSE1", K_MOUSE1 },
	};

	for( size_t i = 0; i < sizeof( keys ) / sizeof( keys[0] ); i++ )
	{
		if( stricmp( EngFuncs::CmdArgv( 1 ), keys[i].name ))
			continue;
		UI_KeyEvent( keys[i].key, true );
		UI_KeyEvent( keys[i].key, false );
	}
}
ADD_COMMAND( menu_test_key, UI_TestKey_f );

static void UI_TestMouse_f( void )
{
	UI_MouseMove( atoi( EngFuncs::CmdArgv( 1 )), atoi( EngFuncs::CmdArgv( 2 )));
}
ADD_COMMAND( menu_test_mouse, UI_TestMouse_f );

/*
menu_test_run file

Runs one line per frame, "wait 60" waits for 60 frames. Unlike a config with waits it doesn't hold back other commands
*/
static char *s_pTest, *s_pTestPos;
static int s_iTestWait;

static void UI_TestRun_f( void )
{
	if( s_pTest )
		EngFuncs::COM_FreeFile( s_pTest );
	s_pTest = s_pTestPos = (char *)EngFuncs::COM_LoadFile( EngFuncs::CmdArgv( 1 ));
	s_iTestWait = 0;
}
ADD_COMMAND( menu_test_run, UI_TestRun_f );

void UI_TestFrame( void )
{
	char line[256];
	size_t len = 0;

	if( !s_pTest || s_iTestWait-- > 0 )
		return;

	while( *s_pTestPos && *s_pTestPos != '\n' )
	{
		if( *s_pTestPos != '\r' && len < sizeof( line ) - 1 )
			line[len++] = *s_pTestPos;
		s_pTestPos++;
	}
	line[len] = 0;

	if( !strncmp( line, "wait ", 5 ))
		s_iTestWait = atoi( line + 5 );
	else if( len )
		EngFuncs::ClientCmdF( false, "%s\n", line );

	if( *s_pTestPos )
		s_pTestPos++;
	else
	{
		EngFuncs::COM_FreeFile( s_pTest );
		s_pTest = NULL;
	}
}
