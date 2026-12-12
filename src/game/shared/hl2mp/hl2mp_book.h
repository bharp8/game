/**
 * @file hl2mp_book.h
 * @brief BrentMod Field Guide (weapon_book): given to every player on spawn. Opening the
 * book freezes the player in place while they read detailed pages covering every weapon,
 * Lucky Box item, movement mechanic, and scoring rule in the mod.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#ifndef HL2MP_BOOK_H
#define HL2MP_BOOK_H
#ifdef _WIN32
#pragma once
#endif

class CBasePlayer;
class CCommand;

namespace HL2MPBook
{
	constexpr const char *MESSAGE = "FieldGuide";
	constexpr const char *CLOSE_COMMAND = "book_close";
}

#ifndef CLIENT_DLL

/// Opens the Field Guide for pPlayer and freezes them in place until they close it.
void FieldGuide_Open( CBasePlayer *pPlayer );

/// Closes the Field Guide for pPlayer and restores movement if they were frozen by the book.
void FieldGuide_Close( CBasePlayer *pPlayer, bool bUnfreeze = true );

/// Closes the Field Guide for all players (e.g. at round end).
void FieldGuide_CloseAll( bool bUnfreeze );

/// Handles "book_close" from a client.
bool FieldGuide_ClientCommand( CBasePlayer *pPlayer, const CCommand &args );

/// True if pPlayer is currently reading the Field Guide.
bool FieldGuide_IsReading( CBasePlayer *pPlayer );

#else

#include "inputsystem/ButtonCode.h"

/// True while the local player has the Field Guide open.
bool FieldGuide_IsOpen();

/// Handles key presses while the Field Guide is open (page flipping, chapter jump, close).
/// Returns 0 to swallow the key, 1 to pass through to the engine.
int FieldGuide_KeyInput( int down, ButtonCode_t keynum, const char *pszCurrentBinding );

#endif // !CLIENT_DLL

#endif // HL2MP_BOOK_H
