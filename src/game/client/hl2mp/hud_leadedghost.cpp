/**
 * @file hud_leadedghost.cpp
 * @brief Client HUD and audio feedback for the Leaded Ghost item:
 * draws a heavy lead-gray ghostly vignette + countdown bar for affected players,
 * and a clean active timer badge for the caller.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "hl2mp_leadedghost.h"
#include "c_hl2mp_player.h"
#include "hudelement.h"
#include "hud_macros.h"
#include "iclientmode.h"
#include <vgui/ISurface.h>
#include <vgui_controls/Panel.h>

#include <cmath>

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

namespace
{
	constexpr int PILL_Y = 392;			///< Lower-center (640x480 scaled units), above health/ammo.
	constexpr int PILL_TALL = 22;
	constexpr int BAR_TALL = 3;
	constexpr int VIGNETTE_STEPS = 8;
}

class CHudLeadedGhost : public CHudElement, public vgui::Panel
{
	DECLARE_CLASS_SIMPLE( CHudLeadedGhost, vgui::Panel );

public:
	explicit CHudLeadedGhost( const char *pElementName );

	void Init() override;
	void VidInit() override;
	bool ShouldDraw() override;
	void MsgFunc_LeadedGhost( bf_read &msg );

protected:
	void ApplySchemeSettings( vgui::IScheme *pScheme ) override;
	void Paint() override;

private:
	int Scaled( int i ) const { return vgui::scheme()->GetProportionalScaledValue( i ); }
	void DrawLeadVignette( float flIntensity );

	vgui::HFont m_hFont = vgui::INVALID_FONT;
	vgui::HFont m_hSmallFont = vgui::INVALID_FONT;

	bool m_bActive = false;
	bool m_bIsCaller = false;
	float m_flStartTime = 0.0f;
	float m_flEndTime = 0.0f;
	char m_szCallerName[MAX_PLAYER_NAME_LENGTH] = "";
};

DECLARE_HUDELEMENT( CHudLeadedGhost );
DECLARE_HUD_MESSAGE( CHudLeadedGhost, LeadedGhost );

CHudLeadedGhost::CHudLeadedGhost( const char *pElementName )
	: CHudElement( pElementName ), BaseClass( nullptr, "HudLeadedGhost" )
{
	SetParent( g_pClientMode->GetViewport() );
	SetPaintBackgroundEnabled( false );
}

void CHudLeadedGhost::Init()
{
	HOOK_HUD_MESSAGE( CHudLeadedGhost, LeadedGhost );
}

void CHudLeadedGhost::VidInit()
{
	m_bActive = false;
	m_bIsCaller = false;
	m_flStartTime = 0.0f;
	m_flEndTime = 0.0f;
	m_szCallerName[0] = '\0';
}

void CHudLeadedGhost::ApplySchemeSettings( vgui::IScheme *pScheme )
{
	BaseClass::ApplySchemeSettings( pScheme );
	m_hFont = pScheme->GetFont( "Trebuchet18", true );
	if ( m_hFont == vgui::INVALID_FONT )
		m_hFont = pScheme->GetFont( "Default", true );
	m_hSmallFont = pScheme->GetFont( "HudHintTextSmall", true );

	SetBounds( 0, 0, ScreenWidth(), ScreenHeight() );
}

void CHudLeadedGhost::MsgFunc_LeadedGhost( bf_read &msg )
{
	const bool bActive = msg.ReadByte() != 0;
	const bool bIsCaller = msg.ReadByte() != 0;
	const float flEndTime = msg.ReadFloat();
	char szCaller[MAX_PLAYER_NAME_LENGTH];
	msg.ReadString( szCaller, sizeof( szCaller ) );

	m_bActive = bActive;
	m_bIsCaller = bIsCaller;
	m_flStartTime = gpGlobals->curtime;
	m_flEndTime = flEndTime;
	V_strncpy( m_szCallerName, szCaller, sizeof( m_szCallerName ) );

	if ( bActive )
	{
		vgui::surface()->PlaySound( "ambient/atmosphere/tone_alley.wav" );
		if ( !bIsCaller )
			vgui::surface()->PlaySound( "physics/metal/metal_solid_impact_hard5.wav" );
	}
}

bool CHudLeadedGhost::ShouldDraw()
{
	if ( !CHudElement::ShouldDraw() || !m_bActive )
		return false;

	if ( gpGlobals->curtime >= m_flEndTime )
	{
		m_bActive = false;
		return false;
	}

	return true;
}

void CHudLeadedGhost::DrawLeadVignette( float flIntensity )
{
	const int w = GetWide();
	const int h = GetTall();
	const int maxBandX = w / 7;
	const int maxBandY = h / 6;

	// Soft stepped edge frame in cold spectral lead-gray.
	for ( int i = 0; i < VIGNETTE_STEPS; ++i )
	{
		const float t = 1.0f - static_cast<float>( i ) / static_cast<float>( VIGNETTE_STEPS );
		const int alpha = static_cast<int>( 14.0f * t * t * flIntensity );
		if ( alpha <= 0 )
			continue;

		const int bx = ( maxBandX * ( i + 1 ) ) / VIGNETTE_STEPS;
		const int by = ( maxBandY * ( i + 1 ) ) / VIGNETTE_STEPS;
		const int prevX = ( maxBandX * i ) / VIGNETTE_STEPS;
		const int prevY = ( maxBandY * i ) / VIGNETTE_STEPS;

		vgui::surface()->DrawSetColor( 55, 65, 80, alpha );
		// Top & bottom strips (heavier at bottom to evoke lead weight).
		vgui::surface()->DrawFilledRect( 0, prevY, w, by );
		vgui::surface()->DrawFilledRect( 0, h - by, w, h - prevY );
		// Left & right strips.
		vgui::surface()->DrawFilledRect( prevX, by, bx, h - by );
		vgui::surface()->DrawFilledRect( w - bx, by, w - prevX, h - by );
	}

	// Extra heavy bottom mist band.
	const int bottomAlpha = static_cast<int>( 45.0f * flIntensity );
	vgui::surface()->DrawSetColor( 42, 50, 62, bottomAlpha );
	vgui::surface()->DrawFilledRect( 0, h - h / 14, w, h );
}

void CHudLeadedGhost::Paint()
{
	if ( m_hFont == vgui::INVALID_FONT )
		return;

	const float flLeft = MAX( 0.0f, m_flEndTime - gpGlobals->curtime );
	const float flTotal = MAX( 1.0f, mp_leadedghost_duration.GetFloat() );
	const float flFrac = clamp( flLeft / flTotal, 0.0f, 1.0f );

	C_HL2MP_Player *pLocal = C_HL2MP_Player::GetLocalHL2MPPlayer();
	const bool bGrounded = !m_bIsCaller && pLocal && pLocal->IsLeadedGhosted();

	if ( bGrounded )
	{
		const float flPulse = 0.85f + 0.15f * std::sin( gpGlobals->curtime * 4.5f );
		const float flFadeOut = clamp( flLeft / 1.5f, 0.0f, 1.0f );
		DrawLeadVignette( flPulse * flFadeOut );
	}

	char szLine[128];
	if ( m_bIsCaller )
	{
		V_snprintf( szLine, sizeof( szLine ), "LEADED GHOST ACTIVE  |  %.1fs  |  ALL OTHERS GROUNDED", flLeft );
	}
	else
	{
		V_snprintf( szLine, sizeof( szLine ), "LEADED GHOST  |  %.1fs  |  GROUNDED & HEAVY", flLeft );
	}

	wchar_t szWide[128];
	V_UTF8ToUnicode( szLine, szWide, sizeof( szWide ) );

	const int iTextWide = UTIL_ComputeStringWidth( m_hSmallFont, szWide );
	const int iTextTall = vgui::surface()->GetFontTall( m_hSmallFont );
	const int iPillWide = MAX( iTextWide + Scaled( 20 ), Scaled( 180 ) );
	const int iPillTall = MAX( Scaled( PILL_TALL ), iTextTall + Scaled( 8 ) );
	const int x = ( GetWide() - iPillWide ) / 2;
	const int y = Scaled( PILL_Y );

	const Color bg = m_bIsCaller ? Color( 18, 22, 30, 175 ) : Color( 28, 32, 40, 195 );
	const Color accent = m_bIsCaller ? Color( 220, 195, 95, 235 ) : Color( 145, 170, 200, 240 );
	const Color textColor = m_bIsCaller ? Color( 255, 245, 200, 255 ) : Color( 225, 235, 250, 255 );

	DrawBox( x, y, iPillWide, iPillTall, bg, 1.0f );

	// Progress bar along the bottom of the pill.
	const int iBarTall = Scaled( BAR_TALL );
	const int iBarWide = static_cast<int>( iPillWide * flFrac );
	vgui::surface()->DrawSetColor( 0, 0, 0, 150 );
	vgui::surface()->DrawFilledRect( x, y + iPillTall - iBarTall, x + iPillWide, y + iPillTall );
	vgui::surface()->DrawSetColor( accent );
	vgui::surface()->DrawFilledRect( x, y + iPillTall - iBarTall, x + iBarWide, y + iPillTall );

	vgui::surface()->DrawSetTextFont( m_hSmallFont );
	vgui::surface()->DrawSetTextColor( textColor );
	vgui::surface()->DrawSetTextPos( x + ( iPillWide - iTextWide ) / 2, y + ( iPillTall - iBarTall - iTextTall ) / 2 );
	vgui::surface()->DrawPrintText( szWide, wcslen( szWide ) );
}
