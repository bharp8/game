/**
 * @file hl2mp_movement.h
 * @brief CS:S-style player movement: per-weapon run speed, Shift to walk, CS:S jump. No sprint.
 *        Also leaning (Q/E) and sliding (crouch while running).
 *
 * Used by both the server and client player so movement stays predicted.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#ifndef HL2MP_MOVEMENT_H
#define HL2MP_MOVEMENT_H
#ifdef _WIN32
#pragma once
#endif

class CBasePlayer;
class CMoveData;
class Vector;
struct matrix3x4_t;

namespace HL2MPMovement
{
	/// Run speed with no weapon, or a weapon whose script has no "max_player_speed".
	/// 10% faster than the CS:S knife (250).
	constexpr float DEFAULT_RUN_SPEED = 275.0f;

	/// Walking (Shift) speed as a fraction of run speed. Same as CS:S.
	constexpr float WALK_SPEED_MODIFIER = 0.52f;

	/// Upward jump velocity: sqrt( 2 * 800 * 57 ), the CS:S jump (57 units at 800 gravity).
	constexpr float JUMP_IMPULSE = 301.993377f;

	/// Upward velocity for the midair double jump: 3/4 of a ground jump (refreshed on ground or wall run).
	constexpr float DOUBLE_JUMP_IMPULSE = JUMP_IMPULSE * 0.75f;

	/// 0.3s airborne delay before double jump can trigger (protects mouse-wheel bhop jumps).
	constexpr float DOUBLE_JUMP_DELAY = 0.3f;

	/// Additive horizontal impulse added along WASD on double jump (preserves existing momentum).
	constexpr float DOUBLE_JUMP_WISH_IMPULSE = 200.0f;

	/// Minimum height above walkable ground required to trigger a double jump (lets you land/bhop cleanly).
	constexpr float DOUBLE_JUMP_MIN_GROUND_CLEARANCE = 24.0f;

	/// Run speed for the player's active weapon.
	float GetRunSpeed( CBasePlayer *pPlayer );

	/// True while the player is holding the walk key (Shift, +speed).
	bool IsWalking( const CBasePlayer *pPlayer );

	/// Sets the move's max speed from the active weapon and whether the player is walking.
	void HandleSpeedChanges( CBasePlayer *pPlayer, CMoveData *mv );

	/// Full lean tilt in degrees. The body pivots on its feet, so standing this moves the eyes ~22 units sideways.
	constexpr float LEAN_ANGLE = 20.0f;

	/// Seconds to go from upright to a full lean.
	constexpr float LEAN_TIME = 0.2f;

	/// Fraction of run speed needed to start a slide.
	constexpr float SLIDE_MIN_SPEED_FRACTION = 0.9f;

	/// A slide starts at this multiple of run speed (or your current speed, if faster).
	constexpr float SLIDE_BOOST = 1.5f;

	/// The slide ends once you slow to this fraction of run speed (about crouch-walk speed).
	constexpr float SLIDE_END_SPEED_FRACTION = 0.34f;

	/// Seconds a slide lasts on flat ground.
	constexpr float SLIDE_DURATION = 1.3f;

	/// Camera roll in degrees when sliding straight sideways; it tilts toward the slide and is level when sliding straight ahead.
	constexpr float SLIDE_CAMERA_ROLL = 4.0f;

	/// Degrees the body leans back while sliding, pivoting on its feet, for a feet-first slide.
	constexpr float SLIDE_BODY_TILT = 30.0f;

	/// Seconds for the body to lean back into (and come up out of) a slide.
	constexpr float SLIDE_BODY_TILT_TIME = 0.15f;

	/// Sound played while sliding.
	constexpr const char *SLIDE_SOUND = "Player.Slide";

	// Wall running & wall-stall (A/D into any vertical wall or W alongside it, Space to wall-kick).
	constexpr float WALLRUN_ATTACH_DIST = 28.0f;			///< Probe distance to catch a wall.
	constexpr float WALLRUN_STICK_DIST = 32.0f;				///< Probe distance to stay glued along corners/seams.
	constexpr float WALLRUN_MIN_FLOOR_CLEARANCE = 6.0f;		///< Must be at least this far above the floor to attach.
	constexpr float WALLRUN_MAX_NORMAL_Z = 0.2f;			///< Max vertical normal component (nearly vertical walls only).
	constexpr float WALLRUN_MIN_SPEED_FRACTION = 0.45f;		///< Min horizontal speed fraction when attaching via W only.
	constexpr float WALLRUN_MAX_FALL_ATTACH = -500.0f;		///< Don't catch walls if plummeting faster than this.
	constexpr float WALLRUN_LOOK_AWAY_DOT = 0.62f;			///< Lose traction when looking further away from wall than this.
	constexpr float WALLRUN_STALL_MIN_SPEED = 75.0f;		///< Below this speed along the wall counts as stalling.
	constexpr float WALLRUN_MAX_STALL_TIME = 0.8f;			///< Max seconds stalled on a wall before losing traction.
	constexpr float WALLRUN_SPEED_GRACE_TIME = 0.35f;		///< Hold recent airborne peak XY speed so strafing/bumping into a wall doesn't bleed speed.
	constexpr float WALLRUN_SPEED_DECAY_RATE = 450.0f;		///< Rate (u/s^2) peak airborne speed decays after grace time.
	constexpr float WALLRUN_SPEED_BOOST = 1.25f;			///< Horizontal run speed multiplier along a wall.
	constexpr float WALLRUN_MAX_SPEED_FRACTION = 1.65f;		///< Speed cap when chaining wall kicks.
	constexpr float WALLRUN_MAX_DURATION = 2.5f;			///< Max seconds on a single wall before dropping off.
	constexpr float WALLRUN_KICK_UP = 315.0f;				///< Upward velocity on a wall-kick jump.
	constexpr float WALLRUN_KICK_OUT = 240.0f;				///< Outward velocity away from the wall on kick.
	constexpr float WALLRUN_KICK_FORWARD_BOOST = 55.0f;		///< Extra forward speed gained on wall kick.
	constexpr float WALLRUN_SAME_WALL_COOLDOWN = 0.45f;		///< Seconds before re-attaching to the same wall normal.
	constexpr float WALLRUN_ANY_WALL_COOLDOWN = 0.12f;		///< Brief grace period before catching a different wall.
	constexpr float WALLRUN_CAMERA_ROLL = 15.0f;			///< Camera tilt in degrees away from the wall.
	constexpr float WALLRUN_BODY_TILT = 22.0f;				///< Third-person body tilt in degrees away from the wall.
	constexpr float WALLRUN_TILT_TIME = 0.15f;				///< Seconds to ease camera and body tilt in/out.
	constexpr float WALLRUN_STEP_DIST = 96.0f;				///< Distance between wall-run footsteps.

	/// Transform that tilts a body standing at origin, facing flYaw, by flLeanAngle degrees (positive leans right)
	/// and flTiltBack degrees backward, pivoting on its feet.
	matrix3x4_t LeanTransform( const Vector &origin, float flYaw, float flLeanAngle, float flTiltBack = 0.0f );

	/// How far the eyes move when leaning.
	Vector LeanEyeOffset( const Vector &viewOffset, float flYaw, float flLeanAngle );
}

#endif // HL2MP_MOVEMENT_H
