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

class CHL2MP_Player;

#include "basemultiplayerplayer.h"
#include "hl2_playerlocaldata.h"
#include "hl2_player.h"
#include "simtimer.h"
#include "soundenvelope.h"
#include "hl2mp_player_shared.h"
#include "hl2mp_gamerules.h"
#include "utldict.h"

//=============================================================================
// >> HL2MP_Player
//=============================================================================
class CHL2MPPlayerStateInfo
{
public:
	HL2MPPlayerState m_iPlayerState;
	const char *m_pStateName;

	void (CHL2MP_Player::*pfnEnterState)();	// Init and deinit the state.
	void (CHL2MP_Player::*pfnLeaveState)();

	void (CHL2MP_Player::*pfnPreThink)();	// Do a PreThink() in this state.
};

class CHL2MP_Player : public CHL2_Player
{
public:
	DECLARE_CLASS( CHL2MP_Player, CHL2_Player );

	CHL2MP_Player();
	~CHL2MP_Player( void );
	
	static CHL2MP_Player *CreatePlayer( const char *className, edict_t *ed )
	{
		CHL2MP_Player::s_PlayerEdict = ed;
		return (CHL2MP_Player*)CreateEntityByName( className );
	}

	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();
	DECLARE_ENT_SCRIPTDESC();

	virtual void Precache( void );
	virtual void Spawn( void );
	virtual void PostThink( void );
	virtual void PreThink( void );
	virtual void PlayerDeathThink( void );
	virtual void SetAnimation( PLAYER_ANIM playerAnim );
	virtual bool HandleCommand_JoinTeam( int team );
	virtual bool ClientCommand( const CCommand &args );
	virtual void CreateViewModel( int viewmodelindex = 0 );
	virtual bool BecomeRagdollOnClient( const Vector &force );
	virtual void Event_Killed( const CTakeDamageInfo &info );
	virtual int OnTakeDamage( const CTakeDamageInfo &inputInfo );
	virtual bool WantsLagCompensationOnEntity( const CBasePlayer *pPlayer, const CUserCmd *pCmd, const CBitVec<MAX_EDICTS> *pEntityTransmitBits ) const;
	virtual void FireBullets ( const FireBulletsInfo_t &info );
	void ModifyFireBulletsDamage( CTakeDamageInfo *pInfo ) override;	// Mod: lets the active weapon change its bullets' damage.
	virtual void OnMyWeaponFired( CBaseCombatWeapon* weapon );
	virtual bool Weapon_Switch( CBaseCombatWeapon *pWeapon, int viewmodelindex = 0);
	virtual bool BumpWeapon( CBaseCombatWeapon *pWeapon );
	virtual void ChangeTeam( int iTeam ) OVERRIDE;
	virtual void PickupObject ( CBaseEntity *pObject, bool bLimitMassAndSize );
	virtual void PlayStepSound( Vector &vecOrigin, surfacedata_t *psurface, float fvol, bool force );

	// Mod: CS:S-style movement with no sprint (shared/hl2mp/hl2mp_movement.h). These replace
	// CHL2_Player's versions; hl_gamemovement.cpp calls them through CHL2MP_Player.
	void HandleSpeedChanges( CMoveData *mv );
	void ReduceTimers( CMoveData *mv );

	// Mod: leaning, sliding, and wall running (shared/hl2mp/hl2mp_movement.h).
	float GetLeanAmount() const { return m_flLeanAmount; }	// -1 = full left, 1 = full right
	void SetLeanAmount( float flLean ) { m_flLeanAmount = flLean; }
	float GetLeanAngle() const;
	bool IsSliding() const { return m_bSliding; }
	void SetSliding( bool bSliding ) { m_bSliding = bSliding; }
	float GetSlideTiltAngle() const;
	float GetLeadedGhostEndTime() const { return m_flLeadedGhostEndTime; }
	void SetLeadedGhostEndTime( float flEndTime ) { m_flLeadedGhostEndTime = flEndTime; }
	bool IsLeadedGhosted() const { return m_flLeadedGhostEndTime > gpGlobals->curtime; }
	void UpdateSlideTilt();
	bool IsWallRunning() const { return m_bWallRunning; }
	void SetWallRunning( bool bWallRunning ) { m_bWallRunning = bWallRunning; }
	const Vector &GetWallRunNormal() const { return m_vecWallRunNormal.Get(); }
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
	Vector EyePosition() override;
	void SetupBones( matrix3x4_t *pBoneToWorld, int boneMask ) override;
	virtual void Weapon_Drop( CBaseCombatWeapon *pWeapon, const Vector *pvecTarget = NULL, const Vector *pVelocity = NULL );
	virtual void UpdateOnRemove( void );
	virtual void DeathSound( const CTakeDamageInfo &info );
	virtual CBaseEntity* EntSelectSpawnPoint( void );
		
	int FlashlightIsOn( void );
	void FlashlightTurnOn( void );
	void FlashlightTurnOff( void );
	void	PrecacheFootStepSounds( void );
	bool	ValidatePlayerModel( const char *pModel );

	QAngle GetAnimEyeAngles( void ) { return m_angEyeAngles.Get(); }

	Vector GetAttackSpread( CBaseCombatWeapon *pWeapon, CBaseEntity *pTarget = NULL );

	void CheatImpulseCommands( int iImpulse );
	void CreateRagdollEntity( void );
	void GiveAllItems( void );
	void GiveDefaultItems( void );

	void NoteWeaponFired( void );

	void ResetAnimation( void );
	void SetPlayerModel( void );
	void SetPlayerTeamModel( void );
	Activity TranslateTeamActivity( Activity ActToTranslate );
	
	float GetNextModelChangeTime( void ) { return m_flNextModelChangeTime; }
	float GetNextTeamChangeTime( void ) { return m_flNextTeamChangeTime; }
	void  PickDefaultSpawnTeam( void );
	void  SetupPlayerSoundsByModel( const char *pModelName );
	const char *GetPlayerModelSoundPrefix( void );
	int	  GetPlayerModelType( void ) { return m_iPlayerSoundType;	}

	int	GetMaxAmmo( int iAmmoIndex ) const;
	
	void  DetonateTripmines( void );

	void Reset();

	bool IsReady();
	void SetReady( bool bReady );

	void CheckChatText( char *p, int bufsize );

	void State_Transition( HL2MPPlayerState newState );
	void State_Enter( HL2MPPlayerState newState );
	void State_Leave();
	void State_PreThink();
	CHL2MPPlayerStateInfo *State_LookupInfo( HL2MPPlayerState state );

	void State_Enter_ACTIVE();
	void State_PreThink_ACTIVE();
	void State_Enter_OBSERVER_MODE();
	void State_PreThink_OBSERVER_MODE();


	virtual bool StartObserverMode( int mode );
	virtual void StopObserverMode( void );


	Vector m_vecTotalBulletForce;	//Accumulator for bullet force in a single frame

	// Tracks our ragdoll entity.
	CNetworkHandle( CBaseEntity, m_hRagdoll );	// networked entity handle 

	virtual bool	CanHearAndReadChatFrom( CBasePlayer *pPlayer );
	virtual void	SetupVisibility( CBaseEntity *pViewEntity, unsigned char *pvs, int pvssize );	// Mod: portal PVS

	bool IsThreatAimingTowardMe( CBaseEntity* threat, float cosTolerance = 0.8f ) const;
	bool IsThreatFiringAtMe( CBaseEntity* threat ) const;
private:

	CNetworkQAngle( m_angEyeAngles );
	CPlayerAnimState   m_PlayerAnimState;

	int m_iLastWeaponFireUsercmd;
	int m_iModelType;
	CNetworkVar( int, m_iSpawnInterpCounter );
	CNetworkVar( int, m_iPlayerSoundType );

	CNetworkVar( float, m_flLeanAmount );	// Mod
	CNetworkVar( bool, m_bSliding );		// Mod
	CNetworkVar( bool, m_bWallRunning );	// Mod
	CNetworkVar( bool, m_bDoubleJumped );	// Mod
	CNetworkVar( float, m_flDoubleJumpReadyTime );	// Mod
	CNetworkVector( m_vecWallRunNormal );	// Mod
	CNetworkVar( float, m_flWallRunTime );	// Mod
	CNetworkVar( float, m_flWallRunStallTime );	// Mod
	CNetworkVar( float, m_flWallRunCooldown );	// Mod
	CNetworkVar( float, m_flWallRunAirPeakSpeed );	// Mod
	CNetworkVar( float, m_flWallRunAirPeakTime );	// Mod
	float m_flWallRunStepDist = 0.0f;		// Mod
	CNetworkVar( float, m_flLeadedGhostEndTime );	// Mod
	float m_flSlideTilt = 0.0f;				// Mod: 0 = upright, 1 = fully leaned back into a slide.
	float m_flWallRunBodyTilt = 0.0f;		// Mod: -1..1 body roll away from the wall.

	float m_flNextModelChangeTime;
	float m_flNextTeamChangeTime;

	float m_flSlamProtectTime;	

	HL2MPPlayerState m_iPlayerState;
	CHL2MPPlayerStateInfo *m_pCurStateInfo;

	bool ShouldRunRateLimitedCommand( const CCommand &args );

	// This lets us rate limit the commands the players can execute so they don't overflow things like reliable buffers.
	CUtlDict<float,int>	m_RateLimitLastCommandTimes;

    bool m_bEnterObserver;
	bool m_bReady;
};

inline CHL2MP_Player *ToHL2MPPlayer( CBaseEntity *pEntity )
{
	if ( !pEntity || !pEntity->IsPlayer() )
		return NULL;

	return dynamic_cast<CHL2MP_Player*>( pEntity );
}

#endif //HL2MP_PLAYER_H
