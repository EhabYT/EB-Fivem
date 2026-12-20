#include "features.h"
#include "game_bridge.h"
#include "menu.h"
#include "settings.h"

#include <Windows.h>
#include <cmath>   // row 268 - sinf/cosf for the fly key's direction vector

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
	static bool g_mdmgWasOn = false;     // row 265
	static bool g_idmgWasOn = false;     // row 265
	static bool g_everyWasOn = false;    // row 265
	static bool g_drownWasOn = false;    // row 265
	static bool g_swimWasOn = false;     // row 265
	static bool g_invisVehWasOn = false; // row 265
	static bool g_driftWasOn = false;    // row 265
	static bool g_weatherWasOn = false;  // row 265
	static bool g_noexplWasOn = false;   // row 266
	static bool g_vdmgWasOn = false;     // row 266
	static bool g_ivdmgWasOn = false;    // row 266
	static bool g_zerogWasOn = false;    // row 266
	static bool g_bigmapWasOn = false;   // row 266
	static bool g_hregenWasOn = false;   // row 267
	static bool g_hcapWasOn = false;     // row 267
	static bool g_noiseWasOn = false;    // row 267
	static bool g_slomoWasOn = false;    // row 268
	static bool g_sneakWasOn = false;    // row 268
	static bool g_noradarWasOn = false;  // row 268
	static bool g_neonWasOn = false;     // row 270
	static bool g_proofsWasOn = false;   // row 271
	static bool g_ncritWasOn = false;    // row 271
	static bool g_oplayWasOn = false;    // row 271
	static bool g_ncollWasOn = false;    // row 271
	static bool g_freezeWasOn = false;   // row 271
	static bool g_walkWasOn = false;     // row 271
	static bool g_hblipWasOn = false;    // row 271
	static bool g_ncopWasOn = false;     // row 271
	static bool g_keepwWasOn = false;    // row 271

	// Teleporting and flying move the vehicle the player is seated in, not
	// just the ped - moving the ped alone leaves the vehicle behind (row 268).
	static int MovableEntity(int myPed)
	{
		const int vehicle = Game::GetVehiclePedIsIn(myPed);
		return vehicle != 0 ? vehicle : myPed;
	}

	// ---- async model load (row 266) ---------------------------------
	// Model streaming takes several frames, so SpawnVehicle / ChangeModel
	// queue one request and Tick completes it once HAS_MODEL_LOADED says
	// the game is ready.  Five seconds to stream in, then it fails cleanly.
	enum class PendingKind { None, Vehicle, Model };
	struct PendingLoad
	{
		PendingKind kind = PendingKind::None;
		uint64_t    hash = 0;
		uint64_t    deadline = 0;
	};
	PendingLoad s_load;
	LoadStatus  s_loadStatus = LoadStatus::None;

	static void AdvancePendingLoad()
	{
		if (s_load.kind == PendingKind::None)
			return;
		if (GetTickCount64() > s_load.deadline)
		{
			s_load.kind = PendingKind::None;
			s_loadStatus = LoadStatus::Failed;
			return;
		}
		if (!Game::Ready() || !Game::HasModelLoaded(s_load.hash))
			return;   // keep waiting; a dropped bridge resolves via the deadline
		if (s_load.kind == PendingKind::Vehicle)
		{
			const int myPed = Game::PlayerPedId();
			const Game::Vec3 pos = Game::GetEntityCoords(myPed);
			const Game::Vec3 fwd = Game::GetEntityForwardVector(myPed);
			const int veh = Game::CreateVehicle(s_load.hash,
				pos.x + fwd.x * 4.0f, pos.y + fwd.y * 4.0f, pos.z,
				Game::GetEntityHeading(myPed));
			if (veh != 0)
			{
				Game::SetVehicleOnGroundProperly(veh);
				Game::SetPedIntoVehicle(myPed, veh, -1);   // -1 = driver seat
				Game::SetModelAsNoLongerNeeded(s_load.hash);
				s_loadStatus = LoadStatus::Spawned;
			}
			else
				s_loadStatus = LoadStatus::Failed;
		}
		else
		{
			Game::SetPlayerModel(Game::PlayerId(), s_load.hash);
			Game::SetPedDefaultComponentVariation(Game::PlayerPedId());
			Game::SetModelAsNoLongerNeeded(s_load.hash);
			s_loadStatus = LoadStatus::ModelChanged;
		}
		s_load.kind = PendingKind::None;
	}

	LoadStatus PollLoadStatus()
	{
		const LoadStatus s = s_loadStatus;
		s_loadStatus = LoadStatus::None;   // clears when read
		return s;
	}

	void Tick()
	{
		AdvancePendingLoad();

		const Settings::GameplayPrefs& gp = Settings::Current.Gameplay;

		if (!Game::Ready())
		{
			// Bridge lost after having been on: undo what can be undone.
			if (g_godWasOn || g_vgodWasOn || g_dmgWasOn || g_seatbeltWasOn || g_engineWasOn
				|| g_ammoWasOn || g_wantedWasOn || g_policeWasOn || g_invisWasOn
				|| g_ragdollWasOn || g_runWasOn || g_nightWasOn || g_thermalWasOn
				|| g_clipWasOn || g_bptiresWasOn || g_mdmgWasOn || g_idmgWasOn
				|| g_everyWasOn || g_drownWasOn || g_swimWasOn || g_invisVehWasOn
				|| g_driftWasOn || g_weatherWasOn || g_noexplWasOn || g_vdmgWasOn
				|| g_ivdmgWasOn || g_zerogWasOn || g_bigmapWasOn || g_hregenWasOn
				|| g_hcapWasOn || g_noiseWasOn || g_slomoWasOn || g_sneakWasOn
				|| g_noradarWasOn || g_neonWasOn
				|| g_proofsWasOn || g_ncritWasOn || g_oplayWasOn || g_ncollWasOn
				|| g_freezeWasOn || g_walkWasOn || g_hblipWasOn || g_ncopWasOn
				|| g_keepwWasOn)
			{
				g_godWasOn = g_vgodWasOn = g_dmgWasOn = g_seatbeltWasOn = g_engineWasOn = false;
				g_ammoWasOn = g_wantedWasOn = g_policeWasOn = g_invisWasOn = false;
				g_ragdollWasOn = g_runWasOn = g_nightWasOn = g_thermalWasOn = false;
				g_clipWasOn = g_bptiresWasOn = g_mdmgWasOn = g_idmgWasOn = false;
				g_everyWasOn = g_drownWasOn = g_swimWasOn = g_invisVehWasOn = false;
				g_driftWasOn = g_weatherWasOn = g_noexplWasOn = g_vdmgWasOn = false;
				g_ivdmgWasOn = g_zerogWasOn = g_bigmapWasOn = g_hregenWasOn = false;
				g_hcapWasOn = g_noiseWasOn = g_slomoWasOn = g_sneakWasOn = false;
				g_noradarWasOn = false;
				g_neonWasOn = false;
				g_proofsWasOn = g_ncritWasOn = g_oplayWasOn = g_ncollWasOn = false;
				g_freezeWasOn = g_walkWasOn = g_hblipWasOn = g_ncopWasOn = false;
				g_keepwWasOn = false;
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

		// ---- proofs: seven documented damage classes (row 271) ----
		if (gp.ProofBullet || gp.ProofFire || gp.ProofExplosion || gp.ProofCollision
			|| gp.ProofMelee || gp.ProofSteam || gp.ProofWater)
		{
			Game::SetEntityProofs(myPed,
				gp.ProofBullet != 0, gp.ProofFire != 0, gp.ProofExplosion != 0,
				gp.ProofCollision != 0, gp.ProofMelee != 0, gp.ProofSteam != 0,
				gp.ProofWater != 0);
			g_proofsWasOn = true;
		}
		else if (g_proofsWasOn)
		{
			Game::SetEntityProofs(myPed, false, false, false, false, false, false, false);
			g_proofsWasOn = false;
		}

		if (gp.NoCrit)
		{
			Game::SetPedSuffersCriticalHits(myPed, false);
			g_ncritWasOn = true;
		}
		else if (g_ncritWasOn)
		{
			Game::SetPedSuffersCriticalHits(myPed, true);
			g_ncritWasOn = false;
		}

		if (gp.OnlyPlayerDamage)
		{
			Game::SetEntityOnlyDamagedByPlayer(myPed, true);
			g_oplayWasOn = true;
		}
		else if (g_oplayWasOn)
		{
			Game::SetEntityOnlyDamagedByPlayer(myPed, false);
			g_oplayWasOn = false;
		}

		// keepPhysics stays on so the ped does not fall through the world.
		if (gp.NoCollision)
		{
			Game::SetEntityCollision(myPed, false, true);
			g_ncollWasOn = true;
		}
		else if (g_ncollWasOn)
		{
			Game::SetEntityCollision(myPed, true, true);
			g_ncollWasOn = false;
		}

		if (gp.FreezePos)
		{
			Game::FreezeEntityPosition(myPed, true);
			g_freezeWasOn = true;
		}
		else if (g_freezeWasOn)
		{
			Game::FreezeEntityPosition(myPed, false);
			g_freezeWasOn = false;
		}

		if (gp.KeepWeapons)
		{
			Game::SetPedDropsWeaponsWhenDead(myPed, false);
			g_keepwWasOn = true;
		}
		else if (g_keepwWasOn)
		{
			Game::SetPedDropsWeaponsWhenDead(myPed, true);
			g_keepwWasOn = false;
		}

		// ---- walk speed multiplier, 100% = stock (row 271) ----
		// The native docs say the override "needs to be looped", so this is a
		// per-frame re-assert like the run-speed multiplier above.
		if (gp.WalkSpeed != 100)
		{
			Game::SetPedMoveRateOverride(myPed, (float)gp.WalkSpeed / 100.0f);
			g_walkWasOn = true;
		}
		else if (g_walkWasOn)
		{
			Game::SetPedMoveRateOverride(myPed, 1.0f);
			g_walkWasOn = false;
		}

		// ---- police presentation (row 271) ----
		if (gp.HideCopBlips)
		{
			Game::SetPoliceRadarBlips(false);
			g_hblipWasOn = true;
		}
		else if (g_hblipWasOn)
		{
			Game::SetPoliceRadarBlips(true);
			g_hblipWasOn = false;
		}

		if (gp.NoRandomCops)
		{
			Game::SetCreateRandomCops(false);
			g_ncopWasOn = true;
		}
		else if (g_ncopWasOn)
		{
			Game::SetCreateRandomCops(true);
			g_ncopWasOn = false;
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

		// ---- explosive melee (row 265) ---- one-frame, self-expiring
		if (gp.ExplosiveMelee)
			Game::SetExplosiveMeleeThisFrame(player);

		// ---- melee damage multiplier, 100% = stock (row 265) ----
		if (gp.MeleeDamage != 100)
		{
			Game::SetPlayerMeleeWeaponDamageModifier(player, (float)gp.MeleeDamage / 100.0f, false);
			g_mdmgWasOn = true;
		}
		else if (g_mdmgWasOn)
		{
			Game::SetPlayerMeleeWeaponDamageModifier(player, 1.0f, false);
			g_mdmgWasOn = false;
		}

		// ---- incoming damage multiplier, 100% = stock (row 265) ----
		if (gp.IncomingDamage != 100)
		{
			Game::SetPlayerWeaponDefenseModifier(player, (float)gp.IncomingDamage / 100.0f);
			g_idmgWasOn = true;
		}
		else if (g_idmgWasOn)
		{
			Game::SetPlayerWeaponDefenseModifier(player, 1.0f);
			g_idmgWasOn = false;
		}

		// ---- everyone ignore (row 265) ----
		if (gp.EveryoneIgnore)
		{
			Game::SetEveryoneIgnorePlayer(player, true);
			g_everyWasOn = true;
		}
		else if (g_everyWasOn)
		{
			Game::SetEveryoneIgnorePlayer(player, false);
			g_everyWasOn = false;
		}

		// ---- never drown (row 265) ----
		if (gp.NeverDrown)
		{
			Game::SetPedDiesInWater(myPed, false);
			g_drownWasOn = true;
		}
		else if (g_drownWasOn)
		{
			Game::SetPedDiesInWater(myPed, true);
			g_drownWasOn = false;
		}

		// ---- fast swim multiplier, 100% = stock (row 265) ----
		if (gp.FastSwim != 100)
		{
			Game::SetSwimMultiplierForPlayer(player, (float)gp.FastSwim / 100.0f);
			g_swimWasOn = true;
		}
		else if (g_swimWasOn)
		{
			Game::SetSwimMultiplierForPlayer(player, 1.0f);
			g_swimWasOn = false;
		}

		// ---- bulletproof tyres / invisible vehicle / drift (rows 264-265) ----
		// Like VehicleGod, the restore on disable reaches the vehicle the
		// player is in at that moment.
		{
			const int fxVeh = Game::GetVehiclePedIsIn(myPed);
			if (gp.BulletproofTires)
			{
				if (fxVeh != 0)
					Game::SetVehicleTyresCanBurst(fxVeh, false);
				g_bptiresWasOn = true;
			}
			else if (g_bptiresWasOn)
			{
				if (fxVeh != 0)
					Game::SetVehicleTyresCanBurst(fxVeh, true);
				g_bptiresWasOn = false;
			}
			if (gp.NeonLights)
			{
				if (fxVeh != 0)
				{
					// Documented side indices: 0 left, 1 right, 2 front, 3 back.
					for (int side = 0; side < 4; ++side)
						Game::SetVehicleNeonEnabled(fxVeh, side, true);
				}
				g_neonWasOn = true;
			}
			else if (g_neonWasOn)
			{
				if (fxVeh != 0)
				{
					for (int side = 0; side < 4; ++side)
						Game::SetVehicleNeonEnabled(fxVeh, side, false);
				}
				g_neonWasOn = false;
			}
			if (gp.InvisibleVehicle)
			{
				if (fxVeh != 0)
					Game::SetEntityVisible(fxVeh, false);
				g_invisVehWasOn = true;
			}
			else if (g_invisVehWasOn)
			{
				if (fxVeh != 0)
					Game::SetEntityVisible(fxVeh, true);
				g_invisVehWasOn = false;
			}
		if (gp.DriftMode)
			{
				if (fxVeh != 0)
					Game::SetVehicleReduceGrip(fxVeh, true);
				g_driftWasOn = true;
			}
			else if (g_driftWasOn)
			{
				if (fxVeh != 0)
					Game::SetVehicleReduceGrip(fxVeh, false);
				g_driftWasOn = false;
			}
			if (gp.NoVehicleExplosion)
			{
				if (fxVeh != 0)
					Game::SetVehicleExplodesOnHighExplosionDamage(fxVeh, false);
				g_noexplWasOn = true;
			}
			else if (g_noexplWasOn)
			{
				if (fxVeh != 0)
					Game::SetVehicleExplodesOnHighExplosionDamage(fxVeh, true);
				g_noexplWasOn = false;
			}
		}

		// ---- freeze time (row 265) ----
		// SET_CLOCK_TIME is a one-shot set; "frozen" simply re-asserts it
		// every frame, and switching off lets the clock tick again.
		if (gp.FreezeTime)
			Game::SetClockTime(gp.TimeOfDay, 0, 0);

		// ---- weather (row 265) ----
		// SET_WEATHER_TYPE_NOW_PERSIST holds the type against the game's own
		// progression; back on "auto" the override is cleared exactly once.
		if (gp.Weather != 0)
		{
			Game::SetWeatherTypeNowPersist(WeatherNativeName(gp.Weather));
			g_weatherWasOn = true;
		}
		else if (g_weatherWasOn)
		{
			Game::ClearWeatherTypePersist();
			g_weatherWasOn = false;
		}

		// ---- vehicle damage / defense multipliers, 100% = stock (row 266) ----
		if (gp.VehicleDamage != 100)
		{
			Game::SetPlayerVehicleDamageModifier(player, (float)gp.VehicleDamage / 100.0f);
			g_vdmgWasOn = true;
		}
		else if (g_vdmgWasOn)
		{
			Game::SetPlayerVehicleDamageModifier(player, 1.0f);
			g_vdmgWasOn = false;
		}
		if (gp.IncomingVehicleDamage != 100)
		{
			Game::SetPlayerVehicleDefenseModifier(player, (float)gp.IncomingVehicleDamage / 100.0f);
			g_ivdmgWasOn = true;
		}
		else if (g_ivdmgWasOn)
		{
			Game::SetPlayerVehicleDefenseModifier(player, 1.0f);
			g_ivdmgWasOn = false;
		}

		// ---- zero gravity (row 266) ----
		if (gp.ZeroGravity)
		{
			Game::SetPedGravity(myPed, false);
			g_zerogWasOn = true;
		}
		else if (g_zerogWasOn)
		{
			Game::SetPedGravity(myPed, true);
			g_zerogWasOn = false;
		}

		// ---- hide HUD (row 266) ---- one-frame, self-expiring
		if (gp.HideHud)
			Game::HideHudAndRadarThisFrame();

		// ---- big map (row 266) ----
		if (gp.BigMap)
		{
			Game::SetBigmapActive(true, false);
			g_bigmapWasOn = true;
		}
		else if (g_bigmapWasOn)
		{
			Game::SetBigmapActive(false, false);
			g_bigmapWasOn = false;
		}

		// ---- health regen rate / limit, 100% = stock (row 267) ----
		if (gp.HealthRegen != 100)
		{
			Game::SetPlayerHealthRechargeMultiplier(player, (float)gp.HealthRegen / 100.0f);
			g_hregenWasOn = true;
		}
		else if (g_hregenWasOn)
		{
			Game::SetPlayerHealthRechargeMultiplier(player, 1.0f);
			g_hregenWasOn = false;
		}
		if (gp.HealthRegenCap != 100)
		{
			Game::SetPlayerHealthRechargeMaxPercent(player, (float)gp.HealthRegenCap / 100.0f);
			g_hcapWasOn = true;
		}
		else if (g_hcapWasOn)
		{
			Game::SetPlayerHealthRechargeMaxPercent(player, 1.0f);
			g_hcapWasOn = false;
		}

		// ---- noise level, 100% = stock (row 267) ----
		if (gp.NoiseLevel != 100)
		{
			Game::SetPlayerNoiseMultiplier(player, (float)gp.NoiseLevel / 100.0f);
			g_noiseWasOn = true;
		}
		else if (g_noiseWasOn)
		{
			Game::SetPlayerNoiseMultiplier(player, 1.0f);
			g_noiseWasOn = false;
		}

		// ---- traffic / ped density (row 267) ---- one-frame, self-expiring
		if (gp.TrafficDensity != 100)
			Game::SetVehicleDensityMultiplierThisFrame((float)gp.TrafficDensity / 100.0f);
		if (gp.PedDensity != 100)
			Game::SetPedDensityMultiplierThisFrame((float)gp.PedDensity / 100.0f);
		// ---- parked density (row 268) ---- same self-expiring shape
		if (gp.ParkedDensity != 100)
			Game::SetParkedVehicleDensityMultiplierThisFrame((float)gp.ParkedDensity / 100.0f);

		// ---- slow motion, 100% = stock (row 268) ----
		// SET_TIME_SCALE is re-asserted every frame (scripts do the same);
		// disabling restores the stock scale exactly once.
		if (gp.SlowMotion != 100)
		{
			Game::SetTimeScale((float)gp.SlowMotion / 100.0f);
			g_slomoWasOn = true;
		}
		else if (g_slomoWasOn)
		{
			Game::SetTimeScale(1.0f);
			g_slomoWasOn = false;
		}

		// ---- sneaking noise, 100% = stock (row 268) ----
		if (gp.SneakNoise != 100)
		{
			Game::SetPlayerSneakingNoiseMultiplier(player, (float)gp.SneakNoise / 100.0f);
			g_sneakWasOn = true;
		}
		else if (g_sneakWasOn)
		{
			Game::SetPlayerSneakingNoiseMultiplier(player, 1.0f);
			g_sneakWasOn = false;
		}

		// ---- hide radar (row 268) ----
		if (gp.HideRadar)
		{
			Game::DisplayRadar(false);
			g_noradarWasOn = true;
		}
		else if (g_noradarWasOn)
		{
			Game::DisplayRadar(true);
			g_noradarWasOn = false;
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

		// ---- fly key: hold to move where you look (row 268) ----
		// Speed is km/h and the movement is integrated over the real frame
		// time, so the pace does not depend on the frame rate.  Moves the
		// vehicle when seated (MovableEntity).
		static ULONGLONG s_flyLast = 0;
		if (gp.FlyKey != 0 && !Menu::IsMenuOpen && GameWindowActive()
			&& (GetAsyncKeyState(gp.FlyKey) & 0x8000) != 0)
		{
			const ULONGLONG now = GetTickCount64();
			if (s_flyLast != 0)
			{
				const float dt = (float)(now - s_flyLast) / 1000.0f;
				if (dt > 0.0f && dt < 0.25f)   // skip stalls and the first frame
				{
					const Game::Vec3 rot = Game::GetGameplayCamRot();
					// Camera rotation is pitch (x) / yaw (z) in degrees; this
					// is the standard unit-vector conversion the game's own
					// scripts use.
					const float pitch = rot.x * 3.14159265f / 180.0f;
					const float yaw = rot.z * 3.14159265f / 180.0f;
					const float step = (float)gp.FlySpeed / 3.6f * dt;
					const int mover = MovableEntity(myPed);
					const Game::Vec3 pos = Game::GetEntityCoords(mover);
					Game::SetEntityCoords(mover,
						pos.x + (-sinf(yaw) * cosf(pitch)) * step,
						pos.y + (cosf(yaw) * cosf(pitch)) * step,
						pos.z + sinf(pitch) * step);
				}
			}
			s_flyLast = now;
		}
		else
			s_flyLast = 0;   // a fresh press starts with dt = 0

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
		Game::SetEntityCoords(MovableEntity(myPed), dest.x, dest.y, dest.z);   // row 268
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
		Game::SetEntityCoords(MovableEntity(myPed),   // row 268: the vehicle when seated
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

	ActionResult SetWantedLevel(int level)
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int player = Game::PlayerId();
		Game::SetPlayerWantedLevel(player, level, false);
		Game::SetPlayerWantedLevelNow(player, false);   // applies immediately
		return ActionResult::Ok;
	}

	ActionResult SetTimeOfDay(int hour)
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		Game::SetClockTime(hour, 0, 0);
		return ActionResult::Ok;
	}

	// ---- weather combo backing (row 265) ----------------------------
	// Index 0 is "Auto"; 1..N are types from the game's own documented
	// list (SET_WEATHER_TYPE_NOW).  Labels for the UI, native names for
	// the call - one table, one length.
	namespace
	{
		struct WeatherEntry { const char* label; const char* nativeName; };
		const WeatherEntry kWeather[] = {
			{ "Auto",         "" },
			{ "Clear",        "CLEAR" },
			{ "Extra sunny",  "EXTRASUNNY" },
			{ "Clouds",       "CLOUDS" },
			{ "Overcast",     "OVERCAST" },
			{ "Rain",         "RAIN" },
			{ "Thunder",      "THUNDER" },
			{ "Foggy",        "FOGGY" },
			{ "Smog",         "SMOG" },
			{ "Snow",         "SNOW" },
			{ "Blizzard",     "BLIZZARD" },
			{ "Xmas",         "XMAS" },
		};
	}

	int WeatherCount()
	{
		return (int)(sizeof(kWeather) / sizeof(kWeather[0])) - 1;   // without Auto
	}

	const char* WeatherLabel(int index)
	{
		if (index < 0 || index > WeatherCount())
			index = 0;
		return kWeather[index].label;
	}

	const char* WeatherNativeName(int index)
	{
		if (index < 0 || index > WeatherCount())
			index = 0;
		return kWeather[index].nativeName;
	}

	// ---- model combo backing (row 266) ------------------------------
	// Base-game model names, hashed by the game itself (GET_HASH_KEY) at
	// request time - no constants to get wrong.
	namespace
	{
		struct ModelEntry { const char* label; const char* nativeName; };
		const ModelEntry kSpawnModels[] = {
			{ "Adder",             "adder" },
			{ "Zentorno",          "zentorno" },
			{ "T20",               "t20" },
			{ "Turismo R",         "turismor" },
			{ "Kuruma (armored)",  "kuruma2" },
			{ "Insurgent",         "insurgent" },
			{ "Bati 801",          "bati" },
			{ "Sanchez",           "sanchez" },
			{ "Buzzard",           "buzzard2" },
			{ "Lazer",             "lazer" },
			{ "Rhino",             "rhino" },
			{ "Monster",           "monster" },
		};
		const ModelEntry kPlayerModels[] = {
			{ "Michael",           "player_zero" },
			{ "Franklin",          "player_one" },
			{ "Trevor",            "player_two" },
			{ "Freemode Male",     "mp_m_freemode_01" },
			{ "Freemode Female",   "mp_f_freemode_01" },
			{ "Monkey",            "a_c_chimp" },
		};
	}

	int SpawnModelCount()
	{
		return (int)(sizeof(kSpawnModels) / sizeof(kSpawnModels[0]));
	}

	const char* SpawnModelLabel(int index)
	{
		if (index < 0 || index >= SpawnModelCount())
			index = 0;
		return kSpawnModels[index].label;
	}

	const char* SpawnModelNative(int index)
	{
		if (index < 0 || index >= SpawnModelCount())
			index = 0;
		return kSpawnModels[index].nativeName;
	}

	int PlayerModelCount()
	{
		return (int)(sizeof(kPlayerModels) / sizeof(kPlayerModels[0]));
	}

	const char* PlayerModelLabel(int index)
	{
		if (index < 0 || index >= PlayerModelCount())
			index = 0;
		return kPlayerModels[index].label;
	}

	const char* PlayerModelNative(int index)
	{
		if (index < 0 || index >= PlayerModelCount())
			index = 0;
		return kPlayerModels[index].nativeName;
	}

	// ---- queued actions (row 266) -----------------------------------

	ActionResult SpawnVehicle(int modelIndex)
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		if (modelIndex < 0 || modelIndex >= SpawnModelCount())
			return ActionResult::BadArg;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		// The game hashes the model name itself - nothing to hardcode.
		s_load.kind = PendingKind::Vehicle;
		s_load.hash = Game::GetHashKey(SpawnModelNative(modelIndex));
		s_load.deadline = GetTickCount64() + 5000;
		s_loadStatus = LoadStatus::None;   // a new request clears a stale outcome
		Game::RequestModel(s_load.hash);
		return ActionResult::Ok;
	}

	ActionResult ChangeModel(int modelIndex)
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		if (modelIndex < 0 || modelIndex >= PlayerModelCount())
			return ActionResult::BadArg;
		s_load.kind = PendingKind::Model;
		s_load.hash = Game::GetHashKey(PlayerModelNative(modelIndex));
		s_load.deadline = GetTickCount64() + 5000;
		s_loadStatus = LoadStatus::None;
		Game::RequestModel(s_load.hash);
		return ActionResult::Ok;
	}

	ActionResult EnterClosestVehicle()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		const Game::Vec3 pos = Game::GetEntityCoords(myPed);
		const int veh = Game::GetClosestVehicle(pos.x, pos.y, pos.z, 8.0f);
		if (veh == 0)
			return ActionResult::NoVehicle;
		Game::SetPedIntoVehicle(myPed, veh, -1);   // -1 = driver seat
		return ActionResult::Ok;
	}

	ActionResult DeleteVehicle()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		const int vehicle = Game::GetVehiclePedIsIn(myPed);
		if (vehicle == 0)
			return ActionResult::NoVehicle;
		Game::DeleteEntity(vehicle);
		return ActionResult::Ok;
	}

	// ---- one-shot actions (row 267) ---------------------------------

	ActionResult SetWaypointHere()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		const Game::Vec3 pos = Game::GetEntityCoords(myPed);
		Game::SetNewWaypoint(pos.x, pos.y);
		return ActionResult::Ok;
	}

	ActionResult BringClosestVehicle()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		const Game::Vec3 pos = Game::GetEntityCoords(myPed);
		const Game::Vec3 fwd = Game::GetEntityForwardVector(myPed);
		const int veh = Game::GetClosestVehicle(pos.x, pos.y, pos.z, 30.0f);
		if (veh == 0)
			return ActionResult::NoVehicle;
		Game::SetEntityCoords(veh, pos.x + fwd.x * 4.0f, pos.y + fwd.y * 4.0f, pos.z);
		Game::SetVehicleOnGroundProperly(veh);
		return ActionResult::Ok;
	}

	ActionResult UprightVehicle()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		const int vehicle = Game::GetVehiclePedIsIn(myPed);
		if (vehicle == 0)
			return ActionResult::NoVehicle;
		Game::SetVehicleOnGroundProperly(vehicle);
		return ActionResult::Ok;
	}

	ActionResult ResetPed()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		Game::ClearPedTasksImmediately(myPed);
		return ActionResult::Ok;
	}

	ActionResult Extinguish()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		Game::StopEntityFire(myPed);
		return ActionResult::Ok;
	}

	// ---- one-shot actions (row 268) ---------------------------------

	ActionResult RandomWeather()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		Game::SetRandomWeatherType();
		return ActionResult::Ok;
	}

	ActionResult ExplodeClosestVehicle()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		const Game::Vec3 pos = Game::GetEntityCoords(myPed);
		const int veh = Game::GetClosestVehicle(pos.x, pos.y, pos.z, 30.0f);
		if (veh == 0)
			return ActionResult::NoVehicle;
		Game::ExplodeVehicle(veh, true, false);   // audible, visible
		return ActionResult::Ok;
	}

	ActionResult SetPlate(const char* text)
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		const int vehicle = Game::GetVehiclePedIsIn(myPed);
		if (vehicle == 0)
			return ActionResult::NoVehicle;
		Game::SetVehicleNumberPlateText(vehicle, text);
		return ActionResult::Ok;
	}

	ActionResult MaxUpgrades()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		const int vehicle = Game::GetVehiclePedIsIn(myPed);
		if (vehicle == 0)
			return ActionResult::NoVehicle;
		// Mod kit 0 is the one every documented upgrade flow starts with.
		Game::SetVehicleModKit(vehicle, 0);
		// Indexed slots 0..16 (spoiler .. armour): highest available index.
		for (int modType = 0; modType <= 16; ++modType)
		{
			const int count = Game::GetNumVehicleMods(vehicle, modType);
			if (count > 0)
				Game::SetVehicleMod(vehicle, modType, count - 1, true);   // custom tyres
		}
		// Toggle slots from the documented eVehicleModType enum: turbo (18)
		// and xenon lights (22).
		Game::ToggleVehicleMod(vehicle, 18, true);
		Game::ToggleVehicleMod(vehicle, 22, true);
		return ActionResult::Ok;
	}

	// ---- vehicle colours & styling (row 270) -------------------------
	// The paint table is the game's documented paint index list - the
	// DurtyFree vehicleColors.json the native docs themselves cite.  Index
	// = paint index passed to SET_VEHICLE_COLOURS.
	static const char* kPaintLabels[] =
	{
		"Metallic Black",
		"Metallic Graphite Black",
		"Metallic Black Steal",
		"Metallic Dark Silver",
		"Metallic Silver",
		"Metallic Blue Silver",
		"Metallic Steel Gray",
		"Metallic Shadow Silver",
		"Metallic Stone Silver",
		"Metallic Midnight Silver",
		"Metallic Gun Metal",
		"Metallic Anthracite Grey",
		"Matte Black",
		"Matte Gray",
		"Matte Light Grey",
		"Util Black",
		"Util Black Poly",
		"Util Dark silver",
		"Util Silver",
		"Util Gun Metal",
		"Util Shadow Silver",
		"Worn Black",
		"Worn Graphite",
		"Worn Silver Grey",
		"Worn Silver",
		"Worn Blue Silver",
		"Worn Shadow Silver",
		"Metallic Red",
		"Metallic Torino Red",
		"Metallic Formula Red",
		"Metallic Blaze Red",
		"Metallic Graceful Red",
		"Metallic Garnet Red",
		"Metallic Desert Red",
		"Metallic Cabernet Red",
		"Metallic Candy Red",
		"Metallic Sunrise Orange",
		"Metallic Classic Gold",
		"Metallic Orange",
		"Matte Red",
		"Matte Dark Red",
		"Matte Orange",
		"Matte Yellow",
		"Util Red",
		"Util Bright Red",
		"Util Garnet Red",
		"Worn Red",
		"Worn Golden Red",
		"Worn Dark Red",
		"Metallic Dark Green",
		"Metallic Racing Green",
		"Metallic Sea Green",
		"Metallic Olive Green",
		"Metallic Green",
		"Metallic Gasoline Blue Green",
		"Matte Lime Green",
		"Util Dark Green",
		"Util Green",
		"Worn Dark Green",
		"Worn Green",
		"Worn Sea Wash",
		"Metallic Midnight Blue",
		"Metallic Dark Blue",
		"Metallic Saxony Blue",
		"Metallic Blue",
		"Metallic Mariner Blue",
		"Metallic Harbor Blue",
		"Metallic Diamond Blue",
		"Metallic Surf Blue",
		"Metallic Nautical Blue",
		"Metallic Bright Blue",
		"Metallic Purple Blue",
		"Metallic Spinnaker Blue",
		"Metallic Ultra Blue",
		"Metallic Bright Blue",
		"Util Dark Blue",
		"Util Midnight Blue",
		"Util Blue",
		"Util Sea Foam Blue",
		"Uil Lightning blue",
		"Util Maui Blue Poly",
		"Util Bright Blue",
		"Matte Dark Blue",
		"Matte Blue",
		"Matte Midnight Blue",
		"Worn Dark blue",
		"Worn Blue",
		"Worn Light blue",
		"Metallic Taxi Yellow",
		"Metallic Race Yellow",
		"Metallic Bronze",
		"Metallic Yellow Bird",
		"Metallic Lime",
		"Metallic Champagne",
		"Metallic Pueblo Beige",
		"Metallic Dark Ivory",
		"Metallic Choco Brown",
		"Metallic Golden Brown",
		"Metallic Light Brown",
		"Metallic Straw Beige",
		"Metallic Moss Brown",
		"Metallic Biston Brown",
		"Metallic Beechwood",
		"Metallic Dark Beechwood",
		"Metallic Choco Orange",
		"Metallic Beach Sand",
		"Metallic Sun Bleeched Sand",
		"Metallic Cream",
		"Util Brown",
		"Util Medium Brown",
		"Util Light Brown",
		"Metallic White",
		"Metallic Frost White",
		"Worn Honey Beige",
		"Worn Brown",
		"Worn Dark Brown",
		"Worn straw beige",
		"Brushed Steel",
		"Brushed Black steel",
		"Brushed Aluminium",
		"Chrome",
		"Worn Off White",
		"Util Off White",
		"Worn Orange",
		"Worn Light Orange",
		"Metallic Securicor Green",
		"Worn Taxi Yellow",
		"police car blue",
		"Matte Green",
		"Matte Brown",
		"Worn Orange",
		"Matte White",
		"Worn White",
		"Worn Olive Army Green",
		"Pure White",
		"Hot Pink",
		"Salmon pink",
		"Metallic Vermillion Pink",
		"Orange",
		"Green",
		"Blue",
		"Mettalic Black Blue",
		"Metallic Black Purple",
		"Metallic Black Red",
		"hunter green",
		"Metallic Purple",
		"Metaillic V Dark Blue",
		"MODSHOP BLACK1",
		"Matte Purple",
		"Matte Dark Purple",
		"Metallic Lava Red",
		"Matte Forest Green",
		"Matte Olive Drab",
		"Matte Desert Brown",
		"Matte Desert Tan",
		"Matte Foilage Green",
		"DEFAULT ALLOY COLOR",
		"Epsilon Blue",
		"MP100 GOLD",
		"MP100 GOLD SATIN",
		"MP100 GOLD SPEC",
	};

	// Documented enums from the native docs: wheel types (SET_VEHICLE_WHEEL_TYPE),
	// WindowTints (SET_VEHICLE_WINDOW_TINT), eVehiclePlateIndicies
	// (GET_VEHICLE_NUMBER_PLATE_TEXT_INDEX), eVehicleLockState
	// (SET_VEHICLE_DOORS_LOCKED).
	static const char* kWheelTypeLabels[] =
	{
		"Sport",
		"Muscle",
		"Lowrider",
		"SUV",
		"Offroad",
		"Tuner",
		"Bike Wheels",
		"High End",
		"Benny's Originals",
		"Benny's Bespoke",
		"Racing",
		"Street",
		"Track",
	};
	static const char* kWindowTintLabels[] =
	{
		"None",
		"Pure Black",
		"Dark Smoke",
		"Light Smoke",
		"Stock",
		"Limo",
		"Green",
	};
	static const char* kPlateStyleLabels[] =
	{
		"San Andreas Cursive",
		"San Andreas Black",
		"San Andreas Blue",
		"San Andreas Plain",
		"SA Except",
		"North Yankton",
		"eCola",
		"Las Venturas",
		"Liberty City",
		"LS Car Meet",
		"LS Panic",
		"LS Pounders",
		"Sprunk",
	};
	static const char* kDoorLockLabels[] =
	{
		"None",
		"Unlocked",
		"Locked",
		"Lockout player only",
		"Locked player inside",
		"Locked initially",
		"Force shut doors",
		"Locked but can be damaged",
		"Locked but boot unlocked",
		"Locked no passengers",
		"Cannot enter",
	};

	int PaintCount()
	{
		return (int)(sizeof(kPaintLabels) / sizeof(kPaintLabels[0]));
	}

	const char* PaintLabel(int index)
	{
		if (index < 0 || index >= PaintCount())
			index = 0;
		return kPaintLabels[index];
	}

	int WheelTypeCount()
	{
		return (int)(sizeof(kWheelTypeLabels) / sizeof(kWheelTypeLabels[0]));
	}

	const char* WheelTypeLabel(int index)
	{
		if (index < 0 || index >= WheelTypeCount())
			index = 0;
		return kWheelTypeLabels[index];
	}

	int WindowTintCount()
	{
		return (int)(sizeof(kWindowTintLabels) / sizeof(kWindowTintLabels[0]));
	}

	const char* WindowTintLabel(int index)
	{
		if (index < 0 || index >= WindowTintCount())
			index = 0;
		return kWindowTintLabels[index];
	}

	int PlateStyleCount()
	{
		return (int)(sizeof(kPlateStyleLabels) / sizeof(kPlateStyleLabels[0]));
	}

	const char* PlateStyleLabel(int index)
	{
		if (index < 0 || index >= PlateStyleCount())
			index = 0;
		return kPlateStyleLabels[index];
	}

	int DoorLockCount()
	{
		return (int)(sizeof(kDoorLockLabels) / sizeof(kDoorLockLabels[0]));
	}

	const char* DoorLockLabel(int index)
	{
		if (index < 0 || index >= DoorLockCount())
			index = 0;
		return kDoorLockLabels[index];
	}

	// Shared prelude: the vehicle the player is seated in.
	static ActionResult StyleTarget(int& vehicle)
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		vehicle = Game::GetVehiclePedIsIn(myPed);
		if (vehicle == 0)
			return ActionResult::NoVehicle;
		return ActionResult::Ok;
	}

	ActionResult SetPaintColours(int primary, int secondary)
	{
		int vehicle = 0;
		const ActionResult res = StyleTarget(vehicle);
		if (res != ActionResult::Ok)
			return res;
		Game::SetVehicleColours(vehicle, primary, secondary);
		return ActionResult::Ok;
	}

	ActionResult SetCustomPrimary(int r, int g, int b)
	{
		int vehicle = 0;
		const ActionResult res = StyleTarget(vehicle);
		if (res != ActionResult::Ok)
			return res;
		Game::SetVehicleCustomPrimaryColour(vehicle, r, g, b);
		return ActionResult::Ok;
	}

	ActionResult SetCustomSecondary(int r, int g, int b)
	{
		int vehicle = 0;
		const ActionResult res = StyleTarget(vehicle);
		if (res != ActionResult::Ok)
			return res;
		Game::SetVehicleCustomSecondaryColour(vehicle, r, g, b);
		return ActionResult::Ok;
	}

	ActionResult SetNeonColour(int r, int g, int b)
	{
		int vehicle = 0;
		const ActionResult res = StyleTarget(vehicle);
		if (res != ActionResult::Ok)
			return res;
		Game::SetVehicleNeonColour(vehicle, r, g, b);
		return ActionResult::Ok;
	}

	ActionResult SetTyreSmokeColour(int r, int g, int b)
	{
		int vehicle = 0;
		const ActionResult res = StyleTarget(vehicle);
		if (res != ActionResult::Ok)
			return res;
		Game::SetVehicleTyreSmokeColor(vehicle, r, g, b);
		return ActionResult::Ok;
	}

	ActionResult SetXenonColour(int index)
	{
		int vehicle = 0;
		const ActionResult res = StyleTarget(vehicle);
		if (res != ActionResult::Ok)
			return res;
		Game::SetVehicleXenonLightColorIndex(vehicle, index);
		return ActionResult::Ok;
	}

	ActionResult SetWindowTint(int tint)
	{
		int vehicle = 0;
		const ActionResult res = StyleTarget(vehicle);
		if (res != ActionResult::Ok)
			return res;
		Game::SetVehicleWindowTint(vehicle, tint);
		return ActionResult::Ok;
	}

	ActionResult SetWheelType(int type)
	{
		int vehicle = 0;
		const ActionResult res = StyleTarget(vehicle);
		if (res != ActionResult::Ok)
			return res;
		Game::SetVehicleWheelType(vehicle, type);
		return ActionResult::Ok;
	}

	ActionResult SetPlateStyle(int index)
	{
		int vehicle = 0;
		const ActionResult res = StyleTarget(vehicle);
		if (res != ActionResult::Ok)
			return res;
		Game::SetVehicleNumberPlateTextIndex(vehicle, index);
		return ActionResult::Ok;
	}

	ActionResult SetLivery(int livery)
	{
		int vehicle = 0;
		const ActionResult res = StyleTarget(vehicle);
		if (res != ActionResult::Ok)
			return res;
		const int count = Game::GetVehicleLiveryCount(vehicle);
		if (count > 0 && livery >= count)
			livery = count - 1;
		Game::SetVehicleLivery(vehicle, livery);
		return ActionResult::Ok;
	}

	ActionResult SetDoorLock(int state)
	{
		int vehicle = 0;
		const ActionResult res = StyleTarget(vehicle);
		if (res != ActionResult::Ok)
			return res;
		Game::SetVehicleDoorsLocked(vehicle, state);
		return ActionResult::Ok;
	}

	ActionResult SetDirtLevel(float level)
	{
		int vehicle = 0;
		const ActionResult res = StyleTarget(vehicle);
		if (res != ActionResult::Ok)
			return res;
		Game::SetVehicleDirtLevel(vehicle, level);
		return ActionResult::Ok;
	}

	ActionResult ClearCustomColours()
	{
		int vehicle = 0;
		const ActionResult res = StyleTarget(vehicle);
		if (res != ActionResult::Ok)
			return res;
		Game::ClearVehicleCustomPrimaryColour(vehicle);
		Game::ClearVehicleCustomSecondaryColour(vehicle);
		return ActionResult::Ok;
	}

	int LiveryCount()
	{
		int vehicle = 0;
		if (StyleTarget(vehicle) != ActionResult::Ok)
			return 0;
		return Game::GetVehicleLiveryCount(vehicle);
	}


	ActionResult SetTransparency(int alpha)
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		Game::SetEntityAlpha(myPed, alpha, false);   // skin=false: alpha covers everything
		return ActionResult::Ok;
	}

	ActionResult CleanPed()
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		Game::ClearPedBloodDamage(myPed);
		return ActionResult::Ok;
	}

	// The clear actions erase the world around the player inside the Clear
	// radius setting.  Flags follow the docs' own samples (peds/cops: 1).
	static ActionResult ClearAreaNear(int kind)
	{
		if (!Game::Ready())
			return ActionResult::NoBridge;
		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return ActionResult::NoBridge;
		const Game::Vec3 pos = Game::GetEntityCoords(myPed);
		const float radius = (float)Settings::Current.Gameplay.ClearRadius;
		if (kind == 0)
			Game::ClearAreaOfPeds(pos.x, pos.y, pos.z, radius, 1);
		else if (kind == 1)
			Game::ClearAreaOfCops(pos.x, pos.y, pos.z, radius, 1);
		else
			Game::ClearAreaOfVehicles(pos.x, pos.y, pos.z, radius);
		return ActionResult::Ok;
	}

	ActionResult ClearAreaPeds()     { return ClearAreaNear(0); }
	ActionResult ClearAreaCops()     { return ClearAreaNear(1); }
	ActionResult ClearAreaVehicles() { return ClearAreaNear(2); }
}
