/**
 * @file weapon_swap.cpp
 * @brief The Swap Mirror item (weapon_swap). Clicking opens a list of living players;
 * picking one consumes the mirror and instantaneously swaps positions, angles, and velocity.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "weapon_hl2mpbasehlmpcombatweapon.h"
#include "in_buttons.h"

#ifndef CLIENT_DLL
	#include "hl2mp_swap.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#ifdef CLIENT_DLL
	#define CWeaponSwap C_WeaponSwap
#endif

class CWeaponSwap : public CBaseHL2MPCombatWeapon
{
	DECLARE_CLASS( CWeaponSwap, CBaseHL2MPCombatWeapon );

public:
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();

	CWeaponSwap() = default;

	void Precache() override;
	void PrimaryAttack() override;
	void SecondaryAttack() override {}
	void ItemPostFrame() override;

#ifndef CLIENT_DLL
	DECLARE_ACTTABLE();
#endif

private:
	CWeaponSwap( const CWeaponSwap & ) = delete;
};

IMPLEMENT_NETWORKCLASS_ALIASED( WeaponSwap, DT_WeaponSwap )

BEGIN_NETWORK_TABLE( CWeaponSwap, DT_WeaponSwap )
END_NETWORK_TABLE()

#ifdef CLIENT_DLL
BEGIN_PREDICTION_DATA( CWeaponSwap )
END_PREDICTION_DATA()
#endif

LINK_ENTITY_TO_CLASS( weapon_swap, CWeaponSwap );
PRECACHE_WEAPON_REGISTER( weapon_swap );

#ifndef CLIENT_DLL
acttable_t CWeaponSwap::m_acttable[] =
{
	{ ACT_HL2MP_IDLE,                 ACT_HL2MP_IDLE_PISTOL,                 false },
	{ ACT_HL2MP_RUN,                  ACT_HL2MP_RUN_PISTOL,                  false },
	{ ACT_HL2MP_IDLE_CROUCH,          ACT_HL2MP_IDLE_CROUCH_PISTOL,          false },
	{ ACT_HL2MP_WALK_CROUCH,          ACT_HL2MP_WALK_CROUCH_PISTOL,          false },
	{ ACT_HL2MP_GESTURE_RANGE_ATTACK, ACT_HL2MP_GESTURE_RANGE_ATTACK_PISTOL, false },
	{ ACT_HL2MP_GESTURE_RELOAD,       ACT_HL2MP_GESTURE_RELOAD_PISTOL,       false },
	{ ACT_HL2MP_JUMP,                 ACT_HL2MP_JUMP_PISTOL,                 false },
	{ ACT_RANGE_ATTACK1,              ACT_RANGE_ATTACK_PISTOL,               false },
};

IMPLEMENT_ACTTABLE( CWeaponSwap );
#endif

void CWeaponSwap::Precache()
{
	BaseClass::Precache();
	PrecacheSound( "ambient/machines/teleport1.wav" );
}

void CWeaponSwap::PrimaryAttack()
{
	m_flNextPrimaryAttack = gpGlobals->curtime + 0.5f;

#ifndef CLIENT_DLL
	if ( CBasePlayer *pOwner = ToBasePlayer( GetOwner() ) )
		SwapMirror_OpenMenu( pOwner );
#endif
}

void CWeaponSwap::ItemPostFrame()
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

	if ( ( pOwner->m_nButtons & IN_ATTACK ) && m_flNextPrimaryAttack <= gpGlobals->curtime )
		PrimaryAttack();
	else
		WeaponIdle();
}
