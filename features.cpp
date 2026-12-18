#include "features.h"
#include "game_bridge.h"
#include "menu.h"
#include "settings.h"

#include <Windows.h>

extern HWND window;   // main.cpp: the host swap-chain window

namespace
{
	bool GameWindowActive()
	{
		return window != NULL && GetForegroundWindow() == window;
	}

	// Triggerbot fire: one synthesised left click.  The game reads mouse input
	// through the normal input pipeline, so an injected click fires the weapon
	// exactly like a physical one.
	void Fire()
	{
		INPUT in[2];
		ZeroMemory(in, sizeof(in));
		in[0].type = INPUT_MOUSE;
		in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
		in[1].type = INPUT_MOUSE;
		in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
		SendInput(2, in, sizeof(INPUT));
	}
}

namespace Features
{
	// Previous toggle states, so switching anything off restores stock
	// behaviour exactly once instead of guessing every frame.
	static bool g_godWasOn = false;
	static bool g_vgodWasOn = false;
	static bool g_dmgWasOn = false;
	static bool g_seatbeltWasOn = false;
	static bool g_engineWasOn = false;
	static bool g_ammoWasOn = false;     // row 263
	static bool g_wantedWasOn = false;   // row 263
	static bool g_policeWasOn = false;   // row 263
	static bool g_invisWasOn = false;    // row 263
	static bool g_ragdollWasOn = false;  // row 263
	static bool g_runWasOn = false;      // row 263
	static bool g_nightWasOn = false;    // row 263
	static bool g_thermalWasOn = false;  // row 263
	static bool g_clipWasOn = false;     // row 264
	static bool g_bptiresWasOn = false;  // row 264

	void Tick()
	{
		const Settings::GameplayPrefs& gp = Settings::Current.Gameplay;

		if (!Game::Ready())
		{
			// Bridge lost after having been on: undo what can be undone.
			if (g_godWasOn || g_vgodWasOn || g_dmgWasOn || g_seatbeltWasOn || g_engineWasOn
				|| g_ammoWasOn || g_wantedWasOn || g_policeWasOn || g_invisWasOn
				|| g_ragdollWasOn || g_runWasOn || g_nightWasOn || g_thermalWasOn
				|| g_clipWasOn || g_bptiresWasOn)
			{
				g_godWasOn = g_vgodWasOn = g_dmgWasOn = g_seatbeltWasOn = g_engineWasOn = false;
				g_ammoWasOn = g_wantedWasOn = g_policeWasOn = g_invisWasOn = false;
				g_ragdollWasOn = g_runWasOn = g_nightWasOn = g_thermalWasOn = false;
				g_clipWasOn = g_bptiresWasOn = false;
			}
			return;
		}

		const int player = Game::PlayerId();
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return;

		// ---- godmode: player + ped, re-asserted every frame ----
		if (gp.Godmode)
		{
			Game::SetPlayerInvincible(player, true);
			Game::SetEntityInvincible(myPed, true);
			g_godWasOn = true;
		}
		else if (g_godWasOn)
		{
			Game::SetPlayerInvincible(player, false);
			Game::SetEntityInvincible(myPed, false);
			g_godWasOn = false;
		}

		const int vehicle = Game::GetVehiclePedIsIn(myPed);

		// ---- vehicle invincibility ----
		if (gp.VehicleGod && vehicle != 0)
		{
			Game::SetEntityInvincible(vehicle, true);
			g_vgodWasOn = true;
		}
		else if (g_vgodWasOn)
		{
			if (vehicle != 0)
				Game::SetEntityInvincible(vehicle, false);
			g_vgodWasOn = false;
		}

		// ---- weapon damage multiplier ----
		if (gp.WeaponDamage != 100)
		{
			Game::SetPlayerWeaponDamageModifier(player, (float)gp.WeaponDamage / 100.0f);
			g_dmgWasOn = true;
		}
		else if (g_dmgWasOn)
		{
			Game::SetPlayerWeaponDamageModifier(player, 1.0f);
			g_dmgWasOn = false;
		}

		// ---- infinite ammo: the weapon in hand (row 263) ----
		if (gp.InfiniteAmmo)
		{
			Game::SetPedInfiniteAmmo(myPed, true, Game::GetSelectedPedWeapon(myPed));
			g_ammoWasOn = true;
		}
		else if (g_ammoWasOn)
		{
			Game::SetPedInfiniteAmmo(myPed, false, 0);
			g_ammoWasOn = false;
		}

		// ---- never wanted: hold the level at zero (row 263) ----
		if (gp.NeverWanted)
		{
			Game::SetPlayerWantedLevel(player, 0, false);
			Game::SetMaxWantedLevel(0);
			g_wantedWasOn = true;
		}
		else if (g_wantedWasOn)
		{
			Game::SetMaxWantedLevel(5);   // stock GTA ceiling
			g_wantedWasOn = false;
		}

		// ---- police ignore (row 263) ----
		if (gp.PoliceIgnore)
		{
			Game::SetPoliceIgnorePlayer(player, true);
			g_policeWasOn = true;
		}
		else if (g_policeWasOn)
		{
			Game::SetPoliceIgnorePlayer(player, false);
			g_policeWasOn = false;
		}

		// ---- invisibility: the ped is not drawn (row 263) ----
		if (gp.Invisibility)
		{
			Game::SetEntityVisible(myPed, false);
			g_invisWasOn = true;
		}
		else if (g_invisWasOn)
		{
			Game::SetEntityVisible(myPed, true);
			g_invisWasOn = false;
		}

		// ---- no ragdoll (row 263) ----
		if (gp.NoRagdoll)
		{
			Game::SetPedCanRagdoll(myPed, false);
			g_ragdollWasOn = true;
		}
		else if (g_ragdollWasOn)
		{
			Game::SetPedCanRagdoll(myPed, true);
			g_ragdollWasOn = false;
		}

		// ---- run speed multiplier, 100% = stock (row 263) ----
		if (gp.RunSpeed != 100)
		{
			Game::SetRunSprintMultiplierForPlayer(player, (float)gp.RunSpeed / 100.0f);
			g_runWasOn = true;
		}
		else if (g_runWasOn)
		{
			Game::SetRunSprintMultiplierForPlayer(player, 1.0f);
			g_runWasOn = false;
		}

		// ---- night / thermal vision overlays (row 263) ----
		if (gp.NightVision)
		{
			Game::SetNightvision(true);
			g_nightWasOn = true;
		}
		else if (g_nightWasOn)
		{
			Game::SetNightvision(false);
			g_nightWasOn = false;
		}
		if (gp.ThermalVision)
		{
			Game::SetSeethrough(true);
			g_thermalWasOn = true;
		}
		else if (g_thermalWasOn)
		{
			Game::SetSeethrough(false);
			g_thermalWasOn = false;
		}

		// ---- infinite clip: the weapon never reloads (row 264) ----
		if (gp.InfiniteClip)
		{
			Game::SetPedInfiniteAmmoClip(myPed, true);
			g_clipWasOn = true;
		}
		else if (g_clipWasOn)
		{
			Game::SetPedInfiniteAmmoClip(myPed, false);
			g_clipWasOn = false;
		}

		// ---- explosive / fire ammo (row 264) ----
		// These are one-frame natives: the game expires the effect every
		// frame on its own, so switching off needs no restore - the effect
		// simply stops being re-asserted.
		if (gp.ExplosiveAmmo)
			Game::SetExplosiveAmmoThisFrame(player);
		if (gp.FireAmmo)
			Game::SetFireAmmoThisFrame(player);

		// ---- infinite stamina (row 264) ----
		// Same self-expiring shape: stamina refills on its own once this
		// stops asking for a restore.
		if (gp.InfiniteStamina)
			Game::RestorePlayerStamina(player, 1.0f);

		// ---- auto revive (row 264) ----
		// RESURRECT_PED is the scripted revive: the ped comes back where it
		// fell, at full health.  Only fires on an actual death.
		if (gp.AutoRevive && Game::IsEntityDead(myPed))
		{
			Game::ResurrectPed(myPed);
			Game::SetEntityHealth(myPed, Game::GetPedMaxHealth(myPed));
		}

		// ---- bulletproof tyres (row 264) ----
		// Like VehicleGod, the restore on disable reaches the vehicle the
		// player is in at that moment.
		{
			const int tyresVeh = Game::GetVehiclePedIsIn(myPed);
			if (gp.BulletproofTires)
			{
				if (tyresVeh != 0)
					Game::SetVehicleTyresCanBurst(tyresVeh, false);
				g_bptiresWasOn = true;
			}
			else if (g_bptiresWasOn)
			{
				if (tyresVeh != 0)
					Game::SetVehicleTyresCanBurst(tyresVeh, true);
				g_bptiresWasOn = false;
			}
		}

		// ---- super jump ----
		if (gp.SuperJump)
			Game::SetSuperJumpThisFrame(player);

		// ---- seatbelt: no ejection, no windscreen exit ----
		if (gp.Seatbelt)
		{
			Game::SetPedConfigFlag(myPed, 32, false);
			Game::SetPedCanBeKnockedOffVehicle(myPed, 3);
			g_seatbeltWasOn = true;
		}
		else if (g_seatbeltWasOn)
		{
			Game::SetPedConfigFlag(myPed, 32, true);
			Game::SetPedCanBeKnockedOffVehicle(myPed, 0);
			g_seatbeltWasOn = false;
		}

		// ---- engine power multiplier ----
		if (gp.EnginePower > 0 && vehicle != 0)
		{
			Game::SetVehicleEnginePowerMultiplier(vehicle, (float)gp.EnginePower);
			g_engineWasOn = true;
		}
		else if (g_engineWasOn)
		{
			if (vehicle != 0)
				Game::SetVehicleEnginePowerMultiplier(vehicle, 0.0f);
			g_engineWasOn = false;
		}

		// ---- speed boost: hold the key, in a vehicle ----
		if (gp.BoostKey != 0 && vehicle != 0
			&& !Menu::IsMenuOpen && GameWindowActive()
			&& (GetAsyncKeyState(gp.BoostKey) & 0x8000) != 0)
		{
			// SET_VEHICLE_FORWARD_SPEED takes metres per second.
			Game::SetVehicleForwardSpeed(vehicle, (float)gp.BoostSpeed / 3.6f);
		}

		// ---- triggerbot ----
		if (gp.Triggerbot && !Menu::IsMenuOpen && GameWindowActive()
			&& Game::IsPlayerFreeAiming(player))
		{
			int target = 0;
			if (Game::GetEntityPlayerIsFreeAimingAt(player, &target)
				&& target != 0 && target != myPed
				&& Game::IsPedAPlayer(target)
				&& !Game::IsEntityDead(target))
			{
				bool ok = true;
				if (gp.TriggerVisible)
					ok = Game::HasEntityClearLosToEntity(myPed, target, 17);

				if (ok)
				{
					static DWORD lastShot = 0;
					const DWORD now = GetTickCount();
					if (now - lastShot >= (DWORD)gp.TriggerDelay)
					{
						lastShot = now;
						Fire();
					}
				}
			}
		}
	}

	// ---- one-shot actions (row 263) ----------------------------------

	ActionResult RepairVehicle()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		const int vehicle = Game::GetVehiclePedIsIn(myPed);
		if (vehicle == 0)
			return ActionResult::NoVehicle;
		// SET_VEHICLE_FIXED restores body, engine and wheels in one call.
		Game::SetVehicleFixed(vehicle);
		return ActionResult::Ok;
	}

	ActionResult TeleportToWaypoint()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		// Blip sprite 8 is the map waypoint (RadarWaypoint); the loop below
		// scans the same sprite space the radar draws from, so a second
		// waypoint-coloured blip would still beat an empty map.
		const int blip = Game::GetFirstBlipInfoId(8);
		if (blip == 0)
			return ActionResult::NoWaypoint;
		const Game::Vec3 dest = Game::GetBlipInfoIdCoord(blip);
		Game::SetEntityCoords(myPed, dest.x, dest.y, dest.z);
		return ActionResult::Ok;
	}

	ActionResult Heal()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		Game::SetEntityHealth(myPed, Game::GetPedMaxHealth(myPed));
		return ActionResult::Ok;
	}

	ActionResult FillArmor()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		Game::SetPedArmour(myPed, 100);   // stock armour ceiling
		return ActionResult::Ok;
	}

	ActionResult TeleportForward()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		const Game::Vec3 fwd = Game::GetEntityForwardVector(myPed);
		const Game::Vec3 pos = Game::GetEntityCoords(myPed);
		Game::SetEntityCoords(myPed,
			pos.x + fwd.x * 10.0f,
			pos.y + fwd.y * 10.0f,
			pos.z + fwd.z * 10.0f);
		return ActionResult::Ok;
	}

	ActionResult CleanVehicle()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		const int vehicle = Game::GetVehiclePedIsIn(myPed);
		if (vehicle == 0)
			return ActionResult::NoVehicle;
		Game::SetVehicleDirtLevel(vehicle, 0.0f);
		return ActionResult::Ok;
	}
}
