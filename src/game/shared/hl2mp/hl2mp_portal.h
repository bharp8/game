/**
 * @file hl2mp_portal.h
 * @brief Portal-style linked portals (hl2mp_portal): placeable on any solid wall, floor,
 * or ceiling. Preserves momentum ("speedy thing goes in, speedy thing comes out") for
 * players, grenades, physics props, NPCs/NextBots (Djinn, antlions), and hitscan bullets.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#ifndef HL2MP_PORTAL_H
#define HL2MP_PORTAL_H
#ifdef _WIN32
#pragma once
#endif

class CBasePlayer;
class CBaseEntity;
class ITraceFilter;

#ifdef CLIENT_DLL
	#define CHL2MPPortal C_HL2MPPortal
#endif

class CHL2MPPortal : public CBaseEntity
{
	DECLARE_CLASS( CHL2MPPortal, CBaseEntity );
	DECLARE_NETWORKCLASS();

public:
	static constexpr float HALF_WIDTH = 38.0f;
	static constexpr float HALF_HEIGHT = 48.0f;

	CHL2MPPortal();
	~CHL2MPPortal() override;

	bool IsOrange() const { return m_bIsOrange; }
	bool IsLinked() const { return m_bLinked && m_hLinkedPortal.Get() != nullptr; }
	CHL2MPPortal *GetLinkedPortal() const;

	/// Outward surface normal, right, and up axes lying on the portal plane.
	void GetBasis( Vector &vecNormal, Vector &vecRight, Vector &vecUp ) const;

	/// Maps a point / direction vector from entering this portal to exiting its linked partner.
	Vector TransformPointToLinked( const Vector &vecPoint ) const;
	Vector TransformVectorToLinked( const Vector &vecDir ) const;

#ifndef CLIENT_DLL
	DECLARE_DATADESC();

	void Precache() override;
	void Spawn() override;
	void UpdateOnRemove() override;
	int UpdateTransmitState() override;

	void SetOrange( bool bOrange ) { m_bIsOrange = bOrange; }
	void SetLinkedPortal( CHL2MPPortal *pOther );

private:
	void PortalThink();
	void TryTeleportEntity( CBaseEntity *pEntity );
	bool IsInsidePortalAperture( const Vector &vecPoint, float flDepthMargin, float flRadiusScale ) const;
#else
	void OnDataChanged( DataUpdateType_t updateType ) override;
	void ClientThink() override;
	bool ShouldDraw() override;
	bool IsTransparent() override { return true; }
	RenderGroup_t GetRenderGroup() override { return RENDER_GROUP_TRANSLUCENT_ENTITY; }
	void GetRenderBounds( Vector &mins, Vector &maxs ) override;
	int DrawModel( int flags ) override;

	/// Draws an alpha-0 aperture ellipse (depth-tested, no depth/color write) to stamp the stencil mask.
	void DrawStencilAperture();
	/// Draws the Splitgate-style glowing outer portal rim (and optionally a tinted translucent core).
	void DrawPortalVisuals( bool bDrawCore );

private:
	void EnsureMaterials();
	IMaterial *m_pCoreMaterial = nullptr;
	IMaterial *m_pRimMaterial = nullptr;
#endif

private:
	CNetworkVar( bool, m_bIsOrange );
	CNetworkVar( bool, m_bLinked );
	CNetworkHandle( CBaseEntity, m_hLinkedPortal );
};

#ifndef CLIENT_DLL
/// Places (or moves) the player's Blue or Orange portal at the surface they are aiming at.
/// Returns true if placement succeeded and fills vecOutHit with the impact position.
bool HL2MPPortal_Place( CBasePlayer *pPlayer, bool bOrange, Vector &vecOutHit );

/// Adds every linked portal's exit origin to the player's server-side PVS so remote
/// players, bots, props, and grenades on the other side of portals always transmit.
void HL2MPPortal_AddPVSForPlayer( CBasePlayer *pPlayer );
#endif

/// Shared hitscan bullet pass-through for CBaseEntity::FireBullets.
/// If the segment [vecStart, tr.endpos] enters a linked portal before hitting geometry,
/// redirects the bullet through the exit portal (up to 4 hops) and updates tr and vecDir.
/// Returns true if the bullet went through at least one portal (and outputs vecOutFinalStart
/// for tracers emerging from the final exit portal).
bool HL2MPPortal_TraceBullet( const Vector &vecStart, const Vector &vecEnd, unsigned int fMask,
	ITraceFilter *pFilter, trace_t &tr, Vector &vecDir, Vector &vecOutEntryHit, Vector &vecOutExitStart );

#ifdef CLIENT_DLL
/// Client-side Splitgate-style stencil portal rendering helpers (called from viewrender.cpp).
bool HL2MPPortal_IsRenderingPortalView();
void HL2MPPortal_SetRenderingPortalView( bool bRendering );
void HL2MPPortal_CollectVisibleLinked( const Vector &vecEyeOrigin, const Vector &vecEyeForward,
	CUtlVector<C_HL2MPPortal *> &outPortals, int iMaxPortals );
#endif

#endif // HL2MP_PORTAL_H
