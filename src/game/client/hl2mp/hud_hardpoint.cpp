/**
 * @file hud_hardpoint.cpp
 * @brief Client HUD for Hardpoint mode: compact top status strip showing the
 * active bombsite, rotation countdown, and control state, plus a 3D-tracked
 * objective waypoint marker clamped to the screen edges.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "hl2mp_gamemodes.h"
#include "hl2mp_gamerules.h"
#include "hudelement.h"
#include "hud_macros.h"
#include "iclientmode.h"
#include "view.h"
#include <vgui/ISurface.h>
#include <vgui_controls/Panel.h>

#include <cmath>

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

namespace
{
	constexpr int STRIP_Y = 44;			///< Below the top round-score bar (640x480 units).
	constexpr int STRIP_TALL = 16;
	constexpr int WAYPOINT_MARGIN = 32;
	constexpr int WAYPOINT_BOX = 22;

	Color ControlColor( HardpointControl eControl, int iAlpha )
	{
		switch ( eControl )
		{
		case HardpointControl::Red:       return Color( 215, 45, 45, iAlpha );
		case HardpointControl::Blue:      return Color( 45, 95, 225, iAlpha );
		case HardpointControl::Contested: return Color( 235, 175, 25, iAlpha );
		case HardpointControl::Open:
		default:                          return Color( 220, 205, 120, iAlpha );
		}
	}

	const char *ControlLabel( HardpointControl eControl )
	{
		switch ( eControl )
		{
		case HardpointControl::Red:       return "RED CONTROL";
		case HardpointControl::Blue:      return "BLUE CONTROL";
		case HardpointControl::Contested: return "CONTESTED";
		case HardpointControl::Open:
		default:                          return "OPEN";
		}
	}
}

class CHudHardpoint : public CHudElement, public vgui::Panel
{
	DECLARE_CLASS_SIMPLE( CHudHardpoint, vgui::Panel );

public:
	explicit CHudHardpoint( const char *pElementName );

	void Init() override;
	void VidInit() override;
	bool ShouldDraw() override;
	void MsgFunc_HardpointState( bf_read &msg );

protected:
	void ApplySchemeSettings( vgui::IScheme *pScheme ) override;
	void Paint() override;

private:
	int Scaled( int i ) const { return vgui::scheme()->GetProportionalScaledValue( i ); }
	void DrawCenteredText( const wchar_t *pszText, vgui::HFont hFont, int xCenter, int y, Color color );
	void DrawStatusStrip();
	void DrawWaypoint();

	vgui::HFont m_hFont = vgui::INVALID_FONT;
	vgui::HFont m_hBoldFont = vgui::INVALID_FONT;

	bool m_bActive = false;
	int m_iZoneIndex = 0;
	int m_iZoneCount = 0;
	HardpointControl m_eControl = HardpointControl::Open;
	float m_flRotateEndTime = 0.0f;
	Vector m_vecZoneCenter = vec3_origin;
	char m_szZoneName[16] = "A";
};

DECLARE_HUDELEMENT( CHudHardpoint );
DECLARE_HUD_MESSAGE( CHudHardpoint, HardpointState );

CHudHardpoint::CHudHardpoint( const char *pElementName )
	: CHudElement( pElementName ), BaseClass( nullptr, "HudHardpoint" )
{
	SetParent( g_pClientMode->GetViewport() );
	SetPaintBackgroundEnabled( false );
}

void CHudHardpoint::Init()
{
	HOOK_HUD_MESSAGE( CHudHardpoint, HardpointState );
}

void CHudHardpoint::VidInit()
{
	m_bActive = false;
	m_iZoneIndex = 0;
	m_iZoneCount = 0;
	m_eControl = HardpointControl::Open;
	m_flRotateEndTime = 0.0f;
	m_vecZoneCenter = vec3_origin;
	V_strncpy( m_szZoneName, "A", sizeof( m_szZoneName ) );
}

void CHudHardpoint::ApplySchemeSettings( vgui::IScheme *pScheme )
{
	BaseClass::ApplySchemeSettings( pScheme );
	m_hFont = pScheme->GetFont( "HudHintTextSmall", true );
	m_hBoldFont = pScheme->GetFont( "Trebuchet18", true );
	if ( m_hBoldFont == vgui::INVALID_FONT )
		m_hBoldFont = pScheme->GetFont( "Trebuchet24", true );

	SetBounds( 0, 0, ScreenWidth(), ScreenHeight() );
}

void CHudHardpoint::MsgFunc_HardpointState( bf_read &msg )
{
	m_bActive = msg.ReadByte() != 0;
	m_iZoneIndex = msg.ReadByte();
	m_iZoneCount = msg.ReadByte();
	m_eControl = static_cast<HardpointControl>( clamp( msg.ReadByte(), 0, 3 ) );
	m_flRotateEndTime = msg.ReadFloat();
	m_vecZoneCenter.x = msg.ReadFloat();
	m_vecZoneCenter.y = msg.ReadFloat();
	m_vecZoneCenter.z = msg.ReadFloat();
	msg.ReadString( m_szZoneName, sizeof( m_szZoneName ) );
}

bool CHudHardpoint::ShouldDraw()
{
	return CHudElement::ShouldDraw()
		&& m_bActive
		&& HL2MP_GetGameMode() == GameMode::Hardpoint
		&& HL2MPRules()
		&& HL2MPRules()->GetRoundState() == RoundState::Playing;
}

void CHudHardpoint::DrawCenteredText( const wchar_t *pszText, vgui::HFont hFont, int xCenter, int y, Color color )
{
	vgui::surface()->DrawSetTextFont( hFont );
	vgui::surface()->DrawSetTextColor( color );
	vgui::surface()->DrawSetTextPos( xCenter - UTIL_ComputeStringWidth( hFont, pszText ) / 2, y );
	vgui::surface()->DrawPrintText( pszText, wcslen( pszText ) );
}

void CHudHardpoint::DrawStatusStrip()
{
	const float flLeft = MAX( 0.0f, m_flRotateEndTime - gpGlobals->curtime );
	const int iSecs = static_cast<int>( std::ceil( flLeft ) );

	char szUtf8[128];
	if ( m_iZoneCount > 1 )
	{
		V_snprintf( szUtf8, sizeof( szUtf8 ), "HARDPOINT %s  |  NEXT %d:%02d  |  %s",
			m_szZoneName, iSecs / 60, iSecs % 60, ControlLabel( m_eControl ) );
	}
	else
	{
		V_snprintf( szUtf8, sizeof( szUtf8 ), "HARDPOINT %s  |  %s",
			m_szZoneName, ControlLabel( m_eControl ) );
	}

	wchar_t szWide[128];
	V_UTF8ToUnicode( szUtf8, szWide, sizeof( szWide ) );

	const int iTextWide = UTIL_ComputeStringWidth( m_hFont, szWide );
	const int iTextTall = vgui::surface()->GetFontTall( m_hFont );
	const int iBoxWide = iTextWide + Scaled( 16 );
	const int iBoxTall = MAX( Scaled( STRIP_TALL ), iTextTall + Scaled( 4 ) );
	const int x = ( GetWide() - iBoxWide ) / 2;
	const int y = Scaled( STRIP_Y );

	DrawBox( x, y, iBoxWide, iBoxTall, Color( 0, 0, 0, 165 ), 1.0f );

	// Colored accent bar along the left and bottom edge.
	const Color accent = ControlColor( m_eControl, 235 );
	vgui::surface()->DrawSetColor( accent );
	vgui::surface()->DrawFilledRect( x, y, x + Scaled( 3 ), y + iBoxTall );
	vgui::surface()->DrawFilledRect( x, y + iBoxTall - Scaled( 2 ), x + iBoxWide, y + iBoxTall );

	DrawCenteredText( szWide, m_hFont, GetWide() / 2, y + ( iBoxTall - iTextTall ) / 2, Color( 255, 255, 255, 255 ) );
}

void CHudHardpoint::DrawWaypoint()
{
	const int iScreenW = GetWide();
	const int iScreenH = GetTall();
	const int iMargin = Scaled( WAYPOINT_MARGIN );

	int x = 0;
	int y = 0;
	const bool bInFront = GetVectorInScreenSpace( m_vecZoneCenter, x, y );

	if ( !bInFront )
	{
		// Behind the camera: push smoothly to the corresponding screen edge.
		const Vector vecDir = m_vecZoneCenter - MainViewOrigin();
		float flRight = DotProduct( vecDir, MainViewRight() );
		float flUp = DotProduct( vecDir, MainViewUp() );
		const float flLen = std::sqrt( flRight * flRight + flUp * flUp );
		if ( flLen > 0.001f )
		{
			flRight /= flLen;
			flUp /= flLen;
		}
		else
		{
			flRight = 0.0f;
			flUp = -1.0f;
		}
		const float flHalfW = iScreenW * 0.5f - iMargin;
		const float flHalfH = iScreenH * 0.5f - iMargin;
		const float flScaleX = std::fabs( flRight ) > 0.001f ? flHalfW / std::fabs( flRight ) : 1e6f;
		const float flScaleY = std::fabs( flUp ) > 0.001f ? flHalfH / std::fabs( flUp ) : 1e6f;
		const float flScale = MIN( flScaleX, flScaleY );
		x = static_cast<int>( iScreenW * 0.5f + flRight * flScale );
		y = static_cast<int>( iScreenH * 0.5f - flUp * flScale );
	}

	x = clamp( x, iMargin, iScreenW - iMargin );
	y = clamp( y, iMargin + Scaled( 48 ), iScreenH - iMargin );

	const int iBox = Scaled( WAYPOINT_BOX );
	const int x0 = x - iBox / 2;
	const int y0 = y - iBox / 2;

	// Background badge + crisp border colored by control state.
	DrawBox( x0, y0, iBox, iBox, Color( 0, 0, 0, 175 ), 1.0f );
	const Color border = ControlColor( m_eControl, 240 );
	vgui::surface()->DrawSetColor( border );
	vgui::surface()->DrawOutlinedRect( x0, y0, x0 + iBox, y0 + iBox );
	vgui::surface()->DrawOutlinedRect( x0 + 1, y0 + 1, x0 + iBox - 1, y0 + iBox - 1 );

	wchar_t szSite[16];
	V_UTF8ToUnicode( m_szZoneName, szSite, sizeof( szSite ) );
	const int iSiteTall = vgui::surface()->GetFontTall( m_hBoldFont );
	DrawCenteredText( szSite, m_hBoldFont, x, y - iSiteTall / 2, border );

	// Distance in meters underneath (1 meter ~= 39.37 Source units).
	const float flDistUnits = ( m_vecZoneCenter - MainViewOrigin() ).Length();
	const int iMeters = static_cast<int>( flDistUnits / 39.37f + 0.5f );
	char szDist[16];
	V_snprintf( szDist, sizeof( szDist ), "%dm", iMeters );
	wchar_t szDistWide[16];
	V_UTF8ToUnicode( szDist, szDistWide, sizeof( szDistWide ) );
	DrawCenteredText( szDistWide, m_hFont, x, y0 + iBox + Scaled( 2 ), Color( 255, 255, 255, 230 ) );
}

void CHudHardpoint::Paint()
{
	if ( m_hFont == vgui::INVALID_FONT || m_hBoldFont == vgui::INVALID_FONT )
		return;

	DrawWaypoint();
	DrawStatusStrip();
}
