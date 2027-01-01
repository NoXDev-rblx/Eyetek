/*
StyledMain.cpp - main menu that is drawn from a menu style, and the page to choose one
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
#include "Framework.h"
#include "PicButton.h"
#include "YesNoMessageBox.h"
#include "FontManager.h"
#include "Utils.h"
#include "keydefs.h"

#define MAX_STYLE_PAGES 8

class CStyledButton : public CMenuBaseItem
{
public:
	CStyledButton( const styleList_t *l, const styleButton_t *b ) : list( l ), button( b ), m_flFocus( 0 ), m_iLastDraw( 0 )
	{
		SetNameAndStatus( button->text, NULL ); // the style draws the status line
		m_pImage = m_pFocusImage = 0;
	}

	void VidInit() override {} // placed by CMenuStyled::Layout
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	void Draw() override;
	VGUI_DefaultCursor CursorAction() override { return FBitSet( iFlags, QMF_GRAYED ) ? dc_arrow : dc_hand; }

	void Measure();
	void Place( Point p ) { m_scPos = p; }
	void Resize( int w ) { m_scSize.w = w; }

	const styleList_t *list;
	const styleButton_t *button;
private:
	bool Activates( int key )
	{
		if( FBitSet( iFlags, QMF_GRAYED ))
			return false;
		return UI::Key::IsEnter( key ) || ( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ));
	}

	char m_szText[128];
	int m_iTextWidth;
	float m_flFocus;
	int m_iLastDraw;
	HIMAGE m_pImage, m_pFocusImage;
};

class CMenuStyled : public CMenuFramework
{
public:
	typedef CMenuFramework BaseClass;
	CMenuStyled() : CMenuFramework( "CMenuStyled" ), m_iDepth( 0 ), m_iState( -1 ), m_iOpenTime( 0 ), m_iErrorTime( 0 ) { m_Pages[0][0] = 0; }
	~CMenuStyled() override
	{
		FOR_EACH_VEC( m_Buttons, i ) delete m_Buttons[i];
	}

	void Show() override;
	void Draw() override;
	void Think() override;
	bool KeyDown( int key ) override;

	void Run( const styleButton_t *b );
	void QuitDialog();

private:
	void _Init() override;
	void _VidInit() override { Layout(); }
	void Layout();
	bool Usable( const styleButton_t *b, bool &gray );
	void OpenPage( const char *page );
	bool PageBack();

	void DisconnectCb() { EngFuncs::ClientCmd( false, "disconnect\n" ); }
	void TrainingCb()
	{
		UI_PrepareSingleplayerGame( 1 );
		EngFuncs::ClientCmd( false, "hazardcourse\n" );
	}

	CUtlVector<CStyledButton *> m_Buttons;
	CMenuYesNoMessageBox dialog;

	char m_Pages[MAX_STYLE_PAGES][32];
	int m_iDepth;
	int m_iState;
	int m_iOpenTime;
	int m_iErrorTime;
};

/*
=======================================================================

CStyledButton

=======================================================================
*/
void CStyledButton::Measure()
{
	const styleLook_t &look = button->look;
	const styleFont_t *font = g_pMenuStyle->FindFont( look.font );

	Q_strncpy( m_szText, L( button->text ), sizeof( m_szText ));
	CMenuStyle::ApplyCase( m_szText, sizeof( m_szText ), look.letterCase );

	m_iTextWidth = CMenuStyle::TextWidth( font, m_szText );
	m_pImage = CMenuStyle::LoadPic( look.image );
	m_pFocusImage = CMenuStyle::LoadPic( look.focusImage );

	int tall = g_FontMgr->GetFontTall( font->handle );
	m_scSize.w = look.width.Pixels( ScreenWidth );
	m_scSize.h = look.height > 0 ? look.height * uiStatic.scaleY : tall;

	// a picture without text gives its own shape
	if( m_pImage && !look.width.value )
	{
		if( look.height <= 0 )
			m_scSize.h = EngFuncs::PIC_Height( m_pImage ) * uiStatic.scaleY;
		m_scSize.w = m_scSize.h * EngFuncs::PIC_Width( m_pImage ) / Q_max( 1, EngFuncs::PIC_Height( m_pImage ));
	}

	if( m_scSize.w <= 0 )
		m_scSize.w = m_iTextWidth + 2 * look.padding * uiStatic.scaleY;
}

bool CStyledButton::KeyDown( int key )
{
	if( !Activates( key ))
		return false;

	_Event( QM_PRESSED );
	return true;
}

bool CStyledButton::KeyUp( int key )
{
	if( !Activates( key ))
		return false;

	PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
	_Event( QM_RELEASED );
	return true;
}

void CStyledButton::Draw()
{
	const styleLook_t &look = button->look;
	const bool gray = FBitSet( iFlags, QMF_GRAYED );
	const bool focus = !gray && this == m_pParent->ItemAtCursor();

	float dt = bound( 0, uiStatic.realTime - m_iLastDraw, 100 ) * 0.001f;
	float step = look.time > 0 ? dt / look.time : 1.0f;
	m_iLastDraw = uiStatic.realTime;
	m_flFocus = bound( 0.0f, m_flFocus + ( focus ? step : -step ), 1.0f );

	const float f = m_flFocus * m_flFocus * ( 3 - 2 * m_flFocus );
	const float s = uiStatic.scaleY;
	Point p = m_scPos;
	Size sz = m_scSize;

	// the default colors depend on the normal one
	const unsigned int unset = 0x00010203;
	unsigned int focusColor = look.focusColor == unset ? 0xFFFFFFFF : look.focusColor;
	unsigned int disabled = look.disabledColor == unset ? PackAlpha( look.color, UnpackAlpha( look.color ) * 2 / 5 ) : look.disabledColor;
	unsigned int color = gray ? disabled : InterpColor( look.color, focusColor, f );
	unsigned int glowColor = look.glowColor == unset ? focusColor : look.glowColor;
	unsigned int barColor = look.barColor == unset ? focusColor : look.barColor;

	const unsigned int box = gray ? look.boxColor : InterpColor( UnpackAlpha( look.boxColor ) ? look.boxColor : PackAlpha( look.boxFocusColor, 0 ),
		UnpackAlpha( look.boxFocusColor ) ? look.boxFocusColor : look.boxColor, f );
	if( UnpackAlpha( box ))
		UI_FillRect( p, sz, box );

	if( m_pImage )
	{
		CImage img( m_pImage );
		UI_DrawPic( p, sz, gray ? disabled : 0xFFFFFFFF, img, QM_DRAWTRANS );
	}
	if( m_pFocusImage && f > 0 )
	{
		CImage img( m_pFocusImage );
		UI_DrawPic( p, sz, PackRGBA( 255, 255, 255, 255 * f ), img, QM_DRAWTRANS );
	}

	if( look.barSize > 0 && f > 0 )
	{
		const int bar = Q_max( 1, (int)( look.barSize * s ));

		// grows from the middle
		if( look.barSide & ( QM_TOP|QM_BOTTOM ))
			UI_FillRect( p.x + sz.w * ( 1 - f ) / 2, look.barSide & QM_TOP ? p.y : p.y + sz.h - bar, sz.w * f, bar, barColor );
		else
			UI_FillRect( look.barSide & QM_RIGHT ? p.x + sz.w - bar : p.x, p.y + sz.h * ( 1 - f ) / 2, bar, sz.h * f, barColor );
	}

	const styleFont_t *font = g_pMenuStyle->FindFont( look.font );
	int width = m_iTextWidth;

	if( look.focusFont[0] && focus )
	{
		font = g_pMenuStyle->FindFont( look.focusFont );
		width = CMenuStyle::TextWidth( font, m_szText );
	}

	const int pad = look.padding * s;
	int x = p.x + pad;
	if( look.align & QM_RIGHT ) x = p.x + sz.w - width - pad;
	else if( !( look.align & QM_LEFT )) x = p.x + ( sz.w - width ) / 2;
	x += look.move * s * f;

	const int y = p.y + ( sz.h - g_FontMgr->GetFontTall( font->handle )) / 2;

	if( look.marker[0] && f > 0 )
		CMenuStyle::DrawText( font, x - CMenuStyle::TextWidth( font, look.marker ) - 6 * s, y, look.marker, PackAlpha( focusColor, UnpackAlpha( focusColor ) * f ), look.shadow );

	CMenuStyle::DrawText( font, x, y, m_szText, color, look.shadow, gray ? 0 : f, glowColor );
}

/*
=======================================================================

CMenuStyled

=======================================================================
*/
static void RunButtonCb( CMenuBaseItem *self, void *extra )
{
	((CMenuStyled *)extra)->Run( ((CStyledButton *)self)->button );
}

void CMenuStyled::_Init()
{
	dialog.Link( this );

	FOR_EACH_VEC( g_pMenuStyle->m_Lists, i )
	{
		styleList_t *l = g_pMenuStyle->m_Lists[i];

		FOR_EACH_VEC( l->buttons, j )
		{
			CStyledButton *b = new CStyledButton( l, l->buttons[j] );
			b->onReleased = CEventCallback( RunButtonCb, this );
			m_Buttons.AddToTail( b );
			AddItem( *b );
		}
	}
}

// is this action possible at all
bool CMenuStyled::Usable( const styleButton_t *b, bool &gray )
{
	const gameinfo2_t &gi = gMenu.m_gameinfo;
	const bool training = gi.trainmap[0] && stricmp( gi.trainmap, gi.startmap );

	gray = false;
	switch( b->action )
	{
	case SA_NEWGAME:
		gray = !EngFuncs::CheckGameDll();
		return gi.gamemode != GAME_MULTIPLAYER_ONLY && gi.startmap[0];
	case SA_LOAD:
	case SA_SAVE:
	case SA_SAVELOAD:
		gray = !EngFuncs::CheckGameDll();
		return gi.gamemode != GAME_MULTIPLAYER_ONLY || training;
	case SA_TRAINING:
		gray = !EngFuncs::CheckGameDll();
		return training;
	case SA_MULTIPLAYER:
		gray = gi.gamemode == GAME_SINGLEPLAYER_ONLY;
		return true;
	case SA_CUSTOMGAME:
		return EngFuncs::GetCvarFloat( "host_allow_changegame" ) != 0.0f;
	default:
		return true;
	}
}

void CMenuStyled::Layout()
{
	const char *page = m_Pages[m_iDepth];
	const float s = uiStatic.scaleY;

	m_iState = CMenuStyle::CurrentState();

	FOR_EACH_VEC( g_pMenuStyle->m_Lists, i )
	{
		const styleList_t *l = g_pMenuStyle->m_Lists[i];
		const bool shown = !stricmp( l->page, page ) && CMenuStyle::Matches( l->when, m_iState );
		const int spacing = l->spacing * s;
		int length = 0, widest = 0, tallest = 0, count = 0;

		FOR_EACH_VEC( m_Buttons, j )
		{
			CStyledButton *b = m_Buttons[j];
			bool gray;

			if( b->list != l ) continue;

			b->SetVisibility( shown && CMenuStyle::Matches( b->button->when, m_iState ) && Usable( b->button, gray ));
			if( !b->IsVisible( )) continue;

			b->SetGrayed( gray );
			b->Measure();

			Size sz = b->GetRenderSize();
			length += ( l->horizontal ? sz.w : sz.h ) + ( count++ ? spacing : 0 );
			widest = Q_max( widest, sz.w );
			tallest = Q_max( tallest, sz.h );
		}

		const int w = l->horizontal ? length : widest, h = l->horizontal ? tallest : length;
		int x = l->x.Pixels( ScreenWidth ), y = l->y.Pixels( ScreenHeight );

		if( l->anchor & QM_RIGHT ) x = ScreenWidth - w - x;
		else if( !( l->anchor & QM_LEFT )) x += ( ScreenWidth - w ) / 2;
		if( l->anchor & QM_BOTTOM ) y = ScreenHeight - h - y;
		else if( !( l->anchor & QM_TOP )) y += ( ScreenHeight - h ) / 2;

		FOR_EACH_VEC( m_Buttons, j )
		{
			CStyledButton *b = m_Buttons[j];

			if( b->list != l || !b->IsVisible( )) continue;

			Size sz = b->GetRenderSize();
			if( l->horizontal )
			{
				b->Place( Point( x, y + ( h - sz.h ) / 2 ));
				x += sz.w + spacing;
				continue;
			}

			// buttons of a column share the width, so the whole row can be clicked
			if( !b->button->look.width.value && !b->button->look.image[0] )
				b->Resize( w );
			b->Place( Point( x, y ));
			y += sz.h + spacing;
		}
	}

	// the cursor may be on a button that is gone
	if( m_pItems.Count( ))
	{
		m_iCursor = bound( 0, m_iCursor, m_pItems.Count() - 1 );
		m_iCursorPrev = bound( 0, m_iCursorPrev, m_pItems.Count() - 1 );
		if( !AdjustCursor( 1 ))
			m_iCursor = 0;
	}
}

void CMenuStyled::Show()
{
	m_iDepth = 0;
	m_iOpenTime = uiStatic.realTime;
	BaseClass::Show();

	// Show() goes to the first item even if it's not visible
	AdjustCursor( 1 );
}

void CMenuStyled::Think()
{
	if( m_iState != CMenuStyle::CurrentState( ))
	{
		m_iDepth = 0;
		Layout();
	}
	BaseClass::Think();
}

void CMenuStyled::Draw()
{
	const char *page = m_Pages[m_iDepth];
	const CStyledButton *item = static_cast<CStyledButton *>( ItemAtCursor( )); // there is nothing else in this window
	const char *status = item && item->IsVisible() ? item->button->status : NULL;

	g_pMenuStyle->DrawElements( page, false, status, m_iOpenTime );
	BaseClass::Draw();
	g_pMenuStyle->DrawElements( page, true, status, m_iOpenTime );
}

void CMenuStyled::OpenPage( const char *page )
{
	bool found = false;

	FOR_EACH_VEC( g_pMenuStyle->m_Lists, i )
		found = found || !stricmp( g_pMenuStyle->m_Lists[i]->page, page );

	if( !found )
	{
		Con_Printf( "^1The menu style has no list on the page \"%s\"\n", page );
		return;
	}

	if( m_iDepth < MAX_STYLE_PAGES - 1 )
		m_iDepth++;
	Q_strncpy( m_Pages[m_iDepth], page, sizeof( m_Pages[0] ));
	m_iCursor = 0;
	m_iOpenTime = uiStatic.realTime;
	Layout();
	MouseMove( uiStatic.cursorX, uiStatic.cursorY );
}

bool CMenuStyled::PageBack()
{
	if( !m_iDepth )
		return false;

	m_iDepth--;
	m_iCursor = 0;
	m_iOpenTime = uiStatic.realTime;
	Layout();
	MouseMove( uiStatic.cursorX, uiStatic.cursorY );
	EngFuncs::PlayLocalSound( uiStatic.sounds[SND_OUT] );
	return true;
}

bool CMenuStyled::KeyDown( int key )
{
	if( UI::Key::IsEscape( key ))
	{
		if( PageBack( ))
			return true;

		if( !CL_IsActive( ))
			QuitDialog();
		else if( !dialog.IsVisible( ))
			UI_CloseMenu();
		return true;
	}
	return CMenuFramework::KeyDown( key );
}

void CMenuStyled::QuitDialog()
{
	if( CL_IsActive() && EngFuncs::GetCvarFloat( "host_serverstate" ) && EngFuncs::GetCvarFloat( "maxplayers" ) == 1.0f )
		dialog.SetMessage( L( "StringsList_235" ));
	else
		dialog.SetMessage( L( "GameUI_QuitConfirmationText" ));

	dialog.onPositive.SetCommand( false, "quit \"menu dialog\"\n" );
	dialog.Show();
}

void CMenuStyled::Run( const styleButton_t *b )
{
	const bool single = CL_IsActive() && gpGlobals->maxClients < 2;

	switch( b->action )
	{
	case SA_NEWGAME: UI_NewGame_Menu(); break;
	case SA_LOAD: UI_LoadGame_Menu(); break;
	case SA_SAVE: UI_SaveGame_Menu(); break;
	case SA_SAVELOAD: single ? UI_SaveLoad_Menu() : UI_LoadGame_Menu(); break;
	case SA_MULTIPLAYER: UI_MultiPlayer_Menu(); break;
	case SA_OPTIONS: UI_Options_Menu(); break;
	case SA_CONTROLS: UI_Controls_Menu(); break;
	case SA_AUDIO: UI_Audio_Menu(); break;
	case SA_VIDEO: UI_Video_Menu(); break;
	case SA_GAMEPAD: UI_GamePad_Menu(); break;
	case SA_TOUCH: UI_Touch_Menu(); break;
	case SA_CUSTOMGAME: UI_CustomGame_Menu(); break;
	case SA_RESUME: UI_CloseMenu(); break;
	case SA_QUIT: QuitDialog(); break;
	case SA_QUITNOW: EngFuncs::ClientCmd( false, "quit \"menu\"\n" ); break;
	case SA_BACK: PageBack(); break;
	case SA_PAGE: OpenPage( b->page ); break;
	case SA_COMMAND: EngFuncs::ClientCmdF( false, "%s\n", b->command ); break;
	case SA_CONSOLE:
		UI_SetActiveMenu( false );
		EngFuncs::KEY_SetDest( KEY_CONSOLE );
		break;
	case SA_DISCONNECT:
		dialog.onPositive = VoidCb( &CMenuStyled::DisconnectCb );
		dialog.SetMessage( L( "Really disconnect?" ));
		dialog.Show();
		break;
	case SA_TRAINING:
		if( !CL_IsActive( ))
		{
			TrainingCb();
			break;
		}
		dialog.onPositive = VoidCb( &CMenuStyled::TrainingCb );
		dialog.SetMessage( L( "StringsList_234" ));
		dialog.Show();
		break;
	default: break;
	}
}

ADD_MENU3( menu_main_styled, CMenuStyled, UI_StyledMenu_f );

static void UI_StyledMenu_f( void )
{
	UI_Main_Menu();
}

bool UI_StyledMenu( void )
{
	if( !g_pMenuStyle )
		return false;

	menu_main_styled->Show();
	return true;
}

bool UI_StyledMenuOnTop( void )
{
	return g_pMenuStyle && uiStatic.menu.Current() == menu_main_styled;
}

bool UI_StyledQuitDialog( void )
{
	if( !g_pMenuStyle )
		return false;

	menu_main_styled->QuitDialog();
	return true;
}
