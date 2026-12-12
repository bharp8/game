/**
 * @file hl2mp_leadedghost.h
 * @brief The Leaded Ghost item: slams everyone except the caller out of the air
 * and forces them to stay grounded and weighted down (75% speed, no jumping,
 * double-jumping, or wall-running) for 15 seconds.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#ifndef HL2MP_LEADEDGHOST_H
#define HL2MP_LEADEDGHOST_H
#ifdef _WIN32
#pragma once
#endif

class ConVar;
class CBasePlayer;
class CHL2MP_Player;

namespace HL2MPLeadedGhost
{
	/// Reliable per-client message:
	/// byte bActive, byte bIsCaller, float flEndTime, string szCallerName
	constexpr const char *MESSAGE = "LeadedGhost";
}

extern ConVar mp_leadedghost_duration;
extern ConVar mp_leadedghost_speed_scale;
extern ConVar mp_leadedghost_slam_speed;
extern ConVar mp_leadedghost_gravity_scale;

#ifndef CLIENT_DLL
void LeadedGhost_Precache();
void LeadedGhost_Trigger( CBasePlayer *pCaller );
void LeadedGhost_ClearAll();
void LeadedGhost_OnPlayerSpawn( CHL2MP_Player *pPlayer );
void LeadedGhost_ClientActive( CBasePlayer *pPlayer );
#endif

#endif // HL2MP_LEADEDGHOST_H
