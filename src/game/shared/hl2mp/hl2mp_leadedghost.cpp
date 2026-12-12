/**
 * @file hl2mp_leadedghost.cpp
 * @brief Server logic and shared ConVars for the Leaded Ghost item.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "hl2mp_leadedghost.h"

#ifndef CLIENT_DLL
#include "hl2mp_player.h"
#include "igamesystem.h"
#include "recipientfilter.h"
#include "shake.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar mp_leadedghost_duration( "mp_leadedghost_duration", "15", FCVAR_NOTIFY | FCVAR_REPLICATED,
	"Seconds everyone except the caller stays grounded and heavy after Leaded Ghost is used.", true, 1.0f, false, 0.0f );
ConVar mp_leadedghost_speed_scale( "mp_leadedghost_speed_scale", "0.75", FCVAR_NOTIFY | FCVAR_REPLICATED,
	"Movement speed multiplier while weighted down by Leaded Ghost.", true, 0.25f, true, 1.0f );
ConVar mp_leadedghost_slam_speed( "mp_leadedghost_slam_speed", "750", FCVAR_NOTIFY | FCVAR_REPLICATED,
	"Downward slam speed (units/sec) applied to airborne players when Leaded Ghost activates.", true, 100.0f, false, 0.0f );
ConVar mp_leadedghost_gravity_scale( "mp_leadedghost_gravity_scale", "3.0", FCVAR_NOTIFY | FCVAR_REPLICATED,
	"Gravity multiplier applied to airborne players while grounded by Leaded Ghost.", true, 1.0f, false, 0.0f );

#ifndef CLIENT_DLL

namespace
{
	constexpr const char *GHOST_SOUND = "ambient/atmosphere/tone_alley.wav";
	constexpr const char *SLAM_SOUND = "physics/metal/metal_solid_impact_hard5.wav";

	int s_iCallerUserID = -1;
	float s_flEndTime = 0.0f;
	char s_szCallerName[MAX_PLAYER_NAME_LENGTH] = "";

	void SendStateToPlayer( CBasePlayer *pPlayer, bool bActive )
	{
		if ( !pPlayer || !pPlayer->IsConnected() || pPlayer->IsFakeClient() )
			return;

		const bool bIsCaller = bActive && ( pPlayer->GetUserID() == s_iCallerUserID );

		CSingleUserRecipientFilter filter( pPlayer );
		filter.MakeReliable();
		UserMessageBegin( filter, HL2MPLeadedGhost::MESSAGE );
			WRITE_BYTE( bActive ? 1 : 0 );
			WRITE_BYTE( bIsCaller ? 1 : 0 );
			WRITE_FLOAT( bActive ? s_flEndTime : 0.0f );
			WRITE_STRING( bActive ? s_szCallerName : "" );
		MessageEnd();
	}

	class CLeadedGhostSystem : public CAutoGameSystem
	{
	public:
		CLeadedGhostSystem() : CAutoGameSystem( "CLeadedGhostSystem" ) {}

		void LevelShutdownPostEntity() override
		{
			s_iCallerUserID = -1;
			s_flEndTime = 0.0f;
			s_szCallerName[0] = '\0';
		}
	};

	CLeadedGhostSystem g_LeadedGhostSystem;
}

void LeadedGhost_Precache()
{
	CBaseEntity::PrecacheSound( GHOST_SOUND );
	CBaseEntity::PrecacheSound( SLAM_SOUND );
}

void LeadedGhost_Trigger( CBasePlayer *pCaller )
{
	if ( !pCaller )
		return;

	const float flDuration = MAX( 1.0f, mp_leadedghost_duration.GetFloat() );
	const float flSlamSpeed = mp_leadedghost_slam_speed.GetFloat();

	s_iCallerUserID = pCaller->GetUserID();
	s_flEndTime = gpGlobals->curtime + flDuration;
	V_strncpy( s_szCallerName, pCaller->GetPlayerName(), sizeof( s_szCallerName ) );

	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		CHL2MP_Player *pPlayer = ToHL2MPPlayer( UTIL_PlayerByIndex( i ) );
		if ( !pPlayer || !pPlayer->IsConnected() )
			continue;

		if ( pPlayer == pCaller )
		{
			// Caller is completely exempt (and cured if another Leaded Ghost was active on them).
			pPlayer->SetLeadedGhostEndTime( 0.0f );
			SendStateToPlayer( pPlayer, true );
			continue;
		}

		if ( pPlayer->GetTeamNumber() != TEAM_SPECTATOR )
		{
			pPlayer->SetLeadedGhostEndTime( s_flEndTime );

			if ( pPlayer->IsAlive() && !pPlayer->IsObserver() )
			{
				// Immediately detach wall-running and slam airborne/rising players straight out of the air.
				if ( pPlayer->IsWallRunning() )
				{
					pPlayer->SetWallRunning( false );
					pPlayer->SetWallRunTime( 0.0f );
					pPlayer->SetWallRunStallTime( 0.0f );
					pPlayer->SetWallRunStepDist( 0.0f );
				}

				Vector vecVel = pPlayer->GetAbsVelocity();
				if ( pPlayer->GetGroundEntity() == nullptr || vecVel.z > 0.0f )
				{
					vecVel.z = MIN( vecVel.z, -flSlamSpeed );
					pPlayer->SetAbsVelocity( vecVel );
					pPlayer->SetGroundEntity( nullptr );
				}

				// Heavy thud screen shake on every victim.
				UTIL_ScreenShake( pPlayer->GetAbsOrigin(), 7.5f, 120.0f, 0.7f, 64.0f, SHAKE_START, true );
			}
		}

		SendStateToPlayer( pPlayer, true );
	}

	char szMsg[160];
	V_snprintf( szMsg, sizeof( szMsg ),
		"[Leaded Ghost] %s summoned the Leaded Ghost! Everyone else is grounded & weighted down for %ds!\n",
		s_szCallerName, static_cast<int>( flDuration + 0.5f ) );
	UTIL_ClientPrintAll( HUD_PRINTTALK, szMsg );
}

void LeadedGhost_ClearAll()
{
	s_iCallerUserID = -1;
	s_flEndTime = 0.0f;
	s_szCallerName[0] = '\0';

	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		if ( CHL2MP_Player *pPlayer = ToHL2MPPlayer( UTIL_PlayerByIndex( i ) ) )
		{
			pPlayer->SetLeadedGhostEndTime( 0.0f );
			SendStateToPlayer( pPlayer, false );
		}
	}
}

void LeadedGhost_OnPlayerSpawn( CHL2MP_Player *pPlayer )
{
	if ( !pPlayer )
		return;

	if ( s_flEndTime > gpGlobals->curtime
		&& pPlayer->GetUserID() != s_iCallerUserID
		&& pPlayer->GetTeamNumber() != TEAM_SPECTATOR )
	{
		pPlayer->SetLeadedGhostEndTime( s_flEndTime );
	}
	else if ( s_flEndTime <= gpGlobals->curtime )
	{
		pPlayer->SetLeadedGhostEndTime( 0.0f );
	}
}

void LeadedGhost_ClientActive( CBasePlayer *pPlayer )
{
	if ( !pPlayer )
		return;

	if ( s_flEndTime > gpGlobals->curtime )
	{
		if ( CHL2MP_Player *pHL2Player = ToHL2MPPlayer( pPlayer ) )
			LeadedGhost_OnPlayerSpawn( pHL2Player );
		SendStateToPlayer( pPlayer, true );
	}
}

#endif // !CLIENT_DLL
