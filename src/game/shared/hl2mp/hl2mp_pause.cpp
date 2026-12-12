/**
 * @file hl2mp_pause.cpp
 * @brief Shared ConVars and server state machine for the Deadlock-style match pause system.
 * See hl2mp_pause.h.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "hl2mp_pause.h"
#include "hl2mp_gamerules.h"

#ifndef CLIENT_DLL
#include "igamesystem.h"
#include "player.h"
#include "recipientfilter.h"
#include "tier1/fmtstr.h"

#include <cmath>
#include <string>
#include <unordered_map>
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar mp_pause_enabled( "mp_pause_enabled", "1", FCVAR_NOTIFY | FCVAR_REPLICATED, "Allow players to pause the match with P." );
ConVar mp_pause_start_lock( "mp_pause_start_lock", "120", FCVAR_NOTIFY | FCVAR_REPLICATED, "Seconds at the start of a match before pausing is allowed.", true, 0.0f, false, 0.0f );
ConVar mp_pause_limit_player( "mp_pause_limit_player", "1", FCVAR_NOTIFY | FCVAR_REPLICATED, "Pauses allowed per player per match.", true, 0.0f, false, 0.0f );
ConVar mp_pause_limit_team( "mp_pause_limit_team", "3", FCVAR_NOTIFY | FCVAR_REPLICATED, "Pauses allowed per team per match.", true, 0.0f, false, 0.0f );
ConVar mp_pause_caller_lock( "mp_pause_caller_lock", "30", FCVAR_NOTIFY | FCVAR_REPLICATED, "Seconds only the player who paused can unpause.", true, 0.0f, false, 0.0f );
ConVar mp_pause_resume_time( "mp_pause_resume_time", "3", FCVAR_NOTIFY | FCVAR_REPLICATED, "Seconds to count down before gameplay resumes.", true, 0.0f, false, 0.0f );

#ifndef CLIENT_DLL

namespace
{
	MatchPauseState s_state = MatchPauseState::None;
	float s_flMatchStartCurTime = 0.0f;
	double s_flStateStartRealTime = 0.0;
	int s_iCallerEntIndex = 0;
	int s_iCallerUserID = -1;
	int s_iCallerTeam = TEAM_UNASSIGNED;
	char s_szCallerName[MAX_PLAYER_NAME_LENGTH] = "";
	int s_iRedPausesUsed = 0;
	int s_iBluePausesUsed = 0;
	std::unordered_map<std::string, int> s_playerPausesUsed;

	std::string GetPlayerPauseKey( CBasePlayer *pPlayer )
	{
		const char *pszNetID = pPlayer->edict() ? engine->GetPlayerNetworkIDString( pPlayer->edict() ) : nullptr;
		if ( pszNetID && pszNetID[0] != '\0'
			&& Q_stricmp( pszNetID, "BOT" ) != 0
			&& Q_stricmp( pszNetID, "STEAM_ID_LAN" ) != 0
			&& Q_stricmp( pszNetID, "STEAM_ID_PENDING" ) != 0
			&& Q_stricmp( pszNetID, "UNKNOWN" ) != 0 )
		{
			return std::string( pszNetID );
		}
		return std::string( CFmtStr( "uid:%d", pPlayer->GetUserID() ).Access() );
	}

	int GetPlayerPausesUsed( CBasePlayer *pPlayer )
	{
		const auto it = s_playerPausesUsed.find( GetPlayerPauseKey( pPlayer ) );
		return it != s_playerPausesUsed.end() ? it->second : 0;
	}

	int &TeamPausesUsed( int iTeam )
	{
		return iTeam == TEAM_RED ? s_iRedPausesUsed : s_iBluePausesUsed;
	}

	float GetCurrentPhaseRemaining()
	{
		const double flElapsed = Plat_FloatTime() - s_flStateStartRealTime;
		if ( s_state == MatchPauseState::PausedLocked )
		{
			const double flRem = static_cast<double>( mp_pause_caller_lock.GetFloat() ) - flElapsed;
			return flRem > 0.0 ? static_cast<float>( flRem ) : 0.0f;
		}
		if ( s_state == MatchPauseState::Resuming )
		{
			const double flRem = static_cast<double>( mp_pause_resume_time.GetFloat() ) - flElapsed;
			return flRem > 0.0 ? static_cast<float>( flRem ) : 0.0f;
		}
		return 0.0f;
	}

	void WritePauseState( IRecipientFilter &filter )
	{
		UserMessageBegin( filter, HL2MPPause::STATE_MESSAGE );
			WRITE_BYTE( static_cast<int>( s_state ) );
			WRITE_BYTE( s_iCallerEntIndex );
			WRITE_BYTE( s_iCallerTeam );
			WRITE_BYTE( MIN( s_iRedPausesUsed, 255 ) );
			WRITE_BYTE( MIN( s_iBluePausesUsed, 255 ) );
			WRITE_FLOAT( GetCurrentPhaseRemaining() );
			WRITE_STRING( s_szCallerName );
		MessageEnd();
	}

	void BroadcastPauseState()
	{
		CBroadcastRecipientFilter filter;
		filter.MakeReliable();
		WritePauseState( filter );
	}

	void SendPauseStateTo( CBasePlayer *pPlayer )
	{
		if ( !pPlayer || pPlayer->IsFakeClient() )
			return;

		CSingleUserRecipientFilter filter( pPlayer );
		filter.MakeReliable();
		WritePauseState( filter );
	}

	void SendFeedback( CBasePlayer *pPlayer, const char *pszMessage )
	{
		if ( !pPlayer || pPlayer->IsFakeClient() || !pszMessage )
			return;

		CSingleUserRecipientFilter filter( pPlayer );
		filter.MakeReliable();
		UserMessageBegin( filter, HL2MPPause::FEEDBACK_MESSAGE );
			WRITE_STRING( pszMessage );
		MessageEnd();
	}

	void ClearActivePause( bool bReleaseEnginePause, bool bBroadcast )
	{
		const bool bWasActive = s_state != MatchPauseState::None;
		s_state = MatchPauseState::None;
		s_flStateStartRealTime = 0.0;
		s_iCallerEntIndex = 0;
		s_iCallerUserID = -1;
		s_iCallerTeam = TEAM_UNASSIGNED;
		s_szCallerName[0] = '\0';

		if ( bReleaseEnginePause && ( bWasActive || engine->IsPaused() ) )
			engine->SetPausedForced( false );

		if ( bBroadcast && bWasActive )
			BroadcastPauseState();
	}

	void FinishResume()
	{
		ClearActivePause( true, true );
		UTIL_ClientPrintAll( HUD_PRINTTALK, "[Pause] Match resumed!\n" );
	}

	void StartResuming( CBasePlayer *pResumer )
	{
		const float flResumeTime = mp_pause_resume_time.GetFloat();
		if ( flResumeTime <= 0.0f )
		{
			FinishResume();
			return;
		}

		s_state = MatchPauseState::Resuming;
		s_flStateStartRealTime = Plat_FloatTime();
		if ( pResumer )
		{
			s_iCallerEntIndex = pResumer->entindex();
			s_iCallerUserID = pResumer->GetUserID();
			s_iCallerTeam = pResumer->GetTeamNumber();
			Q_strncpy( s_szCallerName, pResumer->GetPlayerName(), sizeof( s_szCallerName ) );
		}

		BroadcastPauseState();
		if ( pResumer )
			UTIL_ClientPrintAll( HUD_PRINTTALK, "[Pause] %s1 resumed the match.\n", pResumer->GetPlayerName() );
	}

	class CMatchPauseSystem : public CAutoGameSystem
	{
	public:
		CMatchPauseSystem() : CAutoGameSystem( "CMatchPauseSystem" ) {}

		void LevelInitPostEntity() override
		{
			s_flMatchStartCurTime = gpGlobals->curtime;
			s_iRedPausesUsed = 0;
			s_iBluePausesUsed = 0;
			s_playerPausesUsed.clear();
			ClearActivePause( true, false );
		}

		void LevelShutdownPostEntity() override
		{
			ClearActivePause( true, false );
			s_iRedPausesUsed = 0;
			s_iBluePausesUsed = 0;
			s_playerPausesUsed.clear();
		}
	};

	CMatchPauseSystem g_MatchPauseSystem;
}

void MatchPause_OnNewMatch()
{
	ClearActivePause( true, false );
	s_flMatchStartCurTime = gpGlobals->curtime;
	s_iRedPausesUsed = 0;
	s_iBluePausesUsed = 0;
	s_playerPausesUsed.clear();
	BroadcastPauseState();
}

void MatchPause_OnRoundEnd()
{
	ClearActivePause( true, true );
}

void MatchPause_ClientActive( CBasePlayer *pPlayer )
{
	SendPauseStateTo( pPlayer );
}

void MatchPause_ClientDisconnected( CBasePlayer *pPlayer )
{
	if ( !pPlayer || s_state != MatchPauseState::PausedLocked )
		return;

	if ( pPlayer->entindex() == s_iCallerEntIndex && pPlayer->GetUserID() == s_iCallerUserID )
	{
		s_state = MatchPauseState::PausedOpen;
		s_iCallerEntIndex = 0;
		s_iCallerUserID = -1;
		BroadcastPauseState();
		UTIL_ClientPrintAll( HUD_PRINTTALK, "[Pause] %s1 disconnected. Anyone can now unpause by pressing P.\n", pPlayer->GetPlayerName() );
	}
}

bool MatchPause_ClientCommand( CBasePlayer *pPlayer, const CCommand &args )
{
	if ( args.ArgC() < 1 || !FStrEq( args[0], HL2MPPause::COMMAND ) )
		return false;

	if ( !pPlayer || pPlayer->IsFakeClient() )
		return true;

	const int iTeam = pPlayer->GetTeamNumber();
	const bool bTeamplay = HL2MPRules() ? HL2MPRules()->IsTeamplay() : true;
	if ( bTeamplay )
	{
		if ( iTeam != TEAM_RED && iTeam != TEAM_BLUE )
		{
			SendFeedback( pPlayer, "Join Red or Blue to pause the match." );
			return true;
		}
	}
	else if ( iTeam == TEAM_SPECTATOR )
	{
		SendFeedback( pPlayer, "Spectators cannot pause the match." );
		return true;
	}

	switch ( s_state )
	{
	case MatchPauseState::None:
	{
		if ( !mp_pause_enabled.GetBool() )
		{
			SendFeedback( pPlayer, "Pausing is disabled." );
			return true;
		}

		CHL2MPRules *pRules = HL2MPRules();
		if ( !pRules || pRules->GetRoundState() != RoundState::Playing )
		{
			SendFeedback( pPlayer, "Pausing is only available during an active round." );
			return true;
		}

		const float flLockSeconds = mp_pause_start_lock.GetFloat();
		const float flElapsed = gpGlobals->curtime - s_flMatchStartCurTime;
		if ( flElapsed < flLockSeconds )
		{
			const int iRemaining = static_cast<int>( std::ceil( flLockSeconds - flElapsed ) );
			SendFeedback( pPlayer, CFmtStr( "Pausing unlocks in %d:%02d.", iRemaining / 60, iRemaining % 60 ) );
			return true;
		}

		const int iPlayerLimit = mp_pause_limit_player.GetInt();
		if ( GetPlayerPausesUsed( pPlayer ) >= iPlayerLimit )
		{
			SendFeedback( pPlayer, "You have already used your pause for this match." );
			return true;
		}

		const int iTeamLimit = mp_pause_limit_team.GetInt();
		if ( bTeamplay )
		{
			if ( TeamPausesUsed( iTeam ) >= iTeamLimit )
			{
				SendFeedback( pPlayer, "Your team has no pauses remaining this match." );
				return true;
			}
		}
		else
		{
			const int iLobbyLimit = iTeamLimit * 2;
			if ( ( s_iRedPausesUsed + s_iBluePausesUsed ) >= iLobbyLimit )
			{
				SendFeedback( pPlayer, "No pauses remaining for this match." );
				return true;
			}
		}

		// Consume charges and enter Paused state immediately.
		++s_playerPausesUsed[GetPlayerPauseKey( pPlayer )];
		if ( bTeamplay )
			++TeamPausesUsed( iTeam );
		else
			++s_iRedPausesUsed;

		s_iCallerEntIndex = pPlayer->entindex();
		s_iCallerUserID = pPlayer->GetUserID();
		s_iCallerTeam = iTeam;
		Q_strncpy( s_szCallerName, pPlayer->GetPlayerName(), sizeof( s_szCallerName ) );

		s_flStateStartRealTime = Plat_FloatTime();
		s_state = mp_pause_caller_lock.GetFloat() > 0.0f
			? MatchPauseState::PausedLocked
			: MatchPauseState::PausedOpen;

		engine->SetPausedForced( true, -1.0f );
		BroadcastPauseState();

		if ( bTeamplay )
		{
			const int iTeamLeft = MAX( 0, iTeamLimit - TeamPausesUsed( iTeam ) );
			UTIL_ClientPrintAll( HUD_PRINTTALK, "[Pause] %s1 paused the match (%s2 team: %s3 %s4 left).\n",
				pPlayer->GetPlayerName(),
				iTeam == TEAM_RED ? "Red" : "Blue",
				CFmtStr( "%d", iTeamLeft ).Access(),
				iTeamLeft == 1 ? "pause" : "pauses" );
		}
		else
		{
			const int iLobbyLeft = MAX( 0, iTeamLimit * 2 - ( s_iRedPausesUsed + s_iBluePausesUsed ) );
			UTIL_ClientPrintAll( HUD_PRINTTALK, "[Pause] %s1 paused the match (%s2 %s3 left in lobby).\n",
				pPlayer->GetPlayerName(),
				CFmtStr( "%d", iLobbyLeft ).Access(),
				iLobbyLeft == 1 ? "pause" : "pauses" );
		}
		return true;
	}

	case MatchPauseState::PausedLocked:
	{
		if ( pPlayer->entindex() == s_iCallerEntIndex && pPlayer->GetUserID() == s_iCallerUserID )
		{
			StartResuming( pPlayer );
		}
		else
		{
			const int iRemaining = MAX( 1, static_cast<int>( std::ceil( GetCurrentPhaseRemaining() ) ) );
			SendFeedback( pPlayer, CFmtStr( "Only %s can unpause for %ds.", s_szCallerName, iRemaining ) );
		}
		return true;
	}

	case MatchPauseState::PausedOpen:
	{
		StartResuming( pPlayer );
		return true;
	}

	case MatchPauseState::Resuming:
		// Already counting down to resume.
		return true;
	}

	return true;
}

void MatchPause_FrameUpdate()
{
	if ( s_state == MatchPauseState::PausedLocked )
	{
		const double flElapsed = Plat_FloatTime() - s_flStateStartRealTime;
		if ( flElapsed >= static_cast<double>( mp_pause_caller_lock.GetFloat() ) )
		{
			s_state = MatchPauseState::PausedOpen;
			BroadcastPauseState();
			UTIL_ClientPrintAll( HUD_PRINTTALK, "[Pause] Anyone can now unpause by pressing P.\n" );
		}
	}
	else if ( s_state == MatchPauseState::Resuming )
	{
		const double flElapsed = Plat_FloatTime() - s_flStateStartRealTime;
		if ( flElapsed >= static_cast<double>( mp_pause_resume_time.GetFloat() ) )
		{
			FinishResume();
		}
	}
}

bool MatchPause_IsActive()
{
	return s_state != MatchPauseState::None;
}

#endif // !CLIENT_DLL
