/**
 * @file hl2mp_gamemodes.cpp
 * @brief Gamemode settings, Free-For-All individual scoring, CS:S bombsite
 * brush entity registration, and Hardpoint capture/rotation logic.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "hl2mp_gamemodes.h"
#include "hl2mp_gamerules.h"

#ifndef CLIENT_DLL
#include "beam_shared.h"
#include "collisionutils.h"
#include "igamesystem.h"
#include "nav_area.h"
#include "nav_mesh.h"
#include "recipientfilter.h"
#include "team.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar mp_gamemode( "mp_gamemode", "0", FCVAR_NOTIFY | FCVAR_REPLICATED,
	"Gamemode: 0 = Team Deathmatch, 1 = Free For All, 2 = Hardpoint.", true, 0.0f, true, 2.0f );
ConVar mp_ffa_scorelimit( "mp_ffa_scorelimit", "2000", FCVAR_NOTIFY | FCVAR_REPLICATED,
	"Points needed for a player to win a Free For All match.", true, 100.0f, false, 0.0f );
ConVar mp_hardpoint_rotate_time( "mp_hardpoint_rotate_time", "60", FCVAR_NOTIFY | FCVAR_REPLICATED,
	"Seconds before the active Hardpoint rotates to the next bombsite.", true, 10.0f, false, 0.0f );
ConVar mp_hardpoint_rate( "mp_hardpoint_rate", "25", FCVAR_NOTIFY | FCVAR_REPLICATED,
	"Points awarded per second to the team holding the active Hardpoint uncontested.", true, 1.0f, false, 0.0f );

GameMode HL2MP_GetGameMode()
{
	const int iMode = clamp( mp_gamemode.GetInt(), 0, 2 );
	return static_cast<GameMode>( iMode );
}

const char *HL2MP_GetGameModeName( GameMode mode )
{
	switch ( mode )
	{
	case GameMode::FFA:       return "Free For All";
	case GameMode::Hardpoint: return "Hardpoint";
	case GameMode::TDM:
	default:                  return "Team Deathmatch";
	}
}

#ifndef CLIENT_DLL

//-----------------------------------------------------------------------------
// CS:S brush zone entities: preserved as invisible volumes so Hardpoint uses
// real bombsite A / B (or hostage rescue) geometry on CS:S maps.
//-----------------------------------------------------------------------------
class CBombTargetZone : public CBaseEntity
{
public:
	DECLARE_CLASS( CBombTargetZone, CBaseEntity );

	void Spawn() override
	{
		SetSolid( SOLID_NONE );
		SetMoveType( MOVETYPE_NONE );
		AddEffects( EF_NODRAW );
		if ( GetModelName() != NULL_STRING )
			SetModel( STRING( GetModelName() ) );
	}
};

LINK_ENTITY_TO_CLASS( func_bomb_target, CBombTargetZone );

class CHostageRescueZone : public CBaseEntity
{
public:
	DECLARE_CLASS( CHostageRescueZone, CBaseEntity );

	void Spawn() override
	{
		SetSolid( SOLID_NONE );
		SetMoveType( MOVETYPE_NONE );
		AddEffects( EF_NODRAW );
		if ( GetModelName() != NULL_STRING )
			SetModel( STRING( GetModelName() ) );
	}
};

LINK_ENTITY_TO_CLASS( func_hostage_rescue, CHostageRescueZone );

namespace
{
	constexpr const char *HARDPOINT_BEAM_SPRITE = "sprites/laserbeam.vmt";
	constexpr float HARDPOINT_CHECK_INTERVAL = 0.1f;
	constexpr float HARDPOINT_SCORE_INTERVAL = 1.0f;
	constexpr float FALLBACK_ZONE_HALF = 96.0f;
	constexpr float FALLBACK_ZONE_HEIGHT = 128.0f;
	constexpr float FALLBACK_MIN_SPACING = 512.0f;

	//-------------------------------------------------------------------------
	// Free-For-All state
	//-------------------------------------------------------------------------
	struct FFAEntry
	{
		int iUserID = 0;
		int iScore = 0;
	};

	std::array<FFAEntry, MAX_PLAYERS + 1> s_FFAScores{};

	FFAEntry *GetOrInitFFAEntry( CBasePlayer *pPlayer )
	{
		if ( !pPlayer )
			return nullptr;
		const int iIdx = pPlayer->entindex();
		if ( iIdx < 1 || iIdx > MAX_PLAYERS )
			return nullptr;

		FFAEntry &entry = s_FFAScores[iIdx];
		if ( entry.iUserID != pPlayer->GetUserID() )
		{
			entry.iUserID = pPlayer->GetUserID();
			entry.iScore = 0;
		}
		return &entry;
	}

	void SendFFAStateToPlayer( CBasePlayer *pTarget, CBasePlayer *pLeader, int iTopScore, bool bTied )
	{
		if ( !pTarget || !pTarget->IsConnected() || pTarget->IsFakeClient() )
			return;

		const int iMyScore = FFA_GetPlayerPoints( pTarget );
		const int iLeaderIdx = pLeader ? pLeader->entindex() : 0;
		const char *pszLeaderName = pLeader ? pLeader->GetPlayerName() : "";

		CSingleUserRecipientFilter filter( pTarget );
		filter.MakeReliable();
		UserMessageBegin( filter, HL2MPGamemodes::FFA_STATE_MESSAGE );
			WRITE_LONG( iMyScore );
			WRITE_BYTE( iLeaderIdx );
			WRITE_LONG( iTopScore );
			WRITE_BYTE( bTied ? 1 : 0 );
			WRITE_STRING( pszLeaderName );
		MessageEnd();
	}

	//-------------------------------------------------------------------------
	// Hardpoint state
	//-------------------------------------------------------------------------
	struct HardpointZone
	{
		Vector vecMins = vec3_origin;
		Vector vecMaxs = vec3_origin;
		Vector vecCenter = vec3_origin;
		char szName[16] = "A";
		char cPreferred = '\0';
	};

	std::vector<HardpointZone> s_HardpointZones;
	std::vector<EHANDLE> s_HardpointBeams;
	int s_iActiveZone = -1;
	HardpointControl s_eControl = HardpointControl::Open;
	float s_flRotateEndTime = 0.0f;
	float s_flNextCheckTime = 0.0f;
	float s_flNextScoreTime = 0.0f;

	void GetControlBeamColor( HardpointControl eControl, int &r, int &g, int &b )
	{
		switch ( eControl )
		{
		case HardpointControl::Red:
			r = 255; g = 55; b = 55;
			break;
		case HardpointControl::Blue:
			r = 65; g = 135; b = 255;
			break;
		case HardpointControl::Contested:
			r = 255; g = 190; b = 25;
			break;
		case HardpointControl::Open:
		default:
			r = 240; g = 230; b = 150;
			break;
		}
	}

	void Hardpoint_ClearBeams()
	{
		for ( const EHANDLE &hBeam : s_HardpointBeams )
		{
			if ( CBaseEntity *pEnt = hBeam.Get() )
				UTIL_Remove( pEnt );
		}
		s_HardpointBeams.clear();
	}

	void Hardpoint_UpdateBeamColors()
	{
		int r, g, b;
		GetControlBeamColor( s_eControl, r, g, b );
		for ( const EHANDLE &hBeam : s_HardpointBeams )
		{
			if ( CBeam *pBeam = dynamic_cast<CBeam *>( hBeam.Get() ) )
				pBeam->SetColor( r, g, b );
		}
	}

	void Hardpoint_SpawnBeams( const HardpointZone &zone )
	{
		Hardpoint_ClearBeams();

		int r, g, b;
		GetControlBeamColor( s_eControl, r, g, b );

		const float flBottomZ = zone.vecMins.z + 10.0f;
		const float flTopZ = MIN( zone.vecMaxs.z, zone.vecMins.z + 96.0f );
		const Vector corners[4] =
		{
			Vector( zone.vecMins.x, zone.vecMins.y, 0.0f ),
			Vector( zone.vecMaxs.x, zone.vecMins.y, 0.0f ),
			Vector( zone.vecMaxs.x, zone.vecMaxs.y, 0.0f ),
			Vector( zone.vecMins.x, zone.vecMaxs.y, 0.0f ),
		};

		auto addBeam = [&]( const Vector &vecStart, const Vector &vecEnd, float flWidth, int iBrightness )
		{
			CBeam *pBeam = CBeam::BeamCreate( HARDPOINT_BEAM_SPRITE, flWidth );
			if ( !pBeam )
				return;
			pBeam->PointsInit( vecStart, vecEnd );
			pBeam->SetColor( r, g, b );
			pBeam->SetBrightness( iBrightness );
			pBeam->SetNoise( 0 );
			s_HardpointBeams.push_back( pBeam );
		};

		// Perimeter frame (bottom + top + 4 corner pillars).
		for ( int i = 0; i < 4; ++i )
		{
			const Vector &c0 = corners[i];
			const Vector &c1 = corners[( i + 1 ) % 4];
			addBeam( c0 + Vector( 0, 0, flBottomZ ), c1 + Vector( 0, 0, flBottomZ ), 4.0f, 220 );
			addBeam( c0 + Vector( 0, 0, flTopZ ), c1 + Vector( 0, 0, flTopZ ), 2.5f, 160 );
			addBeam( c0 + Vector( 0, 0, flBottomZ ), c0 + Vector( 0, 0, flTopZ ), 3.0f, 190 );
		}

		// Central vertical sky-beacon so the active site is visible across the map.
		const Vector vecBeaconStart( zone.vecCenter.x, zone.vecCenter.y, flBottomZ );
		trace_t tr;
		CTraceFilterWorldOnly worldFilter;
		UTIL_TraceLine( vecBeaconStart, vecBeaconStart + Vector( 0, 0, 1024.0f ), MASK_SOLID_BRUSHONLY, &worldFilter, &tr );
		const Vector vecBeaconEnd = tr.endpos - Vector( 0, 0, 4.0f );
		if ( vecBeaconEnd.z > vecBeaconStart.z + 32.0f )
			addBeam( vecBeaconStart, vecBeaconEnd, 6.0f, 180 );
	}

	void SendHardpointState( IRecipientFilter &filter, bool bActive )
	{
		UserMessageBegin( filter, HL2MPGamemodes::HARDPOINT_STATE_MESSAGE );
			if ( !bActive || s_iActiveZone < 0 || s_iActiveZone >= static_cast<int>( s_HardpointZones.size() ) )
			{
				WRITE_BYTE( 0 );
				WRITE_BYTE( 0 );
				WRITE_BYTE( 0 );
				WRITE_BYTE( static_cast<int>( HardpointControl::Open ) );
				WRITE_FLOAT( 0.0f );
				WRITE_FLOAT( 0.0f );
				WRITE_FLOAT( 0.0f );
				WRITE_FLOAT( 0.0f );
				WRITE_STRING( "" );
			}
			else
			{
				const HardpointZone &zone = s_HardpointZones[s_iActiveZone];
				WRITE_BYTE( 1 );
				WRITE_BYTE( s_iActiveZone );
				WRITE_BYTE( static_cast<int>( s_HardpointZones.size() ) );
				WRITE_BYTE( static_cast<int>( s_eControl ) );
				WRITE_FLOAT( s_flRotateEndTime );
				WRITE_FLOAT( zone.vecCenter.x );
				WRITE_FLOAT( zone.vecCenter.y );
				WRITE_FLOAT( zone.vecCenter.z );
				WRITE_STRING( zone.szName );
			}
		MessageEnd();
	}

	void BroadcastHardpointState( bool bActive )
	{
		CBroadcastRecipientFilter filter;
		filter.MakeReliable();
		SendHardpointState( filter, bActive );
	}

	/// Inspects the nav place name and entity targetname for CS:S "BombsiteA" / "BombsiteB" labels.
	char DetectPreferredSiteLetter( CBaseEntity *pEnt, const Vector &vecCenter )
	{
		if ( TheNavMesh )
		{
			if ( CNavArea *pArea = TheNavMesh->GetNearestNavArea( vecCenter, true, 512.0f, false, false ) )
			{
				const char *pszPlace = TheNavMesh->PlaceToName( pArea->GetPlace() );
				if ( pszPlace && pszPlace[0] )
				{
					if ( Q_stristr( pszPlace, "BombsiteA" ) || Q_stristr( pszPlace, "SiteA" ) || Q_stricmp( pszPlace, "A" ) == 0 )
						return 'A';
					if ( Q_stristr( pszPlace, "BombsiteB" ) || Q_stristr( pszPlace, "SiteB" ) || Q_stricmp( pszPlace, "B" ) == 0 )
						return 'B';
					if ( Q_stristr( pszPlace, "BombsiteC" ) || Q_stristr( pszPlace, "SiteC" ) || Q_stricmp( pszPlace, "C" ) == 0 )
						return 'C';
				}
			}
		}

		if ( pEnt && pEnt->GetEntityName() != NULL_STRING )
		{
			const char *pszName = STRING( pEnt->GetEntityName() );
			if ( Q_stristr( pszName, "site_a" ) || Q_stristr( pszName, "sitea" ) || Q_stristr( pszName, "bomb_a" ) || Q_stricmp( pszName, "a" ) == 0 )
				return 'A';
			if ( Q_stristr( pszName, "site_b" ) || Q_stristr( pszName, "siteb" ) || Q_stristr( pszName, "bomb_b" ) || Q_stricmp( pszName, "b" ) == 0 )
				return 'B';
			if ( Q_stristr( pszName, "site_c" ) || Q_stristr( pszName, "sitec" ) || Q_stristr( pszName, "bomb_c" ) || Q_stricmp( pszName, "c" ) == 0 )
				return 'C';
		}

		return '\0';
	}

	bool CollectBrushZones( const char *pszClassname )
	{
		for ( CBaseEntity *pEnt = gEntList.FindEntityByClassname( nullptr, pszClassname );
		      pEnt != nullptr;
		      pEnt = gEntList.FindEntityByClassname( pEnt, pszClassname ) )
		{
			Vector vecMins, vecMaxs;
			pEnt->CollisionProp()->WorldSpaceAABB( &vecMins, &vecMaxs );
			if ( vecMaxs.x - vecMins.x < 16.0f || vecMaxs.y - vecMins.y < 16.0f )
				continue;

			// Pad vertically so jumping players inside thin CS:S floor brushes still count.
			vecMins.z -= 8.0f;
			vecMaxs.z = MAX( vecMaxs.z, vecMins.z + 128.0f );

			HardpointZone zone;
			zone.vecMins = vecMins;
			zone.vecMaxs = vecMaxs;
			zone.vecCenter = Vector( ( vecMins.x + vecMaxs.x ) * 0.5f, ( vecMins.y + vecMaxs.y ) * 0.5f, vecMins.z + 56.0f );
			zone.cPreferred = DetectPreferredSiteLetter( pEnt, zone.vecCenter );
			s_HardpointZones.push_back( zone );
		}
		return !s_HardpointZones.empty();
	}

	void CollectFallbackZones()
	{
		std::vector<Vector> candidates;

		// Prefer the largest nav areas if a nav mesh is present.
		if ( TheNavAreas.Count() > 0 )
		{
			std::vector<CNavArea *> areas;
			areas.reserve( TheNavAreas.Count() );
			for ( int i = 0; i < TheNavAreas.Count(); ++i )
				areas.push_back( TheNavAreas[i] );

			std::sort( areas.begin(), areas.end(), []( const CNavArea *a, const CNavArea *b )
			{
				return a->GetSizeX() * a->GetSizeY() > b->GetSizeX() * b->GetSizeY();
			} );

			const int nLimit = MIN( static_cast<int>( areas.size() ), 64 );
			for ( int i = 0; i < nLimit; ++i )
				candidates.push_back( areas[i]->GetCenter() );
		}

		// Also include spawn points so maps without nav meshes still get Hardpoint zones.
		static const char *const s_spawnClasses[] =
		{
			"info_player_deathmatch", "info_player_combine", "info_player_rebel",
			"info_player_terrorist", "info_player_counterterrorist", "info_player_start",
		};
		for ( const char *pszClass : s_spawnClasses )
		{
			for ( CBaseEntity *pSpawn = gEntList.FindEntityByClassname( nullptr, pszClass );
			      pSpawn != nullptr;
			      pSpawn = gEntList.FindEntityByClassname( pSpawn, pszClass ) )
			{
				candidates.push_back( pSpawn->GetAbsOrigin() );
			}
		}

		CTraceFilterWorldOnly worldFilter;
		for ( const float flMinSpacing : { FALLBACK_MIN_SPACING, 256.0f, 0.0f } )
		{
			for ( const Vector &vecPos : candidates )
			{
				if ( s_HardpointZones.size() >= 3 )
					break;

				trace_t tr;
				UTIL_TraceLine( vecPos + Vector( 0, 0, 32.0f ), vecPos - Vector( 0, 0, 128.0f ), MASK_SOLID_BRUSHONLY, &worldFilter, &tr );
				const Vector vecFloor = tr.fraction < 1.0f ? tr.endpos : vecPos;

				bool bTooClose = false;
				for ( const HardpointZone &existing : s_HardpointZones )
				{
					if ( ( existing.vecCenter - vecFloor ).Length2D() < flMinSpacing )
					{
						bTooClose = true;
						break;
					}
				}
				if ( bTooClose )
					continue;

				HardpointZone zone;
				zone.vecMins = Vector( vecFloor.x - FALLBACK_ZONE_HALF, vecFloor.y - FALLBACK_ZONE_HALF, vecFloor.z - 8.0f );
				zone.vecMaxs = Vector( vecFloor.x + FALLBACK_ZONE_HALF, vecFloor.y + FALLBACK_ZONE_HALF, vecFloor.z + FALLBACK_ZONE_HEIGHT );
				zone.vecCenter = Vector( vecFloor.x, vecFloor.y, vecFloor.z + 56.0f );
				s_HardpointZones.push_back( zone );
			}
			if ( s_HardpointZones.size() >= 2 )
				break;
		}
	}

	void Hardpoint_CollectZones()
	{
		s_HardpointZones.clear();

		// Priority 1: CS:S bombsites (func_bomb_target).
		// Priority 2: CS:S hostage rescue zones (func_hostage_rescue).
		// Priority 3: Open nav areas / spawn points on non-CS maps.
		if ( !CollectBrushZones( "func_bomb_target" ) )
		{
			if ( !CollectBrushZones( "func_hostage_rescue" ) )
				CollectFallbackZones();
		}

		if ( s_HardpointZones.empty() )
			return;

		// Deterministic order: labeled A/B/C first, then sorted by (x, y).
		std::sort( s_HardpointZones.begin(), s_HardpointZones.end(), []( const HardpointZone &a, const HardpointZone &b )
		{
			if ( a.cPreferred != b.cPreferred )
			{
				if ( a.cPreferred == '\0' ) return false;
				if ( b.cPreferred == '\0' ) return true;
				return a.cPreferred < b.cPreferred;
			}
			if ( std::fabs( a.vecCenter.x - b.vecCenter.x ) > 1.0f )
				return a.vecCenter.x < b.vecCenter.x;
			return a.vecCenter.y < b.vecCenter.y;
		} );

		// Assign clean unique site letters ("A", "B", "C", ...).
		std::array<bool, 26> usedLetters{};
		for ( HardpointZone &zone : s_HardpointZones )
		{
			if ( zone.cPreferred >= 'A' && zone.cPreferred <= 'Z' && !usedLetters[zone.cPreferred - 'A'] )
			{
				usedLetters[zone.cPreferred - 'A'] = true;
				V_snprintf( zone.szName, sizeof( zone.szName ), "%c", zone.cPreferred );
			}
			else
			{
				zone.szName[0] = '\0';
			}
		}
		for ( HardpointZone &zone : s_HardpointZones )
		{
			if ( zone.szName[0] != '\0' )
				continue;
			char cNext = 'A';
			for ( int i = 0; i < 26; ++i )
			{
				if ( !usedLetters[i] )
				{
					usedLetters[i] = true;
					cNext = static_cast<char>( 'A' + i );
					break;
				}
			}
			V_snprintf( zone.szName, sizeof( zone.szName ), "%c", cNext );
		}
	}

	void Hardpoint_ActivateZone( int iIndex, bool bAnnounceMove )
	{
		if ( iIndex < 0 || iIndex >= static_cast<int>( s_HardpointZones.size() ) )
			return;

		s_iActiveZone = iIndex;
		s_eControl = HardpointControl::Open;
		s_flRotateEndTime = gpGlobals->curtime + MAX( 10.0f, mp_hardpoint_rotate_time.GetFloat() );
		s_flNextCheckTime = gpGlobals->curtime;
		s_flNextScoreTime = gpGlobals->curtime + HARDPOINT_SCORE_INTERVAL;

		const HardpointZone &zone = s_HardpointZones[s_iActiveZone];
		Hardpoint_SpawnBeams( zone );
		BroadcastHardpointState( true );

		if ( bAnnounceMove )
		{
			char szMsg[128];
			V_snprintf( szMsg, sizeof( szMsg ), "[Hardpoint] Active zone moved to Site %s!\n", zone.szName );
			UTIL_ClientPrintAll( HUD_PRINTTALK, szMsg );
		}
	}

	class CGamemodeCleanupSystem : public CAutoGameSystem
	{
	public:
		CGamemodeCleanupSystem() : CAutoGameSystem( "CGamemodeCleanupSystem" ) {}

		void LevelShutdownPostEntity() override
		{
			s_HardpointZones.clear();
			s_HardpointBeams.clear();
			s_iActiveZone = -1;
			s_eControl = HardpointControl::Open;
			s_flRotateEndTime = 0.0f;
			s_FFAScores.fill( FFAEntry{} );
		}
	};

	CGamemodeCleanupSystem g_GamemodeCleanupSystem;
}

void Gamemodes_Precache()
{
	CBaseEntity::PrecacheModel( HARDPOINT_BEAM_SPRITE );
}

void Gamemodes_OnRoundStart( bool bNewMatch )
{
	Hardpoint_ClearBeams();
	s_HardpointZones.clear();
	s_iActiveZone = -1;
	s_eControl = HardpointControl::Open;
	s_flRotateEndTime = 0.0f;

	const GameMode mode = HL2MP_GetGameMode();

	if ( bNewMatch )
	{
		s_FFAScores.fill( FFAEntry{} );
		for ( int i = 1; i <= gpGlobals->maxClients; ++i )
		{
			if ( CBasePlayer *pPlayer = UTIL_PlayerByIndex( i ) )
				GetOrInitFFAEntry( pPlayer );
		}
	}

	if ( mode == GameMode::FFA )
	{
		BroadcastHardpointState( false );
		FFA_BroadcastState();
		return;
	}

	if ( mode == GameMode::Hardpoint )
	{
		Hardpoint_CollectZones();
		if ( !s_HardpointZones.empty() )
		{
			// Alternate starting bombsite each round if multiple exist.
			const int iRound = HL2MPRules() ? MAX( 0, HL2MPRules()->GetRoundNumber() - 1 ) : 0;
			Hardpoint_ActivateZone( iRound % static_cast<int>( s_HardpointZones.size() ), false );
			char szMsg[128];
			V_snprintf( szMsg, sizeof( szMsg ), "[Hardpoint] Capture and hold Site %s! (+%d pts/s)\n",
				s_HardpointZones[s_iActiveZone].szName, mp_hardpoint_rate.GetInt() );
			UTIL_ClientPrintAll( HUD_PRINTTALK, szMsg );
		}
		else
		{
			BroadcastHardpointState( false );
		}
		return;
	}

	// TDM: ensure Hardpoint HUD is hidden.
	BroadcastHardpointState( false );
}

void Gamemodes_OnRoundEnd()
{
	Hardpoint_ClearBeams();
	s_eControl = HardpointControl::Open;
	BroadcastHardpointState( false );

	if ( HL2MP_GetGameMode() == GameMode::FFA )
		FFA_BroadcastState();
}

void Gamemodes_ClientActive( CBasePlayer *pPlayer )
{
	if ( !pPlayer )
		return;

	const GameMode mode = HL2MP_GetGameMode();
	if ( mode == GameMode::FFA )
	{
		GetOrInitFFAEntry( pPlayer );
		FFA_BroadcastState();
	}
	else if ( mode == GameMode::Hardpoint && !pPlayer->IsFakeClient() )
	{
		CSingleUserRecipientFilter filter( pPlayer );
		filter.MakeReliable();
		const bool bActive = HL2MPRules() && HL2MPRules()->GetRoundState() == RoundState::Playing
			&& s_iActiveZone >= 0 && s_iActiveZone < static_cast<int>( s_HardpointZones.size() );
		SendHardpointState( filter, bActive );
	}
}

void Gamemodes_ClientDisconnected( CBasePlayer *pPlayer )
{
	if ( !pPlayer )
		return;

	const int iIdx = pPlayer->entindex();
	if ( iIdx >= 1 && iIdx <= MAX_PLAYERS )
		s_FFAScores[iIdx] = FFAEntry{};

	if ( HL2MP_GetGameMode() == GameMode::FFA )
		FFA_BroadcastState();
}

int FFA_GetPlayerPoints( CBasePlayer *pPlayer )
{
	if ( !pPlayer )
		return 0;
	const int iIdx = pPlayer->entindex();
	if ( iIdx < 1 || iIdx > MAX_PLAYERS )
		return 0;
	const FFAEntry &entry = s_FFAScores[iIdx];
	if ( entry.iUserID != pPlayer->GetUserID() )
		return 0;
	return entry.iScore;
}

CBasePlayer *FFA_GetLeader( int &iTopScore, bool &bTied )
{
	iTopScore = 0;
	bTied = false;
	CBasePlayer *pLeader = nullptr;

	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		CBasePlayer *pPlayer = UTIL_PlayerByIndex( i );
		if ( !pPlayer || !pPlayer->IsConnected() || pPlayer->GetTeamNumber() == TEAM_SPECTATOR )
			continue;

		const int iScore = FFA_GetPlayerPoints( pPlayer );
		if ( !pLeader || iScore > iTopScore )
		{
			pLeader = pPlayer;
			iTopScore = iScore;
			bTied = false;
		}
		else if ( iScore == iTopScore )
		{
			bTied = true;
		}
	}

	return pLeader;
}

void FFA_BroadcastState()
{
	int iTopScore = 0;
	bool bTied = false;
	CBasePlayer *pLeader = FFA_GetLeader( iTopScore, bTied );

	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		if ( CBasePlayer *pPlayer = UTIL_PlayerByIndex( i ) )
			SendFFAStateToPlayer( pPlayer, pLeader, iTopScore, bTied );
	}
}

void FFA_AddPlayerPoints( CBasePlayer *pPlayer, int iPoints, const char *pszLabel )
{
	CHL2MPRules *pRules = HL2MPRules();
	if ( !pRules || !pPlayer || HL2MP_GetGameMode() != GameMode::FFA )
		return;
	if ( pRules->GetRoundState() != RoundState::Playing )
		return;

	FFAEntry *pEntry = GetOrInitFFAEntry( pPlayer );
	if ( !pEntry )
		return;

	pEntry->iScore += iPoints;

	if ( pszLabel && !pPlayer->IsFakeClient() )
	{
		CSingleUserRecipientFilter filter( pPlayer );
		UserMessageBegin( filter, HL2MPGamemodes::FFA_POINTS_MESSAGE );
			WRITE_LONG( iPoints );
			WRITE_STRING( pszLabel );
		MessageEnd();
	}

	FFA_BroadcastState();

	if ( pEntry->iScore >= mp_ffa_scorelimit.GetInt() )
		pRules->EndFFAMatch( pPlayer );
}

void Hardpoint_Think()
{
	CHL2MPRules *pRules = HL2MPRules();
	if ( !pRules || HL2MP_GetGameMode() != GameMode::Hardpoint )
		return;
	if ( pRules->GetRoundState() != RoundState::Playing )
		return;
	if ( s_HardpointZones.empty() || s_iActiveZone < 0 || s_iActiveZone >= static_cast<int>( s_HardpointZones.size() ) )
		return;

	// Rotate to the next bombsite when the rotation timer expires.
	if ( gpGlobals->curtime >= s_flRotateEndTime )
	{
		if ( s_HardpointZones.size() > 1 )
		{
			const int iNext = ( s_iActiveZone + 1 ) % static_cast<int>( s_HardpointZones.size() );
			Hardpoint_ActivateZone( iNext, true );
			return;
		}
		else
		{
			s_flRotateEndTime = gpGlobals->curtime + MAX( 10.0f, mp_hardpoint_rotate_time.GetFloat() );
			BroadcastHardpointState( true );
		}
	}

	// Periodically evaluate who is inside the active hardpoint AABB.
	if ( gpGlobals->curtime >= s_flNextCheckTime )
	{
		s_flNextCheckTime = gpGlobals->curtime + HARDPOINT_CHECK_INTERVAL;

		const HardpointZone &zone = s_HardpointZones[s_iActiveZone];
		int nRed = 0;
		int nBlue = 0;

		for ( int i = 1; i <= gpGlobals->maxClients; ++i )
		{
			CBasePlayer *pPlayer = UTIL_PlayerByIndex( i );
			if ( !pPlayer || !pPlayer->IsConnected() || !pPlayer->IsAlive() || pPlayer->IsObserver() )
				continue;

			const int iTeam = pPlayer->GetTeamNumber();
			if ( iTeam != TEAM_RED && iTeam != TEAM_BLUE )
				continue;

			const Vector vecAbsMin = pPlayer->GetAbsOrigin() + pPlayer->WorldAlignMins();
			const Vector vecAbsMax = pPlayer->GetAbsOrigin() + pPlayer->WorldAlignMaxs();
			if ( !IsBoxIntersectingBox( vecAbsMin, vecAbsMax, zone.vecMins, zone.vecMaxs ) )
				continue;

			if ( iTeam == TEAM_RED )
				++nRed;
			else
				++nBlue;
		}

		HardpointControl eNewControl = HardpointControl::Open;
		if ( nRed > 0 && nBlue > 0 )
			eNewControl = HardpointControl::Contested;
		else if ( nRed > 0 )
			eNewControl = HardpointControl::Red;
		else if ( nBlue > 0 )
			eNewControl = HardpointControl::Blue;

		if ( eNewControl != s_eControl )
		{
			s_eControl = eNewControl;
			Hardpoint_UpdateBeamColors();
			BroadcastHardpointState( true );
		}
	}

	// Award hold points every second to the uncontested team holding the zone.
	if ( gpGlobals->curtime >= s_flNextScoreTime )
	{
		s_flNextScoreTime = gpGlobals->curtime + HARDPOINT_SCORE_INTERVAL;

		if ( s_eControl == HardpointControl::Red )
			pRules->AddTeamPoints( TEAM_RED, mp_hardpoint_rate.GetInt(), "HARDPOINT" );
		else if ( s_eControl == HardpointControl::Blue )
			pRules->AddTeamPoints( TEAM_BLUE, mp_hardpoint_rate.GetInt(), "HARDPOINT" );
	}
}

CON_COMMAND( gamemode, "Switch gamemode and restart the match. Usage: gamemode <tdm|ffa|hardpoint>" )
{
	if ( !UTIL_IsCommandIssuedByServerAdmin() )
		return;

	if ( args.ArgC() < 2 )
	{
		Msg( "Current gamemode: %s (mp_gamemode %d)\nUsage: gamemode <tdm|ffa|hardpoint> (or 0, 1, 2)\n",
			HL2MP_GetGameModeName( HL2MP_GetGameMode() ), mp_gamemode.GetInt() );
		return;
	}

	const char *pszArg = args.Arg( 1 );
	int iNewMode = -1;
	if ( Q_stricmp( pszArg, "tdm" ) == 0 || Q_stricmp( pszArg, "team" ) == 0 || Q_stricmp( pszArg, "0" ) == 0 )
		iNewMode = static_cast<int>( GameMode::TDM );
	else if ( Q_stricmp( pszArg, "ffa" ) == 0 || Q_stricmp( pszArg, "freeforall" ) == 0 || Q_stricmp( pszArg, "dm" ) == 0 || Q_stricmp( pszArg, "1" ) == 0 )
		iNewMode = static_cast<int>( GameMode::FFA );
	else if ( Q_stricmp( pszArg, "hardpoint" ) == 0 || Q_stricmp( pszArg, "hp" ) == 0 || Q_stricmp( pszArg, "2" ) == 0 )
		iNewMode = static_cast<int>( GameMode::Hardpoint );

	if ( iNewMode < 0 )
	{
		Msg( "Unknown gamemode '%s'. Valid options: tdm (0), ffa (1), hardpoint (2)\n", pszArg );
		return;
	}

	mp_gamemode.SetValue( iNewMode );

	char szMsg[128];
	V_snprintf( szMsg, sizeof( szMsg ), "Gamemode switched to %s! Starting new match...\n",
		HL2MP_GetGameModeName( static_cast<GameMode>( iNewMode ) ) );
	UTIL_ClientPrintAll( HUD_PRINTTALK, szMsg );
	Msg( "%s", szMsg );

	if ( HL2MPRules() )
		HL2MPRules()->StartNewMatch();
}

#endif // !CLIENT_DLL
