/**
 * @file weapon_portalgun.cpp
 * @brief Portal-style gun (weapon_portalgun): left-click fires a Blue Portal,
 * right-click fires an Orange Portal onto any solid wall, floor, or ceiling.
 * Stays in your inventory until you die; portals stay open until round reset.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "weapon_hl2mpbasehlmpcombatweapon.h"
#include "in_buttons.h"
#include "hl2mp_portal.h"

#ifndef CLIENT_DLL
	#include "te_effect_dispatch.h"
	#include "beam_shared.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#ifdef CLIENT_DLL
	#define CWeaponPortalGun C_WeaponPortalGun
#endif

namespace
{
	constexpr float PORTAL_FIRE_COOLDOWN = 0.35f;
	constexpr const char *BEAM_SPRITE = "sprites/laserbeam.vmt";
}

class CWeaponPortalGun : public CBaseHL2MPCombatWeapon
{
	DECLARE_CLASS( CWeaponPortalGun, CBaseHL2MPCombatWeapon );

public:
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();

	CWeaponPortalGun() = default;

	void Precache() override;
	void PrimaryAttack() override;
	void SecondaryAttack() override;
	void ItemPostFrame() override;

#ifndef CLIENT_DLL
	DECLARE_ACTTABLE();
#endif

private:
	void FirePortal( bool bOrange );
	CWeaponPortalGun( const CWeaponPortalGun & ) = delete;
};

IMPLEMENT_NETWORKCLASS_ALIASED( WeaponPortalGun, DT_WeaponPortalGun )

BEGIN_NETWORK_TABLE( CWeaponPortalGun, DT_WeaponPortalGun )
END_NETWORK_TABLE()

#ifdef CLIENT_DLL
BEGIN_PREDICTION_DATA( CWeaponPortalGun )
END_PREDICTION_DATA()
#endif

LINK_ENTITY_TO_CLASS( weapon_portalgun, CWeaponPortalGun );
PRECACHE_WEAPON_REGISTER( weapon_portalgun );

#ifndef CLIENT_DLL
acttable_t CWeaponPortalGun::m_acttable[] =
{
	{ ACT_HL2MP_IDLE,                 ACT_HL2MP_IDLE_PHYSGUN,                 false },
	{ ACT_HL2MP_RUN,                  ACT_HL2MP_RUN_PHYSGUN,                  false },
	{ ACT_HL2MP_IDLE_CROUCH,          ACT_HL2MP_IDLE_CROUCH_PHYSGUN,          false },
	{ ACT_HL2MP_WALK_CROUCH,          ACT_HL2MP_WALK_CROUCH_PHYSGUN,          false },
	{ ACT_HL2MP_GESTURE_RANGE_ATTACK, ACT_HL2MP_GESTURE_RANGE_ATTACK_PHYSGUN, false },
	{ ACT_HL2MP_GESTURE_RELOAD,       ACT_HL2MP_GESTURE_RELOAD_PHYSGUN,       false },
	{ ACT_HL2MP_JUMP,                 ACT_HL2MP_JUMP_PHYSGUN,                 false },
};

IMPLEMENT_ACTTABLE( CWeaponPortalGun );
#endif

void CWeaponPortalGun::Precache()
{
	BaseClass::Precache();
	PrecacheModel( BEAM_SPRITE );
#ifndef CLIENT_DLL
	UTIL_PrecacheOther( "hl2mp_portal" );
#endif
}

void CWeaponPortalGun::FirePortal( bool bOrange )
{
	m_flNextPrimaryAttack = gpGlobals->curtime + PORTAL_FIRE_COOLDOWN;
	m_flNextSecondaryAttack = gpGlobals->curtime + PORTAL_FIRE_COOLDOWN;

	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

	SendWeaponAnim( ACT_VM_PRIMARYATTACK );
	pOwner->SetAnimation( PLAYER_ATTACK1 );
	WeaponSound( SINGLE );

#ifndef CLIENT_DLL
	Vector vecHit;
	if ( HL2MPPortal_Place( pOwner, bOrange, vecHit ) )
	{
		// Brief colored energy beam from the shooter to the newly opened portal.
		CBeam *pBeam = CBeam::BeamCreate( BEAM_SPRITE, 4.0f );
		if ( pBeam )
		{
			pBeam->PointsInit( pOwner->Weapon_ShootPosition() - Vector( 0, 0, 6 ), vecHit );
			if ( bOrange )
				pBeam->SetColor( 255, 135, 30 );
			else
				pBeam->SetColor( 45, 190, 255 );
			pBeam->SetBrightness( 240 );
			pBeam->LiveForTime( 0.14f );
		}
	}
#endif
}

void CWeaponPortalGun::PrimaryAttack()
{
	FirePortal( false );	// Blue portal
}

void CWeaponPortalGun::SecondaryAttack()
{
	FirePortal( true );		// Orange portal
}

void CWeaponPortalGun::ItemPostFrame()
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

	if ( ( pOwner->m_nButtons & IN_ATTACK ) && m_flNextPrimaryAttack <= gpGlobals->curtime )
	{
		PrimaryAttack();
	}
	else if ( ( pOwner->m_nButtons & IN_ATTACK2 ) && m_flNextSecondaryAttack <= gpGlobals->curtime )
	{
		SecondaryAttack();
	}
	else
	{
		WeaponIdle();
	}
}
