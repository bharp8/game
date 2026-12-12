/**
 * @file weapon_book.cpp
 * @brief The BrentMod Field Guide (weapon_book). Every player spawns with it.
 * Clicking opens the book overlay and freezes the player in place while reading.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "weapon_hl2mpbasehlmpcombatweapon.h"
#include "in_buttons.h"
#include "hl2mp_book.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#ifdef CLIENT_DLL
	#define CWeaponBook C_WeaponBook
#endif

class CWeaponBook : public CBaseHL2MPCombatWeapon
{
	DECLARE_CLASS( CWeaponBook, CBaseHL2MPCombatWeapon );

public:
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();

	CWeaponBook() = default;

	void PrimaryAttack() override;
	void SecondaryAttack() override;
	void ItemPostFrame() override;

#ifndef CLIENT_DLL
	DECLARE_ACTTABLE();
#endif

private:
	CWeaponBook( const CWeaponBook & ) = delete;
};

IMPLEMENT_NETWORKCLASS_ALIASED( WeaponBook, DT_WeaponBook )

BEGIN_NETWORK_TABLE( CWeaponBook, DT_WeaponBook )
END_NETWORK_TABLE()

#ifdef CLIENT_DLL
BEGIN_PREDICTION_DATA( CWeaponBook )
END_PREDICTION_DATA()
#endif

LINK_ENTITY_TO_CLASS( weapon_book, CWeaponBook );
PRECACHE_WEAPON_REGISTER( weapon_book );

#ifndef CLIENT_DLL
acttable_t CWeaponBook::m_acttable[] =
{
	{ ACT_HL2MP_IDLE,                 ACT_HL2MP_IDLE_SLAM,                 false },
	{ ACT_HL2MP_RUN,                  ACT_HL2MP_RUN_SLAM,                  false },
	{ ACT_HL2MP_IDLE_CROUCH,          ACT_HL2MP_IDLE_CROUCH_SLAM,          false },
	{ ACT_HL2MP_WALK_CROUCH,          ACT_HL2MP_WALK_CROUCH_SLAM,          false },
	{ ACT_HL2MP_GESTURE_RANGE_ATTACK, ACT_HL2MP_GESTURE_RANGE_ATTACK_SLAM, false },
	{ ACT_HL2MP_GESTURE_RELOAD,       ACT_HL2MP_GESTURE_RELOAD_SLAM,       false },
	{ ACT_HL2MP_JUMP,                 ACT_HL2MP_JUMP_SLAM,                 false },
	{ ACT_RANGE_ATTACK1,              ACT_RANGE_ATTACK_SLAM,               false },
};

IMPLEMENT_ACTTABLE( CWeaponBook );
#endif

void CWeaponBook::PrimaryAttack()
{
	m_flNextPrimaryAttack = gpGlobals->curtime + 0.4f;
	m_flNextSecondaryAttack = gpGlobals->curtime + 0.4f;

#ifndef CLIENT_DLL
	if ( CBasePlayer *pOwner = ToBasePlayer( GetOwner() ) )
		FieldGuide_Open( pOwner );
#endif
}

void CWeaponBook::SecondaryAttack()
{
	PrimaryAttack();
}

void CWeaponBook::ItemPostFrame()
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

	if ( ( ( pOwner->m_nButtons & IN_ATTACK ) || ( pOwner->m_nButtons & IN_ATTACK2 ) )
		&& m_flNextPrimaryAttack <= gpGlobals->curtime )
	{
		PrimaryAttack();
	}
	else
	{
		WeaponIdle();
	}
}
