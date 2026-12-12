/**
 * @file weapon_leadedghost.cpp
 * @brief The Leaded Ghost Lucky Box item (weapon_leadedghost). Single-use:
 * left-click summons the Leaded Ghost, slamming everyone except the caller
 * out of the air and keeping them grounded & heavy (75% speed) for 15 seconds.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "weapon_hl2mpbasehlmpcombatweapon.h"
#include "in_buttons.h"
#include "hl2mp_leadedghost.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#ifdef CLIENT_DLL
	#define CWeaponLeadedGhost C_WeaponLeadedGhost
#endif

class CWeaponLeadedGhost : public CBaseHL2MPCombatWeapon
{
	DECLARE_CLASS( CWeaponLeadedGhost, CBaseHL2MPCombatWeapon );

public:
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();

	CWeaponLeadedGhost() = default;

	void Precache() override;
	void PrimaryAttack() override;
	void SecondaryAttack() override {}
	void ItemPostFrame() override;

#ifndef CLIENT_DLL
	DECLARE_ACTTABLE();
#endif

private:
	CWeaponLeadedGhost( const CWeaponLeadedGhost & ) = delete;
};

IMPLEMENT_NETWORKCLASS_ALIASED( WeaponLeadedGhost, DT_WeaponLeadedGhost )

BEGIN_NETWORK_TABLE( CWeaponLeadedGhost, DT_WeaponLeadedGhost )
END_NETWORK_TABLE()

#ifdef CLIENT_DLL
BEGIN_PREDICTION_DATA( CWeaponLeadedGhost )
END_PREDICTION_DATA()
#endif

LINK_ENTITY_TO_CLASS( weapon_leadedghost, CWeaponLeadedGhost );
PRECACHE_WEAPON_REGISTER( weapon_leadedghost );

#ifndef CLIENT_DLL
acttable_t CWeaponLeadedGhost::m_acttable[] =
{
	{ ACT_HL2MP_IDLE,                 ACT_HL2MP_IDLE_GRENADE,                 false },
	{ ACT_HL2MP_RUN,                  ACT_HL2MP_RUN_GRENADE,                  false },
	{ ACT_HL2MP_IDLE_CROUCH,          ACT_HL2MP_IDLE_CROUCH_GRENADE,          false },
	{ ACT_HL2MP_WALK_CROUCH,          ACT_HL2MP_WALK_CROUCH_GRENADE,          false },
	{ ACT_HL2MP_GESTURE_RANGE_ATTACK, ACT_HL2MP_GESTURE_RANGE_ATTACK_GRENADE, false },
	{ ACT_HL2MP_GESTURE_RELOAD,       ACT_HL2MP_GESTURE_RELOAD_GRENADE,       false },
	{ ACT_HL2MP_JUMP,                 ACT_HL2MP_JUMP_GRENADE,                 false },
	{ ACT_RANGE_ATTACK1,              ACT_RANGE_ATTACK_THROW,                 false },
};

IMPLEMENT_ACTTABLE( CWeaponLeadedGhost );
#endif

void CWeaponLeadedGhost::Precache()
{
	BaseClass::Precache();
#ifndef CLIENT_DLL
	LeadedGhost_Precache();
#endif
}

void CWeaponLeadedGhost::PrimaryAttack()
{
	m_flNextPrimaryAttack = gpGlobals->curtime + 1.0f;

#ifndef CLIENT_DLL
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

	LeadedGhost_Trigger( pOwner );
	pOwner->SwitchToNextBestWeapon( this );
	UTIL_Remove( this );
#endif
}

void CWeaponLeadedGhost::ItemPostFrame()
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

	if ( ( pOwner->m_nButtons & IN_ATTACK ) && m_flNextPrimaryAttack <= gpGlobals->curtime )
		PrimaryAttack();
	else
		WeaponIdle();
}
