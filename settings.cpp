#include "settings.h"
#include "assets.h"
#include "config.h"     // UI: row 194 - ValidToggleKey() for the load clamp
#include "activity.h"
#include "toasts.h"

#include "imgui/imgui.h"

#include <Windows.h>
#include <cstdio>
#include <cstdlib>  // std::atoi - the [menus] count clamp (row 261)

namespace Settings
{
	Prefs Current;
	float DpiScale = 1.0f;
	static bool g_saveFailed = false;
	static bool g_firstStart = false;
	// UI: row 195 - true once Load() has run; Save() refuses to write before
	// that (see Save() below for why).
	static bool g_loaded = false;

	std::string IniPath()
	{
		return ResolveAssetPath("settings.ini");
	}

	void Load()
	{
		const std::string path = IniPath();
		// First start on a machine: no ini means compiled defaults, and the
		// file only appears with the first saved change.  Nothing said so -
		// a "why is there no settings.ini?" report had no answer on screen.
		if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES)
		{
			Activity::Push("No settings.ini at " + path
				+ " - compiled defaults in use; the file appears with the first saved change.");
			g_firstStart = true;
		}
		Current.WindowX   = GetPrivateProfileIntA("window", "x", -1, path.c_str());
		Current.WindowY   = GetPrivateProfileIntA("window", "y", -1, path.c_str());
		Current.Tab       = GetPrivateProfileIntA("menu", "tab", 0, path.c_str());
		Current.ToggleKey = GetPrivateProfileIntA("menu", "togglekey", 0x2D, path.c_str());
		Current.Animations = GetPrivateProfileIntA("ui", "anim", 1, path.c_str()) != 0;
		Current.Toasts     = GetPrivateProfileIntA("ui", "toasts", 1, path.c_str()) != 0;
		Current.Hud        = GetPrivateProfileIntA("ui", "hud", 1, path.c_str()) != 0;
		Current.HudCorner  = GetPrivateProfileIntA("ui", "hudcorner", 0, path.c_str());
		Current.ShowWhitespace = GetPrivateProfileIntA("ui", "whitespace", 0, path.c_str()) != 0;
		Current.ResourceTab    = GetPrivateProfileIntA("menu", "resourcetab", 0, path.c_str());
		Current.ScalePercent   = GetPrivateProfileIntA("ui", "scale", 100, path.c_str());

		// [recent] 0..4, newest first; empty slots are simply absent.  A hand-
		// edited ini cannot break anything here: unreadable paths fail at use.
		Current.Recent.clear();
		for (int i = 0; i < 5; ++i)
		{
			char buf[MAX_PATH] = { 0 };
			GetPrivateProfileStringA("recent", std::to_string(i).c_str(), "", buf, MAX_PATH, path.c_str());
			if (buf[0])
				Current.Recent.push_back(buf);
		}
		char resBuf[128] = { 0 };
		GetPrivateProfileStringA("menu", "resource", "", resBuf, sizeof(resBuf), path.c_str());
		Current.ResourceName = resBuf;

		// [menus] - Menus tab run-request counts, keyed by the compiled menu
		// name ("Lynx_10.0=3") - row 261.  The whole section is enumerated, so
		// this side needs no knowledge of the name lists: a new menu simply
		// starts without a key (== 0) and a removed one leaves a harmless
		// leftover.  A hand-edited ini cannot break anything either - values
		// clamp into 0..999999 and unknown names stay unused.
		Current.MenuRuns.clear();
		{
			char sec[2048] = { 0 };
			GetPrivateProfileSectionA("menus", sec, (DWORD)sizeof(sec), path.c_str());
			for (const char* p = sec; *p; p += strlen(p) + 1)
			{
				const std::string entry(p);
				const size_t eq = entry.find('=');
				if (eq == std::string::npos || eq == 0)
					continue;
				int v = std::atoi(entry.c_str() + eq + 1);
				if (v < 0) v = 0;
				if (v > 999999) v = 999999;
				Current.MenuRuns[entry.substr(0, eq)] = v;
			}
		}

		// [gameplay] - Gameplay tab preferences.  The compiled defaults in
		// settings.h double as the load defaults, so the two can never drift;
		// a missing key simply keeps its compiled value.
		{
			GameplayPrefs& g = Current.Gameplay;
			g.Aimbot        = GetPrivateProfileIntA("gameplay", "aimbot", g.Aimbot, path.c_str());
			g.AimMode       = GetPrivateProfileIntA("gameplay", "aimmode", g.AimMode, path.c_str());
			g.AimKey        = GetPrivateProfileIntA("gameplay", "aimkey", g.AimKey, path.c_str());
			g.AimBone       = GetPrivateProfileIntA("gameplay", "aimbone", g.AimBone, path.c_str());
			g.AimFov        = GetPrivateProfileIntA("gameplay", "aimfov", g.AimFov, path.c_str());
			g.AimSmooth     = GetPrivateProfileIntA("gameplay", "aimsmooth", g.AimSmooth, path.c_str());
			g.AimDistance   = GetPrivateProfileIntA("gameplay", "aimdist", g.AimDistance, path.c_str());
			g.AimVisible    = GetPrivateProfileIntA("gameplay", "aimvis", g.AimVisible, path.c_str());
			g.Esp           = GetPrivateProfileIntA("gameplay", "esp", g.Esp, path.c_str());
			g.EspBoxes      = GetPrivateProfileIntA("gameplay", "espboxes", g.EspBoxes, path.c_str());
			g.EspSkeleton   = GetPrivateProfileIntA("gameplay", "espskel", g.EspSkeleton, path.c_str());
			g.EspNames      = GetPrivateProfileIntA("gameplay", "espnames", g.EspNames, path.c_str());
			g.EspHealth     = GetPrivateProfileIntA("gameplay", "esphp", g.EspHealth, path.c_str());
			g.EspDistance   = GetPrivateProfileIntA("gameplay", "espdist", g.EspDistance, path.c_str());
			g.EspVehicles   = GetPrivateProfileIntA("gameplay", "espveh", g.EspVehicles, path.c_str());
			g.EspDistanceMax = GetPrivateProfileIntA("gameplay", "espdistmax", g.EspDistanceMax, path.c_str());
			g.EspOpacity    = GetPrivateProfileIntA("gameplay", "espop", g.EspOpacity, path.c_str());
			g.EspColorVisible = GetPrivateProfileIntA("gameplay", "colvis", g.EspColorVisible, path.c_str());
			g.EspColorHidden  = GetPrivateProfileIntA("gameplay", "colhid", g.EspColorHidden, path.c_str());
			g.Triggerbot    = GetPrivateProfileIntA("gameplay", "trig", g.Triggerbot, path.c_str());
			g.TriggerVisible = GetPrivateProfileIntA("gameplay", "trigvis", g.TriggerVisible, path.c_str());
			g.TriggerDelay  = GetPrivateProfileIntA("gameplay", "trigdelay", g.TriggerDelay, path.c_str());
			g.Godmode       = GetPrivateProfileIntA("gameplay", "god", g.Godmode, path.c_str());
			g.VehicleGod    = GetPrivateProfileIntA("gameplay", "vgod", g.VehicleGod, path.c_str());
			g.WeaponDamage  = GetPrivateProfileIntA("gameplay", "dmg", g.WeaponDamage, path.c_str());
			g.BoostKey      = GetPrivateProfileIntA("gameplay", "boostkey", g.BoostKey, path.c_str());
			g.BoostSpeed    = GetPrivateProfileIntA("gameplay", "boostspeed", g.BoostSpeed, path.c_str());
			g.EnginePower   = GetPrivateProfileIntA("gameplay", "engpow", g.EnginePower, path.c_str());
			g.SuperJump     = GetPrivateProfileIntA("gameplay", "superjump", g.SuperJump, path.c_str());
			g.Seatbelt      = GetPrivateProfileIntA("gameplay", "seatbelt", g.Seatbelt, path.c_str());
			g.Crosshair     = GetPrivateProfileIntA("gameplay", "cross", g.Crosshair, path.c_str());
			g.CrossStyle    = GetPrivateProfileIntA("gameplay", "crossstyle", g.CrossStyle, path.c_str());
			g.CrossSize     = GetPrivateProfileIntA("gameplay", "crosssize", g.CrossSize, path.c_str());
			g.FovCircle     = GetPrivateProfileIntA("gameplay", "fovcircle", g.FovCircle, path.c_str());
			// row 263 - player & weapons
			g.InfiniteAmmo  = GetPrivateProfileIntA("gameplay", "ammo", g.InfiniteAmmo, path.c_str());
			g.NeverWanted   = GetPrivateProfileIntA("gameplay", "nwanted", g.NeverWanted, path.c_str());
			g.PoliceIgnore  = GetPrivateProfileIntA("gameplay", "police", g.PoliceIgnore, path.c_str());
			g.Invisibility  = GetPrivateProfileIntA("gameplay", "invis", g.Invisibility, path.c_str());
			g.NoRagdoll     = GetPrivateProfileIntA("gameplay", "norag", g.NoRagdoll, path.c_str());
			g.RunSpeed      = GetPrivateProfileIntA("gameplay", "runspeed", g.RunSpeed, path.c_str());
			g.NightVision   = GetPrivateProfileIntA("gameplay", "night", g.NightVision, path.c_str());
			g.ThermalVision = GetPrivateProfileIntA("gameplay", "thermal", g.ThermalVision, path.c_str());
			// row 264 - second batch
			g.InfiniteClip    = GetPrivateProfileIntA("gameplay", "clip", g.InfiniteClip, path.c_str());
			g.ExplosiveAmmo   = GetPrivateProfileIntA("gameplay", "expl", g.ExplosiveAmmo, path.c_str());
			g.FireAmmo        = GetPrivateProfileIntA("gameplay", "fire", g.FireAmmo, path.c_str());
			g.InfiniteStamina = GetPrivateProfileIntA("gameplay", "stam", g.InfiniteStamina, path.c_str());
			g.AutoRevive      = GetPrivateProfileIntA("gameplay", "autorev", g.AutoRevive, path.c_str());
			g.BulletproofTires = GetPrivateProfileIntA("gameplay", "bptires", g.BulletproofTires, path.c_str());
			// row 265 - third batch
			g.ExplosiveMelee  = GetPrivateProfileIntA("gameplay", "explmelee", g.ExplosiveMelee, path.c_str());
			g.MeleeDamage     = GetPrivateProfileIntA("gameplay", "mdmg", g.MeleeDamage, path.c_str());
			g.IncomingDamage  = GetPrivateProfileIntA("gameplay", "idmg", g.IncomingDamage, path.c_str());
			g.EveryoneIgnore  = GetPrivateProfileIntA("gameplay", "everyig", g.EveryoneIgnore, path.c_str());
			g.NeverDrown      = GetPrivateProfileIntA("gameplay", "drown", g.NeverDrown, path.c_str());
			g.FastSwim        = GetPrivateProfileIntA("gameplay", "swim", g.FastSwim, path.c_str());
			g.WantedLevel     = GetPrivateProfileIntA("gameplay", "wanted", g.WantedLevel, path.c_str());
			g.InvisibleVehicle = GetPrivateProfileIntA("gameplay", "invisveh", g.InvisibleVehicle, path.c_str());
			g.DriftMode       = GetPrivateProfileIntA("gameplay", "drift", g.DriftMode, path.c_str());
			g.FreezeTime      = GetPrivateProfileIntA("gameplay", "frozen", g.FreezeTime, path.c_str());
			g.TimeOfDay       = GetPrivateProfileIntA("gameplay", "hour", g.TimeOfDay, path.c_str());
			g.Weather         = GetPrivateProfileIntA("gameplay", "weather", g.Weather, path.c_str());
			// row 266 - fourth batch
			g.VehicleDamage        = GetPrivateProfileIntA("gameplay", "vdmg", g.VehicleDamage, path.c_str());
			g.IncomingVehicleDamage = GetPrivateProfileIntA("gameplay", "ivdmg", g.IncomingVehicleDamage, path.c_str());
			g.NoVehicleExplosion   = GetPrivateProfileIntA("gameplay", "noexpl", g.NoVehicleExplosion, path.c_str());
			g.ZeroGravity          = GetPrivateProfileIntA("gameplay", "zerog", g.ZeroGravity, path.c_str());
			g.HideHud              = GetPrivateProfileIntA("gameplay", "hidehud", g.HideHud, path.c_str());
			g.BigMap               = GetPrivateProfileIntA("gameplay", "bigmap", g.BigMap, path.c_str());
			g.SpawnModel           = GetPrivateProfileIntA("gameplay", "spawnm", g.SpawnModel, path.c_str());
			g.ModelPick            = GetPrivateProfileIntA("gameplay", "modelm", g.ModelPick, path.c_str());
			// row 267 - fifth batch
			g.HealthRegen    = GetPrivateProfileIntA("gameplay", "hregen", g.HealthRegen, path.c_str());
			g.HealthRegenCap = GetPrivateProfileIntA("gameplay", "hcap", g.HealthRegenCap, path.c_str());
			g.NoiseLevel     = GetPrivateProfileIntA("gameplay", "noise", g.NoiseLevel, path.c_str());
			g.TrafficDensity = GetPrivateProfileIntA("gameplay", "tdens", g.TrafficDensity, path.c_str());
			g.PedDensity     = GetPrivateProfileIntA("gameplay", "pdens", g.PedDensity, path.c_str());
			// row 268 - sixth batch
			g.SlowMotion     = GetPrivateProfileIntA("gameplay", "slomo", g.SlowMotion, path.c_str());
			g.SneakNoise     = GetPrivateProfileIntA("gameplay", "sneak", g.SneakNoise, path.c_str());
			g.ParkedDensity  = GetPrivateProfileIntA("gameplay", "parkd", g.ParkedDensity, path.c_str());
			g.HideRadar      = GetPrivateProfileIntA("gameplay", "noradar", g.HideRadar, path.c_str());
			g.FlyKey         = GetPrivateProfileIntA("gameplay", "flykey", g.FlyKey, path.c_str());
			g.FlySpeed       = GetPrivateProfileIntA("gameplay", "flyspd", g.FlySpeed, path.c_str());
			// seventh batch (row 270) - vehicle colours & styling
			g.PaintPrimary   = GetPrivateProfileIntA("gameplay", "paint1", g.PaintPrimary, path.c_str());
			g.PaintSecondary = GetPrivateProfileIntA("gameplay", "paint2", g.PaintSecondary, path.c_str());
			g.Cust1R = GetPrivateProfileIntA("gameplay", "c1r", g.Cust1R, path.c_str());
			g.Cust1G = GetPrivateProfileIntA("gameplay", "c1g", g.Cust1G, path.c_str());
			g.Cust1B = GetPrivateProfileIntA("gameplay", "c1b", g.Cust1B, path.c_str());
			g.Cust2R = GetPrivateProfileIntA("gameplay", "c2r", g.Cust2R, path.c_str());
			g.Cust2G = GetPrivateProfileIntA("gameplay", "c2g", g.Cust2G, path.c_str());
			g.Cust2B = GetPrivateProfileIntA("gameplay", "c2b", g.Cust2B, path.c_str());
			g.NeonLights = GetPrivateProfileIntA("gameplay", "neon", g.NeonLights, path.c_str());
			g.NeonR = GetPrivateProfileIntA("gameplay", "nnr", g.NeonR, path.c_str());
			g.NeonG = GetPrivateProfileIntA("gameplay", "nng", g.NeonG, path.c_str());
			g.NeonB = GetPrivateProfileIntA("gameplay", "nnb", g.NeonB, path.c_str());
			g.SmokeR = GetPrivateProfileIntA("gameplay", "smr", g.SmokeR, path.c_str());
			g.SmokeG = GetPrivateProfileIntA("gameplay", "smg", g.SmokeG, path.c_str());
			g.SmokeB = GetPrivateProfileIntA("gameplay", "smb", g.SmokeB, path.c_str());
			g.XenonColour = GetPrivateProfileIntA("gameplay", "xenon", g.XenonColour, path.c_str());
			g.WheelType   = GetPrivateProfileIntA("gameplay", "wheel", g.WheelType, path.c_str());
			g.WindowTint  = GetPrivateProfileIntA("gameplay", "tint", g.WindowTint, path.c_str());
			g.PlateStyle  = GetPrivateProfileIntA("gameplay", "plate", g.PlateStyle, path.c_str());
			g.Livery      = GetPrivateProfileIntA("gameplay", "liv", g.Livery, path.c_str());
			g.DoorLock    = GetPrivateProfileIntA("gameplay", "lock", g.DoorLock, path.c_str());
			g.DirtLevel   = GetPrivateProfileIntA("gameplay", "dirt", g.DirtLevel, path.c_str());
			// eighth batch (row 271) - proofs, entity physics, area control
			g.ProofBullet    = GetPrivateProfileIntA("gameplay", "prbul", g.ProofBullet, path.c_str());
			g.ProofFire      = GetPrivateProfileIntA("gameplay", "prfir", g.ProofFire, path.c_str());
			g.ProofExplosion = GetPrivateProfileIntA("gameplay", "prexp", g.ProofExplosion, path.c_str());
			g.ProofCollision = GetPrivateProfileIntA("gameplay", "prcol", g.ProofCollision, path.c_str());
			g.ProofMelee     = GetPrivateProfileIntA("gameplay", "prmel", g.ProofMelee, path.c_str());
			g.ProofSteam     = GetPrivateProfileIntA("gameplay", "prstm", g.ProofSteam, path.c_str());
			g.ProofWater     = GetPrivateProfileIntA("gameplay", "prwat", g.ProofWater, path.c_str());
			g.NoCrit           = GetPrivateProfileIntA("gameplay", "ncrit", g.NoCrit, path.c_str());
			g.OnlyPlayerDamage = GetPrivateProfileIntA("gameplay", "oplay", g.OnlyPlayerDamage, path.c_str());
			g.Transparency     = GetPrivateProfileIntA("gameplay", "trans", g.Transparency, path.c_str());
			g.NoCollision      = GetPrivateProfileIntA("gameplay", "nocoll", g.NoCollision, path.c_str());
			g.FreezePos        = GetPrivateProfileIntA("gameplay", "frzpos", g.FreezePos, path.c_str());
			g.WalkSpeed        = GetPrivateProfileIntA("gameplay", "wkspd", g.WalkSpeed, path.c_str());
			g.KeepWeapons      = GetPrivateProfileIntA("gameplay", "keepw", g.KeepWeapons, path.c_str());
			g.HideCopBlips     = GetPrivateProfileIntA("gameplay", "hblip", g.HideCopBlips, path.c_str());
			g.NoRandomCops     = GetPrivateProfileIntA("gameplay", "ncop", g.NoRandomCops, path.c_str());
			g.ClearRadius      = GetPrivateProfileIntA("gameplay", "crad", g.ClearRadius, path.c_str());

			// A hand-edited ini must not produce settings the tab cannot
			// represent: clamp every ranged value back to its range and
			// normalise the flags to 0/1.
			if (g.AimMode < 0 || g.AimMode > 1) g.AimMode = 0;
			if (g.AimBone < 0 || g.AimBone > 2) g.AimBone = 0;
			if (g.AimFov < 1 || g.AimFov > 50) g.AimFov = 12;
			if (g.AimSmooth < 1 || g.AimSmooth > 20) g.AimSmooth = 6;
			if (g.AimDistance < 25 || g.AimDistance > 2000) g.AimDistance = 300;
			if (g.EspDistanceMax < 25 || g.EspDistanceMax > 2000) g.EspDistanceMax = 300;
			if (g.EspOpacity < 20 || g.EspOpacity > 100) g.EspOpacity = 100;
			if (g.TriggerDelay < 0 || g.TriggerDelay > 2000) g.TriggerDelay = 120;
			if (g.WeaponDamage < 100 || g.WeaponDamage > 1000) g.WeaponDamage = 100;
			if (g.BoostSpeed < 20 || g.BoostSpeed > 400) g.BoostSpeed = 120;
			if (g.EnginePower < 0 || g.EnginePower > 200) g.EnginePower = 0;
			if (g.CrossStyle < 0 || g.CrossStyle > 1) g.CrossStyle = 0;
			if (g.CrossSize < 2 || g.CrossSize > 24) g.CrossSize = 6;
			// Bindable keys: 0 (off / always) or a real VK.  Mouse buttons are
			// allowed here by design - the aim key and the boost key live
			// naturally on one.
			if (g.AimKey < 0 || g.AimKey > 254) g.AimKey = 0;
			if (g.BoostKey < 0 || g.BoostKey > 254) g.BoostKey = 0;
			g.Aimbot = g.Aimbot ? 1 : 0;
			g.AimVisible = g.AimVisible ? 1 : 0;
			g.Esp = g.Esp ? 1 : 0;
			g.EspBoxes = g.EspBoxes ? 1 : 0;
			g.EspSkeleton = g.EspSkeleton ? 1 : 0;
			g.EspNames = g.EspNames ? 1 : 0;
			g.EspHealth = g.EspHealth ? 1 : 0;
			g.EspDistance = g.EspDistance ? 1 : 0;
			g.EspVehicles = g.EspVehicles ? 1 : 0;
			g.Triggerbot = g.Triggerbot ? 1 : 0;
			g.TriggerVisible = g.TriggerVisible ? 1 : 0;
			g.Godmode = g.Godmode ? 1 : 0;
			g.VehicleGod = g.VehicleGod ? 1 : 0;
			g.SuperJump = g.SuperJump ? 1 : 0;
			g.Seatbelt = g.Seatbelt ? 1 : 0;
			g.Crosshair = g.Crosshair ? 1 : 0;
			g.FovCircle = g.FovCircle ? 1 : 0;
			g.InfiniteAmmo = g.InfiniteAmmo ? 1 : 0;
			g.NeverWanted = g.NeverWanted ? 1 : 0;
			g.PoliceIgnore = g.PoliceIgnore ? 1 : 0;
			g.Invisibility = g.Invisibility ? 1 : 0;
			g.NoRagdoll = g.NoRagdoll ? 1 : 0;
			g.NightVision = g.NightVision ? 1 : 0;
			g.ThermalVision = g.ThermalVision ? 1 : 0;
			if (g.RunSpeed < 100 || g.RunSpeed > 300) g.RunSpeed = 100;
			g.InfiniteClip = g.InfiniteClip ? 1 : 0;
			g.ExplosiveAmmo = g.ExplosiveAmmo ? 1 : 0;
			g.FireAmmo = g.FireAmmo ? 1 : 0;
			g.InfiniteStamina = g.InfiniteStamina ? 1 : 0;
			g.AutoRevive = g.AutoRevive ? 1 : 0;
			g.BulletproofTires = g.BulletproofTires ? 1 : 0;
			g.ExplosiveMelee = g.ExplosiveMelee ? 1 : 0;
			g.EveryoneIgnore = g.EveryoneIgnore ? 1 : 0;
			g.NeverDrown = g.NeverDrown ? 1 : 0;
			g.InvisibleVehicle = g.InvisibleVehicle ? 1 : 0;
			g.DriftMode = g.DriftMode ? 1 : 0;
			g.FreezeTime = g.FreezeTime ? 1 : 0;
			if (g.MeleeDamage < 100 || g.MeleeDamage > 1000) g.MeleeDamage = 100;
			if (g.IncomingDamage < 0 || g.IncomingDamage > 200) g.IncomingDamage = 100;
			if (g.FastSwim < 100 || g.FastSwim > 300) g.FastSwim = 100;
			if (g.WantedLevel < 0 || g.WantedLevel > 5) g.WantedLevel = 0;
			if (g.TimeOfDay < 0 || g.TimeOfDay > 23) g.TimeOfDay = 12;
			if (g.Weather < 0 || g.Weather > 11) g.Weather = 0;
			g.NoVehicleExplosion = g.NoVehicleExplosion ? 1 : 0;
			g.ZeroGravity = g.ZeroGravity ? 1 : 0;
			g.HideHud = g.HideHud ? 1 : 0;
			g.BigMap = g.BigMap ? 1 : 0;
			if (g.VehicleDamage < 100 || g.VehicleDamage > 1000) g.VehicleDamage = 100;
			if (g.IncomingVehicleDamage < 0 || g.IncomingVehicleDamage > 200) g.IncomingVehicleDamage = 100;
			if (g.SpawnModel < 0 || g.SpawnModel > 11) g.SpawnModel = 0;
			if (g.ModelPick < 0 || g.ModelPick > 5) g.ModelPick = 0;
			if (g.HealthRegen < 0 || g.HealthRegen > 200) g.HealthRegen = 100;
			if (g.HealthRegenCap < 0 || g.HealthRegenCap > 100) g.HealthRegenCap = 100;
			if (g.NoiseLevel < 0 || g.NoiseLevel > 200) g.NoiseLevel = 100;
			if (g.TrafficDensity < 0 || g.TrafficDensity > 200) g.TrafficDensity = 100;
			if (g.PedDensity < 0 || g.PedDensity > 200) g.PedDensity = 100;
			if (g.SlowMotion < 0 || g.SlowMotion > 100) g.SlowMotion = 100;
			if (g.SneakNoise < 0 || g.SneakNoise > 200) g.SneakNoise = 100;
			if (g.ParkedDensity < 0 || g.ParkedDensity > 200) g.ParkedDensity = 100;
			g.HideRadar = g.HideRadar ? 1 : 0;
			if (g.FlyKey < 0 || g.FlyKey > 255) g.FlyKey = 0;
			if (g.FlySpeed < 10 || g.FlySpeed > 500) g.FlySpeed = 100;
			if (g.PaintPrimary < 0 || g.PaintPrimary > 160) g.PaintPrimary = 0;
			if (g.PaintSecondary < 0 || g.PaintSecondary > 160) g.PaintSecondary = 0;
			if (g.Cust1R < 0 || g.Cust1R > 255) g.Cust1R = 255;
			if (g.Cust1G < 0 || g.Cust1G > 255) g.Cust1G = 255;
			if (g.Cust1B < 0 || g.Cust1B > 255) g.Cust1B = 255;
			if (g.Cust2R < 0 || g.Cust2R > 255) g.Cust2R = 255;
			if (g.Cust2G < 0 || g.Cust2G > 255) g.Cust2G = 255;
			if (g.Cust2B < 0 || g.Cust2B > 255) g.Cust2B = 255;
			g.NeonLights = g.NeonLights ? 1 : 0;
			if (g.NeonR < 0 || g.NeonR > 255) g.NeonR = 255;
			if (g.NeonG < 0 || g.NeonG > 255) g.NeonG = 255;
			if (g.NeonB < 0 || g.NeonB > 255) g.NeonB = 255;
			if (g.SmokeR < 0 || g.SmokeR > 255) g.SmokeR = 255;
			if (g.SmokeG < 0 || g.SmokeG > 255) g.SmokeG = 255;
			if (g.SmokeB < 0 || g.SmokeB > 255) g.SmokeB = 255;
			if (g.XenonColour < 0 || g.XenonColour > 12) g.XenonColour = 0;
			if (g.WheelType < 0 || g.WheelType > 12) g.WheelType = 0;
			if (g.WindowTint < 0 || g.WindowTint > 6) g.WindowTint = 0;
			if (g.PlateStyle < 0 || g.PlateStyle > 12) g.PlateStyle = 0;
			if (g.Livery < 0 || g.Livery > 99) g.Livery = 0;
			if (g.DoorLock < 0 || g.DoorLock > 10) g.DoorLock = 0;
			if (g.DirtLevel < 0 || g.DirtLevel > 15) g.DirtLevel = 0;
			g.ProofBullet = g.ProofBullet ? 1 : 0;
			g.ProofFire = g.ProofFire ? 1 : 0;
			g.ProofExplosion = g.ProofExplosion ? 1 : 0;
			g.ProofCollision = g.ProofCollision ? 1 : 0;
			g.ProofMelee = g.ProofMelee ? 1 : 0;
			g.ProofSteam = g.ProofSteam ? 1 : 0;
			g.ProofWater = g.ProofWater ? 1 : 0;
			g.NoCrit = g.NoCrit ? 1 : 0;
			g.OnlyPlayerDamage = g.OnlyPlayerDamage ? 1 : 0;
			if (g.Transparency < 0 || g.Transparency > 255) g.Transparency = 255;
			g.NoCollision = g.NoCollision ? 1 : 0;
			g.FreezePos = g.FreezePos ? 1 : 0;
			if (g.WalkSpeed < 10 || g.WalkSpeed > 1000) g.WalkSpeed = 100;
			g.KeepWeapons = g.KeepWeapons ? 1 : 0;
			g.HideCopBlips = g.HideCopBlips ? 1 : 0;
			g.NoRandomCops = g.NoRandomCops ? 1 : 0;
			if (g.ClearRadius < 10 || g.ClearRadius > 500) g.ClearRadius = 100;
		}

		// A hand-edited or truncated ini must not produce a tab or key the menu
		// cannot use; clamp both back to their defaults.
		if (Current.Tab < 0 || Current.Tab > 5)
			Current.Tab = 0;
		// UI: row 194 - the old range check (1..254) still let through VKs that
		// can never fire on any keyboard (mouse buttons, unassigned codes): the
		// toggle stayed dead, the menu could not open, and Config's one-time
		// reset - which needs an open menu - never ran.  A hand-edited ini
		// bricked the overlay with no way back.  Validate with the same
		// predicate Config uses; printable bindings stay allowed here because
		// the present loop guards them while text input is focused (row 164)
		// and Config retires them on first visit (row 142).
		{
			const int vk = Current.ToggleKey;
			const bool printable = (vk >= 'A' && vk <= 'Z')
				|| (vk >= '0' && vk <= '9') || vk == VK_SPACE;
			if (!printable && !Config::ValidToggleKey(vk))
			{
				// UI: row 221 - name the actual failure class, as config.cpp now
				// does: no scancode = no physical key produces the edge; a real
				// key outside both allow-lists (numpad, modifiers) fires while
				// typing.  "can never fire" was only true for the first class.
				const bool dead = MapVirtualKeyA((UINT)vk, MAPVK_VK_TO_VSC) == 0;
				Activity::Push(std::string("Stored toggle key ") + KeyName(vk)
					+ (dead ? " can never fire; reset to INSERT."
						: " flips while typing; reset to INSERT."));
				Current.ToggleKey = 0x2D;
			}
		}
		if (Current.HudCorner < 0 || Current.HudCorner > 3)
			Current.HudCorner = 0;
		if (Current.ResourceTab < 0 || Current.ResourceTab > 3)
			Current.ResourceTab = 0;
		// Below 70% the shell is unreadable, above 200% it no longer fits a 1080p
		// screen; a hand-edited ini falls back to the compiled default.
		if (Current.ScalePercent < 70 || Current.ScalePercent > 200)
			Current.ScalePercent = 100;

		g_loaded = true;   // UI: row 195 - Save() may write from here on
	}

	static bool WriteInt(const char* section, const char* key, int value)
	{
		char buf[16];
		snprintf(buf, sizeof(buf), "%d", value);
		return WritePrivateProfileStringA(section, key, buf, IniPath().c_str()) != 0;
	}

	static bool WriteStr(const char* section, const char* key, const char* value)
	{
		return WritePrivateProfileStringA(section, key, value, IniPath().c_str()) != 0;
	}

	void Save()
	{
		// UI: row 195 - DllMain's DETACH flushes settings unconditionally.  When
		// the hook never attached (non-D3D11 host, bind refused, gave up),
		// Load() never ran and Current still held the compiled defaults -
		// unloading then overwrote a perfectly good settings.ini with them.
		// Refuse to write before Load(): a failed session leaves the file as it
		// found it.
		if (!g_loaded)
			return;
		// A DLL folder without write permission (program files, read-only media)
		// used to fail silently here: every preference looked saved and nothing
		// survived a re-inject.  Report the first failure once, loudly.
		bool ok = true;
		ok = WriteInt("window", "x", Current.WindowX) && ok;
		ok = WriteInt("window", "y", Current.WindowY) && ok;
		ok = WriteInt("menu", "tab", Current.Tab) && ok;
		ok = WriteInt("menu", "togglekey", Current.ToggleKey) && ok;
		ok = WriteInt("ui", "anim", Current.Animations ? 1 : 0) && ok;
		ok = WriteInt("ui", "toasts", Current.Toasts ? 1 : 0) && ok;
		ok = WriteInt("ui", "hud", Current.Hud ? 1 : 0) && ok;
		ok = WriteInt("ui", "hudcorner", Current.HudCorner) && ok;
		ok = WriteInt("ui", "whitespace", Current.ShowWhitespace ? 1 : 0) && ok;
		ok = WriteInt("menu", "resourcetab", Current.ResourceTab) && ok;
		ok = WriteInt("ui", "scale", Current.ScalePercent) && ok;
		{
			const GameplayPrefs& g = Current.Gameplay;
			ok = WriteInt("gameplay", "aimbot", g.Aimbot) && ok;
			ok = WriteInt("gameplay", "aimmode", g.AimMode) && ok;
			ok = WriteInt("gameplay", "aimkey", g.AimKey) && ok;
			ok = WriteInt("gameplay", "aimbone", g.AimBone) && ok;
			ok = WriteInt("gameplay", "aimfov", g.AimFov) && ok;
			ok = WriteInt("gameplay", "aimsmooth", g.AimSmooth) && ok;
			ok = WriteInt("gameplay", "aimdist", g.AimDistance) && ok;
			ok = WriteInt("gameplay", "aimvis", g.AimVisible) && ok;
			ok = WriteInt("gameplay", "esp", g.Esp) && ok;
			ok = WriteInt("gameplay", "espboxes", g.EspBoxes) && ok;
			ok = WriteInt("gameplay", "espskel", g.EspSkeleton) && ok;
			ok = WriteInt("gameplay", "espnames", g.EspNames) && ok;
			ok = WriteInt("gameplay", "esphp", g.EspHealth) && ok;
			ok = WriteInt("gameplay", "espdist", g.EspDistance) && ok;
			ok = WriteInt("gameplay", "espveh", g.EspVehicles) && ok;
			ok = WriteInt("gameplay", "espdistmax", g.EspDistanceMax) && ok;
			ok = WriteInt("gameplay", "espop", g.EspOpacity) && ok;
			ok = WriteInt("gameplay", "colvis", g.EspColorVisible) && ok;
			ok = WriteInt("gameplay", "colhid", g.EspColorHidden) && ok;
			ok = WriteInt("gameplay", "trig", g.Triggerbot) && ok;
			ok = WriteInt("gameplay", "trigvis", g.TriggerVisible) && ok;
			ok = WriteInt("gameplay", "trigdelay", g.TriggerDelay) && ok;
			ok = WriteInt("gameplay", "god", g.Godmode) && ok;
			ok = WriteInt("gameplay", "vgod", g.VehicleGod) && ok;
			ok = WriteInt("gameplay", "dmg", g.WeaponDamage) && ok;
			ok = WriteInt("gameplay", "boostkey", g.BoostKey) && ok;
			ok = WriteInt("gameplay", "boostspeed", g.BoostSpeed) && ok;
			ok = WriteInt("gameplay", "engpow", g.EnginePower) && ok;
			ok = WriteInt("gameplay", "superjump", g.SuperJump) && ok;
			ok = WriteInt("gameplay", "seatbelt", g.Seatbelt) && ok;
			ok = WriteInt("gameplay", "cross", g.Crosshair) && ok;
			ok = WriteInt("gameplay", "crossstyle", g.CrossStyle) && ok;
			ok = WriteInt("gameplay", "crosssize", g.CrossSize) && ok;
			ok = WriteInt("gameplay", "fovcircle", g.FovCircle) && ok;
			// row 263 - player & weapons
			ok = WriteInt("gameplay", "ammo", g.InfiniteAmmo) && ok;
			ok = WriteInt("gameplay", "nwanted", g.NeverWanted) && ok;
			ok = WriteInt("gameplay", "police", g.PoliceIgnore) && ok;
			ok = WriteInt("gameplay", "invis", g.Invisibility) && ok;
			ok = WriteInt("gameplay", "norag", g.NoRagdoll) && ok;
			ok = WriteInt("gameplay", "runspeed", g.RunSpeed) && ok;
			ok = WriteInt("gameplay", "night", g.NightVision) && ok;
			ok = WriteInt("gameplay", "thermal", g.ThermalVision) && ok;
			// row 264 - second batch
			ok = WriteInt("gameplay", "clip", g.InfiniteClip) && ok;
			ok = WriteInt("gameplay", "expl", g.ExplosiveAmmo) && ok;
			ok = WriteInt("gameplay", "fire", g.FireAmmo) && ok;
			ok = WriteInt("gameplay", "stam", g.InfiniteStamina) && ok;
			ok = WriteInt("gameplay", "autorev", g.AutoRevive) && ok;
			ok = WriteInt("gameplay", "bptires", g.BulletproofTires) && ok;
			// row 265 - third batch
			ok = WriteInt("gameplay", "explmelee", g.ExplosiveMelee) && ok;
			ok = WriteInt("gameplay", "mdmg", g.MeleeDamage) && ok;
			ok = WriteInt("gameplay", "idmg", g.IncomingDamage) && ok;
			ok = WriteInt("gameplay", "everyig", g.EveryoneIgnore) && ok;
			ok = WriteInt("gameplay", "drown", g.NeverDrown) && ok;
			ok = WriteInt("gameplay", "swim", g.FastSwim) && ok;
			ok = WriteInt("gameplay", "wanted", g.WantedLevel) && ok;
			ok = WriteInt("gameplay", "invisveh", g.InvisibleVehicle) && ok;
			ok = WriteInt("gameplay", "drift", g.DriftMode) && ok;
			ok = WriteInt("gameplay", "frozen", g.FreezeTime) && ok;
			ok = WriteInt("gameplay", "hour", g.TimeOfDay) && ok;
			ok = WriteInt("gameplay", "weather", g.Weather) && ok;
			// row 266 - fourth batch
			ok = WriteInt("gameplay", "vdmg", g.VehicleDamage) && ok;
			ok = WriteInt("gameplay", "ivdmg", g.IncomingVehicleDamage) && ok;
			ok = WriteInt("gameplay", "noexpl", g.NoVehicleExplosion) && ok;
			ok = WriteInt("gameplay", "zerog", g.ZeroGravity) && ok;
			ok = WriteInt("gameplay", "hidehud", g.HideHud) && ok;
			ok = WriteInt("gameplay", "bigmap", g.BigMap) && ok;
			ok = WriteInt("gameplay", "spawnm", g.SpawnModel) && ok;
			ok = WriteInt("gameplay", "modelm", g.ModelPick) && ok;
			// row 267 - fifth batch
			ok = WriteInt("gameplay", "hregen", g.HealthRegen) && ok;
			ok = WriteInt("gameplay", "hcap", g.HealthRegenCap) && ok;
			ok = WriteInt("gameplay", "noise", g.NoiseLevel) && ok;
			ok = WriteInt("gameplay", "tdens", g.TrafficDensity) && ok;
			ok = WriteInt("gameplay", "pdens", g.PedDensity) && ok;
			// row 268 - sixth batch
			ok = WriteInt("gameplay", "slomo", g.SlowMotion) && ok;
			ok = WriteInt("gameplay", "sneak", g.SneakNoise) && ok;
			ok = WriteInt("gameplay", "parkd", g.ParkedDensity) && ok;
			ok = WriteInt("gameplay", "noradar", g.HideRadar) && ok;
			ok = WriteInt("gameplay", "flykey", g.FlyKey) && ok;
			ok = WriteInt("gameplay", "flyspd", g.FlySpeed) && ok;
			// seventh batch (row 270) - vehicle colours & styling
			ok = WriteInt("gameplay", "paint1", g.PaintPrimary) && ok;
			ok = WriteInt("gameplay", "paint2", g.PaintSecondary) && ok;
			ok = WriteInt("gameplay", "c1r", g.Cust1R) && ok;
			ok = WriteInt("gameplay", "c1g", g.Cust1G) && ok;
			ok = WriteInt("gameplay", "c1b", g.Cust1B) && ok;
			ok = WriteInt("gameplay", "c2r", g.Cust2R) && ok;
			ok = WriteInt("gameplay", "c2g", g.Cust2G) && ok;
			ok = WriteInt("gameplay", "c2b", g.Cust2B) && ok;
			ok = WriteInt("gameplay", "neon", g.NeonLights) && ok;
			ok = WriteInt("gameplay", "nnr", g.NeonR) && ok;
			ok = WriteInt("gameplay", "nng", g.NeonG) && ok;
			ok = WriteInt("gameplay", "nnb", g.NeonB) && ok;
			ok = WriteInt("gameplay", "smr", g.SmokeR) && ok;
			ok = WriteInt("gameplay", "smg", g.SmokeG) && ok;
			ok = WriteInt("gameplay", "smb", g.SmokeB) && ok;
			ok = WriteInt("gameplay", "xenon", g.XenonColour) && ok;
			ok = WriteInt("gameplay", "wheel", g.WheelType) && ok;
			ok = WriteInt("gameplay", "tint", g.WindowTint) && ok;
			ok = WriteInt("gameplay", "plate", g.PlateStyle) && ok;
			ok = WriteInt("gameplay", "liv", g.Livery) && ok;
			ok = WriteInt("gameplay", "lock", g.DoorLock) && ok;
			ok = WriteInt("gameplay", "dirt", g.DirtLevel) && ok;
			// eighth batch (row 271) - proofs, entity physics, area control
			ok = WriteInt("gameplay", "prbul", g.ProofBullet) && ok;
			ok = WriteInt("gameplay", "prfir", g.ProofFire) && ok;
			ok = WriteInt("gameplay", "prexp", g.ProofExplosion) && ok;
			ok = WriteInt("gameplay", "prcol", g.ProofCollision) && ok;
			ok = WriteInt("gameplay", "prmel", g.ProofMelee) && ok;
			ok = WriteInt("gameplay", "prstm", g.ProofSteam) && ok;
			ok = WriteInt("gameplay", "prwat", g.ProofWater) && ok;
			ok = WriteInt("gameplay", "ncrit", g.NoCrit) && ok;
			ok = WriteInt("gameplay", "oplay", g.OnlyPlayerDamage) && ok;
			ok = WriteInt("gameplay", "trans", g.Transparency) && ok;
			ok = WriteInt("gameplay", "nocoll", g.NoCollision) && ok;
			ok = WriteInt("gameplay", "frzpos", g.FreezePos) && ok;
			ok = WriteInt("gameplay", "wkspd", g.WalkSpeed) && ok;
			ok = WriteInt("gameplay", "keepw", g.KeepWeapons) && ok;
			ok = WriteInt("gameplay", "hblip", g.HideCopBlips) && ok;
			ok = WriteInt("gameplay", "ncop", g.NoRandomCops) && ok;
			ok = WriteInt("gameplay", "crad", g.ClearRadius) && ok;
		}
		for (size_t i = 0; i < 5; ++i)
			ok = WriteStr("recent", std::to_string(i).c_str(),
				i < Current.Recent.size() ? Current.Recent[i].c_str() : "") && ok;
		// [menus] - the run-request counts behind the Menus tab order (row 261).
		// Only keys the session knows (loaded from the ini or bumped by a Run
		// click) are written; a missing key reads back as 0 next time.
		for (const auto& kv : Current.MenuRuns)
			ok = WriteInt("menus", kv.first.c_str(), kv.second) && ok;
		ok = WriteStr("menu", "resource", Current.ResourceName.c_str()) && ok;
		if (!ok && !g_saveFailed)
		{
			g_saveFailed = true;
			Activity::Push("Settings could not be written to " + IniPath()
				+ " - is the folder writable?");
			Toasts::Push(Toasts::Warn, "Settings could not be saved - is the DLL folder writable?");
		}
		// UI: row 191 - the flag latched for the whole session: a one-off lock
		// (scanner, sync client) kept the About block reporting "settings not
		// writable" long after the next save had succeeded.  A successful write
		// retires it, named, so the report matches reality again.
		else if (ok && g_saveFailed)
		{
			g_saveFailed = false;
			Activity::Push("Settings writable again - the warning line is gone.");
		}
	}

	bool SaveFailed() { return g_saveFailed; }

	bool ConsumeFirstStartNotice()
	{
		const bool had = g_firstStart;
		g_firstStart = false;
		return had;
	}

	void ApplyScale()
	{
		if (Current.ScalePercent < 70)
			Current.ScalePercent = 70;
		if (Current.ScalePercent > 200)
			Current.ScalePercent = 200;

		// UI: row 255 - updated stale "1.92" / "imgui.cpp:9215" comment to
		// match vendored ImGui 1.93.0 (FontScaleDpi is multiplied at :9328).
		// ImGui 1.93 has a first-class global scale factor: FontScaleMain
		// multiplies style.FontSizeBase, and everything derived from the font size
		// (frame height, item spacing, text, the editor) follows it.  Fonts are
		// re-baked on demand at the new size, so this is one assignment rather than
		// a restyle pass.
		ImGuiStyle& style = ImGui::GetStyle();
		style.FontScaleMain = (float)Current.ScalePercent / 100.0f;
		// Per-monitor DPI: 1.93 multiplies FontScaleMain * FontScaleDpi into every
		// font size (imgui.cpp:9328), and ScaleFactor() folds the same factor into
		// every shell metric and Settings::Px(), so the whole layout follows.
		style.FontScaleDpi = DpiScale;

		// menu.cpp sizes the window from style.WindowMinSize, so that has to follow
		// the scale too - a 200% font inside a fixed 900x540 shell would clip.
		// Recomputed from the compiled base, so repeated calls are idempotent.
		// ApplyStyle() resets it to the 100% base, hence the call order in
		// InitImGui(): ApplyStyle() -> Load() -> ApplyScale().
		style.WindowMinSize = ImVec2(900.0f * ScaleFactor(), 540.0f * ScaleFactor());

		// UI: row 185 - roundings and frame padding are absolute style values,
		// not font-derived: FontScaleMain doubles text and frame heights, but a
		// 6px radius on a doubled frame reads as a bevel and 8x6 padding
		// squeezes 40px text (the same squeeze a 144% DPI host produced at
		// 100% interface scale, since ApplyStyle's bases carry no DPI).  Rescale
		// the ApplyStyle bases with the same factor the rest of the shell uses;
		// recomputed from the compiled constants, so calls stay idempotent and
		// k == 1 reproduces ApplyStyle exactly.
		const float k = ScaleFactor();
		style.WindowRounding   = 10.0f * k;
		style.ChildRounding    = 6.0f * k;
		style.FrameRounding    = 6.0f * k;
		style.PopupRounding    = 8.0f * k;
		style.TabRounding      = 6.0f * k;
		style.ScrollbarRounding = 8.0f * k;
		style.GrabRounding     = 6.0f * k;
		style.FramePadding     = ImVec2(8.0f * k, 6.0f * k);

		// UI: row 186 - WindowPadding, ItemSpacing, IndentSpacing, ScrollbarSize
		// and GrabMinSize keep ImGui's compiled defaults; ApplyStyle never sets
		// them, so the compiled-base rescale above cannot cover them, and at
		// k != 1 they stayed at 100% size - cramped rhythm around doubled text,
		// a hairline scrollbar under a 2x frame.  Scale them by the ratio
		// between the previous and the new factor: no knowledge of the defaults
		// needed, idempotent, and a no-op whenever k does not change.
		float& lastK = StyleMetricK();
		if (k != lastK)
		{
			const float r = k / lastK;
			style.WindowPadding = ImVec2(style.WindowPadding.x * r, style.WindowPadding.y * r);
			style.ItemSpacing   = ImVec2(style.ItemSpacing.x * r, style.ItemSpacing.y * r);
			style.IndentSpacing *= r;
			style.ScrollbarSize *= r;
			style.GrabMinSize   *= r;
			lastK = k;
		}
	}

	void SaveWindowPos(float x, float y)
	{
		Current.WindowX = (int)x;
		Current.WindowY = (int)y;
		// UI: row 205 - used to go through Save(): ~20 WritePrivateProfileStringA
		// calls - each its own open/write/close of the same file - for what is a
		// two-integer update.  The position saver throttles by time OR movement,
		// so a fast drag or an Aero-Snap fling re-wrote the entire ini on nearly
		// every frame.  Write the two keys directly; failure keeps the once-only
		// latch Save() established (row 191 retires it on the next success).
		if (!g_loaded)
			return;
		const bool ok = WriteInt("window", "x", Current.WindowX)
			&& WriteInt("window", "y", Current.WindowY);
		if (!ok && !g_saveFailed)
		{
			g_saveFailed = true;
			Activity::Push("Settings could not be written to " + IniPath()
				+ " - is the folder writable?");
			Toasts::Push(Toasts::Warn, "Settings could not be saved - is the DLL folder writable?");
		}
		// UI: row 255 - retire the save-failure latch when a subsequent
		// SaveWindowPos succeeds, matching Save() (row 191).
		else if (ok && g_saveFailed)
		{
			g_saveFailed = false;
			Activity::Push("Settings writable again - the warning line is gone.");
		}
	}

	const char* KeyName(int vk)
	{
		static char buf[64];
		// UI: row 255 - VK_PAUSE has no single-byte make scancode (MapVirtualKeyA
		// returns 0 or 0x45, which collides with Num Lock), and navigation/numlock
		// keys share scancodes 0x45..0x53 with the numeric keypad unless bit 24
		// (the extended-key flag) is set in GetKeyNameTextA's lParam: without
		// bit 24, default VK_INSERT (0x2D, scan 0x52) displayed as "Num 0" /
		// "0 (ZEHNERTASTATUR)" instead of "Insert" / "EINFG".
		if (vk == VK_PAUSE)
		{
			if (GetKeyNameTextA((LONG)(0x45 << 16), buf, (int)sizeof(buf)) != 0)
				return buf;
			return "PAUSE";
		}
		const UINT scanEx = MapVirtualKeyA((UINT)vk, MAPVK_VK_TO_VSC_EX);
		const UINT scan = scanEx != 0 ? (scanEx & 0xFFu) : MapVirtualKeyA((UINT)vk, MAPVK_VK_TO_VSC);
		const bool extended = ((scanEx & 0xFF00u) == 0xE000u)
			|| vk == VK_INSERT || vk == VK_DELETE || vk == VK_HOME || vk == VK_END
			|| vk == VK_PRIOR || vk == VK_NEXT || vk == VK_NUMLOCK
			|| vk == VK_SNAPSHOT || vk == VK_DIVIDE
			|| vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT
			|| vk == VK_RMENU || vk == VK_RCONTROL || vk == VK_LWIN || vk == VK_RWIN || vk == VK_APPS;
		if (scan != 0)
		{
			const LONG lParam = (LONG)(scan << 16) | (extended ? (1L << 24) : 0L);
			if (GetKeyNameTextA(lParam, buf, (int)sizeof(buf)) != 0)
				return buf;
		}
		snprintf(buf, sizeof(buf), "VK %d", vk);
		return buf;
	}
}
