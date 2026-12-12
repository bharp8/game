/**
 * @file hl2mp_movement.cpp
 * @brief CS:S-style player movement: per-weapon run speed, Shift to walk, CS:S jump. No sprint.
 *        Also leaning (Q/E) and sliding (crouch while running).
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "cbase.h"
#include "hl2mp_movement.h"
#include "igamemovement.h"
#include "in_buttons.h"

#ifdef CLIENT_DLL
	#include "c_hl2mp_player.h"
#else
	#include "hl2mp_player.h"
#endif

#include "weapon_hl2mpbase.h"
#include "hl_gamemovement.h"
#include "movevars_shared.h"

#include <algorithm>

#ifdef CLIENT_DLL
	#include "prediction.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

extern ConVar sv_maxspeed;

namespace HL2MPMovement
{
float GetRunSpeed( CBasePlayer *pPlayer )
{
	auto *pWeapon = dynamic_cast<CWeaponHL2MPBase *>( pPlayer->GetActiveWeapon() );
	return pWeapon ? pWeapon->GetMaxPlayerSpeed() : DEFAULT_RUN_SPEED;
}

bool IsWalking( const CBasePlayer *pPlayer )
{
	return ( pPlayer->m_nButtons & IN_SPEED ) != 0;
}

void HandleSpeedChanges( CBasePlayer *pPlayer, CMoveData *mv )
{
	const float flRunSpeed = GetRunSpeed( pPlayer );
	const bool bWalking = ( mv->m_nButtons & IN_SPEED ) != 0;

	mv->m_flClientMaxSpeed = bWalking ? flRunSpeed * WALK_SPEED_MODIFIER : flRunSpeed;
	mv->m_flMaxSpeed = sv_maxspeed.GetFloat();
}

matrix3x4_t LeanTransform( const Vector &origin, float flYaw, float flLeanAngle, float flTiltBack )
{
	matrix3x4_t upright, tilted, fromUpright, rotation;
	AngleMatrix( QAngle( 0.0f, flYaw, 0.0f ), upright );
	AngleMatrix( QAngle( -flTiltBack, flYaw, flLeanAngle ), tilted );
	MatrixInvert( upright, fromUpright );
	ConcatTransforms( tilted, fromUpright, rotation );

	// Pivot around the feet.
	Vector vecRotatedOrigin;
	VectorRotate( origin, rotation, vecRotatedOrigin );
	MatrixSetColumn( origin - vecRotatedOrigin, 3, rotation );
	return rotation;
}

Vector LeanEyeOffset( const Vector &viewOffset, float flYaw, float flLeanAngle )
{
	Vector vecLeaned;
	VectorTransform( viewOffset, LeanTransform( vec3_origin, flYaw, flLeanAngle ), vecLeaned );
	return vecLeaned - viewOffset;
}
}

namespace
{
	/// Half-size of the box swept from the eyes when leaning, so walls stop the camera short of clipping.
	constexpr float LEAN_HULL = 6.0f;

	class CHL2MPGameMovement : public CHL2GameMovement
	{
	public:
		DECLARE_CLASS( CHL2MPGameMovement, CHL2GameMovement );

		void PlayerMove() override;
		void FullWalkMove() override;
		bool CheckJumpButton() override;
		void Friction() override;
		void OnLand( float flFallVelocity ) override;

	private:
		CHL2MP_Player *GetHL2MPPlayer() const { return static_cast<CHL2MP_Player *>( player ); }
		void UpdateLean( CHL2MP_Player *pPlayer );
		void UpdateSlide( CHL2MP_Player *pPlayer );
		void TryStartSlide( CHL2MP_Player *pPlayer );
		void PlaySlideSound( CHL2MP_Player *pPlayer, bool bStart );
		bool CanWallRun( CHL2MP_Player *pPlayer ) const;
		bool ProbeWall( const Vector &vecDir, float flDist, Vector &vecOutNormal );
		bool TryStartWallRun( CHL2MP_Player *pPlayer );
		void StopWallRun( CHL2MP_Player *pPlayer, float flCooldown );
		bool WallRunMove( CHL2MP_Player *pPlayer );
	};

	void CHL2MPGameMovement::PlayerMove()
	{
		CHL2MP_Player *pPlayer = GetHL2MPPlayer();
		UpdateLean( pPlayer );
		UpdateSlide( pPlayer );
		BaseClass::PlayerMove();
	}

	void CHL2MPGameMovement::UpdateLean( CHL2MP_Player *pPlayer )
	{
		float flTarget = 0.0f;
		if ( pPlayer->IsAlive() && pPlayer->GetMoveType() == MOVETYPE_WALK && !pPlayer->IsWallRunning() )
		{
			const bool bLeft = ( mv->m_nButtons & IN_LEANLEFT ) != 0;
			const bool bRight = ( mv->m_nButtons & IN_LEANRIGHT ) != 0;
			if ( bLeft != bRight )
				flTarget = bRight ? 1.0f : -1.0f;
		}

		float flLean = Approach( flTarget, pPlayer->GetLeanAmount(), gpGlobals->frametime / HL2MPMovement::LEAN_TIME );
		if ( flLean != 0.0f )
		{
			// Walls stop the lean so the camera can't poke through them.
			const float flYaw = mv->m_vecViewAngles[YAW];
			const Vector vecViewOffset = pPlayer->GetViewOffset();
			const Vector vecEye = mv->GetAbsOrigin() + vecViewOffset;
			const float flFullLean = ( flLean > 0.0f ? 1.0f : -1.0f ) * HL2MPMovement::LEAN_ANGLE;
			const Vector vecLeaned = vecEye + HL2MPMovement::LeanEyeOffset( vecViewOffset, flYaw, flFullLean );
			const Vector vecHull( LEAN_HULL, LEAN_HULL, LEAN_HULL );

			trace_t tr;
			UTIL_TraceHull( vecEye, vecLeaned, -vecHull, vecHull, MASK_PLAYERSOLID_BRUSHONLY, pPlayer, COLLISION_GROUP_PLAYER_MOVEMENT, &tr );
			const float flMaxLean = tr.startsolid ? 0.0f : tr.fraction;
			flLean = clamp( flLean, -flMaxLean, flMaxLean );
		}

		pPlayer->SetLeanAmount( flLean );
	}

	bool CanSlide( CHL2MP_Player *pPlayer )
	{
		return pPlayer->IsAlive()
			&& pPlayer->GetMoveType() == MOVETYPE_WALK
			&& pPlayer->GetGroundEntity() != nullptr
			&& pPlayer->GetWaterLevel() < WL_Waist;
	}

	void CHL2MPGameMovement::UpdateSlide( CHL2MP_Player *pPlayer )
	{
		const bool bDuckHeld = ( mv->m_nButtons & IN_DUCK ) != 0;

		if ( pPlayer->IsSliding() )
		{
			const float flEndSpeed = HL2MPMovement::GetRunSpeed( pPlayer ) * HL2MPMovement::SLIDE_END_SPEED_FRACTION;
			if ( !CanSlide( pPlayer ) || !bDuckHeld || mv->m_vecVelocity.Length2D() < flEndSpeed )
			{
				pPlayer->SetSliding( false );
				PlaySlideSound( pPlayer, false );
			}
			return;
		}

		if ( bDuckHeld && !( mv->m_nOldButtons & IN_DUCK ) )
			TryStartSlide( pPlayer );
	}

	// Landing with crouch held starts a slide, so you can bhop straight into one.
	void CHL2MPGameMovement::OnLand( float flFallVelocity )
	{
		BaseClass::OnLand( flFallVelocity );

		CHL2MP_Player *pPlayer = GetHL2MPPlayer();
		if ( pPlayer->IsWallRunning() )
			StopWallRun( pPlayer, 0.0f );
		pPlayer->SetWallRunCooldown( 0.0f );
		pPlayer->SetDoubleJumped( false );
		pPlayer->SetDoubleJumpReadyTime( gpGlobals->curtime + HL2MPMovement::DOUBLE_JUMP_DELAY );
		pPlayer->SetWallRunAirPeakSpeed( mv->m_vecVelocity.Length2D() );
		pPlayer->SetWallRunAirPeakTime( gpGlobals->curtime );

		if ( !pPlayer->IsSliding() && ( mv->m_nButtons & IN_DUCK ) )
			TryStartSlide( pPlayer );
	}

	bool CHL2MPGameMovement::CanWallRun( CHL2MP_Player *pPlayer ) const
	{
		return pPlayer->IsAlive()
			&& pPlayer->GetMoveType() == MOVETYPE_WALK
			&& pPlayer->GetGroundEntity() == nullptr
			&& pPlayer->GetWaterLevel() < WL_Waist
			&& !( pPlayer->GetFlags() & FL_DUCKING )
			&& !( mv->m_nButtons & IN_DUCK );
	}

	bool CHL2MPGameMovement::ProbeWall( const Vector &vecDir, float flDist, Vector &vecOutNormal )
	{
		trace_t tr;
		const Vector vecStart = mv->GetAbsOrigin();
		const Vector vecEnd = vecStart + vecDir * flDist;
		TracePlayerBBox( vecStart, vecEnd, MASK_PLAYERSOLID_BRUSHONLY, COLLISION_GROUP_PLAYER_MOVEMENT, tr );
		if ( tr.fraction >= 1.0f || tr.startsolid )
			return false;

		if ( fabsf( tr.plane.normal.z ) > HL2MPMovement::WALLRUN_MAX_NORMAL_Z )
			return false;

		vecOutNormal = tr.plane.normal;
		vecOutNormal.z = 0.0f;
		return VectorNormalize( vecOutNormal ) > 0.5f;
	}

	void CHL2MPGameMovement::StopWallRun( CHL2MP_Player *pPlayer, float flCooldown )
	{
		pPlayer->SetWallRunning( false );
		pPlayer->SetWallRunTime( 0.0f );
		pPlayer->SetWallRunStallTime( 0.0f );
		pPlayer->SetWallRunStepDist( 0.0f );
		pPlayer->SetDoubleJumpReadyTime( gpGlobals->curtime + HL2MPMovement::DOUBLE_JUMP_DELAY );
		pPlayer->SetWallRunAirPeakSpeed( mv->m_vecVelocity.Length2D() );
		pPlayer->SetWallRunAirPeakTime( gpGlobals->curtime );
		if ( flCooldown > 0.0f )
			pPlayer->SetWallRunCooldown( gpGlobals->curtime + flCooldown );
	}

	bool CHL2MPGameMovement::TryStartWallRun( CHL2MP_Player *pPlayer )
	{
		if ( !CanWallRun( pPlayer ) )
			return false;

		if ( mv->m_vecVelocity.z < HL2MPMovement::WALLRUN_MAX_FALL_ATTACH )
			return false;

		// Require slight ground clearance so stepping off stairs or curbs doesn't trigger a wall run.
		trace_t trFloor;
		TracePlayerBBox( mv->GetAbsOrigin(), mv->GetAbsOrigin() - Vector( 0.0f, 0.0f, HL2MPMovement::WALLRUN_MIN_FLOOR_CLEARANCE ),
			MASK_PLAYERSOLID_BRUSHONLY, COLLISION_GROUP_PLAYER_MOVEMENT, trFloor );
		if ( trFloor.fraction < 1.0f && !trFloor.startsolid && trFloor.plane.normal.z >= 0.7f )
			return false;

		// Brief universal grace period after a wall-kick so you cleanly clear the wall.
		const float flCooldownLeft = pPlayer->GetWallRunCooldown() - gpGlobals->curtime;
		const float flGraceThreshold = HL2MPMovement::WALLRUN_SAME_WALL_COOLDOWN - HL2MPMovement::WALLRUN_ANY_WALL_COOLDOWN;
		if ( flCooldownLeft > flGraceThreshold )
			return false;

		Vector vecForward, vecRight;
		AngleVectors( QAngle( 0.0f, mv->m_vecViewAngles[YAW], 0.0f ), &vecForward, &vecRight, nullptr );

		Vector vecWish = vecForward * mv->m_flForwardMove + vecRight * mv->m_flSideMove;
		vecWish.z = 0.0f;
		if ( VectorNormalize( vecWish ) < 0.1f )
			return false;

		// Probe in the A/D strafe direction first so pressing into a wall locks on effortlessly.
		Vector vecNormal;
		bool bFound = false;
		if ( mv->m_flSideMove > 1.0f )
			bFound = ProbeWall( vecRight, HL2MPMovement::WALLRUN_ATTACH_DIST, vecNormal );
		else if ( mv->m_flSideMove < -1.0f )
			bFound = ProbeWall( -vecRight, HL2MPMovement::WALLRUN_ATTACH_DIST, vecNormal );

		// If not found via pure A/D probe, also probe along wish direction, current horizontal velocity, and both sides when holding W.
		if ( !bFound && fabsf( mv->m_flSideMove ) > 1.0f )
			bFound = ProbeWall( vecWish, HL2MPMovement::WALLRUN_ATTACH_DIST, vecNormal );
		if ( !bFound && fabsf( mv->m_flSideMove ) > 1.0f )
		{
			Vector vecVelDir( mv->m_vecVelocity.x, mv->m_vecVelocity.y, 0.0f );
			if ( VectorNormalize( vecVelDir ) > 40.0f )
				bFound = ProbeWall( vecVelDir, HL2MPMovement::WALLRUN_ATTACH_DIST, vecNormal );
		}
		if ( !bFound && mv->m_flForwardMove > 1.0f )
		{
			bFound = ProbeWall( vecRight, HL2MPMovement::WALLRUN_ATTACH_DIST, vecNormal );
			if ( !bFound )
				bFound = ProbeWall( -vecRight, HL2MPMovement::WALLRUN_ATTACH_DIST, vecNormal );
		}
		if ( !bFound )
			return false;

		// Can't immediately re-grab the same wall surface after detaching/kicking.
		if ( flCooldownLeft > 0.0f && DotProduct( vecNormal, pPlayer->GetWallRunNormal() ) > 0.7f )
			return false;

		// Don't attach if looking too far away from the wall.
		if ( DotProduct( vecForward, vecNormal ) > HL2MPMovement::WALLRUN_LOOK_AWAY_DOT )
			return false;

		const float flRunSpeed = HL2MPMovement::GetRunSpeed( pPlayer );
		const float flSpeed2D = mv->m_vecVelocity.Length2D();
		const float flIntoWall = DotProduct( vecWish, -vecNormal );

		// Primary trigger: pressing A/D into the wall (allows wall-run or wall-stall even from low speed).
		// Secondary trigger: holding W while already moving alongside a wall.
		const bool bPressingIntoWall = fabsf( mv->m_flSideMove ) > 1.0f && flIntoWall > 0.25f;
		const bool bParallelForward = mv->m_flForwardMove > 1.0f
			&& flSpeed2D >= flRunSpeed * HL2MPMovement::WALLRUN_MIN_SPEED_FRACTION
			&& fabsf( DotProduct( vecForward, vecNormal ) ) <= 0.65f;
		if ( !bPressingIntoWall && !bParallelForward )
			return false;

		// Compute tangent along the wall: follow existing along-wall motion when moving noticeably along it
		// (unless holding W), otherwise align with look direction so angled approaches never redirect backwards.
		Vector vecTangent( -vecNormal.y, vecNormal.x, 0.0f );
		Vector vecHorizVel( mv->m_vecVelocity.x, mv->m_vecVelocity.y, 0.0f );
		const float flAlongCurrent = DotProduct( vecTangent, vecHorizVel );
		const bool bUseForward = ( mv->m_flForwardMove > 1.0f ) || ( fabsf( flAlongCurrent ) < 40.0f );
		const Vector &vecRef = bUseForward ? vecForward : vecHorizVel;
		if ( DotProduct( vecTangent, vecRef ) < 0.0f )
			vecTangent = -vecTangent;

		// Transfer total X-Y velocity (including recent pre-strafe/pre-bump airborne speed) parallel to the wall,
		// unless actively holding S to brake into a wall-stall.
		const bool bHoldingBack = mv->m_flForwardMove < -1.0f;
		const float flTotalXYSpeed = bHoldingBack
			? flSpeed2D
			: MAX( flSpeed2D, pPlayer->GetWallRunAirPeakSpeed() );
		const float flAlongSpeed = MAX( 0.0f, DotProduct( vecHorizVel, vecTangent ) );
		float flEntrySpeed = 0.0f;
		if ( mv->m_flForwardMove > 1.0f )
		{
			flEntrySpeed = MAX( flTotalXYSpeed, flRunSpeed * HL2MPMovement::WALLRUN_SPEED_BOOST );
			mv->m_vecVelocity.x = vecTangent.x * flEntrySpeed;
			mv->m_vecVelocity.y = vecTangent.y * flEntrySpeed;
			mv->m_vecVelocity.z = MAX( mv->m_vecVelocity.z * 0.5f, 25.0f );
		}
		else
		{
			// Transfer full X-Y speed parallel to the wall when locking on with A/D (only stall if already slow).
			flEntrySpeed = ( flTotalXYSpeed >= HL2MPMovement::WALLRUN_STALL_MIN_SPEED ) ? flTotalXYSpeed : flAlongSpeed;
			mv->m_vecVelocity.x = vecTangent.x * flEntrySpeed;
			mv->m_vecVelocity.y = vecTangent.y * flEntrySpeed;
			mv->m_vecVelocity.z = MAX( mv->m_vecVelocity.z * 0.45f, 18.0f );
		}

		pPlayer->SetWallRunning( true );
		pPlayer->SetWallRunNormal( vecNormal );
		pPlayer->SetWallRunTime( 0.0f );
		pPlayer->SetWallRunStallTime( 0.0f );
		pPlayer->SetWallRunStepDist( 0.0f );
		pPlayer->SetDoubleJumped( false );
		pPlayer->SetDoubleJumpReadyTime( gpGlobals->curtime + HL2MPMovement::DOUBLE_JUMP_DELAY );
		pPlayer->SetWallRunAirPeakSpeed( flEntrySpeed );
		pPlayer->SetWallRunAirPeakTime( gpGlobals->curtime );
		player->m_Local.m_flFallVelocity = 0.0f;

		Vector vecOrigin = mv->GetAbsOrigin();
		pPlayer->PlayStepSound( vecOrigin, nullptr, 0.75f, true );
		return true;
	}

	bool CHL2MPGameMovement::WallRunMove( CHL2MP_Player *pPlayer )
	{
		if ( !CanWallRun( pPlayer ) )
		{
			StopWallRun( pPlayer, HL2MPMovement::WALLRUN_SAME_WALL_COOLDOWN );
			return false;
		}

		// Probe directly into the current wall normal so the player can freely turn to aim/shoot.
		Vector vecWallNormal;
		if ( !ProbeWall( -pPlayer->GetWallRunNormal(), HL2MPMovement::WALLRUN_STICK_DIST, vecWallNormal ) )
		{
			StopWallRun( pPlayer, HL2MPMovement::WALLRUN_SAME_WALL_COOLDOWN );
			return false;
		}
		pPlayer->SetWallRunNormal( vecWallNormal );

		const float flTime = pPlayer->GetWallRunTime() + gpGlobals->frametime;
		if ( flTime >= HL2MPMovement::WALLRUN_MAX_DURATION )
		{
			StopWallRun( pPlayer, HL2MPMovement::WALLRUN_SAME_WALL_COOLDOWN );
			return false;
		}
		pPlayer->SetWallRunTime( flTime );

		Vector vecForward, vecRight;
		AngleVectors( QAngle( 0.0f, mv->m_vecViewAngles[YAW], 0.0f ), &vecForward, &vecRight, nullptr );

		// Looking too far away from the wall breaks traction cleanly.
		if ( DotProduct( vecForward, vecWallNormal ) > HL2MPMovement::WALLRUN_LOOK_AWAY_DOT )
		{
			StopWallRun( pPlayer, HL2MPMovement::WALLRUN_SAME_WALL_COOLDOWN );
			return false;
		}

		Vector vecWish = vecForward * mv->m_flForwardMove + vecRight * mv->m_flSideMove;
		vecWish.z = 0.0f;
		const float flWishLen = VectorNormalize( vecWish );
		const float flIntoWall = ( flWishLen > 0.1f ) ? DotProduct( vecWish, -vecWallNormal ) : 0.0f;
		const bool bHoldingIntoWall = flIntoWall > 0.15f;
		const bool bHoldingForward = mv->m_flForwardMove > 1.0f;

		// Must keep pressing A/D into the wall or holding W along it to stay attached.
		if ( !bHoldingIntoWall && !bHoldingForward )
		{
			StopWallRun( pPlayer, HL2MPMovement::WALLRUN_SAME_WALL_COOLDOWN );
			return false;
		}

		// Wall tangent aligned with player's current motion (or look direction).
		Vector vecTangent( -vecWallNormal.y, vecWallNormal.x, 0.0f );
		Vector vecHorizVel( mv->m_vecVelocity.x, mv->m_vecVelocity.y, 0.0f );
		const Vector &vecRef = vecHorizVel.LengthSqr() > 16.0f ? vecHorizVel : vecForward;
		if ( DotProduct( vecTangent, vecRef ) < 0.0f )
			vecTangent = -vecTangent;

		const float flRunSpeed = HL2MPMovement::GetRunSpeed( pPlayer );

		// Space while wall running or wall-stalling triggers a wall-kick jump!
		if ( ( mv->m_nButtons & IN_JUMP ) && !( mv->m_nOldButtons & IN_JUMP ) )
		{
			mv->m_nOldButtons |= IN_JUMP;
			StopWallRun( pPlayer, HL2MPMovement::WALLRUN_SAME_WALL_COOLDOWN );

			const float flCurHoriz = vecHorizVel.Length2D();
			if ( flCurHoriz >= HL2MPMovement::WALLRUN_STALL_MIN_SPEED || bHoldingForward )
			{
				// Never clamp below the speed we already carried into the wall-run.
				const float flSpeedCap = MAX( flCurHoriz, flRunSpeed * HL2MPMovement::WALLRUN_MAX_SPEED_FRACTION );
				const float flBoostedForward = MIN(
					MAX( flCurHoriz, flRunSpeed * HL2MPMovement::WALLRUN_SPEED_BOOST ) + HL2MPMovement::WALLRUN_KICK_FORWARD_BOOST,
					flSpeedCap );

				Vector vecKickDir = vecTangent + vecForward * 0.35f;
				vecKickDir.z = 0.0f;
				if ( VectorNormalize( vecKickDir ) < 0.1f )
					vecKickDir = vecTangent;

				mv->m_vecVelocity.x = vecKickDir.x * flBoostedForward + vecWallNormal.x * HL2MPMovement::WALLRUN_KICK_OUT;
				mv->m_vecVelocity.y = vecKickDir.y * flBoostedForward + vecWallNormal.y * HL2MPMovement::WALLRUN_KICK_OUT;
			}
			else
			{
				// Kicking out of a wall-stall pushes cleanly away from the wall + slight look bias.
				Vector vecKick = vecWallNormal * HL2MPMovement::WALLRUN_KICK_OUT + vecForward * ( flRunSpeed * 0.55f );
				mv->m_vecVelocity.x = vecKick.x;
				mv->m_vecVelocity.y = vecKick.y;
			}
			mv->m_vecVelocity.z = MAX( mv->m_vecVelocity.z, HL2MPMovement::WALLRUN_KICK_UP );

			player->m_Local.m_flFallVelocity = 0.0f;
			player->SetAnimation( PLAYER_JUMP );
			Vector vecOrigin = mv->GetAbsOrigin();
			pPlayer->PlayStepSound( vecOrigin, nullptr, 0.9f, true );
			return false;
		}

		if ( !( mv->m_nButtons & IN_JUMP ) )
			mv->m_nOldButtons &= ~IN_JUMP;

		// Horizontal speed: preserve full X-Y momentum along the wall (including gentle bends/seams)!
		// Holding W accelerates up to at least 1.25x run speed; holding S brakes into a wall-stall;
		// holding only A/D preserves whatever speed you carried in (gliding fast if fast, stalling if slow).
		const float flAlongSpeed = ( DotProduct( vecHorizVel, vecTangent ) > 0.0f ) ? vecHorizVel.Length2D() : 0.0f;
		const bool bHoldingBack = mv->m_flForwardMove < -1.0f;
		float flTargetSpeed = flAlongSpeed;
		if ( bHoldingBack )
		{
			flTargetSpeed = Approach( 0.0f, flAlongSpeed, flRunSpeed * 5.0f * gpGlobals->frametime );
		}
		else if ( bHoldingForward )
		{
			const float flGoal = MAX( flAlongSpeed, flRunSpeed * HL2MPMovement::WALLRUN_SPEED_BOOST );
			flTargetSpeed = ( flAlongSpeed >= flGoal )
				? flAlongSpeed
				: Approach( flGoal, flAlongSpeed, flRunSpeed * 6.0f * gpGlobals->frametime );
		}

		// Gentle vertical arc when moving along the wall, slow cling drift when stalling.
		const float flProgress = clamp( flTime / HL2MPMovement::WALLRUN_MAX_DURATION, 0.0f, 1.0f );
		const bool bIsMovingAlongWall = flTargetSpeed >= HL2MPMovement::WALLRUN_STALL_MIN_SPEED;
		const float flTargetZ = bIsMovingAlongWall ? ( 18.0f - 78.0f * flProgress * flProgress ) : -12.0f;
		const float flNewZ = Approach( flTargetZ, mv->m_vecVelocity.z, 900.0f * gpGlobals->frametime );

		// Slight inward velocity keeps the hull snug against curved/segmented walls during TryPlayerMove.
		mv->m_vecVelocity.x = vecTangent.x * flTargetSpeed - vecWallNormal.x * 20.0f;
		mv->m_vecVelocity.y = vecTangent.y * flTargetSpeed - vecWallNormal.y * 20.0f;
		mv->m_vecVelocity.z = flNewZ;

		const Vector vecOldOrigin = mv->GetAbsOrigin();
		TryPlayerMove();
		CategorizePosition();
		CheckVelocity();

		// Remove inward stick bias after movement.
		const float flInward = DotProduct( mv->m_vecVelocity, vecWallNormal );
		if ( flInward < 0.0f )
		{
			mv->m_vecVelocity.x -= vecWallNormal.x * flInward;
			mv->m_vecVelocity.y -= vecWallNormal.y * flInward;
		}

		if ( pPlayer->GetGroundEntity() != nullptr )
		{
			StopWallRun( pPlayer, HL2MPMovement::WALLRUN_SAME_WALL_COOLDOWN );
			return true;
		}

		// Wall-stall traction loss: if stopped/slow along the wall for 0.8s, lose grip and drop off.
		const float flMoved2D = ( mv->GetAbsOrigin() - vecOldOrigin ).Length2D();
		const float flActualSpeed = ( gpGlobals->frametime > 0.0f ) ? ( flMoved2D / gpGlobals->frametime ) : 0.0f;
		if ( flActualSpeed < HL2MPMovement::WALLRUN_STALL_MIN_SPEED )
		{
			const float flStallTime = pPlayer->GetWallRunStallTime() + gpGlobals->frametime;
			if ( flStallTime >= HL2MPMovement::WALLRUN_MAX_STALL_TIME )
			{
				StopWallRun( pPlayer, HL2MPMovement::WALLRUN_SAME_WALL_COOLDOWN );
				return true;
			}
			pPlayer->SetWallRunStallTime( flStallTime );
		}
		else
		{
			pPlayer->SetWallRunStallTime( 0.0f );
		}

		player->m_Local.m_flFallVelocity = 0.0f;

		const float flStepDist = pPlayer->GetWallRunStepDist() + flMoved2D;
		if ( flStepDist >= HL2MPMovement::WALLRUN_STEP_DIST )
		{
			pPlayer->SetWallRunStepDist( flStepDist - HL2MPMovement::WALLRUN_STEP_DIST );
			Vector vecOrigin = mv->GetAbsOrigin();
			pPlayer->PlayStepSound( vecOrigin, nullptr, 0.65f, true );
		}
		else
		{
			pPlayer->SetWallRunStepDist( flStepDist );
		}

		return true;
	}

	bool CHL2MPGameMovement::CheckJumpButton()
	{
		CHL2MP_Player *pPlayer = GetHL2MPPlayer();

		// Midair double jump: delayed 0.3s after leaving ground/wall, blocked when close to landing,
		// adds directional WASD impulse onto existing X-Y momentum (or leaves X-Y untouched if no keys held),
		// and lifts Z by 3/4 of a ground jump.
		if ( pPlayer->GetGroundEntity() == nullptr
			&& !pPlayer->IsWallRunning()
			&& pPlayer->IsAlive()
			&& pPlayer->GetMoveType() == MOVETYPE_WALK
			&& pPlayer->GetWaterLevel() < WL_Waist
			&& !pPlayer->HasDoubleJumped()
			&& gpGlobals->curtime >= pPlayer->GetDoubleJumpReadyTime()
			&& !( mv->m_nOldButtons & IN_JUMP ) )
		{
			// Don't double jump when about to touch walkable ground—let the player land/bhop cleanly.
			trace_t trGround;
			TracePlayerBBox( mv->GetAbsOrigin(),
				mv->GetAbsOrigin() - Vector( 0.0f, 0.0f, HL2MPMovement::DOUBLE_JUMP_MIN_GROUND_CLEARANCE ),
				PlayerSolidMask(), COLLISION_GROUP_PLAYER_MOVEMENT, trGround );
			if ( trGround.fraction < 1.0f && !trGround.startsolid && trGround.plane.normal.z >= 0.7f )
				return BaseClass::CheckJumpButton();

			pPlayer->SetDoubleJumped( true );
			mv->m_nOldButtons |= IN_JUMP;

			// Add directional WASD impulse onto existing momentum instead of replacing it.
			// If no movement keys are pressed, leave X-Y velocity completely untouched.
			Vector vecForward, vecRight;
			AngleVectors( QAngle( 0.0f, mv->m_vecViewAngles[YAW], 0.0f ), &vecForward, &vecRight, nullptr );
			Vector vecWish = vecForward * mv->m_flForwardMove + vecRight * mv->m_flSideMove;
			vecWish.z = 0.0f;
			if ( VectorNormalize( vecWish ) > 0.01f )
			{
				const float flOldSpeed = mv->m_vecVelocity.Length2D();
				const float flRunSpeed = HL2MPMovement::GetRunSpeed( pPlayer );
				mv->m_vecVelocity.x += vecWish.x * HL2MPMovement::DOUBLE_JUMP_WISH_IMPULSE;
				mv->m_vecVelocity.y += vecWish.y * HL2MPMovement::DOUBLE_JUMP_WISH_IMPULSE;

				const float flNewSpeed = mv->m_vecVelocity.Length2D();
				const float flMaxSpeed = MAX( flOldSpeed + 100.0f, flRunSpeed * 1.35f );
				if ( flNewSpeed > flMaxSpeed && flNewSpeed > 0.1f )
				{
					const float flScale = flMaxSpeed / flNewSpeed;
					mv->m_vecVelocity.x *= flScale;
					mv->m_vecVelocity.y *= flScale;
				}
			}

			mv->m_vecVelocity.z = MAX( 0.0f, mv->m_vecVelocity.z ) + HL2MPMovement::DOUBLE_JUMP_IMPULSE;
			player->m_Local.m_flFallVelocity = 0.0f;
			player->SetAnimation( PLAYER_JUMP );

			Vector vecOrigin = mv->GetAbsOrigin();
			pPlayer->PlayStepSound( vecOrigin, nullptr, 0.8f, true );
			return true;
		}

		return BaseClass::CheckJumpButton();
	}

	void CHL2MPGameMovement::FullWalkMove()
	{
		CHL2MP_Player *pPlayer = GetHL2MPPlayer();

		// Track recent airborne peak X-Y speed so air-strafing or brushing a wall right before locking on
		// still transfers your full horizontal momentum parallel to the wall.
		const float flCurSpeed2D = mv->m_vecVelocity.Length2D();
		if ( pPlayer->GetGroundEntity() != nullptr )
		{
			pPlayer->SetDoubleJumped( false );
			pPlayer->SetDoubleJumpReadyTime( gpGlobals->curtime + HL2MPMovement::DOUBLE_JUMP_DELAY );
			pPlayer->SetWallRunAirPeakSpeed( flCurSpeed2D );
			pPlayer->SetWallRunAirPeakTime( gpGlobals->curtime );
		}
		else if ( !pPlayer->IsWallRunning() )
		{
			const float flPeak = pPlayer->GetWallRunAirPeakSpeed();
			if ( flCurSpeed2D >= flPeak )
			{
				pPlayer->SetWallRunAirPeakSpeed( flCurSpeed2D );
				pPlayer->SetWallRunAirPeakTime( gpGlobals->curtime );
			}
			else if ( gpGlobals->curtime - pPlayer->GetWallRunAirPeakTime() > HL2MPMovement::WALLRUN_SPEED_GRACE_TIME )
			{
				const float flDecayed = Approach( flCurSpeed2D, flPeak, HL2MPMovement::WALLRUN_SPEED_DECAY_RATE * gpGlobals->frametime );
				pPlayer->SetWallRunAirPeakSpeed( flDecayed );
			}
		}

		if ( !pPlayer->IsWallRunning() )
			TryStartWallRun( pPlayer );

		if ( pPlayer->IsWallRunning() )
		{
			if ( WallRunMove( pPlayer ) )
				return;
		}

		BaseClass::FullWalkMove();
	}

	void CHL2MPGameMovement::TryStartSlide( CHL2MP_Player *pPlayer )
	{
		const float flRunSpeed = HL2MPMovement::GetRunSpeed( pPlayer );
		const float flSpeed = mv->m_vecVelocity.Length2D();
		if ( !CanSlide( pPlayer ) || flSpeed < flRunSpeed * HL2MPMovement::SLIDE_MIN_SPEED_FRACTION )
			return;

		const float flBoosted = std::max( flSpeed, flRunSpeed * HL2MPMovement::SLIDE_BOOST );
		mv->m_vecVelocity.x *= flBoosted / flSpeed;
		mv->m_vecVelocity.y *= flBoosted / flSpeed;
		pPlayer->SetSliding( true );
		PlaySlideSound( pPlayer, true );
	}

	void CHL2MPGameMovement::Friction()
	{
		CHL2MP_Player *pPlayer = GetHL2MPPlayer();
		if ( !pPlayer->IsSliding() )
		{
			BaseClass::Friction();
			return;
		}

		// Slow down steadily so a slide on flat ground lasts SLIDE_DURATION.
		const float flRunSpeed = HL2MPMovement::GetRunSpeed( pPlayer );
		const float flDecel = flRunSpeed * ( HL2MPMovement::SLIDE_BOOST - HL2MPMovement::SLIDE_END_SPEED_FRACTION ) / HL2MPMovement::SLIDE_DURATION;
		const float flSpeed = mv->m_vecVelocity.Length2D();
		if ( flSpeed > 0.1f )
		{
			const float flScale = std::max( 0.0f, flSpeed - flDecel * gpGlobals->frametime ) / flSpeed;
			mv->m_vecVelocity.x *= flScale;
			mv->m_vecVelocity.y *= flScale;
		}

		// Gravity pulls along slopes: faster downhill, slower uphill.
		trace_t tr;
		TracePlayerBBox( mv->GetAbsOrigin(), mv->GetAbsOrigin() - Vector( 0.0f, 0.0f, 4.0f ), PlayerSolidMask(), COLLISION_GROUP_PLAYER_MOVEMENT, tr );
		if ( tr.fraction < 1.0f && !tr.startsolid )
		{
			const Vector &normal = tr.plane.normal;
			const float flPull = GetCurrentGravity() * normal.z * gpGlobals->frametime;
			mv->m_vecVelocity.x += flPull * normal.x;
			mv->m_vecVelocity.y += flPull * normal.y;
		}
	}

	void CHL2MPGameMovement::PlaySlideSound( CHL2MP_Player *pPlayer, bool bStart )
	{
#ifdef CLIENT_DLL
		if ( !prediction->IsFirstTimePredicted() )
			return;
#endif

		if ( !bStart )
		{
			pPlayer->StopSound( HL2MPMovement::SLIDE_SOUND );
			return;
		}

		CPASAttenuationFilter filter( pPlayer, HL2MPMovement::SLIDE_SOUND );
		filter.UsePredictionRules();
		pPlayer->EmitSound( filter, pPlayer->entindex(), HL2MPMovement::SLIDE_SOUND );
	}
}

// Expose our movement in place of CHL2GameMovement (see hl_gamemovement.cpp).
static CHL2MPGameMovement g_GameMovement;
IGameMovement *g_pGameMovement = &g_GameMovement;

EXPOSE_SINGLE_INTERFACE_GLOBALVAR( CGameMovement, IGameMovement, INTERFACENAME_GAMEMOVEMENT, g_GameMovement );
