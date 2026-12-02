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
// Health.cpp
//
// implementation of CHudHealth class
//

#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#include "hud.h"
#include "hud_vgui.h"
#include "const.h"
#include "cl_util.h"
#include "hud_digital.h"
#include "cl_entity.h"
#include "parsemsg.h"
#include "../engine/keydefs.h"
#include <string.h>

#include "mobility_int.h"

DECLARE_MESSAGE( m_Health, Health )
DECLARE_MESSAGE( m_Health, Damage )

#define PAIN_NAME "sprites/%d_pain.spr"
#define DAMAGE_NAME "sprites/%d_dmg.spr"

// Auxiliary power HUD sheet: frame and fill are cropped from one 80x64 sprite.
static HSPRITE g_hAuxHudSprite = 0;
// Fades the AUX meter with a 0.4-second visibility transition.
static float g_flAuxHudVisibility = 0.0f;
static const wrect_t g_rcAuxHudFrame = { 9, 72, 7, 24 };
static const wrect_t g_rcAuxHudFill = { 13, 66, 43, 52 };

// Latest client-predicted aux reserve, updated by HUD_PlayerMove.
float g_flAuxPower = -1.0f;
// Reserve and PM settings copied from the post-prediction local_state_t result.
float g_flAuxPowerPostRun = -1.0f;
float g_flAuxPowerFrom = -1.0f;
float g_flAuxDrainRate = -1.0f;
float g_flAuxRechargeRate = -1.0f;
float g_flAuxStartMinimum = -1.0f;
int g_iAuxFlagsFrom = 0;
int g_iAuxFlagsPost = 0;
int g_iAuxButtons = 0;
int g_iAuxPMFlagsIn = -1;
int g_iAuxPMFlagsOut = -1;
float g_flAuxPMPowerIn = -1.0f;
float g_flAuxPMPowerOut = -1.0f;
unsigned int g_iAuxWeaponsFrom = 0;
unsigned int g_iAuxWeaponsPost = 0;

static void AuxPower_EditCommand( void );
static void AuxPower_CommitCommand( void );
static void AuxPower_CancelCommand( void );
static void AuxPower_ReportCommand( void );
static void VGuiHud_TextOffsetCommand( void );
static void VGuiHud_NumbersOffsetCommand( void );
static void VGuiHud_SetOffset( const char *group, const char *xCvar, const char *yCvar );
static void VGuiHud_MigrateOffsets( void );

int giDmgHeight, giDmgWidth;

int giDmgFlags[NUM_DMG_TYPES] =
{
	DMG_POISON,
	DMG_ACID,
	DMG_FREEZE|DMG_SLOWFREEZE,
	DMG_DROWN,
	DMG_BURN|DMG_SLOWBURN,
	DMG_NERVEGAS, 
	DMG_RADIATION,
	DMG_SHOCK,
	DMG_CALTROP,
	DMG_TRANQ,
	DMG_CONCUSS,
	DMG_HALLUC
};

static void VGuiHud_SetOffset( const char *group, const char *xCvar, const char *yCvar )
{
	int argc = gEngfuncs.Cmd_Argc ? gEngfuncs.Cmd_Argc() : 0;

	if( argc >= 3 )
	{
		if( !gEngfuncs.Cmd_Argv )
		{
			gEngfuncs.Con_Printf( "[VGUI HUD] Command arguments are unavailable.\n" );
			return;
		}

		int x = atoi( gEngfuncs.Cmd_Argv( 1 ) );
		int y = atoi( gEngfuncs.Cmd_Argv( 2 ) );

		if( !gEngfuncs.Cvar_SetValue )
		{
			gEngfuncs.Con_Printf( "[VGUI HUD] Cannot set %s offsets through this engine API.\n", group );
			return;
		}

		gEngfuncs.Cvar_SetValue( xCvar, (float)x );
		gEngfuncs.Cvar_SetValue( yCvar, (float)y );
	}

	gEngfuncs.Con_Printf( "[VGUI HUD] %s offset: X %d, Y %d\n",
		group, (int)CVAR_GET_FLOAT( xCvar ), (int)CVAR_GET_FLOAT( yCvar ) );
	if( argc < 3 )
		gEngfuncs.Con_Printf( "Usage: %s <x> <y>  (screen pixels; 0 0 removes the offset)\n",
			!strcmp( group, "Text" ) ? "hud_vgui_text_offset" : "hud_vgui_numbers_offset" );
}

static void VGuiHud_TextOffsetCommand( void )
{
	VGuiHud_SetOffset( "Text", "hud_vgui_text_x", "hud_vgui_text_y" );
}

static void VGuiHud_NumbersOffsetCommand( void )
{
	VGuiHud_SetOffset( "Numbers", "hud_vgui_numbers_x", "hud_vgui_numbers_y" );
}

// Move untouched zero-offset defaults to the agreed HUD positions once.
// Non-zero user adjustments are preserved, and the archived version prevents
// the defaults from being reapplied after the player deliberately resets them.
static void VGuiHud_MigrateOffsets( void )
{
	int version = (int)CVAR_GET_FLOAT( "hud_vgui_layout_version" );
	int textX = (int)CVAR_GET_FLOAT( "hud_vgui_text_x" );
	int textY = (int)CVAR_GET_FLOAT( "hud_vgui_text_y" );
	int numbersX = (int)CVAR_GET_FLOAT( "hud_vgui_numbers_x" );
	int numbersY = (int)CVAR_GET_FLOAT( "hud_vgui_numbers_y" );

	if( version >= 1 || !gEngfuncs.Cvar_SetValue )
		return;

	if( textX == 0 && textY == 0 )
		gEngfuncs.Cvar_SetValue( "hud_vgui_text_y", -10.0f );

	if( numbersX == 0 && numbersY == 0 )
		gEngfuncs.Cvar_SetValue( "hud_vgui_numbers_y", -28.0f );

	gEngfuncs.Cvar_SetValue( "hud_vgui_layout_version", 1.0f );
}

int CHudHealth::Init( void )
{
	HOOK_MESSAGE( Health );
	HOOK_MESSAGE( Damage );

	CVAR_CREATE( "hud_auxpower_x", "-1", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_auxpower_y", "-1", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_auxpower_grid", "8", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_auxpower_snap", "1", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_auxpower_layout_version", "0", FCVAR_ARCHIVE );
	// One master switch for all VGUI HUD readouts.
	// Shared screen-pixel offsets: all three captions move together, as do all values.
	CVAR_CREATE( "hud_vgui", "0", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_vgui_text_x", "0", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_vgui_text_y", "-10", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_vgui_numbers_x", "0", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_vgui_numbers_y", "-28", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_vgui_layout_version", "0", FCVAR_ARCHIVE );
	CVAR_CREATE( "hud_vgui_panel_opacity", "56", FCVAR_ARCHIVE );

	gEngfuncs.pfnAddCommand( "hud_vgui_text_offset", VGuiHud_TextOffsetCommand );
	gEngfuncs.pfnAddCommand( "hud_vgui_numbers_offset", VGuiHud_NumbersOffsetCommand );

	gEngfuncs.pfnAddCommand( "hud_auxpower_edit", AuxPower_EditCommand );
	gEngfuncs.pfnAddCommand( "hud_auxpower_commit", AuxPower_CommitCommand );
	gEngfuncs.pfnAddCommand( "hud_auxpower_cancel", AuxPower_CancelCommand );
	gEngfuncs.pfnAddCommand( "hud_auxpower_report", AuxPower_ReportCommand );
	m_iHealth = 100;
	m_fFade = 0;
	m_flDigitalFlashRemaining = 0.0f;
	g_flAuxHudVisibility = 0.0f;
	m_iFlags = 0;
	m_bitsDamage = 0;
	m_fAttackFront = m_fAttackRear = m_fAttackRight = m_fAttackLeft = 0;
	giDmgHeight = 0;
	giDmgWidth = 0;

	memset( m_dmg, 0, sizeof(DAMAGE_IMAGE) * NUM_DMG_TYPES );

	gHUD.AddHudElem( this );
	return 1;
}

void CHudHealth::Reset( void )
{
	g_flAuxHudVisibility = 0.0f;
	m_flDigitalFlashRemaining = 0.0f;

	// make sure the pain compass is cleared when the player respawns
	m_fAttackFront = m_fAttackRear = m_fAttackRight = m_fAttackLeft = 0;

	// force all the flashing damage icons to expire
	m_bitsDamage = 0;
	for( int i = 0; i < NUM_DMG_TYPES; i++ )
	{
		m_dmg[i].fExpire = 0;
	}
}

int CHudHealth::VidInit( void )
{
	m_hSprite = 0;

	m_HUD_dmg_bio = gHUD.GetSpriteIndex( "dmg_bio" ) + 1;
	m_HUD_cross = gHUD.GetSpriteIndex( "cross" );

	// Cache the reference HUD's three-slot inactive digit resources.
	m_HUD_DigitsBG1 = gHUD.GetSpriteIndex( "number_dull1" );
	m_HUD_DigitsBG2 = gHUD.GetSpriteIndex( "number_dull2" );
	m_hDigitsBG1 = ( m_HUD_DigitsBG1 >= 0 ) ? gHUD.GetSprite( m_HUD_DigitsBG1 ) : 0;
	m_hDigitsBG2 = ( m_HUD_DigitsBG2 >= 0 ) ? gHUD.GetSprite( m_HUD_DigitsBG2 ) : 0;
	m_prcDigitsBG1 = ( m_HUD_DigitsBG1 >= 0 ) ? &gHUD.GetSpriteRect( m_HUD_DigitsBG1 ) : NULL;
	m_prcDigitsBG2 = ( m_HUD_DigitsBG2 >= 0 ) ? &gHUD.GetSpriteRect( m_HUD_DigitsBG2 ) : NULL;
	m_HUD_DigitsSmBG1 = gHUD.GetSpriteIndex( "number_sm_dull1" );
	m_HUD_DigitsSmBG2 = gHUD.GetSpriteIndex( "number_sm_dull2" );
	m_hDigitsSmBG1 = ( m_HUD_DigitsSmBG1 >= 0 ) ? gHUD.GetSprite( m_HUD_DigitsSmBG1 ) : 0;
	m_hDigitsSmBG2 = ( m_HUD_DigitsSmBG2 >= 0 ) ? gHUD.GetSprite( m_HUD_DigitsSmBG2 ) : 0;
	m_prcDigitsSmBG1 = ( m_HUD_DigitsSmBG1 >= 0 ) ? &gHUD.GetSpriteRect( m_HUD_DigitsSmBG1 ) : NULL;
	m_prcDigitsSmBG2 = ( m_HUD_DigitsSmBG2 >= 0 ) ? &gHUD.GetSpriteRect( m_HUD_DigitsSmBG2 ) : NULL;

	// This is a standalone sprite sheet, not an entry in hud.txt.
	g_hAuxHudSprite = SPR_Load( "sprites/auxhud.spr" );

	giDmgHeight = gHUD.GetSpriteRect( m_HUD_dmg_bio ).right - gHUD.GetSpriteRect( m_HUD_dmg_bio ).left;
	giDmgWidth = gHUD.GetSpriteRect( m_HUD_dmg_bio ).bottom - gHUD.GetSpriteRect( m_HUD_dmg_bio ).top;

	return 1;
}

int CHudHealth::MsgFunc_Health( const char *pszName, int iSize, void *pbuf )
{
	// TODO: update local health data
	BEGIN_READ( pbuf, iSize );
	int x = READ_BYTE();

	m_iFlags |= HUD_ACTIVE;

	// Only update the fade if we've changed health
	if( x != m_iHealth )
	{
		m_fFade = FADE_TIME;
		m_flDigitalFlashRemaining = HUD_DIGITAL_FADE_DURATION;
		m_iHealth = x;
	}

	return 1;
}

int CHudHealth::MsgFunc_Damage( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	int armor = READ_BYTE();	// armor
	int damageTaken = READ_BYTE();	// health
	long bitsDamage = READ_LONG(); // damage bits

	vec3_t vecFrom;

	for( int i = 0; i < 3; i++ )
		vecFrom[i] = READ_COORD();

	UpdateTiles( gHUD.m_flTime, bitsDamage );

	// Actually took damage?
	if( damageTaken > 0 || armor > 0 )
	{
		CalcDamageDirection( vecFrom );

                if( gMobileEngfuncs && damageTaken > 0 )
                {
			float time = damageTaken * 4.0f;

			if( time > 200.0f )
				time = 200.0f;
			gMobileEngfuncs->pfnVibrate( time, 0 );
                }
	}

	return 1;
}

// Health is white normally and turns red in the low-health warning range.
void CHudHealth::GetPainColor( int &r, int &g, int &b )
{
	if( m_iHealth <= HUD_DIGITAL_HEALTH_WARNING_THRESHOLD )
		HUD_DigitalSetRed( r, g, b );
	else
		HUD_DigitalSetWhite( r, g, b );
}

// AUX. POWER HUD layout/editor state. Coordinates are offsets from the health
// HUD anchor in the same virtual coordinate space used by the health sprites.
static int g_bAuxPowerEditorActive = 0;
static int g_iAuxPowerPreviewX = 0;
static int g_iAuxPowerPreviewY = 0;
static int g_iAuxPowerCursorX = 0;
static int g_iAuxPowerCursorY = 0;
static int g_iAuxPowerMouseButtons = 0;
static int g_bAuxPowerDragging = 0;
static int g_iAuxPowerDragOffsetX = 0;
static int g_iAuxPowerDragOffsetY = 0;
static int g_bAuxPowerShiftDown = 0;

static int AuxPower_RefToScreenX( int x )
{
	if( ScreenWidth <= 0 )
		return x;
	return (int)( (float)x * (float)ScreenWidth / 640.0f + 0.5f );
}

static int AuxPower_RefToScreenY( int y )
{
	if( ScreenHeight <= 0 )
		return y;
	return (int)( (float)y * (float)ScreenHeight / 480.0f + 0.5f );
}

static int AuxPower_ScreenToRefX( int x )
{
	if( ScreenWidth <= 0 )
		return x;
	return (int)( (float)x * 640.0f / (float)ScreenWidth + 0.5f );
}

static int AuxPower_ScreenToRefY( int y )
{
	if( ScreenHeight <= 0 )
		return y;
	return (int)( (float)y * 480.0f / (float)ScreenHeight + 0.5f );
}

static int AuxPower_GetGrid( void )
{
	int grid = (int)CVAR_GET_FLOAT( "hud_auxpower_grid" );
	if( grid < 1 ) grid = 1;
	if( grid > 128 ) grid = 128;
	return grid;
}

static int AuxPower_GetLabelWidth( void )
{
	return gHUD.DrawHudStringLen( (char*)"AUX. POWER" );
}

static void AuxPower_GetDefaultScreenPosition( int *x, int *y )
{
	int healthY = ScreenHeight - gHUD.m_iFontHeight - gHUD.m_iFontHeight / 2;
	int frameWidth = g_rcAuxHudFrame.right - g_rcAuxHudFrame.left;
	int frameHeight = g_rcAuxHudFrame.bottom - g_rcAuxHudFrame.top;
	int labelWidth = AuxPower_GetLabelWidth();
	int frameOffsetX = ( ( labelWidth > frameWidth ) ? labelWidth : frameWidth ) - frameWidth;
	int crossSprite = gHUD.GetSpriteIndex( "cross" );
	int crossWidth = gHUD.GetSpriteRect( crossSprite ).right -
		gHUD.GetSpriteRect( crossSprite ).left;

	// Use the health HUD's own virtual coordinates. The meter then shares
	// the same renderer scaling and aspect handling as the cross and numbers.
	frameOffsetX /= 2;
	*x = crossWidth / 2 + frameOffsetX;
	*y = healthY - frameHeight;
}

static void AuxPower_MigrateSavedPosition( void )
{
	int version = (int)CVAR_GET_FLOAT( "hud_auxpower_layout_version" );
	int x = (int)CVAR_GET_FLOAT( "hud_auxpower_x" );
	int y = (int)CVAR_GET_FLOAT( "hud_auxpower_y" );

	if( version >= 2 )
		return;

	// Version 0 stored the label's origin. Convert it to the frame's
	// top-left in the old 640x480 reference coordinate system first.
	if( version < 1 )
	{
		if( x >= 0 && y >= 0 )
		{
			int labelWidth = AuxPower_GetLabelWidth();
			int frameWidth = g_rcAuxHudFrame.right - g_rcAuxHudFrame.left;
			int frameOffsetX = ( ( labelWidth > frameWidth ) ? labelWidth : frameWidth ) - frameWidth;
			int frameOffsetY = gHUD.m_iFontHeight + 3;

			frameOffsetX /= 2;
			x += AuxPower_ScreenToRefX( frameOffsetX );
			y += AuxPower_ScreenToRefY( frameOffsetY );
			if( gEngfuncs.Cvar_SetValue )
			{
				gEngfuncs.Cvar_SetValue( "hud_auxpower_x", (float)x );
				gEngfuncs.Cvar_SetValue( "hud_auxpower_y", (float)y );
			}
		}
		version = 1;
	}

	// Version 1 stored an absolute 640x480 position. Rebase it as an
	// offset from the health HUD's default frame position, in HUD-space
	// units. This prevents independent X/Y resolution scaling.
	if( version < 2 )
	{
		if( x >= 0 && y >= 0 && ScreenWidth > 0 && ScreenHeight > 0 )
		{
			int anchorX, anchorY;
			int oldScreenX = AuxPower_RefToScreenX( x );
			int oldScreenY = AuxPower_RefToScreenY( y );

			AuxPower_GetDefaultScreenPosition( &anchorX, &anchorY );
			x = oldScreenX - anchorX;
			y = oldScreenY - anchorY;
			if( gEngfuncs.Cvar_SetValue )
			{
				gEngfuncs.Cvar_SetValue( "hud_auxpower_x", (float)x );
				gEngfuncs.Cvar_SetValue( "hud_auxpower_y", (float)y );
			}
		}
		if( gEngfuncs.Cvar_SetValue )
			gEngfuncs.Cvar_SetValue( "hud_auxpower_layout_version", 2.0f );
	}
}

static void AuxPower_GetPosition( int *x, int *y )
{
	AuxPower_MigrateSavedPosition();

	if( g_bAuxPowerEditorActive )
	{
		*x = g_iAuxPowerPreviewX;
		*y = g_iAuxPowerPreviewY;
		return;
	}

	// Saved coordinates are now offsets from the health HUD anchor.
	*x = (int)CVAR_GET_FLOAT( "hud_auxpower_x" );
	*y = (int)CVAR_GET_FLOAT( "hud_auxpower_y" );
	// -1 is the unset/default sentinel; other negative values are valid
	// offsets that move the meter left or upward from the health anchor.
	if( *x == -1 ) *x = 0;
	if( *y == -1 ) *y = 0;
}

static void AuxPower_GetLayout( int offsetX, int offsetY, int *left, int *top,
	int *width, int *height, int *labelX, int *labelY, int *frameX, int *frameY )
{
	int frameWidth = g_rcAuxHudFrame.right - g_rcAuxHudFrame.left;
	int frameHeight = g_rcAuxHudFrame.bottom - g_rcAuxHudFrame.top;
	int anchorX, anchorY;

	AuxPower_GetDefaultScreenPosition( &anchorX, &anchorY );

	*left = anchorX + offsetX;
	*top = anchorY + offsetY;
	*labelX = *left;
	*labelY = *top;
	*frameX = *left;
	*frameY = *top;
	*width = frameWidth;
	*height = frameHeight;
}

static void AuxPower_ClampPosition( int *x, int *y )
{
	int left, top, width, height, labelX, labelY, frameX, frameY;
	int anchorX, anchorY;
	int minX, minY, maxX, maxY;

	AuxPower_GetDefaultScreenPosition( &anchorX, &anchorY );
	AuxPower_GetLayout( *x, *y, &left, &top, &width, &height,
		&labelX, &labelY, &frameX, &frameY );
	(void)left; (void)top; (void)labelX; (void)labelY; (void)frameX; (void)frameY;

	// Clamp the frame in the current HUD coordinate space, not a separate
	// 640x480 plane. The engine applies the same scale to every HUD element.
	minX = -anchorX;
	minY = -anchorY;
	maxX = ScreenWidth - anchorX - width;
	maxY = ScreenHeight - anchorY - height;
	if( maxX < minX ) maxX = minX;
	if( maxY < minY ) maxY = minY;

	if( *x < minX ) *x = minX;
	if( *y < minY ) *y = minY;
	if( *x > maxX ) *x = maxX;
	if( *y > maxY ) *y = maxY;
}

static void AuxPower_SnapPosition( int *x, int *y )
{
	int grid = AuxPower_GetGrid();

	if( CVAR_GET_FLOAT( "hud_auxpower_snap" ) != 0.0f )
	{
		*x = ( ( *x + grid / 2 ) / grid ) * grid;
		*y = ( ( *y + grid / 2 ) / grid ) * grid;
	}
	AuxPower_ClampPosition( x, y );
}

static void AuxPower_SetPreviewPosition( int x, int y, int forceNoSnap = 0 )
{
	if( forceNoSnap )
		AuxPower_ClampPosition( &x, &y );
	else
		AuxPower_SnapPosition( &x, &y );
	g_iAuxPowerPreviewX = x;
	g_iAuxPowerPreviewY = y;
}

static void AuxPower_PrintReport( void )
{
	int x, y;
	int left, top, width, height, labelX, labelY, frameX, frameY;
	int grid = AuxPower_GetGrid();
	cl_entity_t *pLocalPlayer = gEngfuncs.GetLocalPlayer();
	float flNetworkPower = pLocalPlayer ? pLocalPlayer->curstate.fuser4 : -1.0f;

	AuxPower_GetPosition( &x, &y );
	AuxPower_GetLayout( x, y, &left, &top, &width, &height,
		&labelX, &labelY, &frameX, &frameY );
	(void)left; (void)top; (void)labelX; (void)labelY; (void)frameX; (void)frameY;

	gEngfuncs.Con_Printf( "\n[AUX. POWER HUD] %s\n",
		g_bAuxPowerEditorActive ? "PREVIEW (not committed)" : "CURRENT LAYOUT" );
	gEngfuncs.Con_Printf( "hud_auxpower_x %d  // offset from health HUD anchor\n", x );
	gEngfuncs.Con_Printf( "hud_auxpower_y %d  // offset from health HUD anchor\n", y );
	gEngfuncs.Con_Printf( "HUD-space %dx%d | battery origin %d,%d\n",
		ScreenWidth, ScreenHeight, left, top );
	gEngfuncs.Con_Printf( "hud_auxpower_grid %d\n", grid );
	gEngfuncs.Con_Printf( "hud_auxpower_snap %d\n",
		( CVAR_GET_FLOAT( "hud_auxpower_snap" ) != 0.0f ) ? 1 : 0 );
	gEngfuncs.Con_Printf( "auxpower from %.2f | post-run %.2f | predicted %.2f | entity-state %.2f\n",
		g_flAuxPowerFrom, g_flAuxPowerPostRun, g_flAuxPower, flNetworkPower );
	gEngfuncs.Con_Printf( "PM flags from 0x%08x -> 0x%08x | buttons 0x%08x\n",
		g_iAuxFlagsFrom, g_iAuxFlagsPost, g_iAuxButtons );
	gEngfuncs.Con_Printf( "client HUD_PlayerMove iuser4 0x%08x -> 0x%08x | fuser4 %.2f -> %.2f\n",
		(unsigned int)g_iAuxPMFlagsIn, (unsigned int)g_iAuxPMFlagsOut,
		g_flAuxPMPowerIn, g_flAuxPMPowerOut );
	gEngfuncs.Con_Printf( "suit bit 0x80000000: client weapondata from 0x%08x -> 0x%08x | HUD bits 0x%08x\n",
		g_iAuxWeaponsFrom, g_iAuxWeaponsPost, (unsigned int)gHUD.m_iWeaponBits );
	gEngfuncs.Con_Printf( "PM power rates: drain %.2f | recharge %.2f | sprint minimum %.2f\n",
		g_flAuxDrainRate, g_flAuxRechargeRate, g_flAuxStartMinimum );
	gEngfuncs.Con_Printf( "// anchor: health HUD cross/number; X/Y are HUD-space offsets\n" );
	gEngfuncs.Con_Printf( "// battery bounds: %d x %d screen pixels; scale: 1.0\n",
		width, height );
	if( g_bAuxPowerEditorActive )
		gEngfuncs.Con_Printf( "// Run hud_auxpower_commit to save, or hud_auxpower_cancel to discard.\n" );
}

static void AuxPower_CommitEditor( void )
{
	if( !g_bAuxPowerEditorActive )
	{
		gEngfuncs.Con_Printf( "[AUX. POWER HUD] No edit session is active.\n" );
		return;
	}

	if( gEngfuncs.Cvar_SetValue )
	{
		gEngfuncs.Cvar_SetValue( "hud_auxpower_x", (float)g_iAuxPowerPreviewX );
		gEngfuncs.Cvar_SetValue( "hud_auxpower_y", (float)g_iAuxPowerPreviewY );
	}

	g_bAuxPowerEditorActive = 0;
	g_bAuxPowerDragging = 0;
	gEngfuncs.Con_Printf( "[AUX. POWER HUD] Placement committed.\n" );
	AuxPower_PrintReport();
}

static void AuxPower_CancelEditor( void )
{
	if( !g_bAuxPowerEditorActive )
		return;

	g_bAuxPowerEditorActive = 0;
	g_bAuxPowerDragging = 0;
	gEngfuncs.Con_Printf( "[AUX. POWER HUD] Preview discarded; saved placement was kept.\n" );
}

static void AuxPower_StartEditor( void )
{
	int x, y, left, top, width, height, labelX, labelY, frameX, frameY;

	if( g_bAuxPowerEditorActive )
		return;

	AuxPower_GetPosition( &x, &y );
	g_iAuxPowerPreviewX = x;
	g_iAuxPowerPreviewY = y;
	AuxPower_GetLayout( x, y, &left, &top, &width, &height,
		&labelX, &labelY, &frameX, &frameY );
	(void)labelX; (void)labelY; (void)frameX; (void)frameY;

	g_iAuxPowerCursorX = left + width / 2;
	g_iAuxPowerCursorY = top + height / 2;
	g_iAuxPowerMouseButtons = 0;
	g_bAuxPowerDragging = 0;
	g_bAuxPowerShiftDown = 0;
	g_bAuxPowerEditorActive = 1;

	// Release any movement/attack buttons that were held before entering edit mode.
	if( gEngfuncs.pfnClientCmd )
		gEngfuncs.pfnClientCmd( "-forward\n-back\n-moveleft\n-moveright\n-jump\n-duck\n-speed\n-walk\n-attack\n-attack2\n" );

	gEngfuncs.Con_Printf( "\n[AUX. POWER HUD] Editor enabled.\n" );
	gEngfuncs.Con_Printf( "LMB: drag element | arrows: nudge | [ / ]: grid size | S: snap toggle\n" );
	gEngfuncs.Con_Printf( "Enter: commit | Escape: cancel | R: report | hud_auxpower_report: print values\n" );
}

static void AuxPower_EditCommand( void )
{
	int argc = gEngfuncs.Cmd_Argc ? gEngfuncs.Cmd_Argc() : 0;

	if( argc > 1 )
	{
		const char *arg = gEngfuncs.Cmd_Argv ? gEngfuncs.Cmd_Argv( 1 ) : "0";
		if( atoi( arg ) != 0 )
			AuxPower_StartEditor();
		else
			AuxPower_CancelEditor();
	}
	else if( g_bAuxPowerEditorActive )
		AuxPower_CancelEditor();
	else
		AuxPower_StartEditor();
}

static void AuxPower_CommitCommand( void )
{
	AuxPower_CommitEditor();
}

static void AuxPower_CancelCommand( void )
{
	AuxPower_CancelEditor();
}

static void AuxPower_ReportCommand( void )
{
	AuxPower_PrintReport();
}

static void AuxPower_DrawGrid( void )
{
	int grid = AuxPower_GetGrid();
	int stepX = grid;
	int stepY = grid;
	int x, y;

	for( x = 0; x < ScreenWidth; x += stepX )
		FillRGBA( x, 0, 1, ScreenHeight, 220, 220, 220, 28 );
	for( y = 0; y < ScreenHeight; y += stepY )
		FillRGBA( 0, y, ScreenWidth, 1, 220, 220, 220, 28 );

	// Stronger center guides make screen alignment easier to judge.
	FillRGBA( ScreenWidth / 2, 0, 1, ScreenHeight, 255, 255, 255, 110 );
	FillRGBA( 0, ScreenHeight / 2, ScreenWidth, 1, 255, 255, 255, 110 );
}

static void AuxPower_DrawEditorOverlay( int x, int y, int width, int height )
{
	int r = 255, g = 255, b = 255;
	int grid = AuxPower_GetGrid();
	int cursorX = g_iAuxPowerCursorX;
	int cursorY = g_iAuxPowerCursorY;
	char status[160];
	int panelWidth = ScreenWidth - 16;
	int panelHeight = gHUD.m_iFontHeight * 2 + 12;

	if( panelWidth < 200 ) panelWidth = 200;

	// Selection outline and corner handles.
	FillRGBA( x, y, width, 1, r, g, b, 255 );
	FillRGBA( x, y + height - 1, width, 1, r, g, b, 255 );
	FillRGBA( x, y, 1, height, r, g, b, 255 );
	FillRGBA( x + width - 1, y, 1, height, r, g, b, 255 );
	FillRGBA( x - 2, y - 2, 5, 5, 255, 255, 255, 255 );
	FillRGBA( x + width - 2, y - 2, 5, 5, 255, 255, 255, 255 );
	FillRGBA( x - 2, y + height - 2, 5, 5, 255, 255, 255, 255 );
	FillRGBA( x + width - 2, y + height - 2, 5, 5, 255, 255, 255, 255 );

	// In-game virtual cursor; input deltas are diverted away from player view control.
	FillRGBA( cursorX - 7, cursorY, 15, 1, 255, 255, 255, 255 );
	FillRGBA( cursorX, cursorY - 7, 1, 15, 255, 255, 255, 255 );

	FillRGBA( 8, 8, panelWidth, panelHeight, 0, 0, 0, 190 );
	gHUD.DrawHudString( 14, 12, ScreenWidth - 8,
		"AUX POWER HUD EDITOR  |  LMB drag  |  arrows nudge  |  S snap  |  Enter apply  |  Esc cancel",
		255, 255, 255 );

	sprintf( status, "X %d  Y %d  GRID %d  SNAP %s  |  R: report",
		g_iAuxPowerPreviewX, g_iAuxPowerPreviewY, grid,
		( CVAR_GET_FLOAT( "hud_auxpower_snap" ) != 0.0f ) ? "ON" : "OFF" );
	gHUD.DrawHudString( 14, 12 + gHUD.m_iFontHeight, ScreenWidth - 8,
		status, r, g, b );
}

static void DrawAuxPowerMeter( float flPower )
{
	int r, g, b;
	int fillR, fillG, fillB;
	int frameR, frameG, frameB;
	int x, y, left, top, width, height;
	int labelX, labelY, frameX, frameY;
	int iEmptyWidth;
	int iFillAlpha, iFrameAlpha;
	wrect_t rcFill;
	bool bSprinting = ( g_iAuxFlagsPost & PM_STATE_SPRINTING ) != 0;

	// Do not treat an uninitialized prediction value as an empty reserve.
	if( flPower < 0.0f )
		flPower = 100.0f;
	else if( flPower > 100.0f )
		flPower = 100.0f;

	// Keep the meter hidden at full charge; show it once a suit device uses power.
	// Its visibility animation fades over 0.4 seconds.
	float flVisibilityStep = gHUD.m_flTimeDelta / 0.4f;
	if( flVisibilityStep < 0.0f )
		flVisibilityStep = 0.0f;

	if( flPower < 100.0f || g_bAuxPowerEditorActive )
	{
		g_flAuxHudVisibility += flVisibilityStep;
		if( g_flAuxHudVisibility > 1.0f )
			g_flAuxHudVisibility = 1.0f;
	}
	else
	{
		g_flAuxHudVisibility -= flVisibilityStep;
		if( g_flAuxHudVisibility < 0.0f )
			g_flAuxHudVisibility = 0.0f;
	}

	if( g_flAuxHudVisibility <= 0.0f && !g_bAuxPowerEditorActive )
		return;

	// AUX POWER shares the HEV meter's 25% low-charge warning threshold.
	// Both the remaining fill and the frame turn pure red at critical charge.
	if( flPower <= HUD_DIGITAL_SUIT_WARNING_THRESHOLD )
		HUD_DigitalSetRed( r, g, b );
	else
		HUD_DigitalSetWhite( r, g, b );

	// Fade both sprite pieces with the same overall visibility envelope.
	// Only the fill gets the flashlight-like brightness boost while sprinting.
	fillR = frameR = r;
	fillG = frameG = g;
	fillB = frameB = b;
	iFillAlpha = bSprinting ? 225 : MIN_ALPHA;
	iFrameAlpha = MIN_ALPHA;
	iFillAlpha = (int)( (float)iFillAlpha * g_flAuxHudVisibility + 0.5f );
	iFrameAlpha = (int)( (float)iFrameAlpha * g_flAuxHudVisibility + 0.5f );
	ScaleColors( fillR, fillG, fillB, iFillAlpha );
	ScaleColors( frameR, frameG, frameB, iFrameAlpha );

	AuxPower_GetPosition( &x, &y );
	AuxPower_GetLayout( x, y, &left, &top, &width, &height,
		&labelX, &labelY, &frameX, &frameY );

	if( g_bAuxPowerEditorActive )
		AuxPower_DrawGrid();

	if( g_hAuxHudSprite )
	{
		// Keep the fill's left edge fixed; the right edge retreats as power drains.
		iEmptyWidth = (int)( (float)( g_rcAuxHudFill.right - g_rcAuxHudFill.left ) *
			( 1.0f - flPower * 0.01f ) + 0.5f );
		if( iEmptyWidth < 0 )
			iEmptyWidth = 0;
		else if( iEmptyWidth > g_rcAuxHudFill.right - g_rcAuxHudFill.left )
			iEmptyWidth = g_rcAuxHudFill.right - g_rcAuxHudFill.left;

		rcFill = g_rcAuxHudFill;
		rcFill.right -= iEmptyWidth;
		if( rcFill.right > rcFill.left )
		{
			SPR_Set( g_hAuxHudSprite, fillR, fillG, fillB );
			// Center the fill inside the frame using the cropped source dimensions.
			// For the current 63x17 frame and 53x9 fill, this yields a 5x4 inset.
			int iFillOffsetX = ( ( g_rcAuxHudFrame.right - g_rcAuxHudFrame.left ) -
				( g_rcAuxHudFill.right - g_rcAuxHudFill.left ) ) / 2;
			int iFillOffsetY = ( ( g_rcAuxHudFrame.bottom - g_rcAuxHudFrame.top ) -
				( g_rcAuxHudFill.bottom - g_rcAuxHudFill.top ) ) / 2;
			// Keep additive blending; sprinting changes only the fill brightness.
			SPR_DrawAdditive( 0, frameX + iFillOffsetX, frameY + iFillOffsetY + 1, &rcFill );
		}

		// Draw the dimmer frame last so its outline stays crisp over the fill.
		SPR_Set( g_hAuxHudSprite, frameR, frameG, frameB );
		SPR_DrawAdditive( 0, frameX, frameY, &g_rcAuxHudFrame );
	}

	if( g_bAuxPowerEditorActive )
		AuxPower_DrawEditorOverlay( left, top, width, height );
}

// Xash3D input hooks call these while the debug editor owns the mouse.
extern "C" int DLLEXPORT HUD_AuxPowerEditorIsActive( void )
{
	return g_bAuxPowerEditorActive;
}

extern "C" void DLLEXPORT HUD_AuxPowerEditorMouseMove( float deltaX, float deltaY )
{
	int maxX, maxY;

	if( !g_bAuxPowerEditorActive )
		return;

	g_iAuxPowerCursorX += (int)( deltaX + ( deltaX >= 0.0f ? 0.5f : -0.5f ) );
	g_iAuxPowerCursorY += (int)( deltaY + ( deltaY >= 0.0f ? 0.5f : -0.5f ) );

	maxX = ScreenWidth - 1;
	maxY = ScreenHeight - 1;
	if( g_iAuxPowerCursorX < 0 ) g_iAuxPowerCursorX = 0;
	if( g_iAuxPowerCursorY < 0 ) g_iAuxPowerCursorY = 0;
	if( g_iAuxPowerCursorX > maxX ) g_iAuxPowerCursorX = maxX;
	if( g_iAuxPowerCursorY > maxY ) g_iAuxPowerCursorY = maxY;

	if( g_bAuxPowerDragging )
	{
		int anchorX, anchorY;
		int x, y;

		AuxPower_GetDefaultScreenPosition( &anchorX, &anchorY );
		x = g_iAuxPowerCursorX - g_iAuxPowerDragOffsetX - anchorX;
		y = g_iAuxPowerCursorY - g_iAuxPowerDragOffsetY - anchorY;
		AuxPower_SetPreviewPosition( x, y );
	}
}

extern "C" void DLLEXPORT HUD_AuxPowerEditorMouseButtons( int buttons )
{
	int left, top, width, height, labelX, labelY, frameX, frameY;
	int leftDown = ( buttons & 1 ) != 0;
	int wasLeftDown = ( g_iAuxPowerMouseButtons & 1 ) != 0;

	if( !g_bAuxPowerEditorActive )
		return;

	if( leftDown && !wasLeftDown )
	{
		AuxPower_GetLayout( g_iAuxPowerPreviewX, g_iAuxPowerPreviewY,
			&left, &top, &width, &height, &labelX, &labelY, &frameX, &frameY );
		if( g_iAuxPowerCursorX >= left && g_iAuxPowerCursorX <= left + width &&
			g_iAuxPowerCursorY >= top && g_iAuxPowerCursorY <= top + height )
		{
			g_bAuxPowerDragging = 1;
			g_iAuxPowerDragOffsetX = g_iAuxPowerCursorX - left;
			g_iAuxPowerDragOffsetY = g_iAuxPowerCursorY - top;
		}
	}
	else if( !leftDown && wasLeftDown )
		g_bAuxPowerDragging = 0;

	g_iAuxPowerMouseButtons = buttons;
}

extern "C" void DLLEXPORT HUD_AuxPowerEditorKeyEvent( int down, int keynum )
{
	int step;

	if( !g_bAuxPowerEditorActive )
		return;

	if( keynum == K_SHIFT )
	{
		g_bAuxPowerShiftDown = down;
		return;
	}
	if( !down )
		return;

	switch( keynum )
	{
	case K_ENTER:
	case K_KP_ENTER:
		AuxPower_CommitEditor();
		return;
	case K_ESCAPE:
		AuxPower_CancelEditor();
		return;
	case K_LEFTARROW:
	case K_RIGHTARROW:
	case K_UPARROW:
	case K_DOWNARROW:
		step = g_bAuxPowerShiftDown ? 1 : AuxPower_GetGrid();
		if( keynum == K_LEFTARROW )
			AuxPower_SetPreviewPosition( g_iAuxPowerPreviewX - step, g_iAuxPowerPreviewY, g_bAuxPowerShiftDown );
		else if( keynum == K_RIGHTARROW )
			AuxPower_SetPreviewPosition( g_iAuxPowerPreviewX + step, g_iAuxPowerPreviewY, g_bAuxPowerShiftDown );
		else if( keynum == K_UPARROW )
			AuxPower_SetPreviewPosition( g_iAuxPowerPreviewX, g_iAuxPowerPreviewY - step, g_bAuxPowerShiftDown );
		else
			AuxPower_SetPreviewPosition( g_iAuxPowerPreviewX, g_iAuxPowerPreviewY + step, g_bAuxPowerShiftDown );
		return;
	case '[':
		if( gEngfuncs.Cvar_SetValue )
			gEngfuncs.Cvar_SetValue( "hud_auxpower_grid", (float)( AuxPower_GetGrid() - 1 ) );
		return;
	case ']':
		if( gEngfuncs.Cvar_SetValue )
			gEngfuncs.Cvar_SetValue( "hud_auxpower_grid", (float)( AuxPower_GetGrid() + 1 ) );
		return;
	case 's':
		if( gEngfuncs.Cvar_SetValue )
			gEngfuncs.Cvar_SetValue( "hud_auxpower_snap",
				( CVAR_GET_FLOAT( "hud_auxpower_snap" ) != 0.0f ) ? 0.0f : 1.0f );
		return;
	case 'r':
		AuxPower_PrintReport();
		return;
	}
}

// Returns back a color from the Green <-> Yellow <-> Red ramp.
int CHudHealth::Draw( float flTime )
{
	VGuiHud_MigrateOffsets();

	int r, g, b;
	int a = 0, x, y;
	int HealthWidth;

	if( ( gHUD.m_iHideHUDDisplay & ( HIDEHUD_HEALTH | HIDEHUD_ALL ) ) || gEngfuncs.IsSpectateOnly() )
	{
		HUD_VGuiHealthSetVisible( 0 );
		return 1;
	}

	if( !m_hSprite )
		m_hSprite = LoadSprite( PAIN_NAME );

	// Keep the original fade path for the optional VGUI HUD. The sprite HUD
	// has its own short, independently-tuned digital-display flash.
	if( m_fFade )
	{
		m_fFade -= ( (float)gHUD.m_flTimeDelta * 20.0f );
		if( m_fFade <= 0 )
		{
			a = MIN_ALPHA;
			m_fFade = 0;
		}

		a = MIN_ALPHA + ( m_fFade / FADE_TIME ) * 128;
	}
	else
		a = MIN_ALPHA;

	if( m_iHealth <= HUD_DIGITAL_HEALTH_WARNING_THRESHOLD )
		a = 255;

	GetPainColor( r, g, b );
	ScaleColors( r, g, b, a );

	const int digitalAlpha = HUD_DigitalGetFlashAlpha(
		m_flDigitalFlashRemaining, (float)gHUD.m_flTimeDelta );

	// Only draw health if we have the suit.
	if( ( (unsigned int)gHUD.m_iWeaponBits & ( 1u << WEAPON_SUIT ) ) != 0 )
	{
		HealthWidth = gHUD.GetSpriteRect( gHUD.m_HUD_number_0 ).right -
			gHUD.GetSpriteRect( gHUD.m_HUD_number_0 ).left;
		int CrossWidth = gHUD.GetSpriteRect( m_HUD_cross ).right -
			gHUD.GetSpriteRect( m_HUD_cross ).left;

		y = ScreenHeight - gHUD.m_iFontHeight - gHUD.m_iFontHeight / 2;
		const int vguiX = CrossWidth + HealthWidth / 2;

		// Keep the optional VGUI HUD on its original colour/fade path and anchor.
		if( CVAR_GET_FLOAT( "hud_vgui" ) != 0.0f &&
			HUD_VGuiHealthUpdate( m_iHealth, r, g, b, vguiX, y + gHUD.m_iHudNumbersYOffset ) )
		{
			// VGUI owns the health number while the option is enabled.
		}
		else
		{
			HUD_VGuiHealthSetVisible( 0 );

			int displayR, displayG, displayB;
			GetPainColor( displayR, displayG, displayB );

			// Low health stays solid red instead of fading into the background.
			int displayAlpha = digitalAlpha;
			if( m_iHealth <= HUD_DIGITAL_HEALTH_WARNING_THRESHOLD )
			{
				HUD_DigitalSetRed( displayR, displayG, displayB );
				displayAlpha = HUD_DIGITAL_FLASH_ALPHA;

				if( m_iHealth <= HUD_DIGITAL_LOW_HEALTH_THRESHOLD )
					m_flDigitalFlashRemaining = 0.0f;
			}

			// Match the reference sprite layout: the cross sits directly above
			// the left edge of the three digit slots, not beside the number.
			x = CrossWidth / 2;

			int crossR = displayR;
			int crossG = displayG;
			int crossB = displayB;
			HUD_DigitalScaleColor( crossR, crossG, crossB, displayAlpha );

			SPR_Set( gHUD.GetSprite( m_HUD_cross ), crossR, crossG, crossB );
			SPR_DrawAdditive( 0, x, y - 10, &gHUD.GetSpriteRect( m_HUD_cross ) );

			HUD_DigitalDrawNumber( x, y + gHUD.m_iHudNumbersYOffset,
				m_iHealth, displayR, displayG, displayB, displayAlpha,
				m_HUD_DigitsBG1, m_HUD_DigitsBG2 );
		}

		// Use the post-prediction local state, which contains the
		// movement DLL's final fuser4 value for this user command.
		// The established AUX POWER sprite meter is intentionally unchanged.
		float flAuxPower = ( g_flAuxPowerPostRun >= 0.0f ) ?
			g_flAuxPowerPostRun : g_flAuxPower;
		DrawAuxPowerMeter( flAuxPower );
	}
	else
	{
		HUD_VGuiHealthSetVisible( 0 );
	}

	DrawDamage( flTime );
	return DrawPain( flTime );
}

void CHudHealth::CalcDamageDirection( vec3_t vecFrom )
{
	vec3_t forward, right, up;
	float side, front;
	vec3_t vecOrigin, vecAngles;

	if( !vecFrom[0] && !vecFrom[1] && !vecFrom[2] )
	{
		m_fAttackFront = m_fAttackRear = m_fAttackRight = m_fAttackLeft = 0;
		return;
	}

	memcpy( vecOrigin, gHUD.m_vecOrigin, sizeof(vec3_t) );
	memcpy( vecAngles, gHUD.m_vecAngles, sizeof(vec3_t) );

	VectorSubtract( vecFrom, vecOrigin, vecFrom );

	float flDistToTarget = vecFrom.Length();

	vecFrom = vecFrom.Normalize();
	AngleVectors( vecAngles, forward, right, up );

	front = DotProduct( vecFrom, right );
	side = DotProduct( vecFrom, forward );

	if( flDistToTarget <= 50 )
	{
		m_fAttackFront = m_fAttackRear = m_fAttackRight = m_fAttackLeft = 1;
	}
	else 
	{
		if( side > 0.0f )
		{
			if( side > 0.3f )
				m_fAttackFront = Q_max( m_fAttackFront, side );
		}
		else
		{
			float f = fabs( side );
			if( f > 0.3f )
				m_fAttackRear = Q_max( m_fAttackRear, f );
		}

		if( front > 0.0f )
		{
			if( front > 0.3f )
				m_fAttackRight = Q_max( m_fAttackRight, front );
		}
		else
		{
			float f = fabs( front );
			if( f > 0.3f )
				m_fAttackLeft = Q_max( m_fAttackLeft, f );
		}
	}
}

int CHudHealth::DrawPain( float flTime )
{
	if( !( m_fAttackFront || m_fAttackRear || m_fAttackLeft || m_fAttackRight) )
		return 1;

	int r, g, b;
	int x, y, a, shade;

	// TODO:  get the shift value of the health
	a = 255;	// max brightness until then

	float fFade = gHUD.m_flTimeDelta * 2;

	// SPR_Draw top
	if( m_fAttackFront > 0.4f )
	{
		GetPainColor( r, g, b );
		shade = a * Q_max( m_fAttackFront, 0.5f );
		ScaleColors( r, g, b, shade );
		SPR_Set( m_hSprite, r, g, b );

		x = ScreenWidth / 2 - SPR_Width( m_hSprite, 0 ) / 2;
		y = ScreenHeight / 2 - SPR_Height( m_hSprite, 0 ) * 3;
		SPR_DrawAdditive( 0, x, y, NULL );
		m_fAttackFront = Q_max( 0, m_fAttackFront - fFade );
	} else
		m_fAttackFront = 0;

	if( m_fAttackRight > 0.4f )
	{
		GetPainColor( r, g, b );
		shade = a * Q_max( m_fAttackRight, 0.5f );
		ScaleColors( r, g, b, shade );
		SPR_Set( m_hSprite, r, g, b );

		x = ScreenWidth / 2 + SPR_Width( m_hSprite, 1 ) * 2;
		y = ScreenHeight / 2 - SPR_Height( m_hSprite,1 ) / 2;
		SPR_DrawAdditive( 1, x, y, NULL );
		m_fAttackRight = Q_max( 0, m_fAttackRight - fFade );
	}
	else
		m_fAttackRight = 0;

	if( m_fAttackRear > 0.4f )
	{
		GetPainColor( r, g, b );
		shade = a * Q_max( m_fAttackRear, 0.5f );
		ScaleColors( r, g, b, shade );
		SPR_Set( m_hSprite, r, g, b );

		x = ScreenWidth / 2 - SPR_Width( m_hSprite, 2 ) / 2;
		y = ScreenHeight / 2 + SPR_Height( m_hSprite, 2 ) * 2;
		SPR_DrawAdditive( 2, x, y, NULL );
		m_fAttackRear = Q_max( 0, m_fAttackRear - fFade );
	}
	else
		m_fAttackRear = 0;

	if( m_fAttackLeft > 0.4f )
	{
		GetPainColor( r, g, b );
		shade = a * Q_max( m_fAttackLeft, 0.5f );
		ScaleColors( r, g, b, shade );
		SPR_Set( m_hSprite, r, g, b );

		x = ScreenWidth / 2 - SPR_Width( m_hSprite, 3 ) * 3;
		y = ScreenHeight / 2 - SPR_Height( m_hSprite,3 ) / 2;
		SPR_DrawAdditive( 3, x, y, NULL );

		m_fAttackLeft = Q_max( 0, m_fAttackLeft - fFade );
	} else
		m_fAttackLeft = 0;

	return 1;
}

int CHudHealth::DrawDamage( float flTime )
{
	int i, r, g, b, a;
	DAMAGE_IMAGE *pdmg;

	if( !m_bitsDamage )
		return 1;

	HUD_DigitalSetWhite( r, g, b );

	a = (int)( fabs( sin( flTime * 2.0f ) ) * 256.0f );

	ScaleColors( r, g, b, a );

	// check for bits that should be expired
	for( i = 0; i < NUM_DMG_TYPES; i++ )
	{
		if( m_bitsDamage & giDmgFlags[i] )
		{
			pdmg = &m_dmg[i];

			// Draw all the items
			SPR_Set( gHUD.GetSprite( m_HUD_dmg_bio + i ), r, g, b );
			SPR_DrawAdditive( 0, pdmg->x, pdmg->y, &gHUD.GetSpriteRect( m_HUD_dmg_bio + i ) );

			pdmg->fExpire = Q_min( flTime + DMG_IMAGE_LIFE, pdmg->fExpire );

			if( pdmg->fExpire <= flTime		// when the time has expired
				&& a < 40 )						// and the flash is at the low point of the cycle
			{
				pdmg->fExpire = 0;

				int y = pdmg->y;
				pdmg->x = pdmg->y = 0;

				// move everyone above down
				for( int j = 0; j < NUM_DMG_TYPES; j++ )
				{
					pdmg = &m_dmg[j];
					if( ( pdmg->y ) && ( pdmg->y < y ) )
						pdmg->y += giDmgHeight;

				}

				m_bitsDamage &= ~giDmgFlags[i];  // clear the bits
			}
		}
	}

	return 1;
}

void CHudHealth::UpdateTiles( float flTime, long bitsDamage )
{	
	DAMAGE_IMAGE *pdmg;

	// Which types are new?
	long bitsOn = ~m_bitsDamage & bitsDamage;

	for( int i = 0; i < NUM_DMG_TYPES; i++ )
	{
		pdmg = &m_dmg[i];

		// Is this one already on?
		if( m_bitsDamage & giDmgFlags[i] )
		{
			pdmg->fExpire = flTime + DMG_IMAGE_LIFE; // extend the duration
			if( !pdmg->fBaseline )
				pdmg->fBaseline = flTime;
		}

		// Are we just turning it on?
		if( bitsOn & giDmgFlags[i] )
		{
			// put this one at the bottom
			pdmg->x = giDmgWidth / 8;
			pdmg->y = ScreenHeight - giDmgHeight * 2;
			pdmg->fExpire=flTime + DMG_IMAGE_LIFE;

			// move everyone else up
			for( int j = 0; j < NUM_DMG_TYPES; j++ )
			{
				if( j == i )
					continue;

				pdmg = &m_dmg[j];
				if( pdmg->y )
					pdmg->y -= giDmgHeight;
			}
			// pdmg = &m_dmg[i];
		}
	}

	// damage bits are only turned on here;  they are turned off when the draw time has expired (in DrawDamage())
	m_bitsDamage |= bitsDamage;
}
