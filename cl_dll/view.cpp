//========= Copyright (c) 1996-2002, Valve LLC, All rights reserved. ============
//
// Purpose: 
//
// $NoKeywords: $
//=============================================================================

// view/refresh setup functions

#include "hud.h"
#include "parsemsg.h"
#include "cl_util.h"
#include "cvardef.h"
#include "usercmd.h"
#include "const.h"

extern int g_iAuxFlagsPost;

#include "entity_state.h"
#include "cl_entity.h"
#include "ref_params.h"
#include "in_defs.h" // PITCH YAW ROLL
#include "pm_movevars.h"
#include "pm_shared.h"
#include "pm_defs.h"
#include "event_api.h"
#include "pmtrace.h"
#include "screenfade.h"
#include "shake.h"
#include "hltv.h"
#include "view.h"

// Spectator Mode
extern "C" 
{
	float vecNewViewAngles[3];
	int iHasNewViewAngles;
	float vecNewViewOrigin[3];
	int iHasNewViewOrigin;
	int iIsSpectator;
}

extern "C" 
{
	int CL_IsThirdPerson( void );
	void CL_CameraOffset( float *ofs );

	void DLLEXPORT V_CalcRefdef( struct ref_params_s *pparams );

	void PM_ParticleLine( float *start, float *end, int pcolor, float life, float vert );
	int PM_GetVisEntInfo( int ent );
	int PM_GetPhysEntInfo( int ent );
	void InterpolateAngles( float * start, float * end, float * output, float frac );
	void NormalizeAngles( float * angles );
	float Distance( const float * v1, const float * v2 );
	float AngleBetweenVectors(  const float * v1,  const float * v2 );

	float vJumpOrigin[3];
	float vJumpAngles[3];
}

void VectorAngles( const float *forward, float *angles );

#include "r_studioint.h"
#include "com_model.h"

extern engine_studio_api_t IEngineStudio;

extern "C" float IN_FreeAimGetYaw( void );
extern "C" float IN_FreeAimGetPitch( void );
extern "C" float IN_FreeAimGetBlend( void );


/*
The view is allowed to move slightly from it's true position for bobbing,
but if it exceeds 8 pixels linear distance (spherical, not box), the list of
entities sent from the server may not include everything in the pvs, especially
when crossing a water boudnary.
*/

extern cvar_t	*cl_forwardspeed;
extern cvar_t	*chase_active;
extern cvar_t	*scr_ofsx, *scr_ofsy, *scr_ofsz;
extern cvar_t	*cl_vsmoothing;
extern cvar_t	*cl_viewbob;
extern Vector   dead_viewangles;

#define	CAM_MODE_RELAX		1
#define CAM_MODE_FOCUS		2

vec3_t v_origin, v_angles, v_cl_angles, v_sim_org, v_lastAngles;
float v_frametime, v_lastDistance;	
float v_cameraRelaxAngle = 5.0f;
float v_cameraFocusAngle = 35.0f;
int v_cameraMode = CAM_MODE_FOCUS;
qboolean v_resetCamera = 1;

vec3_t v_client_aimangles;

// Accumulated first-person weapon recoil. Kept separate from shared PMove
// punch feedback used for damage and movement impacts.
static vec3_t g_vecWeaponRecoilTargetAngles = { 0.0f, 0.0f, 0.0f };
static vec3_t g_vecWeaponRecoilCurrentAngles = { 0.0f, 0.0f, 0.0f };
static vec3_t g_vecWeaponRecoilTargetOffset = { 0.0f, 0.0f, 0.0f };
static vec3_t g_vecWeaponRecoilCurrentOffset = { 0.0f, 0.0f, 0.0f };
static float g_flWeaponRecoilSnapback = 8.0f;
static cvar_t *cl_weapon_recoil;
static cvar_t *cl_weapon_recoil_scale;
static cvar_t *cl_weapon_recoil_follow;
static cvar_t *cl_weapon_recoil_debug;
static cvar_t *cl_weapon_recoil_test;

static void V_ApplyWeaponRecoilToViewModel( struct ref_params_s *pparams, cl_entity_t *view );

cvar_t	*scr_ofsx;
cvar_t	*scr_ofsy;
cvar_t	*scr_ofsz;

cvar_t	*v_centermove;
cvar_t	*v_centerspeed;

cvar_t	*cl_waterdist;
cvar_t	*cl_chasedist;

// Viewmodel bob and lag controls.

static cvar_t *cl_viewmodel_bob;
static cvar_t *cl_viewmodel_lag;

// Independent first-person camera movement controls.
static cvar_t *cl_camera_bob;
static cvar_t *cl_camera_bob_scale;
static cvar_t *cl_camera_bob_roll;

static float g_flCameraInjurySeverity = 0.0f;
static float g_flCameraInjurySeveritySmoothed = 0.0f;
static float g_flCameraBloodLoss = 0.0f;
static float g_flCameraBloodLossSmoothed = 0.0f;
static float g_flTemporalFeedbackTimer = 0.0f;
static float g_flTemporalFeedbackStrength = 0.0f;
static float g_flTemporalFeedbackCrouchState = 0.0f;


// These cvars are not registered (so users can't cheat), so set the ->value field directly
// Register these cvars in V_Init() if needed for easy tweaking
cvar_t	v_iyaw_cycle		= {"v_iyaw_cycle", "2", 0, 2};
cvar_t	v_iroll_cycle		= {"v_iroll_cycle", "0.5", 0, 0.5};
cvar_t	v_ipitch_cycle		= {"v_ipitch_cycle", "1", 0, 1};
cvar_t	v_iyaw_level		= {"v_iyaw_level", "0.3", 0, 0.3};
cvar_t	v_iroll_level		= {"v_iroll_level", "0.1", 0, 0.1};
cvar_t	v_ipitch_level		= {"v_ipitch_level", "0.3", 0, 0.3};

float	v_idlescale;  // used by TFC for concussion grenade effect

//=============================================================================
/*
void V_NormalizeAngles( float *angles )
{
	int i;

	// Normalize angles
	for( i = 0; i < 3; i++ )
	{
		if( angles[i] > 180.0f )
		{
			angles[i] -= 360.0f;
		}
		else if( angles[i] < -180.0f )
		{
			angles[i] += 360.0f;
		}
	}
}

===================
V_InterpolateAngles

Interpolate Euler angles.
FIXME:  Use Quaternions to avoid discontinuities
Frac is 0.0 to 1.0 ( i.e., should probably be clamped, but doesn't have to be )
===================

void V_InterpolateAngles( float *start, float *end, float *output, float frac )
{
	int i;
	float ang1, ang2;
	float d;

	V_NormalizeAngles( start );
	V_NormalizeAngles( end );

	for( i = 0 ; i < 3 ; i++ )
	{
		ang1 = start[i];
		ang2 = end[i];

		d = ang2 - ang1;
		if( d > 180.0f )
		{
			d -= 360.0f;
		}
		else if( d < -180.0f )
		{
			d += 360.0f;
		}

		output[i] = ang1 + d * frac;
	}

	V_NormalizeAngles( output );
} */


/*
=============================================================================

FIRST-PERSON VIEWMODEL BOB AND LAG

Reference behavior:
  combat weapon viewmodel bob calculation
  combat weapon viewmodel bob application
  viewmodel lag calculation

The bob cycle, full 3D speed scaling, local-axis rotations, and
directional viewmodel lag are retained. GoldSrc supplies
predicted velocity and time through ref_params_s. GoldSrc has no gravity-
relative player-up vector, so the vertical bob translation remains world-Z.

=============================================================================
*/
#define VIEWMODEL_BOB_CYCLE_MAX	0.45f
#define VIEWMODEL_BOB_UP			0.5f
#define VIEWMODEL_LAG	1.5f

// Rotate a direction vector around a normalized local axis. This mirrors
// Local-axis rotation without requiring
// Source's VMatrix class in the GoldSrc client DLL.
static void V_RotateVectorAroundAxis( const vec3_t input, const vec3_t axis, float degrees, vec3_t output )
{
	float radians = degrees * ( M_PI_F / 180.0f );
	float cosine = cos( radians );
	float sine = sin( radians );
	float axisDot = DotProduct( axis, input );
	vec3_t cross;

	cross[0] = axis[1] * input[2] - axis[2] * input[1];
	cross[1] = axis[2] * input[0] - axis[0] * input[2];
	cross[2] = axis[0] * input[1] - axis[1] * input[0];

	output[0] = input[0] * cosine + cross[0] * sine + axis[0] * axisDot * ( 1.0f - cosine );
	output[1] = input[1] * cosine + cross[1] * sine + axis[1] * axisDot * ( 1.0f - cosine );
	output[2] = input[2] * cosine + cross[2] * sine + axis[2] * axisDot * ( 1.0f - cosine );
}

// The three-argument VectorAngles(forward, pseudoup, angles) is not
// available in GoldSrc. This is the same Source mathlib conversion, adapted
// to GoldSrc's float-array vectors so the the reference implementation local-axis rotation keeps
// its resulting roll instead of discarding it.
static void V_VectorAnglesWithUp( const vec3_t forward, const vec3_t pseudoup, vec3_t angles )
{
	vec3_t left;
	float leftLength;
	float xyDist;
	float upZ;

	left[0] = pseudoup[1] * forward[2] - pseudoup[2] * forward[1];
	left[1] = pseudoup[2] * forward[0] - pseudoup[0] * forward[2];
	left[2] = pseudoup[0] * forward[1] - pseudoup[1] * forward[0];

	leftLength = VectorNormalize( left );
	if( leftLength <= 0.000001f )
	{
		// Degenerate forward/up pair: fall back to the engine's ordinary
		// forward-only conversion rather than generating NaN angles.
		VectorAngles( forward, angles );
		return;
	}

	xyDist = sqrt( forward[0] * forward[0] + forward[1] * forward[1] );
	if( xyDist > 0.001f )
	{
		angles[1] = atan2( forward[1], forward[0] ) * ( 180.0f / M_PI_F );
		angles[0] = atan2( -forward[2], xyDist ) * ( 180.0f / M_PI_F );

		upZ = ( left[1] * forward[0] ) - ( left[0] * forward[1] );
		angles[2] = atan2( left[2], upZ ) * ( 180.0f / M_PI_F );
	}
	else
	{
		angles[1] = atan2( -left[0], left[1] ) * ( 180.0f / M_PI_F );
		angles[0] = atan2( -forward[2], xyDist ) * ( 180.0f / M_PI_F );
		angles[2] = 0.0f;
	}
}

static void V_ApplyViewModelBobAndLag( struct ref_params_s *pparams, cl_entity_t *view )
{
	static double bobtime;
	static float lastbobtime;
	static float verticalBob;
	static float lateralBob;
	static vec3_t lastFacing = { 0.0f, 0.0f, 0.0f };
	static int lastModelIndex = -1;
	static model_t *lastViewModel = NULL;
	static float lastViewTime = -1.0f;
	static int haveLastFacing = 0;

	float speed = 0.0f;
	float maxSpeed;
	float bobOffset;
	float bobScale;
	float lagScale;
	float viewVerticalBob;
	float viewLateralBob;
	float cycle;
	float flDiff;
	float flSpeed;
	float rollAngle;
	float pitchAngle;
	float yawAngle;
	vec3_t forward, right, up;
	vec3_t rotationAxis;
	vec3_t rotated;
	vec3_t difference, negativeDifference;

	if( !pparams )
	{
		haveLastFacing = 0;
		lastModelIndex = -1;
		lastViewModel = NULL;
		return;
	}

	// Player camera bob must not depend on whether a weapon model is present.
	if( !view || !view->model )
	{
		haveLastFacing = 0;
		lastModelIndex = -1;
		lastViewModel = NULL;
	}

	// The viewmodel bob uses the full 3D player velocity and normalizes bob phase against
	// the active movement max speed, rather than a fixed 320-unit 2D speed.
	maxSpeed = ( pparams->movevars && pparams->movevars->maxspeed > 0.0f ) ?
		pparams->movevars->maxspeed : 320.0f;
	if( pparams->time < lastbobtime )
	{
		bobtime = 0.0;
		lastbobtime = pparams->time;
		verticalBob = lateralBob = 0.0f;
	}
	if( pparams->frametime != 0.0f )
	{
		speed = Length( pparams->simvel );
		speed = Q_min( speed, maxSpeed );
		bobOffset = speed / maxSpeed;

		bobtime += ( pparams->time - lastbobtime ) * bobOffset;
		lastbobtime = pparams->time;

		// The bob cycle uses a 0.45-second period and half-cycle bob-up.
		cycle = bobtime - (int)( bobtime / VIEWMODEL_BOB_CYCLE_MAX ) * VIEWMODEL_BOB_CYCLE_MAX;
		cycle /= VIEWMODEL_BOB_CYCLE_MAX;
		if( cycle < VIEWMODEL_BOB_UP )
			cycle = M_PI_F * cycle / VIEWMODEL_BOB_UP;
		else
			cycle = M_PI_F + M_PI_F * ( cycle - VIEWMODEL_BOB_UP ) / ( 1.0f - VIEWMODEL_BOB_UP );

		verticalBob = speed * 0.005f;
		verticalBob = verticalBob * 0.3f + verticalBob * 0.7f * sin( cycle );
		verticalBob = Q_min( verticalBob, 4.0f );
		verticalBob = Q_max( verticalBob, -7.0f );

		// Lateral bob has a cycle twice as long as the vertical cycle.
		cycle = bobtime - (int)( bobtime / VIEWMODEL_BOB_CYCLE_MAX * 2 ) *
			VIEWMODEL_BOB_CYCLE_MAX * 2;
		cycle /= VIEWMODEL_BOB_CYCLE_MAX * 2;
		if( cycle < VIEWMODEL_BOB_UP )
			cycle = M_PI_F * cycle / VIEWMODEL_BOB_UP;
		else
			cycle = M_PI_F + M_PI_F * ( cycle - VIEWMODEL_BOB_UP ) / ( 1.0f - VIEWMODEL_BOB_UP );

		lateralBob = speed * 0.005f;
		lateralBob = lateralBob * 0.3f + lateralBob * 0.7f * sin( cycle );
		lateralBob = Q_min( lateralBob, 4.0f );
		lateralBob = Q_max( lateralBob, -7.0f );
	}


	// Continue with the existing viewmodel bob and lag when a weapon
	// model is available. Camera stride bob above remains independent.
	if( !view || !view->model )
		return;

	// Keep the existing tuning cvars for user-config compatibility. 1.0 is
	// the unscaled viewmodel bob and lag behavior.
	bobScale = cl_viewmodel_bob ? Q_max( 0.0f, cl_viewmodel_bob->value ) : 1.0f;
	viewVerticalBob = verticalBob * bobScale;
	viewLateralBob = lateralBob * bobScale;

	// the weapon viewmodel bob translation. GoldSrc has no
	// gravity-relative player-up vector, so vertical translation stays world-Z.
	AngleVectors( view->angles, forward, right, up );
	VectorMA( view->origin, viewVerticalBob * 0.1f, forward, view->origin );
	view->origin[2] += viewVerticalBob * 0.1f;
	VectorMA( view->origin, viewLateralBob * 0.8f, right, view->origin );

	// Apply the ordered local-axis rotations rather than adding
	// Euler offsets directly to the world pitch, yaw, and roll components.
	rotationAxis[0] = right[1] * up[2] - right[2] * up[1];
	rotationAxis[1] = right[2] * up[0] - right[0] * up[2];
	rotationAxis[2] = right[0] * up[1] - right[1] * up[0];
	VectorNormalize( rotationAxis );

	rollAngle = viewVerticalBob * 0.5f;
	pitchAngle = -viewVerticalBob * 0.4f;
	yawAngle = -viewLateralBob * 0.3f;

	V_RotateVectorAroundAxis( up, rotationAxis, rollAngle, rotated );
	VectorCopy( rotated, up );
	V_RotateVectorAroundAxis( forward, rotationAxis, rollAngle, rotated );
	VectorCopy( rotated, forward );
	V_RotateVectorAroundAxis( right, rotationAxis, rollAngle, rotated );
	VectorCopy( rotated, right );

	V_RotateVectorAroundAxis( up, right, pitchAngle, rotated );
	VectorCopy( rotated, up );
	V_RotateVectorAroundAxis( forward, right, pitchAngle, rotated );
	VectorCopy( rotated, forward );

	V_RotateVectorAroundAxis( forward, up, yawAngle, rotated );
	VectorCopy( rotated, forward );
	V_VectorAnglesWithUp( forward, up, view->angles );

	// Directional lag avoids pitch-dependent positional correction because
	// transitions can create abrupt pitch changes. Keep directional lag.
	AngleVectors( view->angles, forward, NULL, NULL );
	if( !haveLastFacing || lastModelIndex != view->curstate.modelindex ||
		lastViewModel != view->model || pparams->time < lastViewTime )
	{
		VectorCopy( forward, lastFacing );
		lastModelIndex = view->curstate.modelindex;
		lastViewModel = view->model;
		lastViewTime = pparams->time;
		haveLastFacing = 1;
	}
	else if( pparams->frametime != 0.0f )
	{
		VectorSubtract( forward, lastFacing, difference );
		flSpeed = 5.0f;
		flDiff = Length( difference );
		if( flDiff > VIEWMODEL_LAG && VIEWMODEL_LAG > 0.0f )
			flSpeed *= flDiff / VIEWMODEL_LAG;

		VectorMA( lastFacing, flSpeed * pparams->frametime, difference, lastFacing );
		VectorNormalize( lastFacing );
		VectorScale( difference, -1.0f, negativeDifference );
		lagScale = cl_viewmodel_lag ? Q_max( 0.0f, cl_viewmodel_lag->value ) : 1.0f;
		VectorMA( view->origin, 5.0f * lagScale, negativeDifference, view->origin );
		lastViewTime = pparams->time;
	}
}


/*
===============
V_CalcRoll
Used by view and sv_user
===============
*/
// First-person camera gait only. Viewmodel movement is handled separately.
static int V_MsgFunc_InjuryState( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	g_flCameraInjurySeverity = (float)(unsigned char)READ_BYTE() *
		( 3.0f / 255.0f );
	return 1;
}

static int V_MsgFunc_BloodLossState( const char *pszName, int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );
	g_flCameraBloodLoss = (float)(unsigned char)READ_BYTE() *
		( 100.0f / 255.0f );
	return 1;
}

static void V_ApplyBloodLossEffects( struct ref_params_s *pparams )
{
	static float lastTime = -1.0f;
	float frametime;
	float bloodLoss;
	float cameraDrop;

	if( !pparams )
		return;

	if( pparams->health <= 0 || pparams->spectator ||
		pparams->intermission || CL_IsThirdPerson() ||
		pparams->viewentity > pparams->maxclients )
	{
		g_flCameraBloodLossSmoothed = 0.0f;
		lastTime = pparams->time;
		return;
	}

	if( pparams->frametime <= 0.0f )
		return;

	frametime = Q_min( pparams->frametime, 0.05f );

	if( lastTime < 0.0f || pparams->time < lastTime ||
		( pparams->time - lastTime ) > 1.0f )
	{
		g_flCameraBloodLossSmoothed =
			Q_min( 100.0f, Q_max( 0.0f, g_flCameraBloodLoss ) );
	}
	else
	{
		g_flCameraBloodLossSmoothed +=
			( Q_min( 100.0f, Q_max( 0.0f, g_flCameraBloodLoss ) ) -
				g_flCameraBloodLossSmoothed ) *
			Q_min( 1.0f, frametime * 1.8f );
	}

	lastTime = pparams->time;
	bloodLoss = Q_min( 100.0f,
		Q_max( 0.0f, g_flCameraBloodLossSmoothed ) );

	// Lower the viewpoint at substantial blood loss.
	cameraDrop = Q_min( 1.0f, Q_max( 0.0f,
		( bloodLoss - 60.0f ) / 40.0f )) * 8.0f;

	pparams->vieworg[2] -= cameraDrop;


}

static void V_UpdateTemporalFeedback( struct ref_params_s *pparams )
{
        static float lastTime = -1.0f;
        float frameScale;
        float bloodLoss;
        float targetCrouch;
        float pulse;
        float sustainedBlur;

        if( !pparams )
                return;

        if( pparams->health <= 0 || pparams->spectator ||
                pparams->intermission || CL_IsThirdPerson() ||
                pparams->viewentity > pparams->maxclients )
        {
                g_flTemporalFeedbackTimer = 0.0f;
                g_flTemporalFeedbackStrength = 0.0f;
                g_flTemporalFeedbackCrouchState = 0.0f;
                lastTime = pparams->time;

                if( gEngfuncs.Cvar_SetValue )
                        gEngfuncs.Cvar_SetValue( "r_temporal_feedback", 0.0f );
                return;
        }

        if( pparams->frametime <= 0.0f )
                return;

        frameScale = pparams->frametime * 70.0f;
        bloodLoss = Q_min( 100.0f,
                Q_max( 0.0f, g_flCameraBloodLoss ) );

        if( lastTime < 0.0f || pparams->time < lastTime ||
                ( pparams->time - lastTime ) > 1.0f )
        {
                g_flTemporalFeedbackTimer = 0.0f;
                g_flTemporalFeedbackStrength = 0.0f;
                g_flTemporalFeedbackCrouchState = 0.0f;
        }

        lastTime = pparams->time;

        // Substantial blood loss forces a lowered stance. Otherwise,
        // use the actual eye height to approximate the player's crouch state.
        targetCrouch = ( bloodLoss > 60.0f ||
                pparams->viewheight[2] < 20.0f ) ? 1.0f : 0.0f;

        g_flTemporalFeedbackCrouchState +=
                ( targetCrouch - g_flTemporalFeedbackCrouchState ) *
                Q_min( 1.0f, frameScale / 10.0f );

        // Original MovePlayer() only raises BlurTimer while Injuries > 1.
        if( g_flCameraInjurySeverity > 1.0f )
        {
                pulse = sin( pparams->time * ( 10.0f * M_PI_F / 180.0f ) ) *
                        bloodLoss * 30.0f;
                sustainedBlur = bloodLoss * 2.0f *
                        ( 2.0f - g_flTemporalFeedbackCrouchState );

                g_flTemporalFeedbackTimer = Q_max( g_flTemporalFeedbackTimer,
                        Q_max( pulse, sustainedBlur ) );
        }

        // CurveValue(0, BlurVolume, 20), followed by the timer contribution.
        g_flTemporalFeedbackStrength +=
                -g_flTemporalFeedbackStrength * Q_min( 1.0f, frameScale / 20.0f );

        g_flTemporalFeedbackStrength = Q_min( 0.95f,
                Q_max( 0.0f, g_flTemporalFeedbackStrength ) );

        if( g_flTemporalFeedbackTimer > 0.0f )
        {
                g_flTemporalFeedbackStrength = Q_max( g_flTemporalFeedbackStrength,
                        Q_min( 0.95f, g_flTemporalFeedbackTimer / 1000.0f ) );

                g_flTemporalFeedbackTimer = Q_max( 0.0f,
                        g_flTemporalFeedbackTimer - frameScale );
        }

        if( gEngfuncs.Cvar_SetValue )
                gEngfuncs.Cvar_SetValue(
                        "r_temporal_feedback", g_flTemporalFeedbackStrength );
}

static void V_ApplyCameraBob( struct ref_params_s *pparams )
{
	static float phase = 0.0f;
	static float rollPhase = 0.0f;
	static float intensity = 0.0f;
	static float lastTime = -1.0f;
	static float airTime = 0.0f;
	static float lastVerticalSpeed = 0.0f;
	static float landingTime = 1.0f;
	static float landingStrength = 0.0f;
	static qboolean wasOnGround = false;

	float frametime;
	float speed;
	float maxSpeed;
	float speedFraction;
	float targetIntensity;
	float crouchScale;
	float bobScale;
	float rollScale;
	float cycleRate;
	float amplitude;
	float verticalBob;
	float lateralBob;
	float landingBob;
	float rollOffset;
	float sprintScale;
	float approach;
	vec3_t forward, right, up;
	vec3_t bobOffset;

	if( !pparams )
		return;

	// These views are not the local first-person player camera.
	if( !cl_camera_bob || cl_camera_bob->value <= 0.0f ||
		pparams->health <= 0 || pparams->spectator || pparams->intermission ||
		CL_IsThirdPerson() || pparams->viewentity > pparams->maxclients )
	{
		intensity = 0.0f;
		rollPhase = 0.0f;
		airTime = 0.0f;
		landingTime = 1.0f;
		landingStrength = 0.0f;
		wasOnGround = ( pparams->onground != 0 );
		lastVerticalSpeed = 0.0f;
		lastTime = pparams->time;
		return;
	}

	if( pparams->frametime <= 0.0f )
		return;

	// Reset the gait after a map/time reset or a long pause in view updates.
	if( lastTime < 0.0f || pparams->time < lastTime ||
		( pparams->time - lastTime ) > 1.0f )
	{
		phase = 0.0f;
		intensity = 0.0f;
		rollPhase = 0.0f;
		airTime = 0.0f;
		landingTime = 1.0f;
		landingStrength = 0.0f;
		wasOnGround = ( pparams->onground != 0 );
		lastVerticalSpeed = 0.0f;
	}

	lastTime = pparams->time;
	frametime = Q_min( pparams->frametime, 0.05f );
	g_flCameraInjurySeveritySmoothed +=
		( Q_min( 3.0f, Q_max( 0.0f, g_flCameraInjurySeverity )) -
		  g_flCameraInjurySeveritySmoothed ) * Q_min( 1.0f, frametime * 2.5f );

	maxSpeed = ( pparams->movevars && pparams->movevars->maxspeed > 0.0f ) ?
		pparams->movevars->maxspeed : 320.0f;

	// Horizontal speed drives the gait; vertical jump/fall velocity does not.
	speed = sqrt( pparams->simvel[0] * pparams->simvel[0] +
		pparams->simvel[1] * pparams->simvel[1] );
	speedFraction = Q_min( 1.0f, Q_max( 0.0f, speed / maxSpeed ));
	// Advance roll timing from directional input, not displacement.
	// Use the predicted sprint state instead of estimating it from speed.
	if( !( g_iAuxFlagsPost & PM_STATE_MOVEMENT_LOCKED ) &&
	    pparams->cmd &&
		( ( pparams->cmd->buttons &
			( IN_FORWARD | IN_BACK | IN_MOVELEFT | IN_MOVERIGHT ) ) != 0 ||
		  fabs( pparams->cmd->forwardmove ) > 1.0f ||
		  fabs( pparams->cmd->sidemove ) > 1.0f ) )
	{
		sprintScale = ( g_iAuxFlagsPost & PM_STATE_SPRINTING ) ?
				1.5f : 1.0f;
		rollPhase += frametime * 70.0f * 7.0f * sprintScale *
				( M_PI_F / 180.0f );
		if( rollPhase >= ( 4.0f * M_PI_F ) )
		{
			rollPhase -= ( (int)( rollPhase / ( 4.0f * M_PI_F ) ) ) *
					( 4.0f * M_PI_F );
		}
	}

	targetIntensity = 0.0f;
	if( pparams->onground && speed > 8.0f )
		targetIntensity = Q_min( 1.0f, speed / ( maxSpeed * 0.22f ));

	// Reduce the gait smoothly with the actual eye-height transition.
	crouchScale = Q_min( 1.0f, Q_max( 0.35f,
		( pparams->viewheight[2] - 12.0f ) / 16.0f ));

	// Swimming should not retain a dry-land walking rhythm.
	if( pparams->waterlevel == 2 )
		targetIntensity *= 0.35f;
	else if( pparams->waterlevel >= 3 )
		targetIntensity *= 0.15f;

	approach = Q_min( 1.0f, frametime * ( targetIntensity > intensity ? 9.0f : 7.0f ));
	intensity += ( targetIntensity - intensity ) * approach;

	// Advance gait in cycles per second. Higher actual movement speed
	// increases cadence without depending on which movement key was pressed.
	if( targetIntensity > 0.0f )
	{
		cycleRate = 1.25f + speedFraction * 0.80f;
		phase += frametime * cycleRate * ( 2.0f * M_PI_F );
		if( phase >= ( 2.0f * M_PI_F ))
			phase -= ( (int)( phase / ( 2.0f * M_PI_F ))) * ( 2.0f * M_PI_F );
	}

	// Detect a real airborne-to-ground transition for a restrained landing response.
	if( pparams->onground )
	{
		if( !wasOnGround && airTime > 0.06f )
		{
			float fallSpeed = Q_max( 0.0f, -lastVerticalSpeed );
			landingStrength = Q_min( 1.0f, Q_max( 0.0f, ( fallSpeed - 110.0f ) / 520.0f ));
			landingTime = 0.0f;
		}
		airTime = 0.0f;
	}
	else
	{
		airTime += frametime;
	}
	wasOnGround = ( pparams->onground != 0 );
	lastVerticalSpeed = pparams->simvel[2];

	if( landingTime < 1.0f )
		landingTime += frametime;

	bobScale = cl_camera_bob_scale ?
		Q_min( 2.0f, Q_max( 0.0f, cl_camera_bob_scale->value )) : 1.0f;
	rollScale = cl_camera_bob_roll ?
		Q_min( 2.0f, Q_max( 0.0f, cl_camera_bob_roll->value )) : 1.0f;

	amplitude = 0.48f * speedFraction * intensity * crouchScale * bobScale;
	verticalBob = ( sin( phase ) * 0.82f + sin( phase * 2.0f ) * 0.18f ) * amplitude;
	lateralBob = sin( phase + ( M_PI_F * 0.5f )) * amplitude * 0.22f;

	// A short, damped dip after a meaningful landing; small drops do not trigger it.
	landingBob = 0.0f;
	if( landingTime < 1.0f && landingStrength > 0.0f )
	{
		landingBob = -sin( landingTime * 17.0f ) * 0.22f * landingStrength /
			( 1.0f + landingTime * 8.0f );
	}
	verticalBob += landingBob * crouchScale * bobScale;

	AngleVectors( pparams->viewangles, forward, right, up );

	// Injury roll follows half the gait phase and current injury severity.
	rollOffset = sin( rollPhase * 0.5f ) * 2.5f *
			Q_min( 3.0f, Q_max( 0.0f, g_flCameraInjurySeverity ) + 0.25f ) *
			rollScale;
	rollOffset = Q_min( 8.0f, Q_max( -8.0f, rollOffset ) );

	bobOffset[0] = right[0] * lateralBob + up[0] * verticalBob;
	bobOffset[1] = right[1] * lateralBob + up[1] * verticalBob;
	bobOffset[2] = right[2] * lateralBob + up[2] * verticalBob;

	// Keep the weapon attached to the moving camera; its own bob and lag are
	// applied separately immediately after this function.
	VectorAdd( pparams->vieworg, bobOffset, pparams->vieworg );

	pparams->viewangles[ROLL] += rollOffset;
}


float V_CalcRoll( vec3_t angles, vec3_t velocity, float rollangle, float rollspeed )
{
	float sign;
	float side;
	float value;
	vec3_t forward, right, up;

	AngleVectors( angles, forward, right, up );

	side = DotProduct( velocity, right );
	sign = side < 0.0f ? -1.0f : 1.0f;
	side = fabs( side );

	value = rollangle;
	if( side < rollspeed )
	{
		side = side * value / rollspeed;
	}
	else
	{
		side = value;
	}
	return side * sign;
}

typedef struct pitchdrift_s
{
	float pitchvel;
	int nodrift;
	float driftmove;
	double laststop;
} pitchdrift_t;

static pitchdrift_t pd;

/*
===============
V_DriftPitch

Moves the client pitch angle towards idealpitch sent by the server.

If the user is adjusting pitch manually, either with lookup/lookdown,
mlook and mouse, or klook and keyboard, pitch drifting is constantly stopped.
===============
*/

/* 
============================================================================== 
						VIEW RENDERING 
============================================================================== 
*/ 

/*
==================
V_CalcGunAngle
==================
*/
void V_CalcGunAngle( struct ref_params_s *pparams )
{	
	cl_entity_t *viewent;

	viewent = gEngfuncs.GetViewModel();
	if( !viewent )
		return;

	viewent->angles[YAW] = pparams->viewangles[YAW] + pparams->crosshairangle[YAW];
	viewent->angles[PITCH] = -pparams->viewangles[PITCH] + pparams->crosshairangle[PITCH] * 0.25f;
	viewent->angles[ROLL] -= v_idlescale * sin( pparams->time * v_iroll_cycle.value ) * v_iroll_level.value;

	// don't apply all of the v_ipitch to prevent normally unseen parts of viewmodel from coming into view.
	viewent->angles[PITCH] -= v_idlescale * sin( pparams->time * v_ipitch_cycle.value ) * ( v_ipitch_level.value * 0.5f );
	viewent->angles[YAW] -= v_idlescale * sin( pparams->time * v_iyaw_cycle.value ) * v_iyaw_level.value;

	if( !( cl_viewbob && cl_viewbob->value ))
	{
		VectorCopy( viewent->angles, viewent->curstate.angles );
		VectorCopy( viewent->angles, viewent->latched.prevangles );
	}
}

/*
==============
V_AddIdle

Idle swaying
==============
*/
void V_AddIdle( struct ref_params_s *pparams )
{
	pparams->viewangles[ROLL] += v_idlescale * sin( pparams->time * v_iroll_cycle.value ) * v_iroll_level.value;
	pparams->viewangles[PITCH] += v_idlescale * sin( pparams->time * v_ipitch_cycle.value ) * v_ipitch_level.value;
	pparams->viewangles[YAW] += v_idlescale * sin( pparams->time * v_iyaw_cycle.value ) * v_iyaw_level.value;
}

/*
==============
V_CalcViewRoll

Roll is induced by movement and damage
==============
*/
void V_CalcViewRoll( struct ref_params_s *pparams )
{
	float side;
	cl_entity_t *viewentity;

	viewentity = gEngfuncs.GetEntityByIndex( pparams->viewentity );
	if( !viewentity )
		return;

	side = V_CalcRoll( viewentity->angles, pparams->simvel, pparams->movevars->rollangle, pparams->movevars->rollspeed );

	pparams->viewangles[ROLL] += side;

	if( pparams->health <= 0 && ( pparams->viewheight[2] != 0 ) )
	{
		// only roll the view if the player is dead and the viewheight[2] is nonzero 
		// this is so deadcam in multiplayer will work.
		pparams->viewangles[ROLL] = 80;	// dead view angle
		return;
	}
}

/*
==================
V_CalcIntermissionRefdef

==================
*/
void V_CalcIntermissionRefdef( struct ref_params_s *pparams )
{
	cl_entity_t /**ent,*/ *view;
	float old;

	// ent is the player model ( visible when out of body )
	//ent = gEngfuncs.GetLocalPlayer();

	// view is the weapon model (only visible from inside body )
	view = gEngfuncs.GetViewModel();

	VectorCopy( pparams->simorg, pparams->vieworg );
	VectorCopy( pparams->cl_viewangles, pparams->viewangles );

	view->model = NULL;

	// allways idle in intermission
	old = v_idlescale;
	v_idlescale = 1;

	V_AddIdle( pparams );

	if( gEngfuncs.IsSpectateOnly() )
	{
		// in HLTV we must go to 'intermission' position by ourself
		VectorCopy( gHUD.m_Spectator.m_cameraOrigin, pparams->vieworg );
		VectorCopy( gHUD.m_Spectator.m_cameraAngles, pparams->viewangles );
	}

	v_idlescale = old;

	v_cl_angles = pparams->cl_viewangles;
	v_origin = pparams->vieworg;
	v_angles = pparams->viewangles;
}

#define ORIGIN_BACKUP 64
#define ORIGIN_MASK ( ORIGIN_BACKUP - 1 )

typedef struct 
{
	float Origins[ORIGIN_BACKUP][3];
	float OriginTime[ORIGIN_BACKUP];

	float Angles[ORIGIN_BACKUP][3];
	float AngleTime[ORIGIN_BACKUP];

	int CurrentOrigin;
	int CurrentAngle;
} viewinterp_t;

/*
==================
V_CalcRefdef

==================
*/
void V_CalcNormalRefdef( struct ref_params_s *pparams )
{
	cl_entity_t *ent, *view;
	int i;
	vec3_t angles;
	float waterOffset;
	static viewinterp_t ViewInterp;

	static float oldz = 0;
	static float lasttime;

	vec3_t camAngles, camForward, camRight, camUp;
	cl_entity_t *pwater;

	if( gEngfuncs.IsSpectateOnly() )
	{
		ent = gEngfuncs.GetEntityByIndex( g_iUser2 );
	}
	else
	{
		// ent is the player model ( visible when out of body )
		ent = gEngfuncs.GetLocalPlayer();
	}

	// view is the weapon model (only visible from inside body)
	view = gEngfuncs.GetViewModel();

	// Start from the unbobbed player view. The subtle walking offset is added
	// after stair/train smoothing so it does not interfere with interpolation.
	VectorCopy( pparams->simorg, pparams->vieworg );
	VectorAdd( pparams->vieworg, pparams->viewheight, pparams->vieworg );

	if( pparams->health <= 0 )
	{
		VectorCopy( dead_viewangles, pparams->viewangles );
	}
	else
	{
		VectorCopy( pparams->cl_viewangles, pparams->viewangles );
	}

	gEngfuncs.V_CalcShake();
	gEngfuncs.V_ApplyShake( pparams->vieworg, pparams->viewangles, 1.0f );

	// never let view origin sit exactly on a node line, because a water plane can
	// dissapear when viewed with the eye exactly on it.
	// FIXME, we send origin at 1/128 now, change this?
	// the server protocol only specifies to 1/16 pixel, so add 1/32 in each axis
	pparams->vieworg[0] += 1.0f / 32.0f;
	pparams->vieworg[1] += 1.0f / 32.0f;
	pparams->vieworg[2] += 1.0f / 32.0f;

	// Check for problems around water, move the viewer artificially if necessary 
	// -- this prevents drawing errors in GL due to waves

	waterOffset = 0;
	if( pparams->waterlevel >= 2 )
	{
		int contents, waterDist, waterEntity;
		vec3_t point;
		waterDist = cl_waterdist->value;

		if( pparams->hardware )
		{
			waterEntity = gEngfuncs.PM_WaterEntity( pparams->simorg );
			if( waterEntity >= 0 && waterEntity < pparams->max_entities )
			{
				pwater = gEngfuncs.GetEntityByIndex( waterEntity );
				if( pwater && ( pwater->model != NULL ) )
				{
					waterDist += ( pwater->curstate.scale * 16.0f );	// Add in wave height
				}
			}
		}
		else
		{
			// waterEntity = 0;	// Don't need this in software
		}
	
		VectorCopy( pparams->vieworg, point );

		// Eyes are above water, make sure we're above the waves
		if( pparams->waterlevel == 2 )	
		{
			point[2] -= waterDist;
			for( i = 0; i < waterDist; i++ )
			{
				contents = gEngfuncs.PM_PointContents( point, NULL );
				if( contents > CONTENTS_WATER )
					break;
				point[2] += 1;
			}
			waterOffset = ( point[2] + waterDist ) - pparams->vieworg[2];
		}
		else
		{
			// eyes are under water.  Make sure we're far enough under
			point[2] += waterDist;

			for( i = 0; i < waterDist; i++ )
			{
				contents = gEngfuncs.PM_PointContents( point, NULL );
				if( contents <= CONTENTS_WATER )
					break;
				point[2] -= 1;
			}
			waterOffset = ( point[2] - waterDist ) - pparams->vieworg[2];
		}
	}

	pparams->vieworg[2] += waterOffset;

	V_CalcViewRoll( pparams );

	V_AddIdle( pparams );

	// offsets
	if( pparams->health <= 0 )
	{
		VectorCopy( dead_viewangles, angles );
	}
	else
	{
		VectorCopy( pparams->cl_viewangles, angles );
	}

	AngleVectors( angles, pparams->forward, pparams->right, pparams->up );

	// don't allow cheats in multiplayer
	if( pparams->maxclients <= 1 )
	{
		for( i = 0; i < 3; i++ )
		{
			pparams->vieworg[i] += scr_ofsx->value*pparams->forward[i] + scr_ofsy->value*pparams->right[i] + scr_ofsz->value*pparams->up[i];
		}
	}

	// Treating cam_ofs[2] as the distance
	if( CL_IsThirdPerson() )
	{
		vec3_t ofs;

		ofs[0] = ofs[1] = ofs[2] = 0.0f;

		CL_CameraOffset( (float *)&ofs );

		VectorCopy( ofs, camAngles );
		camAngles[ROLL]	= 0;

		AngleVectors( camAngles, camForward, camRight, camUp );

		for( i = 0; i < 3; i++ )
		{
			pparams->vieworg[i] += -ofs[2] * camForward[i];
		}
	}

	// Give gun our viewangles
	if( pparams->health <= 0 )
	{
		VectorCopy( dead_viewangles, view->angles );
	}
	else
	{
		VectorCopy( pparams->cl_viewangles, view->angles );
	}

	// set up gun position
	V_CalcGunAngle( pparams );

	// Use predicted origin as view origin.
	VectorCopy( pparams->simorg, view->origin );      
	view->origin[2] += waterOffset;
	VectorAdd( view->origin, pparams->viewheight, view->origin );

	// pushing the view origin down off of the same X/Z plane as the ent's origin will give the
	// gun a very nice 'shifting' effect when the player looks up/down. If there is a problem
	// with view model distortion, this may be a cause. (SJB). 
	view->origin[2] -= 1.0f;

	// fudge position around to keep amount of weapon visible
	// roughly equal with different FOV
	if( pparams->viewsize == 110.0f )
	{
		view->origin[2] += 1.0f;
	}
	else if( pparams->viewsize == 100.0f )
	{
		view->origin[2] += 2.0f;
	}
	else if( pparams->viewsize == 90.0f )
	{
		view->origin[2] += 1.0f;
	}
	else if( pparams->viewsize == 80.0f )
	{
		view->origin[2] += 0.5f;
	}

	// Retain shared movement/damage punch feedback. Weapon recoil is handled
	// independently on the viewmodel after bob, lag, and free-aim alignment.
	VectorAdd( pparams->viewangles, pparams->punchangle, pparams->viewangles );

	// smooth out stair step ups
#if 1
	if( !pparams->smoothing && pparams->onground && pparams->simorg[2] - oldz > 0.0f )
	{
		float steptime;

		steptime = pparams->time - lasttime;

		if( steptime < 0 )
		//FIXME		I_Error( "steptime < 0" );
			steptime = 0;

		oldz += steptime * 150.0f;
		if( oldz > pparams->simorg[2] )
			oldz = pparams->simorg[2];
		if( pparams->simorg[2] - oldz > 18.0f )
			oldz = pparams->simorg[2]- 18.0f;
		pparams->vieworg[2] += oldz - pparams->simorg[2];
		view->origin[2] += oldz - pparams->simorg[2];
	}
	else
	{
		oldz = pparams->simorg[2];
	}
#endif
	{
		static float lastorg[3];
		vec3_t delta;

		VectorSubtract( pparams->simorg, lastorg, delta );

		if( Length( delta ) != 0.0f )
		{
			VectorCopy( pparams->simorg, ViewInterp.Origins[ViewInterp.CurrentOrigin & ORIGIN_MASK] );
			ViewInterp.OriginTime[ViewInterp.CurrentOrigin & ORIGIN_MASK] = pparams->time;
			ViewInterp.CurrentOrigin++;

			VectorCopy( pparams->simorg, lastorg );
		}
	}

	// Smooth out whole view in multiplayer when on trains, lifts
	if( cl_vsmoothing && cl_vsmoothing->value &&
		( pparams->smoothing && ( pparams->maxclients > 1 ) ) )
	{
		int foundidx;
		float t;

		if( cl_vsmoothing->value < 0.0f )
		{
			gEngfuncs.Cvar_SetValue( "cl_vsmoothing", 0.0f );
		}

		t = pparams->time - cl_vsmoothing->value;

		for( i = 1; i < ORIGIN_MASK; i++ )
		{
			foundidx = ViewInterp.CurrentOrigin - 1 - i;
			if( ViewInterp.OriginTime[foundidx & ORIGIN_MASK] <= t )
				break;
		}

		if( i < ORIGIN_MASK && ViewInterp.OriginTime[foundidx & ORIGIN_MASK] != 0.0f )
		{
			// Interpolate
			vec3_t delta;
			double frac;
			double dt;
			vec3_t neworg;

			dt = ViewInterp.OriginTime[( foundidx + 1 ) & ORIGIN_MASK] - ViewInterp.OriginTime[foundidx & ORIGIN_MASK];
			if( dt > 0.0 )
			{
				frac = ( t - ViewInterp.OriginTime[foundidx & ORIGIN_MASK] ) / dt;
				frac = Q_min( 1.0, frac );
				VectorSubtract( ViewInterp.Origins[( foundidx + 1 ) & ORIGIN_MASK], ViewInterp.Origins[foundidx & ORIGIN_MASK], delta );
				VectorMA( ViewInterp.Origins[foundidx & ORIGIN_MASK], frac, delta, neworg );

				// Dont interpolate large changes
				if( Length( delta ) < 64.0f )
				{
					VectorSubtract( neworg, pparams->simorg, delta );

					VectorAdd( pparams->simorg, delta, pparams->simorg );
					VectorAdd( pparams->vieworg, delta, pparams->vieworg );
					VectorAdd( view->origin, delta, view->origin );
				}
			}
		}
	}

	// Apply synchronized player POV stride bob and viewmodel bob/lag
	// after the player view and GoldSrc stair/train smoothing are finalized.
	V_ApplyCameraBob( pparams );

	V_ApplyBloodLossEffects( pparams );
	V_UpdateTemporalFeedback( pparams );

	V_ApplyViewModelBobAndLag( pparams, view );

	// Apply free-aim alignment before cosmetic recoil. The reticle continues
	// to represent the aim point while the weapon model kicks independently.
	const float freeAimBlend = IN_FreeAimGetBlend();
	if( freeAimBlend > 0.001f )
	{
		view->angles[YAW] += IN_FreeAimGetYaw();
		view->angles[PITCH] -= IN_FreeAimGetPitch();
	}

	V_ApplyWeaponRecoilToViewModel( pparams, view );

	// Source applies viewmodel shake at 10% after weapon bob and lag.
	gEngfuncs.V_ApplyShake( view->origin, view->angles, 0.1f );

	// Always publish the final viewmodel transform to the GoldSrc entity state.
	// Do not tie recoil visibility to the optional viewmodel-bob cvar.
	VectorCopy( view->origin, view->curstate.origin );
	VectorCopy( view->origin, view->latched.prevorigin );
	VectorCopy( view->angles, view->curstate.angles );
	VectorCopy( view->angles, view->latched.prevangles );

	// Store off v_angles before munging for third person
	v_angles = pparams->viewangles;
	v_client_aimangles = pparams->cl_viewangles;
	v_lastAngles = pparams->viewangles;
	//v_cl_angles = pparams->cl_viewangles;	// keep old user mouse angles !
	if( CL_IsThirdPerson() )
	{
		VectorCopy( camAngles, pparams->viewangles );
	}

	// Apply this at all times
	{
		float pitch = pparams->viewangles[0];

		// Normalize angles
		if( pitch > 180.0f )
			pitch -= 360.0f;
		else if( pitch < -180.0f )
			pitch += 360.0f;

		// Player pitch is inverted
		pitch /= -3.0f;

		// Slam local player's pitch value
		ent->angles[0] = pitch;
		ent->curstate.angles[0] = pitch;
		ent->prevstate.angles[0] = pitch;
		ent->latched.prevangles[0] = pitch;
	}

	// override all previous settings if the viewent isn't the client
	if( pparams->viewentity > pparams->maxclients )
	{
		cl_entity_t *viewentity;
		viewentity = gEngfuncs.GetEntityByIndex( pparams->viewentity );
		if( viewentity )
		{
			VectorCopy( viewentity->origin, pparams->vieworg );
			VectorCopy( viewentity->angles, pparams->viewangles );

			// Store off overridden viewangles
			v_angles = pparams->viewangles;
		}
	}

	if( cl_viewbob && cl_viewbob->value )
	{
		VectorCopy( view->origin, view->curstate.origin );
		VectorCopy( view->origin, view->latched.prevorigin );
		VectorCopy( view->angles, view->curstate.angles );
		VectorCopy( view->angles, view->latched.prevangles );
	}

	lasttime = pparams->time;

	v_origin = pparams->vieworg;
}

void V_SmoothInterpolateAngles( float * startAngle, float * endAngle, float * finalAngle, float degreesPerSec )
{
	float absd, frac, d, threshhold;

	NormalizeAngles( startAngle );
	NormalizeAngles( endAngle );

	for( int i = 0; i < 3; i++ )
	{
		d = endAngle[i] - startAngle[i];

		if( d > 180.0f )
		{
			d -= 360.0f;
		}
		else if( d < -180.0f )
		{
			d += 360.0f;
		}

		absd = fabs( d );

		if( absd > 0.01f )
		{
			frac = degreesPerSec * v_frametime;

			threshhold= degreesPerSec / 4.0f;

			if( absd < threshhold )
			{
				float h = absd / threshhold;
				h *= h;
				frac *= h;  // slow down last degrees
			}

			if( frac > absd )
			{
				finalAngle[i] = endAngle[i];
			}
			else
			{
				if( d > 0.0f )
					finalAngle[i] = startAngle[i] + frac;
				else
					finalAngle[i] = startAngle[i] - frac;
			}
		}
		else
		{
			finalAngle[i] = endAngle[i];
		}
	}

	NormalizeAngles( finalAngle );
}

// Get the origin of the Observer based around the target's position and angles
void V_GetChaseOrigin( float * angles, float * origin, float distance, float * returnvec )
{
	vec3_t vecEnd;
	vec3_t forward;
	vec3_t vecStart;
	pmtrace_t *trace = 0;
	int maxLoops = 8;

	int ignoreent = -1;	// first, ignore no entity

	cl_entity_t *ent = NULL;

	// Trace back from the target using the player's view angles
	AngleVectors( angles, forward, NULL, NULL );

	VectorScale( forward, -1, forward );

	VectorCopy( origin, vecStart );

	VectorMA( vecStart, distance , forward, vecEnd );

	while( maxLoops > 0 )
	{
		trace = gEngfuncs.PM_TraceLine( vecStart, vecEnd, PM_TRACELINE_PHYSENTSONLY, 2, ignoreent );

		// WARNING! trace->ent is is the number in physent list not the normal entity number

		if( trace->ent <= 0)
			break;	// we hit the world or nothing, stop trace

		ent = gEngfuncs.GetEntityByIndex( PM_GetPhysEntInfo( trace->ent ) );

		if( ent == NULL )
			break;

		// hit non-player solid BSP , stop here
		if( ent->curstate.solid == SOLID_BSP && !ent->player ) 
			break;

		// if close enought to end pos, stop, otherwise continue trace
		if( Distance( trace->endpos, vecEnd ) < 1.0f )
		{
			break;
		}
		else
		{
			ignoreent = trace->ent;	// ignore last hit entity
			VectorCopy( trace->endpos, vecStart );
		}

		maxLoops--;
	}
	assert( trace );
/*	if( ent )
	{
		gEngfuncs.Con_Printf( "Trace loops %i , entity %i, model %s, solid %i\n",(8-maxLoops),ent->curstate.number, ent->model->name , ent->curstate.solid );
	} */

	VectorMA( trace->endpos, 4, trace->plane.normal, returnvec );

	v_lastDistance = Distance( trace->endpos, origin );	// real distance without offset
}

/*void V_GetDeathCam( cl_entity_t * ent1, cl_entity_t * ent2, float * angle, float * origin )
{
	float newAngle[3]; float newOrigin[3];

	float distance = 168.0f;

	v_lastDistance += v_frametime * 96.0f;	// move unit per seconds back

	if( v_resetCamera )
		v_lastDistance = 64.0f;

	if( distance > v_lastDistance )
		distance = v_lastDistance;

	VectorCopy( ent1->origin, newOrigin );

	if( ent1->player )
		newOrigin[2] += 17.0f; // head level of living player

	// get new angle towards second target
	if( ent2 )
	{
		VectorSubtract( ent2->origin, ent1->origin, newAngle );
		VectorAngles( newAngle, newAngle );
		newAngle[0] = -newAngle[0];
	}
	else
	{
		// if no second target is given, look down to dead player
		newAngle[0] = 90.0f;
		newAngle[1] = 0.0f;
		newAngle[2] = 0.0f;
	}

	// and smooth view
	V_SmoothInterpolateAngles( v_lastAngles, newAngle, angle, 120.0f );
	
	V_GetChaseOrigin( angle, newOrigin, distance, origin );

	VectorCopy( angle, v_lastAngles );
}*/

void V_GetSingleTargetCam( cl_entity_t * ent1, float * angle, float * origin )
{
	float newAngle[3]; float newOrigin[3];

	int flags = gHUD.m_Spectator.m_iObserverFlags;

	// see is target is a dead player
	qboolean deadPlayer = ent1->player && ( ent1->curstate.solid == SOLID_NOT );

	float dfactor = ( flags & DRC_FLAG_DRAMATIC ) ? -1.0f : 1.0f;

	float distance = 112.0f + ( 16.0f * dfactor ); // get close if dramatic;

	// go away in final scenes or if player just died
	if( flags & DRC_FLAG_FINAL )
		distance *= 2.0f;	
	else if( deadPlayer )
		distance *= 1.5f;	

	// let v_lastDistance float smoothly away
	v_lastDistance += v_frametime * 32.0f;	// move unit per seconds back

	if( distance > v_lastDistance )
		distance = v_lastDistance;

	VectorCopy( ent1->origin, newOrigin );

	if( ent1->player )
	{
		if( deadPlayer )  
			newOrigin[2] += 2.0f;	//laying on ground
		else
			newOrigin[2] += 17.0f; // head level of living player
	}
	else
		newOrigin[2]+= 8.0f;	// object, tricky, must be above bomb in CS

	// we have no second target, choose view direction based on
	// show front of primary target
	VectorCopy( ent1->angles, newAngle );

	// show dead players from front, normal players back
	if( flags & DRC_FLAG_FACEPLAYER )
		newAngle[1] += 180.0f;

	newAngle[0] += 12.5f * dfactor; // lower angle if dramatic

	// if final scene (bomb), show from real high pos
	if( flags & DRC_FLAG_FINAL )
		newAngle[0] = 22.5f; 

	// choose side of object/player			
	if( flags & DRC_FLAG_SIDE )
		newAngle[1] += 22.5f;
	else
		newAngle[1] -= 22.5f;

	V_SmoothInterpolateAngles( v_lastAngles, newAngle, angle, 120.0f );

	// HACK, if player is dead don't clip against his dead body, can't check this
	V_GetChaseOrigin( angle, newOrigin, distance, origin );
}

float MaxAngleBetweenAngles( float *a1, float *a2 )
{
	float d, maxd = 0.0f;

	NormalizeAngles( a1 );
	NormalizeAngles( a2 );

	for( int i = 0; i < 3; i++ )
	{
		d = a2[i] - a1[i];
		if( d > 180.0f )
		{
			d -= 360.0f;
		}
		else if( d < -180.0f )
		{	
			d += 360.0f;
		}

		d = fabs( d );

		if( d > maxd )
			maxd = d;
	}

	return maxd;
}

void V_GetDoubleTargetsCam( cl_entity_t *ent1, cl_entity_t *ent2, float *angle, float *origin )
{
	float newAngle[3], newOrigin[3], tempVec[3];

	int flags = gHUD.m_Spectator.m_iObserverFlags;

	float dfactor = ( flags & DRC_FLAG_DRAMATIC ) ? -1.0f : 1.0f;

	float distance = 112.0f + ( 16.0f * dfactor ); // get close if dramatic;

	// go away in final scenes or if player just died
	if( flags & DRC_FLAG_FINAL )
		distance *= 2.0f;	

	// let v_lastDistance float smoothly away
	v_lastDistance += v_frametime * 32.0f;	// move unit per seconds back

	if( distance > v_lastDistance )
		distance = v_lastDistance;

	VectorCopy( ent1->origin, newOrigin );

	if( ent1->player )
		newOrigin[2] += 17.0f; // head level of living player
	else
		newOrigin[2] += 8.0f;	// object, tricky, must be above bomb in CS

	// get new angle towards second target
	VectorSubtract( ent2->origin, ent1->origin, newAngle );

	VectorAngles( newAngle, newAngle );
	newAngle[0] = -newAngle[0];

	// set angle diffrent in Dramtaic scenes
	newAngle[0] += 12.5f * dfactor; // lower angle if dramatic

	if( flags & DRC_FLAG_SIDE )
		newAngle[1] += 22.5f;
	else
		newAngle[1] -= 22.5f;

	float d = MaxAngleBetweenAngles( v_lastAngles, newAngle );

	if( ( d < v_cameraFocusAngle) && ( v_cameraMode == CAM_MODE_RELAX ) )
	{
		// difference is to small and we are in relax camera mode, keep viewangles
		VectorCopy( v_lastAngles, newAngle );
	}
	else if( ( d < v_cameraRelaxAngle ) && ( v_cameraMode == CAM_MODE_FOCUS ) )
	{
		// we catched up with our target, relax again
		v_cameraMode = CAM_MODE_RELAX;
	}
	else
	{
		// target move too far away, focus camera again
		v_cameraMode = CAM_MODE_FOCUS;
	}

	// and smooth view, if not a scene cut
	if( v_resetCamera || ( v_cameraMode == CAM_MODE_RELAX ) )
	{
		VectorCopy( newAngle, angle );
	}
	else
	{
		V_SmoothInterpolateAngles( v_lastAngles, newAngle, angle, 180.0f );
	}

	V_GetChaseOrigin( newAngle, newOrigin, distance, origin );

	// move position up, if very close at target
	if( v_lastDistance < 64.0f )
		origin[2] += 16.0f * ( 1.0f - ( v_lastDistance / 64.0f ) );

	// calculate angle to second target
	VectorSubtract( ent2->origin, origin, tempVec );
	VectorAngles( tempVec, tempVec );
	tempVec[0] = -tempVec[0];

	/* take middle between two viewangles
	InterpolateAngles( newAngle, tempVec, newAngle, 0.5f ); */
}

void V_GetDirectedChasePosition(cl_entity_t *ent1, cl_entity_t *ent2,float *angle, float *origin)
{
	if( v_resetCamera )
	{
		v_lastDistance = 4096.0f;
		// v_cameraMode = CAM_MODE_FOCUS;
	}

	if( ( ent2 == (cl_entity_t*)0xFFFFFFFF ) || ( ent1->player && ( ent1->curstate.solid == SOLID_NOT ) ) )
	{
		// we have no second target or player just died
		V_GetSingleTargetCam( ent1, angle, origin );
	}
	else if( ent2 )
	{
		// keep both target in view
		V_GetDoubleTargetsCam( ent1, ent2, angle, origin );
	}
	else
	{
		// second target disappeard somehow (dead)

		// keep last good viewangle
		float newOrigin[3];

		int flags = gHUD.m_Spectator.m_iObserverFlags;

		float dfactor = ( flags & DRC_FLAG_DRAMATIC ) ? -1.0f : 1.0f;

		float distance = 112.0f + ( 16.0f * dfactor ); // get close if dramatic;

		// go away in final scenes or if player just died
		if( flags & DRC_FLAG_FINAL )
			distance *= 2.0f;	

		// let v_lastDistance float smoothly away
		v_lastDistance+= v_frametime * 32.0f;	// move unit per seconds back

		if( distance > v_lastDistance )
			distance = v_lastDistance;

		VectorCopy( ent1->origin, newOrigin );

		if( ent1->player )
			newOrigin[2] += 17.0f; // head level of living player
		else
			newOrigin[2] += 8.0f;	// object, tricky, must be above bomb in CS

		V_GetChaseOrigin( angle, newOrigin, distance, origin );
	}

	VectorCopy( angle, v_lastAngles );
}

void V_GetChasePos( int target, float *cl_angles, float *origin, float *angles )
{
	cl_entity_t *ent = NULL;

	if( target ) 
	{
		ent = gEngfuncs.GetEntityByIndex( target );
	}
	
	if( !ent )
	{
		// just copy a save in-map position
		VectorCopy( vJumpAngles, angles );
		VectorCopy( vJumpOrigin, origin );
		return;
	}

	if( gHUD.m_Spectator.m_autoDirector->value )
	{
		if( g_iUser3 )
			V_GetDirectedChasePosition( ent, gEngfuncs.GetEntityByIndex( g_iUser3 ),
				angles, origin );
		else
			V_GetDirectedChasePosition( ent, (cl_entity_t*)0xFFFFFFFF,
				angles, origin );
	}
	else
	{
		if( cl_angles == NULL )	// no mouse angles given, use entity angles ( locked mode )
		{
			VectorCopy( ent->angles, angles);
			angles[0] *= -1.0f;
		}
		else
			VectorCopy( cl_angles, angles );

		VectorCopy( ent->origin, origin );

		origin[2] += 28.0f; // DEFAULT_VIEWHEIGHT - some offset

		V_GetChaseOrigin( angles, origin, cl_chasedist->value, origin );
	}

	v_resetCamera = false;	
}

void V_ResetChaseCam()
{
	v_resetCamera = true;
}

void V_GetInEyePos( int target, float *origin, float *angles )
{
	if( !target )
	{
		// just copy a save in-map position
		VectorCopy ( vJumpAngles, angles );
		VectorCopy ( vJumpOrigin, origin );
		return;
	};

	cl_entity_t *ent = gEngfuncs.GetEntityByIndex( target );

	if( !ent )
		return;

	VectorCopy( ent->origin, origin );
	VectorCopy( ent->angles, angles );

	angles[PITCH] *= -3.0f;	// see CL_ProcessEntityUpdate()

	if( ent->curstate.solid == SOLID_NOT )
	{
		angles[ROLL] = 80.0f;	// dead view angle
		origin[2] += -8.0f; // PM_DEAD_VIEWHEIGHT
	}
	else if( ent->curstate.usehull == 1 )
		origin[2] += 12.0f; // VEC_DUCK_VIEW;
	else
		origin[2] += 28.0f; // DEFAULT_VIEWHEIGHT
}

void V_GetMapFreePosition( float *cl_angles, float *origin, float *angles )
{
	vec3_t forward;
	vec3_t zScaledTarget;

	VectorCopy( cl_angles, angles );

	// modify angles since we don't wanna see map's bottom
	angles[0] = 51.25f + 38.75f * ( angles[0] / 90.0f );

	zScaledTarget[0] = gHUD.m_Spectator.m_mapOrigin[0];
	zScaledTarget[1] = gHUD.m_Spectator.m_mapOrigin[1];
	zScaledTarget[2] = gHUD.m_Spectator.m_mapOrigin[2] * ( ( 90.0f - angles[0] ) / 90.0f );

	AngleVectors( angles, forward, NULL, NULL );

	VectorNormalize( forward );

	VectorMA( zScaledTarget, -( 4096.0f / gHUD.m_Spectator.m_mapZoom ), forward, origin );
}

void V_GetMapChasePosition( int target, float *cl_angles, float *origin, float *angles )
{
	vec3_t forward;

	if( target )
	{
		cl_entity_t *ent = gEngfuncs.GetEntityByIndex( target );

		if( gHUD.m_Spectator.m_autoDirector->value )
		{
			// this is done to get the angles made by director mode
			V_GetChasePos( target, cl_angles, origin, angles );
			VectorCopy( ent->origin, origin );

			// keep fix chase angle horizontal
			angles[0] = 45.0f;
		}
		else
		{
			VectorCopy( cl_angles, angles );
			VectorCopy( ent->origin, origin );

			// modify angles since we don't wanna see map's bottom
			angles[0] = 51.25f + 38.75f * ( angles[0] / 90.0f );
		}
	}
	else
	{
		// keep out roaming position, but modify angles
		VectorCopy( cl_angles, angles );
		angles[0] = 51.25f + 38.75f * ( angles[0] / 90.0f );
	}

	origin[2] *= ( ( 90.0f - angles[0] ) / 90.0f );
	angles[2] = 0.0f;	// don't roll angle (if chased player is dead)

	AngleVectors( angles, forward, NULL, NULL );

	VectorNormalize( forward );

	VectorMA( origin, -1536.0f, forward, origin ); 
}

int V_FindViewModelByWeaponModel( int weaponindex )
{
	static const char *modelmap[][2] =
	{
		{ "models/p_crossbow.mdl",	"models/v_crossbow.mdl" },
		{ "models/p_crowbar.mdl",	"models/v_crowbar.mdl" },
		{ "models/p_egon.mdl",		"models/v_egon.mdl" },
		{ "models/p_gauss.mdl",		"models/v_gauss.mdl" },
		{ "models/p_9mmhandgun.mdl",	"models/v_9mmhandgun.mdl" },
		{ "models/p_grenade.mdl",	"models/v_grenade.mdl" },
		{ "models/p_hgun.mdl",		"models/v_hgun.mdl" },
		{ "models/p_9mmAR.mdl",		"models/v_9mmAR.mdl" },
		{ "models/p_357.mdl",		"models/v_357.mdl" },
		{ "models/p_rpg.mdl",		"models/v_rpg.mdl" },
		{ "models/p_shotgun.mdl",	"models/v_shotgun.mdl" },
		{ "models/p_squeak.mdl",	"models/v_squeak.mdl" },
		{ "models/p_tripmine.mdl",	"models/v_tripmine.mdl" },
		{ "models/p_satchel_radio.mdl",	"models/v_satchel_radio.mdl" },
		{ "models/p_satchel.mdl",	"models/v_satchel.mdl" },
		{ NULL, NULL }
	};

	struct model_s *weaponModel = IEngineStudio.GetModelByIndex( weaponindex );

	if( weaponModel )
	{
		int len = strlen( weaponModel->name );
		int i = 0;

		while( modelmap[i][0] != NULL )
		{
			if( !strnicmp( weaponModel->name, modelmap[i][0], len ) )
			{
				return gEngfuncs.pEventAPI->EV_FindModelIndex( modelmap[i][1] );
			}
			i++;
		}

		return 0;
	}
	else
		return 0;
}

/*
==================
V_CalcSpectatorRefdef

==================
*/
void V_CalcSpectatorRefdef( struct ref_params_s * pparams )
{
	static vec3_t velocity( 0.0f, 0.0f, 0.0f );

	static int lastWeaponModelIndex = 0;
	static int lastViewModelIndex = 0;

	cl_entity_t *ent = gEngfuncs.GetEntityByIndex( g_iUser2 );

	pparams->onlyClientDraw = false;

	// refresh position
	VectorCopy( pparams->simorg, v_sim_org );

	// get old values
	VectorCopy( pparams->cl_viewangles, v_cl_angles );
	VectorCopy( pparams->viewangles, v_angles );
	VectorCopy( pparams->vieworg, v_origin );

	if( ( g_iUser1 == OBS_IN_EYE || gHUD.m_Spectator.m_pip->value == INSET_IN_EYE ) && ent )
	{
		// calculate player velocity
		float timeDiff = ent->curstate.msg_time - ent->prevstate.msg_time;

		if( timeDiff > 0 )
		{
			vec3_t distance;
			VectorSubtract( ent->prevstate.origin, ent->curstate.origin, distance );
			VectorScale( distance, 1 / timeDiff, distance );

			velocity[0] = velocity[0] * 0.9f + distance[0] * 0.1f;
			velocity[1] = velocity[1] * 0.9f + distance[1] * 0.1f;
			velocity[2] = velocity[2] * 0.9f + distance[2] * 0.1f;

			VectorCopy( velocity, pparams->simvel );
		}

		// predict missing client data and set weapon model ( in HLTV mode or inset in eye mode )
		if( gEngfuncs.IsSpectateOnly() )
		{
			V_GetInEyePos( g_iUser2, pparams->simorg, pparams->cl_viewangles );

			pparams->health = 1;

			cl_entity_t *gunModel = gEngfuncs.GetViewModel();

			if( lastWeaponModelIndex != ent->curstate.weaponmodel )
			{
				// weapon model changed
				lastWeaponModelIndex = ent->curstate.weaponmodel;
				lastViewModelIndex = V_FindViewModelByWeaponModel( lastWeaponModelIndex );
				if( lastViewModelIndex )
				{
					gEngfuncs.pfnWeaponAnim( 0, 0 ); // reset weapon animation
				}
				else
				{
					// model not found
					gunModel->model = NULL;	// disable weapon model
					lastWeaponModelIndex = lastViewModelIndex = 0;
				}
			}

			if( lastViewModelIndex )
			{
				gunModel->model = IEngineStudio.GetModelByIndex( lastViewModelIndex );
				gunModel->curstate.modelindex = lastViewModelIndex;
				gunModel->curstate.frame = 0;
				gunModel->curstate.colormap = 0; 
				gunModel->index = g_iUser2;
			}
			else
			{
				gunModel->model = NULL;	// disable weaopn model
			}
		}
		else
		{
			// only get viewangles from entity
			VectorCopy( ent->angles, pparams->cl_viewangles );
			pparams->cl_viewangles[PITCH] *= -3.0f;	// see CL_ProcessEntityUpdate()
		}
	}

	v_frametime = pparams->frametime;

	if( pparams->nextView == 0 )
	{
		// first renderer cycle, full screen
		switch( g_iUser1 )
		{
			case OBS_CHASE_LOCKED:
				V_GetChasePos( g_iUser2, NULL, v_origin, v_angles );
				break;
			case OBS_CHASE_FREE:
				V_GetChasePos( g_iUser2, v_cl_angles, v_origin, v_angles );
				break;
			case OBS_ROAMING:
				VectorCopy( v_cl_angles, v_angles );
				VectorCopy( v_sim_org, v_origin );
				// override values if director is active
				gHUD.m_Spectator.GetDirectorCamera(v_origin, v_angles);
				break;
			case OBS_IN_EYE:
				V_CalcNormalRefdef( pparams );
				break;
			case OBS_MAP_FREE:
				pparams->onlyClientDraw = true;
				V_GetMapFreePosition( v_cl_angles, v_origin, v_angles );
				break;
			case OBS_MAP_CHASE:
				pparams->onlyClientDraw = true;
				V_GetMapChasePosition( g_iUser2, v_cl_angles, v_origin, v_angles );
				break;
		}

		if( gHUD.m_Spectator.m_pip->value )
			pparams->nextView = 1;	// force a second renderer view

		gHUD.m_Spectator.m_iDrawCycle = 0;
	}
	else
	{
		// second renderer cycle, inset window
		// set inset parameters
		pparams->viewport[0] = XRES_HD( gHUD.m_Spectator.m_OverviewData.insetWindowX );	// change viewport to inset window
		pparams->viewport[1] = YRES_HD( gHUD.m_Spectator.m_OverviewData.insetWindowY );
		pparams->viewport[2] = XRES_HD( gHUD.m_Spectator.m_OverviewData.insetWindowWidth );
		pparams->viewport[3] = YRES_HD( gHUD.m_Spectator.m_OverviewData.insetWindowHeight );
		pparams->nextView = 0;	// on further view

		// override some settings in certain modes
		switch( (int)gHUD.m_Spectator.m_pip->value )
		{
			case INSET_CHASE_FREE:
				V_GetChasePos( g_iUser2, v_cl_angles, v_origin, v_angles );
				break;	
			case INSET_IN_EYE:
				V_CalcNormalRefdef( pparams );
				break;
			case INSET_MAP_FREE:
				pparams->onlyClientDraw = true;
				V_GetMapFreePosition( v_cl_angles, v_origin, v_angles );
				break;
			case INSET_MAP_CHASE:
				pparams->onlyClientDraw = true;
				if( g_iUser1 == OBS_ROAMING )
					V_GetMapChasePosition( 0, v_cl_angles, v_origin, v_angles );
				else
					V_GetMapChasePosition( g_iUser2, v_cl_angles, v_origin, v_angles );
				break;
		}

		gHUD.m_Spectator.m_iDrawCycle = 1;
	}

	// write back new values into pparams
	VectorCopy( v_cl_angles, pparams->cl_viewangles );
	VectorCopy( v_angles, pparams->viewangles )
	VectorCopy( v_origin, pparams->vieworg );
}

void DLLEXPORT V_CalcRefdef( struct ref_params_s *pparams )
{
	// intermission / finale rendering
	if( pparams->intermission )
	{
		V_CalcIntermissionRefdef( pparams );	
	}
	else if( pparams->spectator || g_iUser1 )	// g_iUser true if in spectator mode
	{
		V_CalcSpectatorRefdef( pparams );	
	}
	else if( !pparams->paused )
	{
		V_CalcNormalRefdef( pparams );
	}
/*
// Example of how to overlay the whole screen with red at 50 % alpha
#define SF_TEST	1
#if SF_TEST
	{
		screenfade_t sf;
		gEngfuncs.pfnGetScreenFade( &sf );

		sf.fader = 255;
		sf.fadeg = 0;
		sf.fadeb = 0;
		sf.fadealpha = 128;
		sf.fadeFlags = FFADE_STAYOUT | FFADE_OUT;

		gEngfuncs.pfnSetScreenFade( &sf );
	}
#endif
*/
}

/*
=============
V_ClearWeaponRecoil

Reset cosmetic weapon recoil when the viewmodel is unavailable or changes.
=============
*/
static void V_ClearWeaponRecoil( void )
{
	VectorClear( g_vecWeaponRecoilTargetAngles );
	VectorClear( g_vecWeaponRecoilCurrentAngles );
	VectorClear( g_vecWeaponRecoilTargetOffset );
	VectorClear( g_vecWeaponRecoilCurrentOffset );
	g_flWeaponRecoilSnapback = 8.0f;
}

/*
=============
V_ApplyWeaponRecoil

Add a weapon-specific recoil impulse.
Angles are viewmodel degrees. Translation values are GoldSrc world units:
back moves opposite the weapon's forward axis, side follows its right axis,
and up follows its up axis. Snapback is the target-return rate in 1/seconds.
=============
*/
void V_ApplyWeaponRecoil( float pitch, float yaw, float roll,
	float back, float side, float up, float snapback )
{
	float scale;

	if( !cl_weapon_recoil || cl_weapon_recoil->value <= 0.0f )
		return;

	scale = cl_weapon_recoil_scale ?
		Q_min( 3.0f, Q_max( 0.0f, cl_weapon_recoil_scale->value )) : 1.0f;

	if( scale <= 0.0f )
		return;

	// Accumulate impulses instead of replacing the previous shot's recoil.
	// Limits keep long automatic bursts from turning the viewmodel over.
	g_vecWeaponRecoilTargetAngles[0] = Q_min( 12.0f,
		Q_max( -28.0f, g_vecWeaponRecoilTargetAngles[0] + pitch * scale ));
	g_vecWeaponRecoilTargetAngles[1] = Q_min( 10.0f,
		Q_max( -10.0f, g_vecWeaponRecoilTargetAngles[1] + yaw * scale ));
	g_vecWeaponRecoilTargetAngles[2] = Q_min( 14.0f,
		Q_max( -14.0f, g_vecWeaponRecoilTargetAngles[2] + roll * scale ));

	g_vecWeaponRecoilTargetOffset[0] = Q_min( 7.5f,
		Q_max( 0.0f, g_vecWeaponRecoilTargetOffset[0] + back * scale ));
	g_vecWeaponRecoilTargetOffset[1] = Q_min( 2.5f,
		Q_max( -2.5f, g_vecWeaponRecoilTargetOffset[1] + side * scale ));
	g_vecWeaponRecoilTargetOffset[2] = Q_min( 1.5f,
		Q_max( -1.5f, g_vecWeaponRecoilTargetOffset[2] + up * scale ));

	g_flWeaponRecoilSnapback = Q_min( 24.0f, Q_max( 1.0f, snapback ));

	if( cl_weapon_recoil_debug && cl_weapon_recoil_debug->value > 0.0f )
	{
		gEngfuncs.Con_Printf( "[weapon recoil] impulse: pitch %.2f yaw %.2f roll %.2f back %.2f side %.2f up %.2f\n",
			pitch * scale, yaw * scale, roll * scale, back * scale, side * scale, up * scale );
	}
}

/*
=============
V_ApplyWeaponRecoilToViewModel

Frame-rate-independent two-stage recovery inspired by the accumulated
target/current model: the target returns first, then the viewmodel follows.
This changes only weapon presentation, not player aim or bullet direction.
=============
*/
static void V_ApplyWeaponRecoilToViewModel( struct ref_params_s *pparams, cl_entity_t *view )
{
	static int lastModelIndex = -1;
	static model_t *lastViewModel = NULL;
	static int debugReported = 0;
	static int testPoseReported = 0;
	static float nextDebugTime = 0.0f;
	float frametime;
	float targetDecay;
	float followWeight;
	float followRate;
	vec3_t forward, right, up;
	int i;

	if( !pparams )
		return;

	if( !cl_weapon_recoil || cl_weapon_recoil->value <= 0.0f ||
		pparams->health <= 0 || pparams->spectator || pparams->intermission ||
		CL_IsThirdPerson() || pparams->viewentity > pparams->maxclients ||
		!view || !view->model )
	{
		V_ClearWeaponRecoil();
		lastModelIndex = -1;
		lastViewModel = NULL;
		debugReported = 0;
		testPoseReported = 0;
		return;
	}

	// Preserve a pending first-shot impulse when this is the first valid
	// viewmodel frame. Only clear recoil when replacing an already-known model.
	if( lastModelIndex != view->curstate.modelindex || lastViewModel != view->model )
	{
		if( lastModelIndex != -1 || lastViewModel != NULL )
			V_ClearWeaponRecoil();

		lastModelIndex = view->curstate.modelindex;
		lastViewModel = view->model;
	}

	if( cl_weapon_recoil_debug && cl_weapon_recoil_debug->value > 0.0f && !debugReported )
	{
		gEngfuncs.Con_Printf( "[weapon recoil] viewmodel path active (model index %d)\n",
			view->curstate.modelindex );
		debugReported = 1;
	}

	// Held diagnostic pose: bypass spring recovery and hold a large transform
	// until cl_weapon_recoil_test is set back to zero.
	if( cl_weapon_recoil_test && cl_weapon_recoil_test->value > 0.5f )
	{
		AngleVectors( view->angles, forward, right, up );
		VectorMA( view->origin, -18.0f, forward, view->origin );
		VectorMA( view->origin,   8.0f, right, view->origin );
		VectorMA( view->origin,   4.0f, up, view->origin );

		view->angles[PITCH] += 18.0f;
		view->angles[YAW] += 15.0f;
		view->angles[ROLL] += 20.0f;

		VectorCopy( view->origin, view->curstate.origin );
		VectorCopy( view->origin, view->latched.prevorigin );
		VectorCopy( view->angles, view->curstate.angles );
		VectorCopy( view->angles, view->latched.prevangles );

		if( !testPoseReported )
		{
			gEngfuncs.Con_Printf( "[weapon recoil] HELD TEST POSE applied: origin %.2f %.2f %.2f, angles %.2f %.2f %.2f\n",
				view->origin[0], view->origin[1], view->origin[2],
				view->angles[0], view->angles[1], view->angles[2] );
			testPoseReported = 1;
		}
		return;
	}
	testPoseReported = 0;

	frametime = Q_min( 0.05f, Q_max( 0.0f, pparams->frametime ));
	if( frametime > 0.0f )
	{
		targetDecay = expf( -g_flWeaponRecoilSnapback * frametime );
		followRate = cl_weapon_recoil_follow ?
			Q_min( 40.0f, Q_max( 1.0f, cl_weapon_recoil_follow->value )) : 16.0f;
		followWeight = 1.0f - expf( -followRate * frametime );

		for( i = 0; i < 3; i++ )
		{
			g_vecWeaponRecoilTargetAngles[i] *= targetDecay;
			g_vecWeaponRecoilTargetOffset[i] *= targetDecay;

			g_vecWeaponRecoilCurrentAngles[i] +=
				( g_vecWeaponRecoilTargetAngles[i] -
				  g_vecWeaponRecoilCurrentAngles[i] ) * followWeight;
			g_vecWeaponRecoilCurrentOffset[i] +=
				( g_vecWeaponRecoilTargetOffset[i] -
				  g_vecWeaponRecoilCurrentOffset[i] ) * followWeight;
		}
	}

	// Apply translation in the viewmodel's local basis.
	AngleVectors( view->angles, forward, right, up );
	VectorMA( view->origin, -g_vecWeaponRecoilCurrentOffset[0], forward, view->origin );
	VectorMA( view->origin,  g_vecWeaponRecoilCurrentOffset[1], right, view->origin );
	VectorMA( view->origin,  g_vecWeaponRecoilCurrentOffset[2], up, view->origin );

	// Use GoldSrc's native viewmodel Euler channels directly. The studio
	// renderer consumes view->angles; no basis-to-Euler reconstruction is used.
	view->angles[PITCH] += g_vecWeaponRecoilCurrentAngles[0];
	view->angles[YAW] += g_vecWeaponRecoilCurrentAngles[1];
	view->angles[ROLL] += g_vecWeaponRecoilCurrentAngles[2];

	// Publish the final transform to the live viewmodel entity and interpolation
	// state so built-in and external studio renderers see the same pose.
	VectorCopy( view->origin, view->curstate.origin );
	VectorCopy( view->origin, view->latched.prevorigin );
	VectorCopy( view->angles, view->curstate.angles );
	VectorCopy( view->angles, view->latched.prevangles );

	if( cl_weapon_recoil_debug && cl_weapon_recoil_debug->value > 0.0f &&
		pparams->time >= nextDebugTime )
	{
		gEngfuncs.Con_Printf( "[weapon recoil] frame dt %.4f current angle %.2f %.2f %.2f offset %.2f %.2f %.2f | view origin %.2f %.2f %.2f angles %.2f %.2f %.2f\n",
			frametime,
			g_vecWeaponRecoilCurrentAngles[0], g_vecWeaponRecoilCurrentAngles[1], g_vecWeaponRecoilCurrentAngles[2],
			g_vecWeaponRecoilCurrentOffset[0], g_vecWeaponRecoilCurrentOffset[1], g_vecWeaponRecoilCurrentOffset[2],
			view->origin[0], view->origin[1], view->origin[2],
			view->angles[0], view->angles[1], view->angles[2] );
		nextDebugTime = pparams->time + 0.5f;
	}
}
/*
=============
V_Init
=============
*/
void V_Init( void )
{
	scr_ofsx = gEngfuncs.pfnRegisterVariable( "scr_ofsx","0", 0 );
	scr_ofsy = gEngfuncs.pfnRegisterVariable( "scr_ofsy","0", 0 );
	scr_ofsz = gEngfuncs.pfnRegisterVariable( "scr_ofsz","0", 0 );

	v_centermove = gEngfuncs.pfnRegisterVariable( "v_centermove", "0.15", 0 );
	v_centerspeed = gEngfuncs.pfnRegisterVariable( "v_centerspeed","500", 0 );

	cl_waterdist = gEngfuncs.pfnRegisterVariable( "cl_waterdist","4", 0 );
	cl_chasedist = gEngfuncs.pfnRegisterVariable( "cl_chasedist","112", 0 );

	// First-person camera gait controls.
	cl_camera_bob = gEngfuncs.pfnRegisterVariable( "cl_camera_bob", "1", FCVAR_ARCHIVE );
	cl_camera_bob_scale = gEngfuncs.pfnRegisterVariable( "cl_camera_bob_scale", "1.0", FCVAR_ARCHIVE );
	cl_camera_bob_roll = gEngfuncs.pfnRegisterVariable( "cl_camera_bob_roll", "1.0", FCVAR_ARCHIVE );

	// Viewmodel controls (legacy cvar names retained for compatibility).
	// 1.0 = default behavior; 0.0 = disabled.
	cl_viewmodel_bob = gEngfuncs.pfnRegisterVariable( "cl_hl2_viewmodel_bob", "1.0", FCVAR_ARCHIVE );
	cl_viewmodel_lag = gEngfuncs.pfnRegisterVariable( "cl_hl2_viewmodel_lag", "1.0", FCVAR_ARCHIVE );

	// Accumulated first-person weapon recoil controls.
	cl_weapon_recoil = gEngfuncs.pfnRegisterVariable( "cl_weapon_recoil", "1", FCVAR_ARCHIVE );
	cl_weapon_recoil_scale = gEngfuncs.pfnRegisterVariable( "cl_weapon_recoil_scale", "1.0", FCVAR_ARCHIVE );
	cl_weapon_recoil_follow = gEngfuncs.pfnRegisterVariable( "cl_weapon_recoil_follow", "16.0", FCVAR_ARCHIVE );
	cl_weapon_recoil_debug = gEngfuncs.pfnRegisterVariable( "cl_weapon_recoil_debug", "0", FCVAR_ARCHIVE );
	cl_weapon_recoil_test = gEngfuncs.pfnRegisterVariable( "cl_weapon_recoil_test", "0", FCVAR_ARCHIVE );
	V_ClearWeaponRecoil();
	gEngfuncs.pfnHookUserMsg( "BloodLossState", V_MsgFunc_BloodLossState );
	gEngfuncs.pfnHookUserMsg( "InjuryState", V_MsgFunc_InjuryState );
}

//#define TRACE_TEST	1
#if TRACE_TEST

extern float in_fov;
/*
====================
CalcFov
====================
*/
float CalcFov( float fov_x, float width, float height )
{
	float a;
	float x;

	if( fov_x < 1.0f || fov_x > 179.0f )
		fov_x = 90.0f;	// error, set to 90

	x = width / tan( fov_x / 360.0f * M_PI_F );

	a = atan ( height / x );

	a = a * 360.0f / M_PI_F;

	return a;
}

int hitent = -1;

void V_Move( int mx, int my )
{
	float fov;
	float fx, fy;
	float dx, dy;
	float c_x, c_y;
	float dX, dY;
	vec3_t forward, up, right;
	vec3_t newangles;

	vec3_t farpoint;
	pmtrace_t tr;

	fov = CalcFov( in_fov, (float)ScreenWidth, (float)ScreenHeight );

	c_x = (float)ScreenWidth / 2.0f;
	c_y = (float)ScreenHeight / 2.0f;

	dx = (float)mx - c_x;
	dy = (float)my - c_y;

	// Proportion we moved in each direction
	fx = dx / c_x;
	fy = dy / c_y;

	dX = fx * in_fov / 2.0f;
	dY = fy * fov / 2.0f;

	newangles = v_angles;

	newangles[YAW] -= dX;
	newangles[PITCH] += dY;

	// Now rotate v_forward around that point
	AngleVectors( newangles, forward, right, up );

	farpoint = v_origin + 8192 * forward;

	// Trace
	tr = *( gEngfuncs.PM_TraceLine( (float *)&v_origin, (float *)&farpoint, PM_TRACELINE_PHYSENTSONLY, 2 /*point sized hull*/, -1 ) );

	if( tr.fraction != 1.0f && tr.ent != 0 )
	{
		hitent = PM_GetPhysEntInfo( tr.ent );
		PM_ParticleLine( (float *)&v_origin, (float *)&tr.endpos, 5, 1.0f, 0.0f );
	}
	else
	{
		hitent = -1;
	}
}
#endif
