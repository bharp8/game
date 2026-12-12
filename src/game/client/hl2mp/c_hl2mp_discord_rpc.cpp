/**
 * @file c_hl2mp_discord_rpc.cpp
 * @brief Discord Rich Presence: shows what you're doing in the mod on your
 * Discord profile (menu, map, round score, player count, time played).
 *
 * Talks to the Discord desktop client through CDiscordIPC; does nothing if
 * Discord isn't running. Turn it off with cl_discord_rpc 0.
 *
 * The large image uses the art asset named "logo"; upload one with that key
 * under Rich Presence > Art Assets in the Discord developer portal.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "discord_ipc.h"
#include "hl2mp_gamerules.h"
#include "c_playerresource.h"
#include "c_team.h"

#include <ctime>
#include <string>

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

namespace
{
	/// Application ID from the Discord developer portal. Empty disables Rich Presence.
	constexpr const char DISCORD_CLIENT_ID[] = "1581139275016183892";

	constexpr const char LARGE_IMAGE_KEY[] = "logo";
	constexpr const char LARGE_IMAGE_TEXT[] = "BrentMod";

	constexpr double RECONNECT_INTERVAL = 15.0;		///< While Discord isn't running.
	constexpr double REFRESH_INTERVAL = 1.0;		///< How often the activity is rebuilt.
	constexpr double MIN_SEND_INTERVAL = 5.0;		///< Discord allows 5 updates per 20 seconds.

	void OnDiscordRPCChanged( IConVar *var, const char *pOldValue, float flOldValue );

	ConVar cl_discord_rpc( "cl_discord_rpc", "1", FCVAR_ARCHIVE, "Show what you're playing on your Discord profile.", OnDiscordRPCChanged );

	class CDiscordRPCSystem : public CAutoGameSystemPerFrame
	{
	public:
		CDiscordRPCSystem() : CAutoGameSystemPerFrame( "CDiscordRPCSystem" ) {}

		bool Init() override
		{
			m_StartTime = static_cast<long long>( time( nullptr ) );
			return true;
		}

		void Shutdown() override
		{
			Disconnect();
		}

		void LevelInitPostEntity() override
		{
			m_StartTime = static_cast<long long>( time( nullptr ) );
			m_flNextRefresh = 0.0;	// Show the new map right away.
		}

		void LevelShutdownPostEntity() override
		{
			m_StartTime = static_cast<long long>( time( nullptr ) );
			m_flNextRefresh = 0.0;
		}

		void Update( float frametime ) override;

		/// Clears the presence and closes the connection.
		void Disconnect()
		{
			if ( m_IPC.IsReady() )
				m_IPC.Send( CDiscordIPC::OP_FRAME, BuildCommand( "" ) );
			m_IPC.Close();
			m_LastActivity.clear();
			m_PendingActivity.clear();
		}

	private:
		std::string BuildActivity() const;
		std::string BuildCommand( const std::string &activity );

		CDiscordIPC m_IPC;
		long long m_StartTime = 0;
		double m_flNextConnect = 0.0;
		double m_flNextRefresh = 0.0;
		double m_flNextSend = 0.0;
		unsigned int m_iNonce = 0;
		std::string m_LastActivity;		///< What Discord is showing.
		std::string m_PendingActivity;	///< What it should show.
	};

	CDiscordRPCSystem g_DiscordRPC;

	void OnDiscordRPCChanged( IConVar *var, const char *pOldValue, float flOldValue )
	{
		if ( !cl_discord_rpc.GetBool() )
			g_DiscordRPC.Disconnect();
	}

	void CDiscordRPCSystem::Update( float frametime )
	{
		if ( !DISCORD_CLIENT_ID[0] || !cl_discord_rpc.GetBool() )
			return;

		double flNow = Plat_FloatTime();

		if ( !m_IPC.IsOpen() )
		{
			m_LastActivity.clear();
			if ( flNow < m_flNextConnect )
				return;
			m_flNextConnect = flNow + RECONNECT_INTERVAL;
			if ( !m_IPC.Connect( DISCORD_CLIENT_ID ) )
				return;
		}

		m_IPC.Poll();
		if ( !m_IPC.IsReady() )
			return;

		if ( flNow >= m_flNextRefresh )
		{
			m_flNextRefresh = flNow + REFRESH_INTERVAL;
			m_PendingActivity = BuildActivity();
		}

		if ( m_PendingActivity != m_LastActivity && flNow >= m_flNextSend )
		{
			if ( m_IPC.Send( CDiscordIPC::OP_FRAME, BuildCommand( m_PendingActivity ) ) )
			{
				m_LastActivity = m_PendingActivity;
				m_flNextSend = flNow + MIN_SEND_INTERVAL;
			}
		}
	}

	/// The SET_ACTIVITY command. An empty activity clears the presence.
	std::string CDiscordRPCSystem::BuildCommand( const std::string &activity )
	{
		char szHead[96];
		V_snprintf( szHead, sizeof( szHead ), "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"%u\",\"args\":{\"pid\":%u",
			++m_iNonce, CDiscordIPC::GetProcessId() );

		std::string command = szHead;
		if ( !activity.empty() )
		{
			command += ",\"activity\":";
			command += activity;
		}
		command += "}}";
		return command;
	}

	/// The activity JSON for the current game state.
	std::string CDiscordRPCSystem::BuildActivity() const
	{
		std::string details;
		std::string state;
		int iPlayers = 0;
		int iMaxPlayers = 0;

		if ( engine->IsInGame() )
		{
			char szMap[MAX_PATH];
			V_FileBase( engine->GetLevelName(), szMap, sizeof( szMap ) );
			details = "Playing on ";
			details += szMap;

			C_BasePlayer *pLocal = C_BasePlayer::GetLocalPlayer();
			C_HL2MPRules *pRules = HL2MPRules();

			if ( pLocal && pLocal->GetTeamNumber() == TEAM_SPECTATOR )
			{
				state = "Spectating";
			}
			else if ( pRules && pRules->IsTeamplay() && pRules->GetRoundState() != RoundState::NotStarted )
			{
				char szState[128];
				if ( pRules->GetRoundState() == RoundState::MatchOver )
				{
					V_snprintf( szState, sizeof( szState ), "Match over - Red %d : %d Blue",
						pRules->GetRoundWins( TEAM_RED ), pRules->GetRoundWins( TEAM_BLUE ) );
				}
				else
				{
					C_Team *pRed = GetGlobalTeam( TEAM_RED );
					C_Team *pBlue = GetGlobalTeam( TEAM_BLUE );
					V_snprintf( szState, sizeof( szState ), "Round %d - Red %d : %d Blue",
						pRules->GetRoundNumber(), pRed ? pRed->Get_Score() : 0, pBlue ? pBlue->Get_Score() : 0 );
				}
				state = szState;
			}
			else if ( pLocal && g_PR )
			{
				char szState[64];
				V_snprintf( szState, sizeof( szState ), "%d kills", g_PR->GetPlayerScore( pLocal->entindex() ) );
				state = szState;
			}

			if ( g_PR && gpGlobals->maxClients > 1 )
			{
				for ( int i = 1; i <= gpGlobals->maxClients; i++ )
				{
					if ( g_PR->IsConnected( i ) )
						iPlayers++;
				}
				iMaxPlayers = gpGlobals->maxClients;
			}
		}
		else if ( engine->IsConnected() )
		{
			details = "Loading";
		}
		else
		{
			details = "In the main menu";
		}

		std::string activity = "{\"details\":\"";
		activity += DiscordJsonEscape( details.c_str() );
		activity += "\"";

		if ( !state.empty() )
		{
			activity += ",\"state\":\"";
			activity += DiscordJsonEscape( state.c_str() );
			activity += "\"";
		}

		char szBuf[128];
		if ( iMaxPlayers > 0 && iPlayers > 0 )
		{
			V_snprintf( szBuf, sizeof( szBuf ), ",\"party\":{\"size\":[%d,%d]}", iPlayers, iMaxPlayers );
			activity += szBuf;
		}

		V_snprintf( szBuf, sizeof( szBuf ), ",\"timestamps\":{\"start\":%lld}", m_StartTime );
		activity += szBuf;

		activity += ",\"assets\":{\"large_image\":\"";
		activity += LARGE_IMAGE_KEY;
		activity += "\",\"large_text\":\"";
		activity += LARGE_IMAGE_TEXT;
		activity += "\"}}";

		return activity;
	}
}
