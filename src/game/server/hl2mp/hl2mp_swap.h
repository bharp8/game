/**
 * @file hl2mp_swap.h
 * @brief Swap Mirror (weapon_swap): pick any living player to instantaneously swap
 * positions, look angles, and velocity with them.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#ifndef HL2MP_SWAP_H
#define HL2MP_SWAP_H
#ifdef _WIN32
#pragma once
#endif

class CBasePlayer;

/// Opens the player-list menu for the Swap Mirror user.
void SwapMirror_OpenMenu( CBasePlayer *pUser );

/// Handles "menuselect <slot>". Returns true if the player had the Swap Mirror menu open.
bool SwapMirror_MenuSelect( CBasePlayer *pPlayer, int iSlot );

/// Closes any open menu if the player disconnects.
void SwapMirror_ClientDisconnected( CBasePlayer *pPlayer );

#endif // HL2MP_SWAP_H
