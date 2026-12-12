/**
 * @file hl2mp_swap.cpp
 * @brief Server side of the Swap Mirror (weapon_swap): player picker menu and
 * instant position/angle/velocity swap between two players.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "hl2mp_swap.h"
#include "hl2mp_duel.h"
#include "igamesystem.h"
#include "recipientfilter.h"
#include "shake.h"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

namespace
{
	constexpr int NAMES_PER_PAGE = 7;
	constexpr int SLOT_PREVIOUS = 8;
	constexpr int SLOT_NEXT = 9;
	constexpr int SLOT_CANCEL = 10;	///< The 0 key.

	constexpr const char *SWAP_SOUND = "ambient/machines/teleport1.wav";

	struct SwapMenu
	{
		bool bOpen = false;
		int iPage = 0;
		std::vector<int> userIds;
	};

	std::array<SwapMenu, MAX_PLAYERS + 1> s_menus;

	class CSwapMenuSystem : public CAutoGameSystem
	{
	public:
		CSwapMenuSystem() : CAutoGameSystem( "CSwapMenuSystem" ) {}
		void LevelInitPostEntity() override { s_menus.fill( SwapMenu() ); }
		void LevelShutdownPostEntity() override { s_menus.fill( SwapMenu() ); }
	};
	CSwapMenuSystem g_SwapMenuSystem;

	void PrintTo( CBasePlayer *pPlayer, int iDest, const char *pszMessage, const char *pszParam = nullptr )
	{
		if ( pPlayer && !pPlayer->IsFakeClient() )
			ClientPrint( pPlayer, iDest, pszMessage, pszParam );
	}

	bool IsSwappable( CBasePlayer *pPlayer )
	{
		return pPlayer && pPlayer->IsConnected() && pPlayer->IsAlive() && !pPlayer->IsObserver()
			&& !( pPlayer->GetFlags() & FL_FROZEN )
			&& !HonorDuel_IsActive();
	}

	void SendMenu( CBasePlayer *pPlayer, int iValidSlots, const std::string &text )
	{
		constexpr size_t CHUNK = 175;

		CSingleUserRecipientFilter filter( pPlayer );
		filter.MakeReliable();

		for ( size_t pos = 0; pos < text.size(); pos += CHUNK )
		{
			UserMessageBegin( filter, "ShowMenu" );
				WRITE_WORD( iValidSlots );
				WRITE_CHAR( -1 );
				WRITE_BYTE( pos + CHUNK < text.size() ? 1 : 0 );
				WRITE_STRING( text.substr( pos, CHUNK ).c_str() );
			MessageEnd();
		}
	}

	void ShowMenuPage( CBasePlayer *pPlayer, const SwapMenu &menu )
	{
		std::string text = "Swap Mirror: pick who to swap with\n\n";
		int iValidSlots = 1 << ( SLOT_CANCEL - 1 );

		const int iFirst = menu.iPage * NAMES_PER_PAGE;
		const int iEnd = MIN( iFirst + NAMES_PER_PAGE, static_cast<int>( menu.userIds.size() ) );
		for ( int i = iFirst; i < iEnd; ++i )
		{
			const int iSlot = i - iFirst + 1;
			CBasePlayer *pTarget = UTIL_PlayerByUserId( menu.userIds[i] );
			text += "->" + std::to_string( iSlot ) + ". " + ( pTarget ? pTarget->GetPlayerName() : "(left)" ) + "\n";
			iValidSlots |= 1 << ( iSlot - 1 );
		}

		text += "\n";
		if ( menu.iPage > 0 )
		{
			text += "->8. Previous\n";
			iValidSlots |= 1 << ( SLOT_PREVIOUS - 1 );
		}
		if ( iEnd < static_cast<int>( menu.userIds.size() ) )
		{
			text += "->9. More\n";
			iValidSlots |= 1 << ( SLOT_NEXT - 1 );
		}
		text += "->0. Cancel";

		SendMenu( pPlayer, iValidSlots, text );
	}

	void TrySwap( CBasePlayer *pUser, CBasePlayer *pTarget )
	{
		CBaseCombatWeapon *pItem = pUser ? pUser->Weapon_OwnsThisType( "weapon_swap" ) : nullptr;
		if ( !pItem || !IsSwappable( pUser ) )
			return;

		if ( !pTarget || pTarget == pUser || !IsSwappable( pTarget ) )
		{
			PrintTo( pUser, HUD_PRINTCENTER, "%s1 can't be swapped right now.", pTarget ? pTarget->GetPlayerName() : "They" );
			return;
		}

		if ( pUser->GetActiveWeapon() == pItem )
			pUser->SwitchToNextBestWeapon( pItem );
		pUser->Weapon_Detach( pItem );
		UTIL_Remove( pItem );

		const Vector vecPosA = pUser->GetAbsOrigin();
		const QAngle angEyeA = pUser->EyeAngles();
		const Vector vecVelA = pUser->GetAbsVelocity();

		const Vector vecPosB = pTarget->GetAbsOrigin();
		const QAngle angEyeB = pTarget->EyeAngles();
		const Vector vecVelB = pTarget->GetAbsVelocity();

		pUser->Teleport( &vecPosB, &angEyeB, &vecVelB );
		pUser->SnapEyeAngles( angEyeB );

		pTarget->Teleport( &vecPosA, &angEyeA, &vecVelA );
		pTarget->SnapEyeAngles( angEyeA );

		const color32 cyan = { 120, 220, 255, 130 };
		UTIL_ScreenFade( pUser, cyan, 0.4f, 0.05f, FFADE_IN | FFADE_PURGE );
		UTIL_ScreenFade( pTarget, cyan, 0.4f, 0.05f, FFADE_IN | FFADE_PURGE );

		pUser->EmitSound( SWAP_SOUND );
		pTarget->EmitSound( SWAP_SOUND );

		UTIL_ClientPrintAll( HUD_PRINTTALK, "%s1 swapped places with %s2!", pUser->GetPlayerName(), pTarget->GetPlayerName() );
	}
}

void SwapMirror_OpenMenu( CBasePlayer *pUser )
{
	if ( !pUser || !pUser->IsAlive() || pUser->IsObserver() )
		return;

	if ( HonorDuel_IsActive() )
	{
		PrintTo( pUser, HUD_PRINTCENTER, "Can't use the Swap Mirror during an honor duel." );
		return;
	}

	if ( pUser->GetFlags() & FL_FROZEN )
		return;

	SwapMenu &menu = s_menus[pUser->entindex()];
	menu = SwapMenu();
	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		CBasePlayer *pPlayer = UTIL_PlayerByIndex( i );
		if ( pPlayer != pUser && IsSwappable( pPlayer ) )
			menu.userIds.push_back( pPlayer->GetUserID() );
	}

	if ( menu.userIds.empty() )
	{
		PrintTo( pUser, HUD_PRINTCENTER, "There's nobody to swap with." );
		return;
	}

	menu.bOpen = true;
	ShowMenuPage( pUser, menu );
}

bool SwapMirror_MenuSelect( CBasePlayer *pPlayer, int iSlot )
{
	if ( !pPlayer )
		return false;

	SwapMenu &menu = s_menus[pPlayer->entindex()];
	if ( !menu.bOpen )
		return false;

	if ( iSlot == SLOT_PREVIOUS || iSlot == SLOT_NEXT )
	{
		const int iLastPage = ( static_cast<int>( menu.userIds.size() ) - 1 ) / NAMES_PER_PAGE;
		menu.iPage = std::clamp( menu.iPage + ( iSlot == SLOT_NEXT ? 1 : -1 ), 0, iLastPage );
		ShowMenuPage( pPlayer, menu );
		return true;
	}

	menu.bOpen = false;
	const int iIndex = menu.iPage * NAMES_PER_PAGE + iSlot - 1;
	if ( iSlot < 1 || iSlot > NAMES_PER_PAGE || iIndex >= static_cast<int>( menu.userIds.size() ) )
		return true;	// cancelled

	TrySwap( pPlayer, UTIL_PlayerByUserId( menu.userIds[iIndex] ) );
	return true;
}

void SwapMirror_ClientDisconnected( CBasePlayer *pPlayer )
{
	if ( pPlayer )
		s_menus[pPlayer->entindex()] = SwapMenu();
}
