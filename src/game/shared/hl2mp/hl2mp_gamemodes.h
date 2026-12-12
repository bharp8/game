/**
 * @file hl2mp_gamemodes.h
 * @brief Gamemode definitions, replicated settings, Free-For-All individual
 * scoring, and Hardpoint (CS:S bombsite control) server/client protocol.
 *
 * Modes (mp_gamemode):
 *   0 = Team Deathmatch (Red vs Blue, best-of-3 rounds)
 *   1 = Free For All    (individual scoring, single round)
 *   2 = Hardpoint       (Red vs Blue, best-of-3 rounds, rotating CS:S bombsites)
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#ifndef HL2MP_GAMEMODES_H
#define HL2MP_GAMEMODES_H
#ifdef _WIN32
#pragma once
#endif

class ConVar;
class CBasePlayer;

enum class GameMode : int
{
	TDM = 0,
	FFA = 1,
	Hardpoint = 2,
};

enum class HardpointControl : int
{
	Open = 0,
	Red = 1,
	Blue = 2,
	Contested = 3,
};

namespace HL2MPGamemodes
{
	/// Per-client reliable message in FFA:
	/// long myScore, byte leaderEntIndex, long leaderScore, byte bTied, string leaderName
	constexpr const char *FFA_STATE_MESSAGE = "FFAState";

	/// Per-client message in FFA when that player's score changes:
	/// long points, string label
	constexpr const char *FFA_POINTS_MESSAGE = "FFAPoints";

	/// Broadcast reliable message for Hardpoint state:
	/// byte bActive, byte zoneIndex, byte zoneCount, byte controlState,
	/// float rotateEndTime, float x, float y, float z, string zoneName
	constexpr const char *HARDPOINT_STATE_MESSAGE = "HardpointState";
}

extern ConVar mp_gamemode;
extern ConVar mp_ffa_scorelimit;
extern ConVar mp_hardpoint_rotate_time;
extern ConVar mp_hardpoint_rate;

GameMode HL2MP_GetGameMode();
const char *HL2MP_GetGameModeName( GameMode mode );

#ifndef CLIENT_DLL
void Gamemodes_Precache();
void Gamemodes_OnRoundStart( bool bNewMatch );
void Gamemodes_OnRoundEnd();
void Gamemodes_ClientActive( CBasePlayer *pPlayer );
void Gamemodes_ClientDisconnected( CBasePlayer *pPlayer );

void FFA_AddPlayerPoints( CBasePlayer *pPlayer, int iPoints, const char *pszLabel = nullptr );
int FFA_GetPlayerPoints( CBasePlayer *pPlayer );
CBasePlayer *FFA_GetLeader( int &iTopScore, bool &bTied );
void FFA_BroadcastState();

void Hardpoint_Think();
#endif

#endif // HL2MP_GAMEMODES_H
