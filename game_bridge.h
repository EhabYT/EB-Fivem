#pragma once

#include <cstdint>
#include <cstddef>

// In-process bridge to the game's native functions.
//
// The overlay DLL already lives inside the host process, so no pipe, socket or
// external loader is involved.  FiveM's scripting component exports
// fx::ScriptEngine::CallNativeHandler as a real DLL export (SCRT_EXPORT in
// code/components/scripting-gta/include/ScriptEngine.h); the export name is
// resolved at runtime against the loaded modules, so nothing here is a
// build-specific address, signature scan or offset.  When the export cannot be
// found - a build that strips or renames it - every gameplay control reports
// "bridge unavailable" instead of pretending to work.
//
// Each call is wrapped in its own SEH guard: one bad native call costs that
// call, never the session.  The typed wrappers below are the only surface the
// ESP/aimbot/feature code may use; their hashes were verified against the
// native database mirror before use (game_bridge.cpp names the source).

namespace Game
{
	struct Vec3
	{
		float x, y, z;
	};

	enum class BridgeState
	{
		Untried,    // not attempted yet
		Searching,  // export not found so far; still retrying
		Ready,      // resolved, self-tested
		Missing,    // given up - not available on this build
	};

	// Lazy resolve + self-test.  Call from the frame tick; it retries on its
	// own schedule until it reaches Ready or Missing.  Never blocks.
	void EnsureReady();

	BridgeState State();
	bool Ready();

	// Short status line for the Gameplay tab (honest state, no capability
	// claims beyond what the self-test proved).
	const char* StateText();

	// World -> screen, 0..1 fractions (multiply by displayW/H).  Returns false
	// when the point is behind the camera or the bridge is not ready.  The
	// display size parameter feeds the approximate (math) projector only.
	bool WorldToScreen(const Vec3& world, float& sx, float& sy,
		float displayW, float displayH);

	// Which projector backs WorldToScreen: "native", "math (approximate)" or
	// "unavailable".  The native variant is game-authoritative; the math
	// variant derives the same mapping from camera position/rotation/fov and
	// is only a fallback.
	const char* ProjectionMode();

	// ------------------------------------------------------------------
	// Typed native wrappers (hashes verified against the native DB mirror)
	// ------------------------------------------------------------------

	// player / ped
	int    PlayerId();
	int    PlayerPedId();
	int    GetPlayerPed(int player);
	bool   GetPlayerName(int player, char* out, size_t outLen);
	bool   IsPlayerDead(int player);
	bool   IsPedAPlayer(int ped);
	bool   IsPedInAnyVehicle(int ped);
	bool   IsPedShooting(int ped);
	int    GetPedMaxHealth(int ped);

	// entity
	Vec3   GetEntityCoords(int entity);
	bool   IsEntityVisible(int entity);
	bool   IsEntityDead(int entity);
	int    GetEntityHealth(int entity);
	int    GetEntityBoneIndexByName(int entity, const char* name);
	Vec3   GetWorldPositionOfEntityBone(int entity, int boneIndex);
	bool   HasEntityClearLosToEntity(int from, int to, int traceType);
	bool   IsEntityOnScreen(int entity);

	// vehicle
	int    GetVehiclePedIsIn(int ped);
	void   SetVehicleForwardSpeed(int vehicle, float speed);
	void   SetVehicleEnginePowerMultiplier(int vehicle, float percent);
	void   SetPedCanBeKnockedOffVehicle(int ped, int state);
	void   SetPedConfigFlag(int ped, int flag, bool value);

	// player state
	void   SetPlayerInvincible(int player, bool toggle);
	void   SetEntityInvincible(int entity, bool toggle);
	void   SetPlayerWeaponDamageModifier(int player, float modifier);
	void   SetSuperJumpThisFrame(int player);
	bool   IsPlayerFreeAiming(int player);
	bool   GetEntityPlayerIsFreeAimingAt(int player, int* entity);

	// camera
	Vec3   GetGameplayCamCoord();
	Vec3   GetGameplayCamRot();
	float  GetGameplayCamFov();
	void   SetGameplayCamRawPitch(float pitch);
	void   SetGameplayCamRawYaw(float yaw);

	// Weapon state (row 263 - hashes verified against alloc8or/gta5-nativedb-data
	// and citizenfx/natives; both lists agree).
	uint64_t GetSelectedPedWeapon(int ped);
	void   SetPedInfiniteAmmo(int ped, bool toggle, uint64_t weaponHash);

	// Player state (row 263).
	void   SetMaxWantedLevel(int maxWantedLevel);
	void   SetPlayerWantedLevel(int player, int level, bool disableNoMission);
	void   SetPoliceIgnorePlayer(int player, bool toggle);
	void   SetRunSprintMultiplierForPlayer(int player, float multiplier);

	// Entity / ped state (row 263).
	void   SetEntityVisible(int entity, bool toggle);
	void   SetPedCanRagdoll(int ped, bool toggle);
	void   SetEntityCoords(int entity, float x, float y, float z);

	// Vehicle (row 263).
	void   SetVehicleFixed(int vehicle);

	// HUD blips (row 263) - the map waypoint is blip sprite 8 (RadarWaypoint);
	// GetFirstBlipInfoId returns 0 when no such blip exists.
	int    GetFirstBlipInfoId(int blipSprite);
	Vec3   GetBlipInfoIdCoord(int blip);

	// Graphics overlays (row 263).
	void   SetNightvision(bool toggle);
	void   SetSeethrough(bool toggle);

	// Weapon state, second batch (row 264).
	void   SetPedInfiniteAmmoClip(int ped, bool toggle);
	void   SetExplosiveAmmoThisFrame(int player);
	void   SetFireAmmoThisFrame(int player);

	// Player state, second batch (row 264).
	void   RestorePlayerStamina(int player, float percentage);
	void   ResurrectPed(int ped);
	void   SetEntityHealth(int entity, int health);   // instigator/weapon pushed as 0
	void   SetPedArmour(int ped, int amount);
	Vec3   GetEntityForwardVector(int entity);

	// Vehicle, second batch (row 264).
	void   SetVehicleTyresCanBurst(int vehicle, bool toggle);
	void   SetVehicleDirtLevel(int vehicle, float dirtLevel);

	// Weapon state, third batch (row 265).
	void   SetExplosiveMeleeThisFrame(int player);
	void   SetPlayerMeleeWeaponDamageModifier(int player, float modifier, bool p2);
	void   SetPlayerWeaponDefenseModifier(int player, float modifier);

	// Player state, third batch (row 265).
	void   SetEveryoneIgnorePlayer(int player, bool toggle);
	void   SetPedDiesInWater(int ped, bool toggle);
	void   SetSwimMultiplierForPlayer(int player, float multiplier);
	void   SetPlayerWantedLevelNow(int player, bool p1);

	// Vehicle, third batch (row 265).
	void   SetVehicleReduceGrip(int vehicle, bool toggle);

	// Clock and weather (row 265).  The weather natives take the type name
	// as a string ("RAIN", "EXTRASUNNY", ...); SET_WEATHER_TYPE_NOW_PERSIST
	// is the one documented to work in networked sessions.
	void   SetClockTime(int hour, int minute, int second);
	void   SetWeatherTypeNowPersist(const char* weatherType);
	void   ClearWeatherTypePersist();

	// Streaming / model loading (row 266).
	uint64_t GetHashKey(const char* str);
	void   RequestModel(uint64_t model);
	bool   HasModelLoaded(uint64_t model);
	void   SetModelAsNoLongerNeeded(uint64_t model);

	// Vehicles, fourth batch (row 266).  CreateVehicle spawns a networked
	// vehicle (isNetwork=TRUE, the documented choice for networked sessions).
	int    CreateVehicle(uint64_t model, float x, float y, float z, float heading);
	void   SetPedIntoVehicle(int ped, int vehicle, int seatIndex);
	void   SetVehicleOnGroundProperly(int vehicle);
	int    GetClosestVehicle(float x, float y, float z, float radius);
	void   DeleteEntity(int entity);
	void   SetVehicleExplodesOnHighExplosionDamage(int vehicle, bool toggle);
	float  GetEntityHeading(int entity);

	// Player / ped, fourth batch (row 266).
	void   SetPlayerModel(int player, uint64_t model);
	void   SetPedDefaultComponentVariation(int ped);
	void   SetPedGravity(int ped, bool toggle);
	void   SetPlayerVehicleDamageModifier(int player, float modifier);
	void   SetPlayerVehicleDefenseModifier(int player, float modifier);

	// HUD (row 266).
	void   HideHudAndRadarThisFrame();
	void   SetBigmapActive(bool toggleBigMap, bool showFullMap);

	// Player / ped, fifth batch (row 267).
	void   SetPlayerHealthRechargeMultiplier(int player, float regenRate);
	void   SetPlayerHealthRechargeMaxPercent(int player, float limit);
	void   SetPlayerNoiseMultiplier(int player, float multiplier);
	void   ClearPedTasksImmediately(int ped);
	void   StopEntityFire(int entity);

	// World density, one-frame effects (row 267).
	void   SetPedDensityMultiplierThisFrame(float multiplier);
	void   SetVehicleDensityMultiplierThisFrame(float multiplier);

	// HUD, fifth batch (row 267).
	void   SetNewWaypoint(float x, float y);

	// World / HUD, fifth batch (row 268).
	void   SetTimeScale(float timeScale);
	void   SetRandomWeatherType();
	void   DisplayRadar(bool toggle);
	void   SetParkedVehicleDensityMultiplierThisFrame(float multiplier);
	void   SetPlayerSneakingNoiseMultiplier(int player, float multiplier);

	// Vehicle, fifth batch (row 268).
	void   ExplodeVehicle(int vehicle, bool isAudible, bool isInvisible);
	void   SetVehicleNumberPlateText(int vehicle, const char* plateText);
	void   SetVehicleModKit(int vehicle, int modKit);
	void   SetVehicleMod(int vehicle, int modType, int modIndex, bool customTires);
	int    GetNumVehicleMods(int vehicle, int modType);
	void   ToggleVehicleMod(int vehicle, int modType, bool toggle);

	// Vehicle colours & styling, seventh batch (row 270).  Paint indexes are
	// the game's documented paint table (the DurtyFree dump the native docs
	// cite); RGB setters take 0..255 components.
	void   SetVehicleColours(int vehicle, int colorPrimary, int colorSecondary);
	void   SetVehicleCustomPrimaryColour(int vehicle, int r, int g, int b);
	void   SetVehicleCustomSecondaryColour(int vehicle, int r, int g, int b);
	void   ClearVehicleCustomPrimaryColour(int vehicle);
	void   ClearVehicleCustomSecondaryColour(int vehicle);
	void   SetVehicleNeonEnabled(int vehicle, int index, bool toggle);
	void   SetVehicleNeonColour(int vehicle, int r, int g, int b);
	void   SetVehicleTyreSmokeColor(int vehicle, int r, int g, int b);
	void   SetVehicleXenonLightColorIndex(int vehicle, int colorIndex);
	void   SetVehicleWindowTint(int vehicle, int tint);
	void   SetVehicleWheelType(int vehicle, int wheelType);
	void   SetVehicleNumberPlateTextIndex(int vehicle, int plateIndex);
	int    GetVehicleLiveryCount(int vehicle);
	void   SetVehicleLivery(int vehicle, int livery);
	void   SetVehicleDoorsLocked(int vehicle, int doorLockStatus);

	// Proofs, entity physics and area control, eighth batch (row 271).
	// SET_ENTITY_PROOFS' eight booleans are the documented names; the eighth
	// (dontResetOnCleanup) is pinned to 1 the way the docs' own script sample
	// uses it.  Water proof is water damage, not drowning (see Never drown).
	void   SetEntityProofs(int entity, bool bulletProof, bool fireProof,
		bool explosionProof, bool collisionProof, bool meleeProof,
		bool steamProof, bool waterProof);
	void   SetPedSuffersCriticalHits(int ped, bool toggle);
	void   SetEntityAlpha(int entity, int alphaLevel, bool skin);
	void   SetEntityCollision(int entity, bool toggle, bool keepPhysics);
	void   FreezeEntityPosition(int entity, bool toggle);
	void   SetPedMoveRateOverride(int ped, float value);
	void   SetPoliceRadarBlips(bool toggle);
	void   SetCreateRandomCops(bool toggle);
	void   SetPedDropsWeaponsWhenDead(int ped, bool toggle);
	void   SetEntityOnlyDamagedByPlayer(int entity, bool toggle);
	void   ClearPedBloodDamage(int ped);
	void   ClearAreaOfPeds(float x, float y, float z, float radius, int flags);
	void   ClearAreaOfCops(float x, float y, float z, float radius, int flags);
	void   ClearAreaOfVehicles(float x, float y, float z, float radius);
}
