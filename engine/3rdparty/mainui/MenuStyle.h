/*
MenuStyle.h - main menu described by a text file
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
#ifndef MENUSTYLE_H
#define MENUSTYLE_H

#include "BaseMenu.h"
#include "utlvector.h"

// a length: menu units (the screen is 768 units high) or a percentage of the screen
struct styleLen_t
{
	float value;
	bool percent;

	int Pixels( int screen ) const;
};

enum
{
	WHEN_MENU         = BIT( 0 ), // no game is running
	WHEN_GAME         = BIT( 1 ), // a game is paused behind the menu
	WHEN_SINGLEPLAYER = BIT( 2 ),
	WHEN_MULTIPLAYER  = BIT( 3 ),
	WHEN_DEVELOPER    = BIT( 4 ),
};

struct styleFont_t
{
	char name[32];
	char face[64];
	char file[128];
	float size;
	int weight;
	int flags;
	int outline;
	float spacing;
	float glow;

	HFont handle;
	HFont glowHandle;
};

struct styleLook_t
{
	char font[32];
	char focusFont[32];
	unsigned int color, focusColor, disabledColor;
	unsigned int boxColor, boxFocusColor;
	unsigned int glowColor;
	unsigned int barColor;
	float barSize;
	int barSide;
	int letterCase;
	int align;
	bool shadow;
	float move;
	float time;
	float padding;
	styleLen_t width;
	float height;
	char marker[16];
	char image[128], focusImage[128];
};

enum EStyleAction
{
	SA_NONE = 0, SA_NEWGAME, SA_LOAD, SA_SAVE, SA_SAVELOAD, SA_MULTIPLAYER, SA_OPTIONS, SA_CONTROLS, SA_AUDIO,
	SA_VIDEO, SA_GAMEPAD, SA_TOUCH, SA_CUSTOMGAME, SA_TRAINING, SA_RESUME, SA_DISCONNECT, SA_CONSOLE, SA_QUIT,
	SA_QUITNOW, SA_BACK, SA_PAGE, SA_COMMAND
};

struct styleButton_t
{
	char text[128];
	char status[256];
	char command[256];
	char page[32];
	EStyleAction action;
	int when;
	styleLook_t look;
};

struct styleList_t
{
	char name[32];
	char page[32];
	int when;
	int anchor;
	styleLen_t x, y;
	float spacing;
	bool horizontal;
	styleLook_t look;
	CUtlVector<styleButton_t *> buttons;

	~styleList_t() { FOR_EACH_VEC( buttons, i ) delete buttons[i]; }
};

enum EStyleElement { SE_IMAGE = 0, SE_TEXT, SE_BOX, SE_STATUS };

struct styleElement_t
{
	EStyleElement type;
	char name[32];
	char page[32];
	int when;
	int anchor;
	styleLen_t x, y, w, h;
	unsigned int color;
	char text[256]; // or a path to the image
	char font[32];
	int letterCase;
	bool shadow, additive, front;
	float pulse, delay, fade, parallax;
};

struct styleCameraPoint_t
{
	float pos[3], angles[3], fov, time;
};

struct styleMap_t
{
	char name[64];
	CUtlVector<styleCameraPoint_t> points;
	int loop; // 0 - stop at the end, 1 - around, 2 - back and forth
	float sway, swaySpeed, parallax;
};

struct styleGradient_t
{
	int side;
	unsigned int color;
	styleLen_t size;
};

struct styleNode_t
{
	char key[32];
	char value[256];
	int line;
	bool block;
	styleNode_t *child, *next;

	styleNode_t() : line( 0 ), block( false ), child( NULL ), next( NULL ) { key[0] = value[0] = 0; }
	~styleNode_t()
	{
		delete child;
		while( next )
		{
			styleNode_t *n = next;
			next = n->next;
			n->next = NULL;
			delete n;
		}
	}

	bool Is( const char *s ) const { return !stricmp( key, s ); }
	float Float() const { return atof( value ); }
	bool Bool() const { return !value[0] || atoi( value ) != 0 || !stricmp( value, "yes" ) || !stricmp( value, "true" ) || !stricmp( value, "on" ); }
};

class CMenuStyle
{
public:
	CMenuStyle();
	virtual ~CMenuStyle();

	bool Load( const char *name ); // false if there is nothing usable
	void VidInit();
	void Frame();                  // starts the map and the music, moves the camera
	void DrawBackground( bool submenu );
	void DrawErrors();
	void DrawElements( const char *page, bool front, const char *status, int openTime );

	styleFont_t *FindFont( const char *name );
	const styleMap_t *Map() const { return m_iMap >= 0 ? m_Maps[m_iMap] : NULL; }
	void KeepMapFrom( const CMenuStyle *old );

	static int CurrentState();
	static bool Matches( int when, int state );
	static int TextWidth( const styleFont_t *font, const char *text );
	static void DrawText( const styleFont_t *font, int x, int y, const char *text, unsigned int color, bool shadow, float glow = 0, unsigned int glowColor = 0 );
	static void ApplyCase( char *text, size_t size, int letterCase );
	static HIMAGE LoadPic( const char *path );
	static void GetHash( const char *folder, const char *name, unsigned int &hash );

	char m_szName[64];
	char m_szTitle[64];
	char m_szDescription[256];

	CUtlVector<styleList_t *> m_Lists;
	CUtlVector<styleElement_t *> m_Elements;

	// other pages of the menu
	char m_szSubFont[64], m_szSubFontFile[128];
	int m_iSubWeight;
	bool m_bTextButtons, m_bHideBanners;
	unsigned int m_iSubmenuDim;

	int m_iErrors;
protected:
	void InitFonts();
	void Error( int line, const char *fmt, ... );
	bool LoadFile( const char *name, int depth );
	virtual void Apply( styleNode_t *root );

	void ParseLook( styleLook_t &look, styleNode_t *node, bool &known );
	void ParseList( styleNode_t *node );
	styleButton_t *ParseButton( styleNode_t *node, const styleLook_t &look );
	void ParseElement( styleNode_t *node, EStyleElement type );
	void ParseBackground( styleNode_t *node );
	void ParseMap( styleNode_t *node );
	void ParseFont( styleNode_t *node );
	void ParseSubmenus( styleNode_t *node );
	void ParseSounds( styleNode_t *node );
	unsigned int ParseColor( styleNode_t *node );
	unsigned int ParseColor( const char *str, int line );
	int ParseAnchor( styleNode_t *node );
	int ParseWhen( styleNode_t *node );
	int ParseCase( styleNode_t *node );
	styleLen_t ParseLen( styleNode_t *node );
	void Unknown( styleNode_t *node, const char *where );
	void CheckImage( const char *path, int line );
	void Remove( const char *name );
	void ExpandText( const char *in, char *out, size_t size );
	void DrawPictures();
	void DrawShade( bool ingame );
	void MoveCamera();

	const char *m_szFile, *m_szFolder;

	struct color_t { char name[32]; unsigned int color; };
	CUtlVector<color_t> m_Palette;
	CUtlVector<styleFont_t *> m_Fonts;
	CUtlVector<styleMap_t *> m_Maps;
	CUtlVector<styleGradient_t> m_Gradients;
	struct picture_t { char path[128]; };
	CUtlVector<picture_t> m_Pictures;

	styleLook_t m_Look;

	int m_iMap;
	int m_iFontGeneration;
	bool m_bMapTried, m_bMusicStarted, m_bWasInMap;
	int m_iMapTime, m_iLeftGame;
	float m_flMouse[2];
	int m_iLastFrame;

	unsigned int m_iColor, m_iTint, m_iVignette, m_iIngameTint;
	bool m_bIngameWorld;
	float m_flGrain, m_flLetterbox, m_flFade;
	float m_flSlideTime, m_flSlideFade, m_flPictureParallax, m_flPictureZoom;
	char m_szMusic[128], m_szMusicIntro[128];
	char m_szSounds[4][128];
	bool m_bSounds[4];
	struct { bool set; unsigned int color; } m_SubColors[8];

	char m_szErrors[4][256];
};

extern CMenuStyle *g_pMenuStyle; // NULL when the classic menu is used

bool UI_StyledMenuOnTop( void );
bool UI_StyledQuitDialog( void );
enum { SHADE_GRADIENT = 0, SHADE_VIGNETTE, SHADE_GRAIN, SHADE_ROUND, SHADE_COUNT };

float UI_SmoothStep( float f );
unsigned int UI_ScaleAlpha( unsigned int color, float f );
bool UI_ValidStyleName( const char *name );
HIMAGE UI_GetShade( int which );
void UI_DrawPart( HIMAGE pic, int x, int y, int w, int h, unsigned int color, bool additive, const wrect_t *part = NULL );
void UI_DrawGradient( const styleGradient_t &g );

// HudStyle.cpp
void UI_InitHud( void );
void UI_CheckHud( void );
void UI_ShutdownHud( void );

void UI_ChosenStyle( const char *folder, const char *tryStyle, char *out, size_t size );
void UI_InitStyles( void );
void UI_CheckStyle( void );
void UI_TestFrame( void );
void UI_ReloadMenus( void ); // BaseMenu.cpp
bool UI_StyledMenu( void );  // shows the styled main menu, false if there is no style

#endif // MENUSTYLE_H
