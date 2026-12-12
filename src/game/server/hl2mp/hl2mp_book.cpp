/**
 * @file hl2mp_book.cpp
 * @brief Server side of the Field Guide (weapon_book): tracks which players are currently
 * reading the book and freezes/unfreezes them cleanly.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "hl2mp_book.h"
#include "hl2mp_gamerules.h"
#include "igamesystem.h"
#include "player.h"
#include "recipientfilter.h"

#include <array>

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

namespace
{
	/// UserID of the player in each slot currently reading the book, or -1.
	std::array<int, MAX_PLAYERS + 1> s_readingUserIDs = []
	{
		std::array<int, MAX_PLAYERS + 1> ids;
		ids.fill( -1 );
		return ids;
	}();

	void SendBookState( CBasePlayer *pPlayer, bool bOpen )
	{
		if ( !pPlayer || pPlayer->IsFakeClient() )
			return;

		CSingleUserRecipientFilter filter( pPlayer );
		filter.MakeReliable();
		UserMessageBegin( filter, HL2MPBook::MESSAGE );
			WRITE_BYTE( bOpen ? 1 : 0 );
		MessageEnd();
	}

	class CFieldGuideSystem : public CAutoGameSystem
	{
	public:
		CFieldGuideSystem() : CAutoGameSystem( "CFieldGuideSystem" ) {}

		void LevelInitPostEntity() override { s_readingUserIDs.fill( -1 ); }
		void LevelShutdownPostEntity() override { s_readingUserIDs.fill( -1 ); }
	};

	CFieldGuideSystem g_FieldGuideSystem;
}

bool FieldGuide_IsReading( CBasePlayer *pPlayer )
{
	if ( !pPlayer )
		return false;
	const int idx = pPlayer->entindex();
	if ( idx < 1 || idx > MAX_PLAYERS )
		return false;
	return s_readingUserIDs[idx] == pPlayer->GetUserID();
}

void FieldGuide_Open( CBasePlayer *pPlayer )
{
	if ( !pPlayer || pPlayer->IsFakeClient() || !pPlayer->IsAlive() || pPlayer->IsObserver() )
		return;

	if ( FieldGuide_IsReading( pPlayer ) )
		return;

	// Don't allow opening if already frozen by something else (round end, duel countdown, etc.).
	if ( pPlayer->GetFlags() & FL_FROZEN )
		return;

	const int idx = pPlayer->entindex();
	if ( idx < 1 || idx > MAX_PLAYERS )
		return;

	s_readingUserIDs[idx] = pPlayer->GetUserID();
	pPlayer->AddFlag( FL_FROZEN );
	pPlayer->SetAbsVelocity( vec3_origin );
	SendBookState( pPlayer, true );
}

void FieldGuide_Close( CBasePlayer *pPlayer, bool bUnfreeze )
{
	if ( !pPlayer )
		return;

	const int idx = pPlayer->entindex();
	if ( idx < 1 || idx > MAX_PLAYERS )
		return;

	if ( s_readingUserIDs[idx] != pPlayer->GetUserID() )
		return;

	s_readingUserIDs[idx] = -1;
	if ( bUnfreeze )
	{
		CHL2MPRules *pRules = HL2MPRules();
		if ( !pRules || pRules->GetRoundState() == RoundState::Playing )
			pPlayer->RemoveFlag( FL_FROZEN );
	}
	SendBookState( pPlayer, false );
}

void FieldGuide_CloseAll( bool bUnfreeze )
{
	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		if ( CBasePlayer *pPlayer = UTIL_PlayerByIndex( i ) )
			FieldGuide_Close( pPlayer, bUnfreeze );
	}
	s_readingUserIDs.fill( -1 );
}

bool FieldGuide_ClientCommand( CBasePlayer *pPlayer, const CCommand &args )
{
	if ( args.ArgC() < 1 || !FStrEq( args[0], HL2MPBook::CLOSE_COMMAND ) )
		return false;

	FieldGuide_Close( pPlayer, true );
	return true;
}
