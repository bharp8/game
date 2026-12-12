/**
 * @file hud_match_pause.cpp
 * @brief Client HUD overlay for the Deadlock-style match pause system:
 * - Paused banner showing who paused, caller-only lock countdown (0-30s) or open unpause
 *   prompt (30+s), and each team's remaining pause charges.
 * - Bold centered 3-2-1 visual countdown during the Resuming state.
 * - Brief feedback toast when a player presses P while locked (first 2 min, quota used, etc.).
 *
 * All timers use Plat_FloatTime() because gpGlobals->curtime is frozen while paused.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "hl2mp_pause.h"
#include "hl2mp_gamerules.h"
#include "hud.h"
#include "hud_macros.h"
#include "hudelement.h"
#include "iclientmode.h"
#include "tier1/fmtstr.h"
#include <vgui/ISurface.h>
#include <vgui_controls/Panel.h>

#include <cmath>
#include <cwchar>

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

namespace
{
	constexpr double FEEDBACK_LIFETIME = 2.5;
	constexpr double FEEDBACK_FADE_TIME = 0.5;

	const Color OVERLAY_TINT( 0, 0, 0, 90 );
	const Color CARD_BG( 14, 16, 22, 220 );
	const Color RED_ACCENT( 220, 60, 60, 255 );
	const Color BLUE_ACCENT( 65, 130, 240, 255 );
	const Color NEUTRAL_ACCENT( 230, 190, 70, 255 );
	const Color TITLE_COLOR( 255, 255, 255, 255 );
	const Color SUBTITLE_COLOR( 220, 225, 235, 255 );
	const Color READY_PROMPT_COLOR( 130, 255, 160, 255 );
	const Color LOCKED_PROMPT_COLOR( 255, 200, 90, 255 );
	const Color QUOTA_COLOR( 185, 195, 210, 255 );
	const Color COUNTDOWN_COLOR( 255, 210, 65, 255 );
	const Color TOAST_BG( 18, 20, 26, 210 );
	const Color TOAST_TEXT( 255, 215, 110, 255 );

	MatchPauseState s_pauseState = MatchPauseState::None;
}

bool MatchPause_IsActive()
{
	return s_pauseState != MatchPauseState::None;
}

class CHudMatchPause : public CHudElement, public vgui::Panel
{
	DECLARE_CLASS_SIMPLE( CHudMatchPause, vgui::Panel );

public:
	explicit CHudMatchPause( const char *pElementName );

	void Init() override;
	void VidInit() override;
	void LevelShutdown() override;
	bool ShouldDraw() override;
	void ApplySchemeSettings( vgui::IScheme *pScheme ) override;
	void Paint() override;

	void MsgFunc_MatchPause( bf_read &msg );
	void MsgFunc_MatchPauseMsg( bf_read &msg );

private:
	void ResetState();
	void DrawCenteredUTF8( vgui::HFont hFont, int xCenter, int y, Color color, const char *pszText );
	void PaintPausedBanner( double flNow );
	void PaintResumeCountdown( double flNow );
	void PaintFeedbackToast( double flNow );

	vgui::HFont m_hTitleFont = vgui::INVALID_FONT;
	vgui::HFont m_hBodyFont = vgui::INVALID_FONT;
	vgui::HFont m_hSmallFont = vgui::INVALID_FONT;
	vgui::HFont m_hCountdownFont = vgui::INVALID_FONT;

	int m_iCallerEntIndex = 0;
	int m_iCallerTeam = TEAM_UNASSIGNED;
	int m_iRedPausesUsed = 0;
	int m_iBluePausesUsed = 0;
	double m_flPhaseEndRealTime = 0.0;
	char m_szCallerName[MAX_PLAYER_NAME_LENGTH] = "";

	char m_szFeedback[192] = "";
	double m_flFeedbackEndRealTime = 0.0;
};

DECLARE_HUDELEMENT( CHudMatchPause );
DECLARE_HUD_MESSAGE( CHudMatchPause, MatchPause );
DECLARE_HUD_MESSAGE( CHudMatchPause, MatchPauseMsg );

CHudMatchPause::CHudMatchPause( const char *pElementName )
	: CHudElement( pElementName ), BaseClass( nullptr, "HudMatchPause" )
{
	SetParent( g_pClientMode->GetViewport() );
	SetPaintBackgroundEnabled( false );
	SetHiddenBits( 0 );
	SetZPos( 1100 );
}

void CHudMatchPause::Init()
{
	HOOK_HUD_MESSAGE( CHudMatchPause, MatchPause );
	HOOK_HUD_MESSAGE( CHudMatchPause, MatchPauseMsg );
	ResetState();
}

void CHudMatchPause::VidInit()
{
	// Keep pause state across resolution/HUD reloads; LevelShutdown() clears between maps.
}

void CHudMatchPause::LevelShutdown()
{
	ResetState();
}

void CHudMatchPause::ResetState()
{
	s_pauseState = MatchPauseState::None;
	m_iCallerEntIndex = 0;
	m_iCallerTeam = TEAM_UNASSIGNED;
	m_iRedPausesUsed = 0;
	m_iBluePausesUsed = 0;
	m_flPhaseEndRealTime = 0.0;
	m_szCallerName[0] = '\0';
	m_szFeedback[0] = '\0';
	m_flFeedbackEndRealTime = 0.0;
}

void CHudMatchPause::ApplySchemeSettings( vgui::IScheme *pScheme )
{
	BaseClass::ApplySchemeSettings( pScheme );

	const int h = ScreenHeight();
	const int flags = vgui::ISurface::FONTFLAG_ANTIALIAS | vgui::ISurface::FONTFLAG_DROPSHADOW;

	m_hTitleFont = vgui::surface()->CreateFont();
	vgui::surface()->SetFontGlyphSet( m_hTitleFont, "Trebuchet MS", MAX( 20, h / 22 ), 800, 0, 0, flags );

	m_hBodyFont = vgui::surface()->CreateFont();
	vgui::surface()->SetFontGlyphSet( m_hBodyFont, "Trebuchet MS", MAX( 14, h / 38 ), 600, 0, 0, flags );

	m_hSmallFont = vgui::surface()->CreateFont();
	vgui::surface()->SetFontGlyphSet( m_hSmallFont, "Trebuchet MS", MAX( 12, h / 46 ), 500, 0, 0, flags );

	m_hCountdownFont = vgui::surface()->CreateFont();
	vgui::surface()->SetFontGlyphSet( m_hCountdownFont, "Trebuchet MS", MAX( 48, h / 6 ), 900, 0, 0, flags );

	SetBounds( 0, 0, ScreenWidth(), h );
}

bool CHudMatchPause::ShouldDraw()
{
	if ( !CHudElement::ShouldDraw() )
		return false;

	return s_pauseState != MatchPauseState::None || Plat_FloatTime() < m_flFeedbackEndRealTime;
}

void CHudMatchPause::MsgFunc_MatchPause( bf_read &msg )
{
	const int iRawState = msg.ReadByte();
	m_iCallerEntIndex = msg.ReadByte();
	m_iCallerTeam = msg.ReadByte();
	m_iRedPausesUsed = msg.ReadByte();
	m_iBluePausesUsed = msg.ReadByte();
	const float flRemaining = msg.ReadFloat();
	msg.ReadString( m_szCallerName, sizeof( m_szCallerName ) );

	if ( iRawState >= static_cast<int>( MatchPauseState::None )
		&& iRawState <= static_cast<int>( MatchPauseState::Resuming ) )
	{
		s_pauseState = static_cast<MatchPauseState>( iRawState );
	}
	else
	{
		s_pauseState = MatchPauseState::None;
	}

	m_flPhaseEndRealTime = Plat_FloatTime() + MAX( 0.0f, flRemaining );
}

void CHudMatchPause::MsgFunc_MatchPauseMsg( bf_read &msg )
{
	msg.ReadString( m_szFeedback, sizeof( m_szFeedback ) );
	m_flFeedbackEndRealTime = Plat_FloatTime() + FEEDBACK_LIFETIME;
}

void CHudMatchPause::DrawCenteredUTF8( vgui::HFont hFont, int xCenter, int y, Color color, const char *pszText )
{
	if ( hFont == vgui::INVALID_FONT || !pszText || !pszText[0] )
		return;

	wchar_t wszBuf[256];
	V_UTF8ToUnicode( pszText, wszBuf, sizeof( wszBuf ) );
	const int iLen = static_cast<int>( wcslen( wszBuf ) );
	const int iWide = UTIL_ComputeStringWidth( hFont, wszBuf );

	vgui::surface()->DrawSetTextFont( hFont );
	vgui::surface()->DrawSetTextColor( color );
	vgui::surface()->DrawSetTextPos( xCenter - iWide / 2, y );
	vgui::surface()->DrawPrintText( wszBuf, iLen );
}

void CHudMatchPause::PaintPausedBanner( double flNow )
{
	const int w = GetWide();
	const int h = GetTall();
	const int xCenter = w / 2;

	// Subtle dim across the frozen scene.
	vgui::surface()->DrawSetColor( OVERLAY_TINT );
	vgui::surface()->DrawFilledRect( 0, 0, w, h );

	const int titleH = vgui::surface()->GetFontTall( m_hTitleFont );
	const int bodyH = vgui::surface()->GetFontTall( m_hBodyFont );
	const int smallH = vgui::surface()->GetFontTall( m_hSmallFont );
	const int pad = MAX( 12, h / 54 );
	const int gap = MAX( 6, h / 100 );

	const int cardW = MAX( 360, w / 3 );
	const int cardH = pad * 2 + titleH + bodyH * 2 + smallH + gap * 3 + 4;
	const int cardX = xCenter - cardW / 2;
	const int cardY = h / 3 - cardH / 2;

	vgui::surface()->DrawSetColor( CARD_BG );
	vgui::surface()->DrawFilledRect( cardX, cardY, cardX + cardW, cardY + cardH );

	const Color accent = m_iCallerTeam == TEAM_RED ? RED_ACCENT
		: m_iCallerTeam == TEAM_BLUE ? BLUE_ACCENT : NEUTRAL_ACCENT;
	vgui::surface()->DrawSetColor( accent );
	vgui::surface()->DrawFilledRect( cardX, cardY, cardX + cardW, cardY + 4 );

	int y = cardY + 4 + pad;
	DrawCenteredUTF8( m_hTitleFont, xCenter, y, TITLE_COLOR, "MATCH PAUSED" );
	y += titleH + gap;

	const char *pszTeam = m_iCallerTeam == TEAM_RED ? "Red" : m_iCallerTeam == TEAM_BLUE ? "Blue" : "";
	CFmtStr szPausedBy( pszTeam[0] ? "Paused by %s (%s)" : "Paused by %s",
		m_szCallerName[0] ? m_szCallerName : "a player", pszTeam );
	DrawCenteredUTF8( m_hBodyFont, xCenter, y, SUBTITLE_COLOR, szPausedBy );
	y += bodyH + gap;

	if ( s_pauseState == MatchPauseState::PausedLocked )
	{
		const int iLockLeft = MAX( 1, static_cast<int>( std::ceil( m_flPhaseEndRealTime - flNow ) ) );
		C_BasePlayer *pLocal = C_BasePlayer::GetLocalPlayer();
		const bool bIsCaller = pLocal && pLocal->entindex() == m_iCallerEntIndex && m_iCallerEntIndex != 0;

		if ( bIsCaller )
		{
			CFmtStr szPrompt( "Press [P] to resume  |  Open unpause in %ds", iLockLeft );
			DrawCenteredUTF8( m_hBodyFont, xCenter, y, READY_PROMPT_COLOR, szPrompt );
		}
		else
		{
			CFmtStr szPrompt( "Only %s can unpause for %ds",
				m_szCallerName[0] ? m_szCallerName : "the caller", iLockLeft );
			DrawCenteredUTF8( m_hBodyFont, xCenter, y, LOCKED_PROMPT_COLOR, szPrompt );
		}
	}
	else
	{
		DrawCenteredUTF8( m_hBodyFont, xCenter, y, READY_PROMPT_COLOR, "Press [P] to resume" );
	}
	y += bodyH + gap;

	const int iTeamLimit = mp_pause_limit_team.GetInt();
	const int iRedLeft = MAX( 0, iTeamLimit - m_iRedPausesUsed );
	const int iBlueLeft = MAX( 0, iTeamLimit - m_iBluePausesUsed );
	CFmtStr szQuota( "Red pauses left: %d/%d   |   Blue pauses left: %d/%d",
		iRedLeft, iTeamLimit, iBlueLeft, iTeamLimit );
	DrawCenteredUTF8( m_hSmallFont, xCenter, y, QUOTA_COLOR, szQuota );
}

void CHudMatchPause::PaintResumeCountdown( double flNow )
{
	const int w = GetWide();
	const int h = GetTall();
	const int xCenter = w / 2;

	vgui::surface()->DrawSetColor( OVERLAY_TINT );
	vgui::surface()->DrawFilledRect( 0, 0, w, h );

	const double flRem = MAX( 0.0, m_flPhaseEndRealTime - flNow );
	const int iDigit = MAX( 1, static_cast<int>( std::ceil( flRem ) ) );

	const int titleH = vgui::surface()->GetFontTall( m_hTitleFont );
	const int numH = vgui::surface()->GetFontTall( m_hCountdownFont );
	const int yCenter = h / 3;

	DrawCenteredUTF8( m_hTitleFont, xCenter, yCenter - numH / 2 - titleH, TITLE_COLOR, "RESUMING" );

	// Subtle fade across each second tick.
	const double flFrac = flRem - std::floor( flRem );
	const float flAlpha = flFrac > 0.0 && flFrac < 0.25 ? static_cast<float>( flFrac / 0.25 ) : 1.0f;
	Color numColor = COUNTDOWN_COLOR;
	numColor[3] = static_cast<unsigned char>( 255.0f * clamp( flAlpha, 0.35f, 1.0f ) );

	CFmtStr szDigit( "%d", iDigit );
	DrawCenteredUTF8( m_hCountdownFont, xCenter, yCenter - numH / 2, numColor, szDigit );
}

void CHudMatchPause::PaintFeedbackToast( double flNow )
{
	const double flLeft = m_flFeedbackEndRealTime - flNow;
	if ( flLeft <= 0.0 || !m_szFeedback[0] )
		return;

	const float flAlpha = clamp( static_cast<float>( flLeft / FEEDBACK_FADE_TIME ), 0.0f, 1.0f );

	wchar_t wszBuf[256];
	V_UTF8ToUnicode( m_szFeedback, wszBuf, sizeof( wszBuf ) );
	const int textW = UTIL_ComputeStringWidth( m_hBodyFont, wszBuf );
	const int textH = vgui::surface()->GetFontTall( m_hBodyFont );

	const int padX = MAX( 14, GetWide() / 80 );
	const int padY = MAX( 6, GetTall() / 110 );
	const int boxW = textW + padX * 2;
	const int boxH = textH + padY * 2;
	const int x = ( GetWide() - boxW ) / 2;
	const int y = ( GetTall() * 2 ) / 3;

	Color bg = TOAST_BG;
	bg[3] = static_cast<unsigned char>( bg[3] * flAlpha );
	vgui::surface()->DrawSetColor( bg );
	vgui::surface()->DrawFilledRect( x, y, x + boxW, y + boxH );

	Color text = TOAST_TEXT;
	text[3] = static_cast<unsigned char>( text[3] * flAlpha );
	DrawCenteredUTF8( m_hBodyFont, GetWide() / 2, y + padY, text, m_szFeedback );
}

void CHudMatchPause::Paint()
{
	if ( m_hTitleFont == vgui::INVALID_FONT )
		return;

	const double flNow = Plat_FloatTime();

	if ( s_pauseState == MatchPauseState::PausedLocked || s_pauseState == MatchPauseState::PausedOpen )
		PaintPausedBanner( flNow );
	else if ( s_pauseState == MatchPauseState::Resuming )
		PaintResumeCountdown( flNow );

	PaintFeedbackToast( flNow );
}
