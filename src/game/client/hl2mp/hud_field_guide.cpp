/**
 * @file hud_field_guide.cpp
 * @brief Open-book VGUI overlay for the BrentMod Field Guide (weapon_book).
 * Displays a 5-spread (10-page) parchment handbook explaining every weapon, Lucky Box item,
 * movement mechanic, and scoring rule in detail while the player is frozen in place.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "hl2mp_book.h"
#include "hud.h"
#include "hud_macros.h"
#include "hudelement.h"
#include "iclientmode.h"
#include "iinput.h"
#include "tier1/fmtstr.h"
#include <vgui/ISurface.h>
#include <vgui_controls/Panel.h>

#include <cwchar>
#include <string>
#include <vector>

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

namespace
{
	struct Entry
	{
		const char *pszHeading;
		const char *pszBody;
	};

	struct Page
	{
		const char *pszTitle;
		std::vector<Entry> entries;
	};

	struct Spread
	{
		const char *pszTab;
		Page left;
		Page right;
	};

	const std::vector<Spread> &GetBookSpreads()
	{
		static const std::vector<Spread> s_spreads =
		{
			{
				"1. Rules & Pause",
				{
					"MATCH RULES & SCORING",
					{
						{ "Gamemodes (gamemode <tdm|ffa|hardpoint>)",
						  "TDM (0): Red vs Blue best-of-3 (3000 pts, +100/kill, -100 Cain Tax). Free For All (1): Solo match to 2000 pts (+100/kill + individual bonuses). Hardpoint (2): Best-of-3 rotating CS:S bombsites every 60s (+25/s uncontested hold; no enemy kill bonus)." },
						{ "FPS Leaderboard Bonuses",
						  "Every second, the single highest-FPS human gains +2 pts and the lowest-FPS human gains +3 pts (for their team, or themselves in FFA). Every human below 60 FPS also adds +1 pt per missing frame (capped at +10/sec)." },
						{ "Hysteria & Flash Mob Points",
						  "Each human afflicted by Psychosis drains -1 pt/sec (HYSTERIA). Finishing a Flash Mob rhythm game deducts (100 - score%) pts, or awards bonus pts above 100%." },
					}
				},
				{
					"PAUSE SYSTEM & LUCKY BOXES",
					{
						{ "Match Pause [P]",
						  "Press P at any time during an active round to freeze the entire match immediately (no vote). Everyone's movement, camera, timers, projectiles, and NPCs freeze in place." },
						{ "Pause Locks & Quotas",
						  "Pausing is locked for the first 2 minutes of each match. Each player gets 1 pause per match and each team gets 3 pauses per match (carried across all rounds)." },
						{ "Unpausing & Countdown",
						  "For the first 30 seconds, only the player who paused can press P to resume. After 30 seconds, anyone can press P. Resuming triggers a 3-2-1 visual countdown before control returns." },
						{ "Lucky Boxes",
						  "Floating, spinning crates spawn across the map's nav mesh (or spawn points) and respawn 30 seconds after pickup. Touch one to receive a random custom mod item you don't already hold." },
					}
				}
			},
			{
				"2. Movement & Spawn",
				{
					"MOVEMENT MECHANICS",
					{
						{ "CS:S Base Movement",
						  "Run speed depends on your active weapon. Hold Shift to walk silently at 52% speed. Movement and midair accuracy penalties are reduced so agile gunplay stays viable." },
						{ "Crouch-Sliding [Ctrl]",
						  "Press Ctrl while running near full speed—or hold Ctrl as you land from a jump or bhop—to launch into a fast feet-first slide. Sliding downhill gains speed; your model and hitboxes lean back." },
						{ "Wall Running & Wall-Stall",
						  "Press A/D into any vertical wall while airborne (or hold W alongside it) to lock on. Hold W to wall-run at 1.25x speed, or hold only A/D to wall-stall for up to 0.8s before losing traction. Looking too far away drops grip; Space kicks off." },
						{ "Double Jump [Space]",
						  "Press Space in midair (after a 0.3s bhop-safe delay) for a WASD-directed Double Jump (3/4 jump height)—recharged whenever you touch the ground OR catch a wall run." },
					}
				},
				{
					"DEFAULT SPAWN LOADOUT",
					{
						{ "Fish Knife",
						  "Fast melee slash on Left-Click, heavy stab on Right-Click. Stabbing an enemy in the back is an instant kill. Fastest run speed for rotating or chaining wall runs." },
						{ "AK-47",
						  "Fires 30-round magazines along a fixed CS2-style spray pattern (pulls up, then weaves left and right). Stops recovering 0.25s after firing ceases. Reduced moving and midair spread." },
						{ "Pistol",
						  "Reliable semi-automatic sidearm with plenty of reserve ammo when your AK magazine runs dry mid-fight." },
						{ "Weapon Inspect [G] & Field Guide",
						  "Press G to inspect your Knife, AK-47, or Pistol. Every player also spawns with this Field Guide—reading it freezes you in place until you close it!" },
					}
				}
			},
			{
				"3. Weapons & Portals",
				{
					"LUCKY BOX: AWP SNIPER",
					{
						{ "AWP (.338 Magnum)",
						  "High-powered bolt-action sniper rifle that kills in a single body shot. Right-click cycles through two scope zoom levels (40 deg and 10 deg) and automatically re-scopes after bolting." },
						{ "Wall & Player Penetration",
						  "Bullets punch through up to 3 solid surfaces and/or players, losing damage based on material thickness (wood and grates retain the most; concrete and metal retain less)." },
						{ "Armor Ignore & Always Drops",
						  "AWP rounds completely ignore suit armor. Whenever an AWP carrier dies—even if it wasn't their active weapon—the AWP drops onto the ground for anyone else to grab." },
					}
				},
				{
					"LUCKY BOX: PORTAL GUN & SWAP",
					{
						{ "Portal Gun (Left = Blue, Right = Orange)",
						  "Fires linked Blue and Orange portals onto any solid wall, floor, or ceiling. Stays in your inventory until you die, and your placed portals remain open until the round resets." },
						{ "Speedy Thing Goes In...",
						  "Players (either team), thrown grenades, physics props, antlions, the Djinn, and ALL hitscan bullets pass through linked portals with full 3D momentum preservation—fall into a floor portal to launch out of a wall portal!" },
						{ "Swap Mirror (Single-Use)",
						  "Left-click to open a list of all living players (teammates or enemies). Pick anyone to consume the mirror and instantaneously swap positions, look angles, and velocity with them." },
					}
				}
			},
			{
				"4. Grenades & Traps",
				{
					"LUCKY BOX: COMBAT GRENADES",
					{
						{ "Ant Bomb",
						  "Detonates immediately on impact and bursts into a hostile swarm of 5 antlions that attack anyone nearby." },
						{ "Flashbang",
						  "Classic blinding grenade: players looking toward the blast are blinded white proportionally to their viewing angle and distance." },
						{ "Flash Mob Grenade",
						  "Everyone who sees it detonate is thrown into a live 4-key StepMania rhythm minigame on the left half of their screen (D, F, J, K). When the clip ends, their team loses (100 - score%) points—or gains points above 100%. Disconnecting mid-song costs -100." },
					}
				},
				{
					"LUCKY BOX: PSYCHOSIS & MIMIC",
					{
						{ "Psychosis Grenade",
						  "Anyone who sees it gets a brief green flash and a subtle green vignette lasting until round end (survives death). Victims see phantom enemies charging, peeking corners, and running past, and hear fake gunfire, footsteps, reloads, and voices—while costing their team -1 pt/sec (HYSTERIA)." },
						{ "Mimic Lucky Box (Single-Use)",
						  "Left-click to drop a fake floating, spinning Lucky Box right in front of you. It looks almost identical to a real Lucky Box, with only a subtle green tint visible up close." },
						{ "Mimic Arming & Explosion",
						  "Arms 2 seconds after placement. Once armed, ANY player who touches it—enemies, teammates, or even you—triggers a lethal frag-grenade explosion (260 blast damage) credited to whoever planted it." },
					}
				}
			},
			{
				"5. Chaos Setpieces",
				{
					"LUCKY BOX: DJINN & LEADED GHOST",
					{
						{ "Curse of the Djinn",
						  "Throw the garden gnome grenade; after 1.5s it unleashes a 500 HP Djinn that hunts the nearest living player (including you) at 250 u/s and kills on touch. Kills credit the thrower." },
						{ "Leaded Ghost (Single-Use)",
						  "Left-click to summon the Leaded Ghost, slamming EVERYONE except you (enemies and teammates) straight out of the air and weighting them down for 15 seconds." },
						{ "Grounded & Heavy (15s)",
						  "Affected players cannot jump, double-jump, or wall-run, move at 75% speed, and drop like lead off ledges—persisting even through respawn until the 15-second timer expires." },
					}
				},
				{
					"LUCKY BOX: HONOR DUEL",
					{
						{ "Challenge Anyone (Single-Use)",
						  "Left-click with the ornate mirror to pick any living player. The game automatically constructs a gold beam-walled arena in the biggest open spot on the map and teleports both fighters back-to-back." },
						{ "3-2-1-GO & Spectator Stands",
						  "Duelists are frozen for a big gold 3-2-1-GO countdown, then fight with their own loadouts (even teammates can hurt each other). Everyone else in the lobby is teleported into cyan-railed Spectator Stands where they can walk around and watch safely with all damage disabled." },
						{ "Victory or Mutual Death",
						  "The winner returns to their pre-duel spot fully healed and all spectators return to where they were. If neither duelist dies within 60 seconds, both are slain." },
					}
				}
			},
		};
		return s_spreads;
	}

	const Color BACKDROP_COLOR( 0, 0, 0, 145 );
	const Color COVER_COLOR( 56, 36, 22, 248 );
	const Color TRIM_COLOR( 198, 158, 78, 235 );
	const Color PAGE_COLOR( 242, 232, 208, 250 );
	const Color PAGE_EDGE_COLOR( 218, 204, 174, 250 );
	const Color SPINE_SHADOW( 110, 86, 56, 110 );
	const Color TAB_BG( 38, 26, 18, 230 );
	const Color TAB_ACTIVE_BG( 186, 138, 52, 245 );
	const Color TAB_TEXT( 220, 208, 182, 255 );
	const Color TAB_ACTIVE_TEXT( 24, 16, 10, 255 );
	const Color TITLE_INK( 92, 34, 22, 255 );
	const Color HEADING_INK( 32, 22, 14, 255 );
	const Color BODY_INK( 54, 42, 30, 255 );
	const Color FOOTER_INK( 115, 95, 70, 255 );
	const Color WARNING_COLOR( 255, 195, 95, 255 );
	const Color HINT_COLOR( 235, 230, 215, 255 );

	bool s_bBookOpen = false;
	int s_iCurrentSpread = 0;

	void CloseBookClient()
	{
		if ( !s_bBookOpen )
			return;
		s_bBookOpen = false;
		engine->ServerCmd( HL2MPBook::CLOSE_COMMAND );
	}
}

bool FieldGuide_IsOpen()
{
	return s_bBookOpen;
}

int FieldGuide_KeyInput( int down, ButtonCode_t keynum, const char *pszCurrentBinding )
{
	if ( !s_bBookOpen )
		return 1;

	// Always allow opening console.
	if ( pszCurrentBinding && !Q_stricmp( pszCurrentBinding, "toggleconsole" ) )
		return 1;

	if ( !down )
		return 0;

	const int nSpreads = static_cast<int>( GetBookSpreads().size() );

	if ( keynum == KEY_ESCAPE || keynum == KEY_E || keynum == KEY_SPACE || keynum == KEY_ENTER || keynum == MOUSE_RIGHT )
	{
		CloseBookClient();
		return 0;
	}

	if ( keynum == KEY_LEFT || keynum == KEY_A || keynum == MOUSE_WHEEL_UP )
	{
		s_iCurrentSpread = ( s_iCurrentSpread + nSpreads - 1 ) % nSpreads;
		return 0;
	}

	if ( keynum == KEY_RIGHT || keynum == KEY_D || keynum == MOUSE_WHEEL_DOWN || keynum == MOUSE_LEFT )
	{
		s_iCurrentSpread = ( s_iCurrentSpread + 1 ) % nSpreads;
		return 0;
	}

	if ( keynum >= KEY_1 && keynum <= KEY_9 )
	{
		const int idx = keynum - KEY_1;
		if ( idx < nSpreads )
			s_iCurrentSpread = idx;
		return 0;
	}

	return 0;
}

class CHudFieldGuide : public CHudElement, public vgui::Panel
{
	DECLARE_CLASS_SIMPLE( CHudFieldGuide, vgui::Panel );

public:
	explicit CHudFieldGuide( const char *pElementName );

	void Init() override;
	void LevelShutdown() override;
	bool ShouldDraw() override;
	void ApplySchemeSettings( vgui::IScheme *pScheme ) override;
	void Paint() override;

	void MsgFunc_FieldGuide( bf_read &msg );

private:
	void DrawUTF8( vgui::HFont font, int x, int y, Color color, const char *pszText );
	void DrawCenteredUTF8( vgui::HFont font, int xCenter, int y, Color color, const char *pszText );
	int DrawWrappedUTF8( vgui::HFont font, int x, int y, int maxWide, Color color, const char *pszText );
	void PaintPage( const Page &page, int x, int y, int w, int h, int iPageNum, int iTotalPages );

	vgui::HFont m_hTitleFont = vgui::INVALID_FONT;
	vgui::HFont m_hHeadingFont = vgui::INVALID_FONT;
	vgui::HFont m_hBodyFont = vgui::INVALID_FONT;
	vgui::HFont m_hTabFont = vgui::INVALID_FONT;
};

DECLARE_HUDELEMENT( CHudFieldGuide );
DECLARE_HUD_MESSAGE( CHudFieldGuide, FieldGuide );

CHudFieldGuide::CHudFieldGuide( const char *pElementName )
	: CHudElement( pElementName ), BaseClass( nullptr, "HudFieldGuide" )
{
	SetParent( g_pClientMode->GetViewport() );
	SetPaintBackgroundEnabled( false );
	SetHiddenBits( 0 );
	SetZPos( 900 );
}

void CHudFieldGuide::Init()
{
	HOOK_HUD_MESSAGE( CHudFieldGuide, FieldGuide );
	s_bBookOpen = false;
	s_iCurrentSpread = 0;
}

void CHudFieldGuide::LevelShutdown()
{
	s_bBookOpen = false;
	s_iCurrentSpread = 0;
}

void CHudFieldGuide::ApplySchemeSettings( vgui::IScheme *pScheme )
{
	BaseClass::ApplySchemeSettings( pScheme );

	const int h = ScreenHeight();
	const int flags = vgui::ISurface::FONTFLAG_ANTIALIAS;

	m_hTitleFont = vgui::surface()->CreateFont();
	vgui::surface()->SetFontGlyphSet( m_hTitleFont, "Georgia", MAX( 18, h / 38 ), 800, 0, 0, flags );

	m_hHeadingFont = vgui::surface()->CreateFont();
	vgui::surface()->SetFontGlyphSet( m_hHeadingFont, "Trebuchet MS", MAX( 14, h / 50 ), 800, 0, 0, flags );

	m_hBodyFont = vgui::surface()->CreateFont();
	vgui::surface()->SetFontGlyphSet( m_hBodyFont, "Trebuchet MS", MAX( 12, h / 58 ), 400, 0, 0, flags );

	m_hTabFont = vgui::surface()->CreateFont();
	vgui::surface()->SetFontGlyphSet( m_hTabFont, "Trebuchet MS", MAX( 12, h / 56 ), 700, 0, 0, flags | vgui::ISurface::FONTFLAG_DROPSHADOW );

	SetBounds( 0, 0, ScreenWidth(), h );
}

bool CHudFieldGuide::ShouldDraw()
{
	if ( !s_bBookOpen )
		return false;

	C_BasePlayer *pLocal = C_BasePlayer::GetLocalPlayer();
	if ( !pLocal || !pLocal->IsAlive() )
	{
		s_bBookOpen = false;
		return false;
	}

	return CHudElement::ShouldDraw();
}

void CHudFieldGuide::MsgFunc_FieldGuide( bf_read &msg )
{
	const bool bOpen = msg.ReadByte() != 0;
	s_bBookOpen = bOpen;
	if ( bOpen )
		input->ClearStates();
}

void CHudFieldGuide::DrawUTF8( vgui::HFont font, int x, int y, Color color, const char *pszText )
{
	if ( font == vgui::INVALID_FONT || !pszText || !pszText[0] )
		return;

	wchar_t wsz[512];
	V_UTF8ToUnicode( pszText, wsz, sizeof( wsz ) );
	vgui::surface()->DrawSetTextFont( font );
	vgui::surface()->DrawSetTextColor( color );
	vgui::surface()->DrawSetTextPos( x, y );
	vgui::surface()->DrawPrintText( wsz, static_cast<int>( wcslen( wsz ) ) );
}

void CHudFieldGuide::DrawCenteredUTF8( vgui::HFont font, int xCenter, int y, Color color, const char *pszText )
{
	if ( font == vgui::INVALID_FONT || !pszText || !pszText[0] )
		return;

	wchar_t wsz[512];
	V_UTF8ToUnicode( pszText, wsz, sizeof( wsz ) );
	const int iWide = UTIL_ComputeStringWidth( font, wsz );
	vgui::surface()->DrawSetTextFont( font );
	vgui::surface()->DrawSetTextColor( color );
	vgui::surface()->DrawSetTextPos( xCenter - iWide / 2, y );
	vgui::surface()->DrawPrintText( wsz, static_cast<int>( wcslen( wsz ) ) );
}

int CHudFieldGuide::DrawWrappedUTF8( vgui::HFont font, int x, int y, int maxWide, Color color, const char *pszText )
{
	if ( font == vgui::INVALID_FONT || !pszText || !pszText[0] )
		return y;

	const int lineTall = vgui::surface()->GetFontTall( font ) + 2;
	std::string remaining( pszText );
	std::string line;

	auto measureWidth = [&]( const std::string &s )
	{
		wchar_t wsz[512];
		V_UTF8ToUnicode( s.c_str(), wsz, sizeof( wsz ) );
		return UTIL_ComputeStringWidth( font, wsz );
	};

	size_t pos = 0;
	while ( pos < remaining.size() )
	{
		while ( pos < remaining.size() && remaining[pos] == ' ' )
			++pos;
		if ( pos >= remaining.size() )
			break;

		size_t nextSpace = remaining.find( ' ', pos );
		const std::string word = ( nextSpace == std::string::npos )
			? remaining.substr( pos )
			: remaining.substr( pos, nextSpace - pos );
		pos = ( nextSpace == std::string::npos ) ? remaining.size() : nextSpace + 1;

		const std::string candidate = line.empty() ? word : ( line + " " + word );
		if ( !line.empty() && measureWidth( candidate ) > maxWide )
		{
			DrawUTF8( font, x, y, color, line.c_str() );
			y += lineTall;
			line = word;
		}
		else
		{
			line = candidate;
		}
	}

	if ( !line.empty() )
	{
		DrawUTF8( font, x, y, color, line.c_str() );
		y += lineTall;
	}

	return y;
}

void CHudFieldGuide::PaintPage( const Page &page, int x, int y, int w, int h, int iPageNum, int iTotalPages )
{
	const int padX = MAX( 18, w / 16 );
	const int padY = MAX( 16, h / 22 );
	const int contentW = w - padX * 2;
	int curY = y + padY;

	DrawCenteredUTF8( m_hTitleFont, x + w / 2, curY, TITLE_INK, page.pszTitle );
	curY += vgui::surface()->GetFontTall( m_hTitleFont ) + 6;

	// Decorative rule under page title.
	vgui::surface()->DrawSetColor( TRIM_COLOR );
	vgui::surface()->DrawFilledRect( x + padX, curY, x + w - padX, curY + 2 );
	curY += MAX( 10, h / 48 );

	const int headingH = vgui::surface()->GetFontTall( m_hHeadingFont );
	const int entryGap = MAX( 10, h / 42 );

	for ( const Entry &entry : page.entries )
	{
		DrawUTF8( m_hHeadingFont, x + padX, curY, HEADING_INK, entry.pszHeading );
		curY += headingH + 2;
		curY = DrawWrappedUTF8( m_hBodyFont, x + padX, curY, contentW, BODY_INK, entry.pszBody );
		curY += entryGap;
	}

	CFmtStr szPageNum( "Page %d of %d", iPageNum, iTotalPages );
	const int footH = vgui::surface()->GetFontTall( m_hBodyFont );
	DrawCenteredUTF8( m_hBodyFont, x + w / 2, y + h - footH - padY / 2, FOOTER_INK, szPageNum );
}

void CHudFieldGuide::Paint()
{
	if ( m_hTitleFont == vgui::INVALID_FONT )
		return;

	const auto &spreads = GetBookSpreads();
	const int nSpreads = static_cast<int>( spreads.size() );
	if ( nSpreads == 0 )
		return;

	const int sw = GetWide();
	const int sh = GetTall();

	// Dim background slightly so the book stands out clearly.
	vgui::surface()->DrawSetColor( BACKDROP_COLOR );
	vgui::surface()->DrawFilledRect( 0, 0, sw, sh );

	const int bookW = ( sw * 78 ) / 100;
	const int bookH = ( sh * 76 ) / 100;
	const int bookX = ( sw - bookW ) / 2;
	const int bookY = ( sh - bookH ) / 2;

	// Chapter tabs across the top edge of the book.
	const int tabH = vgui::surface()->GetFontTall( m_hTabFont ) + 12;
	const int tabGap = 6;
	const int tabW = ( bookW - tabGap * ( nSpreads - 1 ) ) / nSpreads;
	const int tabY = bookY - tabH - 4;
	for ( int i = 0; i < nSpreads; ++i )
	{
		const int tx = bookX + i * ( tabW + tabGap );
		const bool bActive = ( i == s_iCurrentSpread );
		vgui::surface()->DrawSetColor( bActive ? TAB_ACTIVE_BG : TAB_BG );
		vgui::surface()->DrawFilledRect( tx, tabY, tx + tabW, tabY + tabH );
		DrawCenteredUTF8( m_hTabFont, tx + tabW / 2, tabY + 6, bActive ? TAB_ACTIVE_TEXT : TAB_TEXT, spreads[i].pszTab );
	}

	// Leather book cover + gold border.
	vgui::surface()->DrawSetColor( COVER_COLOR );
	vgui::surface()->DrawFilledRect( bookX, bookY, bookX + bookW, bookY + bookH );

	vgui::surface()->DrawSetColor( TRIM_COLOR );
	vgui::surface()->DrawOutlinedRect( bookX + 3, bookY + 3, bookX + bookW - 3, bookY + bookH - 3 );

	// Left and right parchment pages with a shaded center spine.
	const int coverMargin = MAX( 10, bookW / 80 );
	const int spineW = MAX( 10, bookW / 90 );
	const int pageW = ( bookW - coverMargin * 2 - spineW ) / 2;
	const int pageH = bookH - coverMargin * 2;
	const int leftX = bookX + coverMargin;
	const int rightX = leftX + pageW + spineW;
	const int pageY = bookY + coverMargin;

	// Subtle stacked-paper edges.
	vgui::surface()->DrawSetColor( PAGE_EDGE_COLOR );
	vgui::surface()->DrawFilledRect( leftX - 3, pageY + 3, leftX + pageW, pageY + pageH + 3 );
	vgui::surface()->DrawFilledRect( rightX, pageY + 3, rightX + pageW + 3, pageY + pageH + 3 );

	vgui::surface()->DrawSetColor( PAGE_COLOR );
	vgui::surface()->DrawFilledRect( leftX, pageY, leftX + pageW, pageY + pageH );
	vgui::surface()->DrawFilledRect( rightX, pageY, rightX + pageW, pageY + pageH );

	// Center spine shadow.
	vgui::surface()->DrawSetColor( SPINE_SHADOW );
	vgui::surface()->DrawFilledRect( leftX + pageW - 8, pageY, rightX + 8, pageY + pageH );

	const Spread &spread = spreads[s_iCurrentSpread];
	PaintPage( spread.left, leftX, pageY, pageW, pageH, s_iCurrentSpread * 2 + 1, nSpreads * 2 );
	PaintPage( spread.right, rightX, pageY, pageW, pageH, s_iCurrentSpread * 2 + 2, nSpreads * 2 );

	// Bottom navigation hints + frozen warning.
	const int hintY = bookY + bookH + 8;
	const int tabFontH = vgui::surface()->GetFontTall( m_hTabFont );
	DrawCenteredUTF8( m_hTabFont, sw / 2, hintY, HINT_COLOR,
		"[A / D] or [Left / Right] Flip Page   |   [1-5] Jump Chapter   |   [E / ESC / Space] Close Book" );
	DrawCenteredUTF8( m_hTabFont, sw / 2, hintY + tabFontH + 4, WARNING_COLOR,
		"You cannot move while reading the Field Guide!" );
}
