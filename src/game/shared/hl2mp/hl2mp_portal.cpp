/**
 * @file hl2mp_portal.cpp
 * @brief Linked Portal Gun portals (hl2mp_portal): placement on walls/floors/ceilings,
 * momentum-preserving teleportation for players, grenades, physics props, and NPCs/NextBots,
 * hitscan bullet pass-through, and client-side 3D glowing elliptical visuals.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "hl2mp_portal.h"

#ifdef CLIENT_DLL
	#include "materialsystem/imaterialsystem.h"
	#include "materialsystem/imesh.h"
	#include "dlight.h"
	#include "iefx.h"
#else
	#include "hl2mp_player.h"
	#include "hl2mp_duel.h"
	#include "ai_basenpc.h"
	#include "basegrenade_shared.h"
	#include "igamesystem.h"
	#include "physics.h"
	#include "shake.h"
	#include "vphysics_interface.h"
#endif

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

namespace
{
	constexpr float SURFACE_OFFSET = 1.5f;			///< Keeps portal visuals cleanly off the wall (no Z-fighting).
	constexpr float PLACE_MAX_DIST = 8192.0f;
	constexpr float MIN_PARTNER_DIST = 64.0f;		///< Prevents placing blue directly on top of orange.
	constexpr float TELEPORT_COOLDOWN = 0.28f;		///< Per-entity re-entry cooldown in seconds.
	constexpr float THINK_INTERVAL = 0.015f;		///< ~66 Hz sweep so fast grenades/players don't tunnel.
	constexpr float MIN_WALL_EXIT_SPEED = 190.0f;
	constexpr float MIN_FLOOR_EXIT_SPEED = 275.0f;
	constexpr float MIN_OBJECT_EXIT_SPEED = 150.0f;
	constexpr float MAX_EXIT_SPEED = 1600.0f;
	constexpr int MAX_BULLET_HOPS = 4;

	constexpr const char *PORTAL_OPEN_SOUND = "ambient/machines/teleport1.wav";
	constexpr const char *PORTAL_ENTER_SOUND = "ambient/machines/teleport4.wav";

	std::vector<CHL2MPPortal *> s_activePortals;

#ifdef CLIENT_DLL
	bool s_bRenderingPortalView = false;
#endif

#ifndef CLIENT_DLL
	struct OwnerPortals
	{
		CHandle<CHL2MPPortal> hBlue;
		CHandle<CHL2MPPortal> hOrange;
	};

	std::unordered_map<int, OwnerPortals> s_ownerPortals;		///< Keyed by player userID.
	std::unordered_map<int, float> s_nextTeleportTime;			///< Keyed by entity index.

	class CPortalTrackerSystem : public CAutoGameSystem
	{
	public:
		CPortalTrackerSystem() : CAutoGameSystem( "CPortalTrackerSystem" ) {}

		void LevelInitPostEntity() override
		{
			s_ownerPortals.clear();
			s_nextTeleportTime.clear();
		}

		void LevelShutdownPostEntity() override
		{
			s_ownerPortals.clear();
			s_nextTeleportTime.clear();
		}
	};

	CPortalTrackerSystem g_PortalTrackerSystem;

	/// Builds an orthonormal QAngle whose Forward is vecNormal, Right is -Y, Up is +Z.
	QAngle BasisToAngles( const Vector &vecNormal, const Vector &vecRight, const Vector &vecUp )
	{
		matrix3x4_t mat;
		MatrixSetColumn( vecNormal, 0, mat );
		MatrixSetColumn( -vecRight, 1, mat );
		MatrixSetColumn( vecUp, 2, mat );
		MatrixSetColumn( vec3_origin, 3, mat );
		QAngle ang;
		MatrixAngles( mat, ang );
		return ang;
	}

	/// Computes clean portal tangent axes for walls, floors, and ceilings.
	void ComputeSurfaceBasis( const Vector &vecNormal, const Vector &vecPlayerForward, Vector &vecRight, Vector &vecUp )
	{
		if ( fabsf( vecNormal.z ) < 0.7f )
		{
			vecUp = Vector( 0.0f, 0.0f, 1.0f ) - vecNormal * vecNormal.z;
			if ( VectorNormalize( vecUp ) < 0.1f )
				vecUp = Vector( 0.0f, 0.0f, 1.0f );
		}
		else
		{
			vecUp = vecPlayerForward - vecNormal * DotProduct( vecPlayerForward, vecNormal );
			if ( VectorNormalize( vecUp ) < 0.1f )
				vecUp = Vector( 1.0f, 0.0f, 0.0f ) - vecNormal * vecNormal.x;
			VectorNormalize( vecUp );
		}

		vecRight = CrossProduct( vecNormal, vecUp );
		VectorNormalize( vecRight );
		vecUp = CrossProduct( vecRight, vecNormal );
		VectorNormalize( vecUp );
	}

	/// Nudges a portal center slightly away from adjacent walls/floors/ceilings so the oval fits cleanly.
	void NudgeFromCorners( Vector &vecCenter, const Vector &vecNormal, const Vector &vecRight, const Vector &vecUp )
	{
		const Vector vecOrigin = vecCenter + vecNormal * 4.0f;
		auto nudgeAxis = [&]( const Vector &vecAxis, float flHalfExtent )
		{
			trace_t trPos, trNeg;
			UTIL_TraceLine( vecOrigin, vecOrigin + vecAxis * flHalfExtent, MASK_SOLID_BRUSHONLY, nullptr, COLLISION_GROUP_NONE, &trPos );
			UTIL_TraceLine( vecOrigin, vecOrigin - vecAxis * flHalfExtent, MASK_SOLID_BRUSHONLY, nullptr, COLLISION_GROUP_NONE, &trNeg );

			if ( trPos.fraction < 1.0f && trNeg.fraction >= 1.0f )
				vecCenter -= vecAxis * ( ( 1.0f - trPos.fraction ) * flHalfExtent + 2.0f );
			else if ( trNeg.fraction < 1.0f && trPos.fraction >= 1.0f )
				vecCenter += vecAxis * ( ( 1.0f - trNeg.fraction ) * flHalfExtent + 2.0f );
		};

		nudgeAxis( vecRight, CHL2MPPortal::HALF_WIDTH );
		nudgeAxis( vecUp, CHL2MPPortal::HALF_HEIGHT );
	}

	bool CanTeleportEntity( CBaseEntity *pEntity )
	{
		if ( !pEntity || pEntity->IsWorld() || pEntity->IsMarkedForDeletion() )
			return false;

		if ( dynamic_cast<CHL2MPPortal *>( pEntity ) )
			return false;

		if ( CBasePlayer *pPlayer = ToBasePlayer( pEntity ) )
		{
			if ( !pPlayer->IsAlive() || pPlayer->IsObserver() || ( pPlayer->GetFlags() & FL_FROZEN ) )
				return false;
			if ( HonorDuel_IsActive() )
				return false;
			return true;
		}

		// NPCs and NextBots (antlions, Curse of the Djinn).
		if ( pEntity->MyCombatCharacterPointer() || pEntity->MyNextBotPointer() )
			return pEntity->IsAlive();

		// Grenades (frag, ant bomb, flashbang, flash mob, psychosis, chaser gnome) and rockets/bolts.
		if ( dynamic_cast<CBaseGrenade *>( pEntity ) )
			return true;

		if ( pEntity->GetMoveType() == MOVETYPE_VPHYSICS && pEntity->VPhysicsGetObject() && pEntity->VPhysicsGetObject()->IsMoveable() )
			return true;

		if ( pEntity->GetMoveType() == MOVETYPE_FLYGRAVITY || pEntity->GetMoveType() == MOVETYPE_FLY )
		{
			// Allow crossbow bolts, RPG rockets, combine balls, etc.
			return pEntity->GetOwnerEntity() != nullptr;
		}

		return false;
	}
#endif
}

IMPLEMENT_NETWORKCLASS_ALIASED( HL2MPPortal, DT_HL2MPPortal )

BEGIN_NETWORK_TABLE( CHL2MPPortal, DT_HL2MPPortal )
#ifdef CLIENT_DLL
	RecvPropBool( RECVINFO( m_bIsOrange ) ),
	RecvPropBool( RECVINFO( m_bLinked ) ),
	RecvPropEHandle( RECVINFO( m_hLinkedPortal ) ),
#else
	SendPropBool( SENDINFO( m_bIsOrange ) ),
	SendPropBool( SENDINFO( m_bLinked ) ),
	SendPropEHandle( SENDINFO( m_hLinkedPortal ) ),
#endif
END_NETWORK_TABLE()

LINK_ENTITY_TO_CLASS( hl2mp_portal, CHL2MPPortal );

#ifndef CLIENT_DLL
BEGIN_DATADESC( CHL2MPPortal )
	DEFINE_THINKFUNC( PortalThink ),
END_DATADESC()
#endif

CHL2MPPortal::CHL2MPPortal()
{
	m_bIsOrange = false;
	m_bLinked = false;
	s_activePortals.push_back( this );
}

CHL2MPPortal::~CHL2MPPortal()
{
	auto it = std::find( s_activePortals.begin(), s_activePortals.end(), this );
	if ( it != s_activePortals.end() )
		s_activePortals.erase( it );
}

CHL2MPPortal *CHL2MPPortal::GetLinkedPortal() const
{
	return dynamic_cast<CHL2MPPortal *>( m_hLinkedPortal.Get() );
}

void CHL2MPPortal::GetBasis( Vector &vecNormal, Vector &vecRight, Vector &vecUp ) const
{
	AngleVectors( GetAbsAngles(), &vecNormal, &vecRight, &vecUp );
}

Vector CHL2MPPortal::TransformPointToLinked( const Vector &vecPoint ) const
{
	CHL2MPPortal *pExit = GetLinkedPortal();
	if ( !pExit )
		return vecPoint;

	Vector nA, rA, uA, nB, rB, uB;
	GetBasis( nA, rA, uA );
	pExit->GetBasis( nB, rB, uB );

	const Vector delta = vecPoint - GetAbsOrigin();
	const float dN = DotProduct( delta, nA );
	const float dR = DotProduct( delta, rA );
	const float dU = DotProduct( delta, uA );

	// Entering Portal A (+normalA -> -normalB, +rightA -> -rightB, +upA -> +upB: det = +1 rigid rotation).
	return pExit->GetAbsOrigin() - nB * dN - rB * dR + uB * dU;
}

Vector CHL2MPPortal::TransformVectorToLinked( const Vector &vecDir ) const
{
	CHL2MPPortal *pExit = GetLinkedPortal();
	if ( !pExit )
		return vecDir;

	Vector nA, rA, uA, nB, rB, uB;
	GetBasis( nA, rA, uA );
	pExit->GetBasis( nB, rB, uB );

	const float dN = DotProduct( vecDir, nA );
	const float dR = DotProduct( vecDir, rA );
	const float dU = DotProduct( vecDir, uA );

	return -nB * dN - rB * dR + uB * dU;
}

#ifndef CLIENT_DLL

void CHL2MPPortal::Precache()
{
	BaseClass::Precache();
	PrecacheSound( PORTAL_OPEN_SOUND );
	PrecacheSound( PORTAL_ENTER_SOUND );
}

void CHL2MPPortal::Spawn()
{
	Precache();
	BaseClass::Spawn();

	SetMoveType( MOVETYPE_NONE );
	SetSolid( SOLID_NONE );
	AddEffects( EF_NOSHADOW );
	RemoveEffects( EF_NODRAW );

	SetThink( &CHL2MPPortal::PortalThink );
	SetNextThink( gpGlobals->curtime + THINK_INTERVAL );
}

void CHL2MPPortal::UpdateOnRemove()
{
	if ( CHL2MPPortal *pPartner = GetLinkedPortal() )
	{
		if ( pPartner->GetLinkedPortal() == this )
			pPartner->SetLinkedPortal( nullptr );
	}
	BaseClass::UpdateOnRemove();
}

int CHL2MPPortal::UpdateTransmitState()
{
	return SetTransmitState( FL_EDICT_ALWAYS );
}

void CHL2MPPortal::SetLinkedPortal( CHL2MPPortal *pOther )
{
	m_hLinkedPortal = pOther;
	m_bLinked = ( pOther != nullptr );
}

bool CHL2MPPortal::IsInsidePortalAperture( const Vector &vecPoint, float flDepthMargin, float flRadiusScale ) const
{
	Vector n, r, u;
	GetBasis( n, r, u );

	const Vector delta = vecPoint - GetAbsOrigin();
	const float dN = DotProduct( delta, n );
	if ( dN < -flDepthMargin || dN > flDepthMargin )
		return false;

	const float dR = DotProduct( delta, r ) / ( HALF_WIDTH * flRadiusScale );
	const float dU = DotProduct( delta, u ) / ( HALF_HEIGHT * flRadiusScale );
	return ( dR * dR + dU * dU ) <= 1.0f;
}

void CHL2MPPortal::PortalThink()
{
	SetNextThink( gpGlobals->curtime + THINK_INTERVAL );

	if ( !IsLinked() )
		return;

	CBaseEntity *pList[64];
	const int iCount = UTIL_EntitiesInSphere( pList, ARRAYSIZE( pList ), GetAbsOrigin(), HALF_HEIGHT + 28.0f, 0 );
	for ( int i = 0; i < iCount; ++i )
		TryTeleportEntity( pList[i] );
}

void CHL2MPPortal::TryTeleportEntity( CBaseEntity *pEntity )
{
	if ( !CanTeleportEntity( pEntity ) )
		return;

	CHL2MPPortal *pExit = GetLinkedPortal();
	if ( !pExit )
		return;

	const int iEntIdx = pEntity->entindex();
	const auto itCd = s_nextTeleportTime.find( iEntIdx );
	if ( itCd != s_nextTeleportTime.end() && gpGlobals->curtime < itCd->second )
		return;

	Vector nA, rA, uA, nB, rB, uB;
	GetBasis( nA, rA, uA );
	pExit->GetBasis( nB, rB, uB );

	// Get entity center and velocity.
	Vector vecCenter = pEntity->WorldSpaceCenter();
	Vector vecInVel = pEntity->GetAbsVelocity();
	IPhysicsObject *pPhys = pEntity->VPhysicsGetObject();
	const bool bUseVPhys = ( !pEntity->IsPlayer() && !pEntity->MyCombatCharacterPointer()
		&& pEntity->GetMoveType() == MOVETYPE_VPHYSICS && pPhys );
	if ( bUseVPhys )
		pPhys->GetVelocity( &vecInVel, nullptr );

	// Players have wider/taller hulls; give a forgiving depth/aperture check.
	const bool bIsPlayer = pEntity->IsPlayer();
	const float flDepth = bIsPlayer ? 28.0f : 24.0f;
	const float flScale = bIsPlayer ? 1.05f : 1.15f;

	if ( !IsInsidePortalAperture( vecCenter, flDepth, flScale ) )
		return;

	// Require moving toward the portal (or deep inside it) so brushing sideways past the outer rim doesn't snag.
	const float flDistFromPlane = DotProduct( vecCenter - GetAbsOrigin(), nA );
	const float flTowardSpeed = -DotProduct( vecInVel, nA );
	if ( flTowardSpeed < -30.0f && flDistFromPlane > 12.0f )
		return;

	// Transform velocity with full momentum preservation!
	Vector vecOutVel = TransformVectorToLinked( vecInVel );
	const float flSpeed = vecOutVel.Length();
	if ( flSpeed > MAX_EXIT_SPEED )
		vecOutVel *= MAX_EXIT_SPEED / flSpeed;

	if ( CBasePlayer *pPlayer = ToBasePlayer( pEntity ) )
	{
		// Ensure crisp pop-out velocity even when walking slowly into a portal.
		if ( nB.z >= 0.7f )
		{
			vecOutVel.z = MAX( vecOutVel.z, MIN_FLOOR_EXIT_SPEED );
		}
		else if ( fabsf( nB.z ) < 0.7f )
		{
			const float flOutDot = DotProduct( vecOutVel, nB );
			if ( flOutDot < MIN_WALL_EXIT_SPEED )
				vecOutVel += nB * ( MIN_WALL_EXIT_SPEED - flOutDot );
		}

		// Compute safe exit foot position clear of the exit surface.
		Vector vecExitPos;
		if ( nB.z >= 0.7f )
			vecExitPos = pExit->GetAbsOrigin() + Vector( 0.0f, 0.0f, 8.0f );
		else if ( nB.z <= -0.7f )
			vecExitPos = pExit->GetAbsOrigin() - Vector( 0.0f, 0.0f, 76.0f );
		else
			vecExitPos = pExit->GetAbsOrigin() + nB * 26.0f - Vector( 0.0f, 0.0f, 36.0f );

		// Nudge slightly along exit normal if the hull starts in solid geometry.
		for ( int iTry = 0; iTry < 6; ++iTry )
		{
			trace_t tr;
			UTIL_TraceHull( vecExitPos, vecExitPos, VEC_HULL_MIN, VEC_HULL_MAX, MASK_PLAYERSOLID_BRUSHONLY, pPlayer, COLLISION_GROUP_PLAYER_MOVEMENT, &tr );
			if ( !tr.startsolid )
				break;
			vecExitPos += nB * 6.0f;
		}

		// Transform look direction while keeping the player's horizon upright (roll = 0).
		Vector vecLookIn;
		AngleVectors( pPlayer->EyeAngles(), &vecLookIn );
		Vector vecLookOut = TransformVectorToLinked( vecLookIn );
		QAngle angOut;
		VectorAngles( vecLookOut, angOut );
		if ( angOut[PITCH] > 180.0f )
			angOut[PITCH] -= 360.0f;
		angOut[PITCH] = clamp( angOut[PITCH], -89.0f, 89.0f );
		angOut[ROLL] = 0.0f;

		pPlayer->Teleport( &vecExitPos, &angOut, &vecOutVel );
		pPlayer->SnapEyeAngles( angOut );

		// Prevent unfair fall damage from floor-to-wall momentum flings.
		if ( vecOutVel.z >= -100.0f )
			pPlayer->m_Local.m_flFallVelocity = 0.0f;

		const color32 tint = pExit->IsOrange()
			? color32{ 255, 145, 40, 85 }
			: color32{ 50, 185, 255, 85 };
		UTIL_ScreenFade( pPlayer, tint, 0.25f, 0.02f, FFADE_IN | FFADE_PURGE );
	}
	else
	{
		// Grenades, physics props, NPCs, NextBots (Djinn, antlions).
		const float flOutDot = DotProduct( vecOutVel, nB );
		if ( flOutDot < MIN_OBJECT_EXIT_SPEED )
			vecOutVel += nB * ( MIN_OBJECT_EXIT_SPEED - flOutDot );

		const Vector vecExitPos = pExit->GetAbsOrigin() + nB * 24.0f;
		QAngle angExit = pEntity->GetAbsAngles();
		if ( vecOutVel.LengthSqr() > 1.0f )
		{
			VectorAngles( vecOutVel, angExit );
			if ( pEntity->MyCombatCharacterPointer() || pEntity->MyNextBotPointer() )
			{
				angExit[PITCH] = 0.0f;
				angExit[ROLL] = 0.0f;
			}
		}

		pEntity->Teleport( &vecExitPos, &angExit, &vecOutVel );
		if ( bUseVPhys )
		{
			pPhys->SetVelocity( &vecOutVel, nullptr );
			pPhys->Wake();
		}
	}

	s_nextTeleportTime[iEntIdx] = gpGlobals->curtime + TELEPORT_COOLDOWN;
	EmitSound( PORTAL_ENTER_SOUND );
	pExit->EmitSound( PORTAL_ENTER_SOUND );
}

bool HL2MPPortal_Place( CBasePlayer *pPlayer, bool bOrange, Vector &vecOutHit )
{
	if ( !pPlayer || !pPlayer->IsAlive() )
		return false;

	if ( HonorDuel_IsActive() )
	{
		ClientPrint( pPlayer, HUD_PRINTCENTER, "Can't place portals during an honor duel." );
		return false;
	}

	Vector vecForward;
	AngleVectors( pPlayer->EyeAngles(), &vecForward );
	const Vector vecStart = pPlayer->Weapon_ShootPosition();
	const Vector vecEnd = vecStart + vecForward * PLACE_MAX_DIST;

	trace_t tr;
	UTIL_TraceLine( vecStart, vecEnd, MASK_SOLID_BRUSHONLY, pPlayer, COLLISION_GROUP_NONE, &tr );
	if ( tr.fraction >= 1.0f || tr.startsolid || ( tr.surface.flags & SURF_SKY ) )
		return false;

	// Don't stick portals onto invisible duel walls.
	if ( tr.m_pEnt && tr.m_pEnt->ClassMatches( "duel_wall" ) )
		return false;

	Vector vecNormal = tr.plane.normal;
	if ( VectorNormalize( vecNormal ) < 0.5f )
		return false;

	Vector vecRight, vecUp;
	ComputeSurfaceBasis( vecNormal, vecForward, vecRight, vecUp );

	Vector vecPos = tr.endpos + vecNormal * SURFACE_OFFSET;
	NudgeFromCorners( vecPos, vecNormal, vecRight, vecUp );

	// Verify the nudged spot still has solid surface behind it.
	trace_t trBack;
	UTIL_TraceLine( vecPos + vecNormal * 4.0f, vecPos - vecNormal * 8.0f, MASK_SOLID_BRUSHONLY, pPlayer, COLLISION_GROUP_NONE, &trBack );
	if ( trBack.fraction >= 1.0f )
		vecPos = tr.endpos + vecNormal * SURFACE_OFFSET;

	OwnerPortals &pair = s_ownerPortals[pPlayer->GetUserID()];
	CHL2MPPortal *pPartner = bOrange ? pair.hBlue.Get() : pair.hOrange.Get();

	if ( pPartner && ( pPartner->GetAbsOrigin() - vecPos ).Length() < MIN_PARTNER_DIST )
		return false;

	// Remove previous portal of the same color owned by this player.
	CHandle<CHL2MPPortal> &hSlot = bOrange ? pair.hOrange : pair.hBlue;
	if ( CHL2MPPortal *pOld = hSlot.Get() )
	{
		pOld->SetLinkedPortal( nullptr );
		UTIL_Remove( pOld );
		hSlot = nullptr;
	}

	const QAngle angPortal = BasisToAngles( vecNormal, vecRight, vecUp );
	auto *pPortal = static_cast<CHL2MPPortal *>( CBaseEntity::Create( "hl2mp_portal", vecPos, angPortal ) );
	if ( !pPortal )
		return false;

	pPortal->SetOrange( bOrange );
	hSlot = pPortal;

	if ( pPartner )
	{
		pPortal->SetLinkedPortal( pPartner );
		pPartner->SetLinkedPortal( pPortal );
	}

	pPortal->EmitSound( PORTAL_OPEN_SOUND );
	vecOutHit = vecPos;
	return true;
}

void HL2MPPortal_AddPVSForPlayer( CBasePlayer *pPlayer )
{
	if ( !pPlayer || s_activePortals.empty() )
		return;

	for ( CHL2MPPortal *pPortal : s_activePortals )
	{
		if ( !pPortal || !pPortal->IsLinked() )
			continue;

		CHL2MPPortal *pExit = pPortal->GetLinkedPortal();
		if ( !pExit )
			continue;

		Vector nExit, rExit, uExit;
		pExit->GetBasis( nExit, rExit, uExit );
		const Vector vecProbe = pExit->GetAbsOrigin() + nExit * 16.0f;
		engine->AddOriginToPVS( vecProbe );
	}
}

#else // CLIENT_DLL

void C_HL2MPPortal::OnDataChanged( DataUpdateType_t updateType )
{
	BaseClass::OnDataChanged( updateType );
	if ( updateType == DATA_UPDATE_CREATED )
	{
		m_pCoreMaterial = materials->FindMaterial( "effects/hl2mp_portal", TEXTURE_GROUP_CLIENT_EFFECTS );
		m_pRimMaterial = materials->FindMaterial( "effects/hl2mp_portal_rim", TEXTURE_GROUP_CLIENT_EFFECTS );
		SetNextClientThink( CLIENT_THINK_ALWAYS );
		UpdateVisibility();
	}
}

void C_HL2MPPortal::ClientThink()
{
	// Subtle dynamic light matching the portal color.
	dlight_t *pLight = effects->CL_AllocDlight( index );
	if ( pLight )
	{
		Vector n, r, u;
		GetBasis( n, r, u );
		pLight->origin = GetAbsOrigin() + n * 10.0f;
		pLight->radius = m_bLinked ? 115.0f : 70.0f;
		pLight->die = gpGlobals->curtime + 0.1f;
		pLight->decay = 0.0f;
		pLight->color.exponent = 2;
		if ( m_bIsOrange )
		{
			pLight->color.r = 255;
			pLight->color.g = 125;
			pLight->color.b = 30;
		}
		else
		{
			pLight->color.r = 40;
			pLight->color.g = 175;
			pLight->color.b = 255;
		}
	}
}

bool C_HL2MPPortal::ShouldDraw()
{
	return !IsEffectActive( EF_NODRAW );
}

void C_HL2MPPortal::GetRenderBounds( Vector &mins, Vector &maxs )
{
	mins.Init( -72.0f, -72.0f, -72.0f );
	maxs.Init( 72.0f, 72.0f, 72.0f );
}

void C_HL2MPPortal::EnsureMaterials()
{
	if ( !m_pCoreMaterial )
		m_pCoreMaterial = materials->FindMaterial( "effects/hl2mp_portal", TEXTURE_GROUP_CLIENT_EFFECTS );
	if ( !m_pRimMaterial )
		m_pRimMaterial = materials->FindMaterial( "effects/hl2mp_portal_rim", TEXTURE_GROUP_CLIENT_EFFECTS );
}

void C_HL2MPPortal::DrawStencilAperture()
{
	EnsureMaterials();
	if ( !m_pCoreMaterial || m_pCoreMaterial->IsErrorMaterial() )
		return;

	Vector n, r, u;
	GetBasis( n, r, u );

	// Slightly off the host wall so the aperture passes depth test against the wall while
	// crates, walls, and players in front of the portal still properly occlude it.
	const Vector center = GetAbsOrigin() + n * 1.25f;
	const float pulse = 1.0f + 0.025f * sinf( gpGlobals->curtime * 6.0f );
	const float w = HALF_WIDTH * pulse * 0.94f;
	const float h = HALF_HEIGHT * pulse * 0.94f;

	constexpr int SEGMENTS = 36;
	constexpr float TWO_PI = 6.2831853f;

	CMatRenderContextPtr pRenderContext( materials );
	pRenderContext->Bind( m_pCoreMaterial, this );

	IMesh *pMesh = pRenderContext->GetDynamicMesh();
	CMeshBuilder mb;
	mb.Begin( pMesh, MATERIAL_TRIANGLES, SEGMENTS );

	// Alpha=0 on $translucent: leaves framebuffer color & depth untouched, tests scene depth, writes stencil.
	for ( int i = 0; i < SEGMENTS; ++i )
	{
		const float a0 = TWO_PI * i / SEGMENTS;
		const float a1 = TWO_PI * ( i + 1 ) / SEGMENTS;
		const Vector p0 = center + r * ( cosf( a0 ) * w ) + u * ( sinf( a0 ) * h );
		const Vector p1 = center + r * ( cosf( a1 ) * w ) + u * ( sinf( a1 ) * h );

		mb.Position3fv( center.Base() );
		mb.Color4ub( 0, 0, 0, 0 );
		mb.TexCoord2f( 0, 0.5f, 0.5f );
		mb.AdvanceVertex();

		mb.Position3fv( p0.Base() );
		mb.Color4ub( 0, 0, 0, 0 );
		mb.TexCoord2f( 0, 0.5f, 0.5f );
		mb.AdvanceVertex();

		mb.Position3fv( p1.Base() );
		mb.Color4ub( 0, 0, 0, 0 );
		mb.TexCoord2f( 0, 0.5f, 0.5f );
		mb.AdvanceVertex();
	}

	mb.End();
	pMesh->Draw();
}

void C_HL2MPPortal::DrawPortalVisuals( bool bDrawCore )
{
	EnsureMaterials();
	if ( !m_pCoreMaterial || !m_pRimMaterial || m_pCoreMaterial->IsErrorMaterial() || m_pRimMaterial->IsErrorMaterial() )
		return;

	Vector n, r, u;
	GetBasis( n, r, u );

	const Vector center = GetAbsOrigin() + n * 0.75f;
	const float t = gpGlobals->curtime;
	const float pulse = 1.0f + 0.025f * sinf( t * 6.0f );
	const float w = HALF_WIDTH * pulse;
	const float h = HALF_HEIGHT * pulse;

	// Colors: iconic Portal Blue vs Portal Orange.
	const unsigned char rimR = m_bIsOrange ? 255 : 45;
	const unsigned char rimG = m_bIsOrange ? 135 : 190;
	const unsigned char rimB = m_bIsOrange ? 25 : 255;

	const unsigned char coreR = m_bIsOrange ? 120 : 15;
	const unsigned char coreG = m_bIsOrange ? 45 : 55;
	const unsigned char coreB = m_bIsOrange ? 10 : 120;
	const unsigned char coreAlpha = m_bLinked ? 185 : 115;

	constexpr int SEGMENTS = 36;
	constexpr float TWO_PI = 6.2831853f;

	CMatRenderContextPtr pRenderContext( materials );

	// 1. Translucent dark energy core ellipse (only drawn when unlinked or inside a recursive portal view).
	if ( bDrawCore )
	{
		pRenderContext->Bind( m_pCoreMaterial, this );
		IMesh *pMesh = pRenderContext->GetDynamicMesh();
		CMeshBuilder mb;
		mb.Begin( pMesh, MATERIAL_TRIANGLES, SEGMENTS );

		for ( int i = 0; i < SEGMENTS; ++i )
		{
			const float a0 = TWO_PI * i / SEGMENTS;
			const float a1 = TWO_PI * ( i + 1 ) / SEGMENTS;
			const Vector p0 = center + r * ( cosf( a0 ) * w * 0.94f ) + u * ( sinf( a0 ) * h * 0.94f );
			const Vector p1 = center + r * ( cosf( a1 ) * w * 0.94f ) + u * ( sinf( a1 ) * h * 0.94f );

			mb.Position3fv( center.Base() );
			mb.Color4ub( coreR / 3, coreG / 3, coreB / 3, coreAlpha );
			mb.TexCoord2f( 0, 0.5f, 0.5f );
			mb.AdvanceVertex();

			mb.Position3fv( p0.Base() );
			mb.Color4ub( coreR, coreG, coreB, coreAlpha );
			mb.TexCoord2f( 0, 0.5f, 0.5f );
			mb.AdvanceVertex();

			mb.Position3fv( p1.Base() );
			mb.Color4ub( coreR, coreG, coreB, coreAlpha );
			mb.TexCoord2f( 0, 0.5f, 0.5f );
			mb.AdvanceVertex();
		}

		mb.End();
		pMesh->Draw();
	}

	// 2. Bright additive glowing outer ring (interior stays 100% clear for Splitgate-style sightlines).
	pRenderContext->Bind( m_pRimMaterial, this );
	auto drawRing = [&]( float innerScale, float outerScale, unsigned char cr, unsigned char cg, unsigned char cb, unsigned char ca, float phase )
	{
		IMesh *pMesh = pRenderContext->GetDynamicMesh();
		CMeshBuilder mb;
		mb.Begin( pMesh, MATERIAL_QUADS, SEGMENTS );

		const Vector ringCenter = center + n * 0.8f;
		for ( int i = 0; i < SEGMENTS; ++i )
		{
			const float a0 = TWO_PI * i / SEGMENTS;
			const float a1 = TWO_PI * ( i + 1 ) / SEGMENTS;
			const float wave0 = 0.78f + 0.22f * sinf( a0 * 3.0f - t * 5.0f + phase );
			const float wave1 = 0.78f + 0.22f * sinf( a1 * 3.0f - t * 5.0f + phase );

			const Vector in0 = ringCenter + r * ( cosf( a0 ) * w * innerScale ) + u * ( sinf( a0 ) * h * innerScale );
			const Vector out0 = ringCenter + r * ( cosf( a0 ) * w * outerScale ) + u * ( sinf( a0 ) * h * outerScale );
			const Vector out1 = ringCenter + r * ( cosf( a1 ) * w * outerScale ) + u * ( sinf( a1 ) * h * outerScale );
			const Vector in1 = ringCenter + r * ( cosf( a1 ) * w * innerScale ) + u * ( sinf( a1 ) * h * innerScale );

			const unsigned char aByte0 = static_cast<unsigned char>( ca * wave0 );
			const unsigned char aByte1 = static_cast<unsigned char>( ca * wave1 );

			mb.Position3fv( in0.Base() );
			mb.Color4ub( cr, cg, cb, aByte0 );
			mb.TexCoord2f( 0, 0.0f, 0.0f );
			mb.AdvanceVertex();

			mb.Position3fv( out0.Base() );
			mb.Color4ub( cr, cg, cb, aByte0 );
			mb.TexCoord2f( 0, 1.0f, 0.0f );
			mb.AdvanceVertex();

			mb.Position3fv( out1.Base() );
			mb.Color4ub( cr, cg, cb, aByte1 );
			mb.TexCoord2f( 0, 1.0f, 1.0f );
			mb.AdvanceVertex();

			mb.Position3fv( in1.Base() );
			mb.Color4ub( cr, cg, cb, aByte1 );
			mb.TexCoord2f( 0, 0.0f, 1.0f );
			mb.AdvanceVertex();
		}

		mb.End();
		pMesh->Draw();
	};

	drawRing( 0.90f, 1.10f, rimR, rimG, rimB, 255, 0.0f );
	drawRing( 0.94f, 1.02f, 255, 255, 255, m_bLinked ? 235 : 130, 1.5f );
	if ( bDrawCore && m_bLinked )
		drawRing( 0.55f, 0.65f, rimR, rimG, rimB, 130, 3.14f );
}

int C_HL2MPPortal::DrawModel( int flags )
{
	// In the main view, linked portals are rendered by CViewRender::RenderHL2MPPortals
	// (live see-through stencil window + rim), so skip them during the main entity pass.
	if ( IsLinked() && !s_bRenderingPortalView )
		return 0;

	DrawPortalVisuals( true );
	return 1;
}

bool HL2MPPortal_IsRenderingPortalView()
{
	return s_bRenderingPortalView;
}

void HL2MPPortal_SetRenderingPortalView( bool bRendering )
{
	s_bRenderingPortalView = bRendering;
}

void HL2MPPortal_CollectVisibleLinked( const Vector &vecEyeOrigin, const Vector &vecEyeForward,
	CUtlVector<C_HL2MPPortal *> &outPortals, int iMaxPortals )
{
	outPortals.RemoveAll();
	if ( s_activePortals.empty() || iMaxPortals <= 0 )
		return;

	struct Candidate
	{
		C_HL2MPPortal *pPortal;
		float flDistSqr;
	};
	std::vector<Candidate> candidates;

	for ( C_HL2MPPortal *pPortal : s_activePortals )
	{
		if ( !pPortal || pPortal->IsDormant() || !pPortal->IsLinked() )
			continue;

		C_HL2MPPortal *pExit = pPortal->GetLinkedPortal();
		if ( !pExit || pExit->IsDormant() )
			continue;

		Vector n, r, u;
		pPortal->GetBasis( n, r, u );

		const Vector toEye = vecEyeOrigin - pPortal->GetAbsOrigin();
		// Must be on the front side of the portal plane.
		if ( DotProduct( toEye, n ) < -4.0f )
			continue;

		// Quick behind-camera cull (accounting for portal radius).
		const Vector toPortal = pPortal->GetAbsOrigin() - vecEyeOrigin;
		const float flDistSqr = toPortal.LengthSqr();
		if ( flDistSqr > 128.0f * 128.0f )
		{
			Vector dir = toPortal;
			VectorNormalize( dir );
			if ( DotProduct( dir, vecEyeForward ) < -0.15f )
				continue;
		}

		candidates.push_back( { pPortal, flDistSqr } );
	}

	std::sort( candidates.begin(), candidates.end(), []( const Candidate &a, const Candidate &b )
	{
		return a.flDistSqr < b.flDistSqr;
	} );

	const int nTake = MIN( static_cast<int>( candidates.size() ), iMaxPortals );
	for ( int i = 0; i < nTake; ++i )
		outPortals.AddToTail( candidates[i].pPortal );
}

#endif // !CLIENT_DLL

bool HL2MPPortal_TraceBullet( const Vector &vecStart, const Vector &vecEnd, unsigned int fMask,
	ITraceFilter *pFilter, trace_t &tr, Vector &vecDir, Vector &vecOutEntryHit, Vector &vecOutExitStart )
{
	if ( s_activePortals.empty() )
		return false;

	Vector curStart = vecStart;
	Vector curDir = vecDir;
	float flRemDist = ( vecEnd - vecStart ).Length();
	bool bPortaled = false;
	CHL2MPPortal *pIgnoreExit = nullptr;

	for ( int iHop = 0; iHop < MAX_BULLET_HOPS && flRemDist > 1.0f; ++iHop )
	{
		const float flHitDist = tr.fraction * flRemDist;

		CHL2MPPortal *pBestPortal = nullptr;
		float flBestT = flHitDist + 4.0f;
		Vector vecBestHit = vec3_origin;

		for ( CHL2MPPortal *pPortal : s_activePortals )
		{
			if ( !pPortal || pPortal == pIgnoreExit || !pPortal->IsLinked() )
				continue;

			Vector n, r, u;
			pPortal->GetBasis( n, r, u );

			// Ray must enter the front face of the portal.
			const float flDenom = DotProduct( curDir, n );
			if ( flDenom >= -0.001f )
				continue;

			const float flT = DotProduct( pPortal->GetAbsOrigin() - curStart, n ) / flDenom;
			if ( flT < 0.0f || flT > flBestT )
				continue;

			const Vector vecHit = curStart + curDir * flT;
			const Vector delta = vecHit - pPortal->GetAbsOrigin();
			const float dR = DotProduct( delta, r ) / CHL2MPPortal::HALF_WIDTH;
			const float dU = DotProduct( delta, u ) / CHL2MPPortal::HALF_HEIGHT;
			if ( ( dR * dR + dU * dU ) > 1.0f )
				continue;

			flBestT = flT;
			pBestPortal = pPortal;
			vecBestHit = vecHit;
		}

		if ( !pBestPortal )
			break;

		CHL2MPPortal *pExit = pBestPortal->GetLinkedPortal();
		if ( !pExit )
			break;

		if ( !bPortaled )
			vecOutEntryHit = vecBestHit;

		Vector nExit, rExit, uExit;
		pExit->GetBasis( nExit, rExit, uExit );

		Vector vecExitPoint = pBestPortal->TransformPointToLinked( vecBestHit ) + nExit * 2.0f;
		Vector vecExitDir = pBestPortal->TransformVectorToLinked( curDir );
		VectorNormalize( vecExitDir );

		flRemDist = MAX( 0.0f, flRemDist - flBestT );
		curStart = vecExitPoint;
		curDir = vecExitDir;
		vecOutExitStart = vecExitPoint;
		pIgnoreExit = pExit;
		bPortaled = true;

		// Use a fresh trace filter on the exit side so you can even shoot yourself through your own portal!
		CTraceFilterSimple exitFilter( nullptr, COLLISION_GROUP_NONE );
		UTIL_TraceLine( curStart, curStart + curDir * flRemDist, fMask, &exitFilter, &tr );
	}

	if ( bPortaled )
		vecDir = curDir;

	return bPortaled;
}
