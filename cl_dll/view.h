//========= Copyright (c) 1996-2002, Valve LLC, All rights reserved. ============
//
// Purpose: 
//
// $NoKeywords: $
//=============================================================================

#if !defined ( VIEWH )
#define VIEWH 
#pragma once

#if !defined(M_PI)
#define M_PI		3.14159265358979323846  // matches value in gcc v2 math.h
#endif

#if !defined(M_PI_F)
#define M_PI_F		(float)M_PI
#endif

void V_Init( void );

// Apply accumulated cosmetic recoil to the first-person viewmodel.
// Angles are degrees; translations are GoldSrc world units.
void V_ApplyWeaponRecoil( float pitch, float yaw, float roll,
	float back, float side, float up, float snapback );
void V_StartPitchDrift( void );
void V_StopPitchDrift( void );
#endif // !VIEWH
