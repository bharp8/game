/**
 * @file hl2mp_pause.h
 * @brief Deadlock-style match pause system: match-start lock, per-player and per-team
 * pause quotas, instant freeze on P, 30-second caller-only unpause lock, open unpause
 * after 30 seconds with no hard duration limit, and a 3-second visual resume countdown.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#ifndef HL2MP_PAUSE_H
#define HL2MP_PAUSE_H
#ifdef _WIN32
#pragma once
#endif

class ConVar;
class CBasePlayer;
class CCommand;

enum class MatchPauseState : int
{
	None = 0,			///< Gameplay running (Ready or Locked depending on timer & quotas).
	PausedLocked = 1,	///< Paused: first 30 seconds, only the caller can unpause.
	PausedOpen = 2,		///< Paused: 30+ seconds, any player can unpause.
	Resuming = 3,		///< Unpause triggered: 3-second visual countdown before control resumes.
};

namespace HL2MPPause
{
	constexpr const char *COMMAND = "match_pause";
	constexpr const char *STATE_MESSAGE = "MatchPause";
	constexpr const char *FEEDBACK_MESSAGE = "MatchPauseMsg";
}

extern ConVar mp_pause_enabled;
extern ConVar mp_pause_start_lock;
extern ConVar mp_pause_limit_player;
extern ConVar mp_pause_limit_team;
extern ConVar mp_pause_caller_lock;
extern ConVar mp_pause_resume_time;

#ifndef CLIENT_DLL

/// Resets quotas and starts the match-start pause lock (called at Round 1 / mp_restartgame).
void MatchPause_OnNewMatch();

/// Ensures the game isn't left paused when a round or match ends.
void MatchPause_OnRoundEnd();

/// Syncs current pause state to a newly joined client.
void MatchPause_ClientActive( CBasePlayer *pPlayer );

/// Lifts the caller-only lock immediately if the pauser disconnects.
void MatchPause_ClientDisconnected( CBasePlayer *pPlayer );

/// Handles the "match_pause" client command (bound to P).
bool MatchPause_ClientCommand( CBasePlayer *pPlayer, const CCommand &args );

/// Advances wall-clock pause timers (30s lock lift, 3s resume countdown) every server frame.
void MatchPause_FrameUpdate();

/// True while the match is paused or counting down to resume.
bool MatchPause_IsActive();

#else

/// True while the match is paused or counting down to resume.
bool MatchPause_IsActive();

#endif // !CLIENT_DLL

#endif // HL2MP_PAUSE_H
