#pragma once

// Live gameplay features beyond aimbot and ESP:
//
//   triggerbot          - fires at the player the free-aim is actually on
//                         (GET_ENTITY_PLAYER_IS_FREE_AIMING_AT), with a
//                         cooldown and an optional visible-only filter
//   godmode             - player + ped invincibility, re-asserted per frame
//   vehicle invincible  - the current vehicle takes no damage
//   weapon damage       - damage multiplier (100% = stock)
//   speed boost         - hold a key to push the vehicle to a set speed
//   engine power        - engine power multiplier while in a vehicle
//   super jump          - SET_SUPER_JUMP_THIS_FRAME while toggled on
//   seatbelt            - stay in the vehicle through collisions
//
// Everything here is a per-frame native effect: each one re-asserts itself
// while enabled and restores the stock behaviour when switched off, so a
// toggle can never leave the game in a modified state.

namespace Features
{
	// Per-frame driver.  Gates on the bridge, the settings and the menu; the
	// aim-sensitive parts (triggerbot, speed boost) additionally require the
	// game window to be foreground and the menu closed.
	void Tick();
}
