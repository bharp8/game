/**
 * @file weapon_mimicbox.cpp
 * @brief Placeable Mimic Lucky Box item (weapon_mimicbox). Left-click places a fake
 * floating Lucky Box (item_mimicbox) with a subtle green tint that arms after 2 seconds
 * and explodes like a lethal frag grenade on whoever touches it.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "weapon_hl2mpbasehlmpcombatweapon.h"
#include "in_buttons.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#ifdef CLIENT_DLL
	#define CWeaponMimicBox C_WeaponMimicBox
#endif

#ifndef CLIENT_DLL
void MimicBox_SetPlacer( CBaseEntity *pEntity, CBasePlayer *pPlacer );
#endif

class CWeaponMimicBox : public CBaseHL2MPCombatWeapon
{
	DECLARE_CLASS( CWeaponMimicBox, CBaseHL2MPCombatWeapon );

public:
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();

	CWeaponMimicBox() = default;

	void Precache() override;
	void PrimaryAttack() override;
	void SecondaryAttack() override {}
	void ItemPostFrame() override;

#ifndef CLIENT_DLL
	DECLARE_ACTTABLE();
#endif

private:
	CWeaponMimicBox( const CWeaponMimicBox & ) = delete;
};

IMPLEMENT_NETWORKCLASS_ALIASED( WeaponMimicBox, DT_WeaponMimicBox )

BEGIN_NETWORK_TABLE( CWeaponMimicBox, DT_WeaponMimicBox )
END_NETWORK_TABLE()

#ifdef CLIENT_DLL
BEGIN_PREDICTION_DATA( CWeaponMimicBox )
END_PREDICTION_DATA()
#endif

LINK_ENTITY_TO_CLASS( weapon_mimicbox, CWeaponMimicBox );
PRECACHE_WEAPON_REGISTER( weapon_mimicbox );

#ifndef CLIENT_DLL
acttable_t CWeaponMimicBox::m_acttable[] =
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

IMPLEMENT_ACTTABLE( CWeaponMimicBox );
#endif

void CWeaponMimicBox::Precache()
{
	BaseClass::Precache();
#ifndef CLIENT_DLL
	UTIL_PrecacheOther( "item_mimicbox" );
#endif
}

void CWeaponMimicBox::PrimaryAttack()
{
	m_flNextPrimaryAttack = gpGlobals->curtime + 0.5f;

#ifndef CLIENT_DLL
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner || !pOwner->IsAlive() )
		return;

	Vector vecForward;
	AngleVectors( QAngle( 0.0f, pOwner->EyeAngles()[YAW], 0.0f ), &vecForward );

	const Vector vecEye = pOwner->EyePosition();
	const Vector vecAhead = vecEye + vecForward * 64.0f;

	trace_t trForward;
	UTIL_TraceHull( vecEye, vecAhead, Vector( -16, -16, -16 ), Vector( 16, 16, 16 ), MASK_SOLID_BRUSHONLY, pOwner, COLLISION_GROUP_NONE, &trForward );

	const Vector vecDropStart = trForward.endpos;
	trace_t trFloor;
	UTIL_TraceLine( vecDropStart, vecDropStart - Vector( 0, 0, 256 ), MASK_SOLID_BRUSHONLY, pOwner, COLLISION_GROUP_NONE, &trFloor );
	if ( trFloor.startsolid || trFloor.fraction >= 1.0f )
	{
		ClientPrint( pOwner, HUD_PRINTCENTER, "No room to place the mimic box here." );
		return;
	}

	const QAngle angles( 0.0f, pOwner->EyeAngles()[YAW], 0.0f );
	CBaseEntity *pBox = CBaseEntity::Create( "item_mimicbox", trFloor.endpos, angles );
	if ( !pBox )
		return;
	MimicBox_SetPlacer( pBox, pOwner );

	ClientPrint( pOwner, HUD_PRINTCENTER, "Mimic box placed! Arms in 2s." );

	if ( pOwner->GetActiveWeapon() == this )
		pOwner->SwitchToNextBestWeapon( this );
	pOwner->Weapon_Detach( this );
	UTIL_Remove( this );
#endif
}

void CWeaponMimicBox::ItemPostFrame()
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

	if ( ( pOwner->m_nButtons & IN_ATTACK ) && m_flNextPrimaryAttack <= gpGlobals->curtime )
		PrimaryAttack();
	else
		WeaponIdle();
}
