//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: 
//
// $NoKeywords: $
//
//=============================================================================//
#ifndef HL2MP_PLAYER_H
#define HL2MP_PLAYER_H
#pragma once

class C_HL2MP_Player;
#include "c_basehlplayer.h"
#include "hl2mp_player_shared.h"
#include "beamdraw.h"

//=============================================================================
//=============================================================================
class CSuitPowerDevice
{
public:
	CSuitPowerDevice( int bitsID, float flDrainRate ) { m_bitsDeviceID = bitsID; m_flDrainRate = flDrainRate; }
private:
	int		m_bitsDeviceID;	// tells what the device is. DEVICE_SPRINT, DEVICE_FLASHLIGHT, etc. BITMASK!!!!!
	float	m_flDrainRate;	// how quickly does this device deplete suit power? ( percent per second )

public:
	int		GetDeviceID( void ) const { return m_bitsDeviceID; }
	float	GetDeviceDrainRate( void ) const
	{
		//if ( g_pGameRules->GetSkillLevel() == SKILL_EASY && hl2_episodic.GetBool() && !( GetDeviceID() & bits_SUIT_DEVICE_SPRINT ) )
		//	return m_flDrainRate * 0.5f;
		//else
			return m_flDrainRate;
	}
};

extern ConVar hl2_sprintspeed;

//=============================================================================
// >> HL2MP_Player
//=============================================================================
class C_HL2MP_Player : public C_BaseHLPlayer
{
public:
	DECLARE_CLASS( C_HL2MP_Player, C_BaseHLPlayer );

	DECLARE_CLIENTCLASS();
	DECLARE_PREDICTABLE();
	DECLARE_INTERPOLATION();


	C_HL2MP_Player();
	~C_HL2MP_Player( void );

	void ClientThink( void );

	static C_HL2MP_Player* GetLocalHL2MPPlayer();
	
	virtual int DrawModel( int flags );
	virtual void AddEntity( void );

	QAngle GetAnimEyeAngles( void ) { return m_angEyeAngles; }
	Vector GetAttackSpread( CBaseCombatWeapon *pWeapon, CBaseEntity *pTarget = NULL );


	// Should this object cast shadows?
	virtual ShadowType_t		ShadowCastType( void );
	virtual C_BaseAnimating *BecomeRagdollOnClient();
	virtual const QAngle& GetRenderAngles();
	virtual bool ShouldDraw( void );
	virtual void OnDataChanged( DataUpdateType_t type );
	virtual float GetFOV( void );
	virtual CStudioHdr *OnNewModel( void );
	virtual void TraceAttack( const CTakeDamageInfo &info, const Vector &vecDir, trace_t *ptr, CDmgAccumulator *pAccumulator );
	virtual void ItemPreFrame( void );
	virtual void ItemPostFrame( void );
	virtual float GetMinFOV()	const { return 5.0f; }
	virtual Vector GetAutoaimVector( float flDelta );
	virtual void NotifyShouldTransmit( ShouldTransmitState_t state );
	virtual void CreateLightEffects( void ) {}
	virtual bool ShouldReceiveProjectedTextures( int flags );
	virtual void PostDataUpdate( DataUpdateType_t updateType );
	virtual void PlayStepSound( Vector &vecOrigin, surfacedata_t *psurface, float fvol, bool force );
	virtual void PreThink( void );
	virtual void DoImpactEffect( trace_t &tr, int nDamageType );
	IRagdoll* GetRepresentativeRagdoll() const;
	virtual void CalcView( Vector &eyeOrigin, QAngle &eyeAngles, float &zNear, float &zFar, float &fov );
	virtual const QAngle& EyeAngles( void );

	void SuitPower_Update( void );
	bool SuitPower_Drain( float flPower ); // consume some of the suit's power.
	void SuitPower_Charge( float flPower ); // add suit power.
	void SuitPower_SetCharge( float flPower ) { m_HL2Local.m_flSuitPower = flPower; }
	void SuitPower_Initialize( void );
	bool SuitPower_IsDeviceActive( const CSuitPowerDevice& device );
	bool SuitPower_AddDevice( const CSuitPowerDevice& device );
	bool SuitPower_RemoveDevice( const CSuitPowerDevice& device );
	bool SuitPower_ShouldRecharge( void );
	float SuitPower_GetCurrentPercentage( void ) { return m_HL2Local.m_flSuitPower; }
	
	bool	CanSprint( void );
	void	StartSprinting( void );
	void	StopSprinting( void );
	virtual void	HandleSpeedChanges( CMoveData *mv ) OVERRIDE;
	virtual void	ReduceTimers( CMoveData* mv ) OVERRIDE;
	void	UpdateLookAt( void );
	void	Initialize( void );
	int		GetIDTarget() const;
	void	UpdateIDTarget( void );
	void	PrecacheFootStepSounds( void );
	const char	*GetPlayerModelSoundPrefix( void );

	HL2MPPlayerState State_Get() const;

	// Walking
	void StartWalking( void );
	void StopWalking( void );
	bool IsWalking( void ) { return m_fIsWalking; }

	// Mod: leaning, sliding, and wall running (shared/hl2mp/hl2mp_movement.h).
	float GetLeanAmount() const { return m_flLeanAmount; }	// -1 = full left, 1 = full right
	void SetLeanAmount( float flLean ) { m_flLeanAmount = flLean; }
	float GetLeanAngle() const;
	bool IsSliding() const { return m_bSliding; }
	void SetSliding( bool bSliding ) { m_bSliding = bSliding; }
	float GetSlideTiltAngle() const;
	void UpdateSlideTilt();
	bool IsWallRunning() const { return m_bWallRunning; }
	void SetWallRunning( bool bWallRunning ) { m_bWallRunning = bWallRunning; }
	const Vector &GetWallRunNormal() const { return m_vecWallRunNormal; }
	void SetWallRunNormal( const Vector &vecNormal ) { m_vecWallRunNormal = vecNormal; }
	float GetWallRunTime() const { return m_flWallRunTime; }
	void SetWallRunTime( float flTime ) { m_flWallRunTime = flTime; }
	float GetWallRunStallTime() const { return m_flWallRunStallTime; }
	void SetWallRunStallTime( float flTime ) { m_flWallRunStallTime = flTime; }
	float GetWallRunCooldown() const { return m_flWallRunCooldown; }
	void SetWallRunCooldown( float flCooldown ) { m_flWallRunCooldown = flCooldown; }
	float GetWallRunAirPeakSpeed() const { return m_flWallRunAirPeakSpeed; }
	void SetWallRunAirPeakSpeed( float flSpeed ) { m_flWallRunAirPeakSpeed = flSpeed; }
	float GetWallRunAirPeakTime() const { return m_flWallRunAirPeakTime; }
	void SetWallRunAirPeakTime( float flTime ) { m_flWallRunAirPeakTime = flTime; }
	float GetWallRunStepDist() const { return m_flWallRunStepDist; }
	void SetWallRunStepDist( float flDist ) { m_flWallRunStepDist = flDist; }
	float GetWallRunBodyTiltAngle() const;
	bool HasDoubleJumped() const { return m_bDoubleJumped; }
	void SetDoubleJumped( bool bDoubleJumped ) { m_bDoubleJumped = bDoubleJumped; }
	float GetDoubleJumpReadyTime() const { return m_flDoubleJumpReadyTime; }
	void SetDoubleJumpReadyTime( float flTime ) { m_flDoubleJumpReadyTime = flTime; }
	float GetLeadedGhostEndTime() const { return m_flLeadedGhostEndTime; }
	void SetLeadedGhostEndTime( float flEndTime ) { m_flLeadedGhostEndTime = flEndTime; }
	bool IsLeadedGhosted() const { return m_flLeadedGhostEndTime > gpGlobals->curtime; }
	Vector EyePosition() override;

	virtual void PostThink( void );

private:
	
	C_HL2MP_Player( const C_HL2MP_Player & );

	CPlayerAnimState m_PlayerAnimState;

	QAngle	m_angEyeAngles;

	CInterpolatedVar< QAngle >	m_iv_angEyeAngles;

	EHANDLE	m_hRagdoll;

	int	m_headYawPoseParam;
	int	m_headPitchPoseParam;
	float m_headYawMin;
	float m_headYawMax;
	float m_headPitchMin;
	float m_headPitchMax;

	bool m_isInit;
	Vector m_vLookAtTarget;

	float m_flLastBodyYaw;
	float m_flCurrentHeadYaw;
	float m_flCurrentHeadPitch;

	int	  m_iIDEntIndex;

	CountdownTimer m_blinkTimer;

	int	  m_iSpawnInterpCounter;
	int	  m_iSpawnInterpCounterCache;

	int	  m_iPlayerSoundType;

	void ReleaseFlashlight( void );
	Beam_t	*m_pFlashlightBeam;

	CNetworkVar( HL2MPPlayerState, m_iPlayerState );	

	bool m_fIsWalking = false;

	// Mod: leaning, sliding, and wall running.
	float m_flLeanAmount = 0.0f;
	bool m_bSliding = false;
	bool m_bWallRunning = false;
	bool m_bDoubleJumped = false;
	float m_flDoubleJumpReadyTime = 0.0f;
	Vector m_vecWallRunNormal = vec3_origin;
	float m_flWallRunTime = 0.0f;
	float m_flWallRunStallTime = 0.0f;
	float m_flWallRunCooldown = 0.0f;
	float m_flWallRunAirPeakSpeed = 0.0f;
	float m_flWallRunAirPeakTime = 0.0f;
	float m_flWallRunStepDist = 0.0f;
	float m_flLeadedGhostEndTime = 0.0f;
	QAngle m_angLeanRender;		// Render angles with the lean's roll added.
	float m_flSlideCameraRoll = 0.0f;
	float m_flWallRunCameraRoll = 0.0f;
	float m_flSlideTilt = 0.0f;	// 0 = upright, 1 = fully leaned back into a slide.
	float m_flWallRunBodyTilt = 0.0f;	// -1..1 body roll away from the wall.
};

inline C_HL2MP_Player *ToHL2MPPlayer( CBaseEntity *pEntity )
{
	if ( !pEntity || !pEntity->IsPlayer() )
		return NULL;

	return dynamic_cast<C_HL2MP_Player*>( pEntity );
}


class C_HL2MPRagdoll : public C_BaseAnimatingOverlay
{
public:
	DECLARE_CLASS( C_HL2MPRagdoll, C_BaseAnimatingOverlay );
	DECLARE_CLIENTCLASS();
	
	C_HL2MPRagdoll();
	~C_HL2MPRagdoll();

	virtual void OnDataChanged( DataUpdateType_t type );

	int GetPlayerEntIndex() const;
	IRagdoll* GetIRagdoll() const;

	void ImpactTrace( trace_t *pTrace, int iDamageType, const char *pCustomImpactName );
	void UpdateOnRemove( void );
	virtual void SetupWeights( const matrix3x4_t *pBoneToWorld, int nFlexWeightCount, float *pFlexWeights, float *pFlexDelayedWeights );
	
private:
	
	C_HL2MPRagdoll( const C_HL2MPRagdoll & ) {}

	void Interp_Copy( C_BaseAnimatingOverlay *pDestinationEntity );
	void CreateHL2MPRagdoll( void );

private:

	EHANDLE	m_hPlayer;
	CNetworkVector( m_vecRagdollVelocity );
	CNetworkVector( m_vecRagdollOrigin );
};

#endif //HL2MP_PLAYER_H
