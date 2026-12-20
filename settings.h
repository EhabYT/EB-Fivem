#pragma once

#include <string>   // std::string in IniPath() below
#include <vector>
#include <map>      // std::map in Prefs: the Menus tab run-request counts

// Persisted interface preferences, stored as <DLL folder>\settings.ini.
// Nothing in here touches the game: it only remembers where the window sat,
// which tab was open and which key toggles the overlay, so a re-inject
// restores the previous session's layout instead of resetting it.

namespace Settings
{
	// Gameplay tab preferences (aimbot, ESP, combat, vehicle & movement,
	// overlay).  Stored as plain integers - 0/1 flags, values, 0xRRGGBB
	// colours - so settings.ini stays the flat key=value file it is; see
	// the [gameplay] section in settings.cpp.  Defaults are compiled here
	// and reused as the ini load defaults.
	struct GameplayPrefs
	{
		// aimbot
		int Aimbot      = 0;
		int AimMode     = 0;     // 0 camera write, 1 mouse movement
		int AimKey      = 0;     // VK to hold; 0 = always active
		int AimBone     = 0;     // 0 head, 1 chest, 2 pelvis
		int AimFov      = 12;    // FOV limit, percent of screen height
		int AimSmooth   = 6;     // 1..20, higher = smoother/slower
		int AimDistance = 300;   // metres
		int AimVisible  = 1;
		// esp
		int Esp         = 0;
		int EspBoxes    = 1;
		int EspSkeleton = 1;
		int EspNames    = 1;
		int EspHealth   = 1;
		int EspDistance = 1;
		int EspVehicles = 1;
		int EspDistanceMax = 300;   // metres
		int EspOpacity  = 100;      // percent
		int EspColorVisible = 0x78DC82;
		int EspColorHidden  = 0xE65A5A;
		// combat
		int Triggerbot  = 0;
		int TriggerVisible = 1;
		int TriggerDelay = 120;     // ms between shots
		int Godmode     = 0;
		int VehicleGod  = 0;
		int WeaponDamage = 100;     // percent (100 = stock)
		// vehicle & movement
		int BoostKey    = 0;        // VK to hold; 0 = feature off
		int BoostSpeed  = 120;      // km/h
		int EnginePower = 0;        // percent added (0 = stock)
		int SuperJump   = 0;
		int Seatbelt    = 0;
		// player & weapons (row 263)
		int InfiniteAmmo  = 0;
		int NeverWanted   = 0;
		int PoliceIgnore  = 0;
		int Invisibility  = 0;
		int NoRagdoll     = 0;
		int RunSpeed      = 100;    // percent, 100..300 (100 = stock)
		int NightVision   = 0;
		int ThermalVision = 0;
		// second batch (row 264)
		int InfiniteClip    = 0;
		int ExplosiveAmmo   = 0;
		int FireAmmo        = 0;
		int InfiniteStamina = 0;
		int AutoRevive      = 0;
		int BulletproofTires = 0;
		// third batch (row 265)
		int ExplosiveMelee  = 0;
		int MeleeDamage     = 100;  // percent, 100..1000 (100 = stock)
		int IncomingDamage  = 100;  // percent, 0..200 (100 = stock)
		int EveryoneIgnore  = 0;
		int NeverDrown      = 0;
		int FastSwim        = 100;  // percent, 100..300 (100 = stock)
		int WantedLevel     = 0;    // 0..5, applied when the slider moves
		int InvisibleVehicle = 0;
		int DriftMode       = 0;
		int FreezeTime      = 0;
		int TimeOfDay       = 12;   // hour, 0..23
		int Weather         = 0;    // 0 = auto, 1..11 = Features::WeatherLabel
		// fourth batch (row 266)
		int VehicleDamage        = 100;  // percent, 100..1000 (100 = stock)
		int IncomingVehicleDamage = 100; // percent, 0..200 (100 = stock)
		int NoVehicleExplosion   = 0;
		int ZeroGravity          = 0;
		int HideHud              = 0;
		int BigMap               = 0;
		int SpawnModel           = 0;    // 0..11 = Features::SpawnModelLabel
		int ModelPick            = 0;    // 0..5  = Features::PlayerModelLabel
		// fifth batch (row 267)
		int HealthRegen   = 100;  // percent, 0..200 (100 = stock)
		int HealthRegenCap = 100; // percent, 0..100 (100 = stock)
		int NoiseLevel    = 100;  // percent, 0..200 (100 = stock)
		int TrafficDensity = 100; // percent, 0..200 (100 = stock)
		int PedDensity    = 100;  // percent, 0..200 (100 = stock)
		// sixth batch (row 268)
		int SlowMotion    = 100;  // percent, 0..100 (100 = stock)
		int SneakNoise    = 100;  // percent, 0..200 (100 = stock)
		int ParkedDensity = 100;  // percent, 0..200 (100 = stock)
		int HideRadar     = 0;
		int FlyKey        = 0;    // VK to hold; 0 = feature off
		int FlySpeed      = 100;  // km/h
		// seventh batch (row 270) - vehicle colours & styling
		int PaintPrimary   = 0;    // 0..160 = Features::PaintLabel (paint index)
		int PaintSecondary = 0;    // 0..160
		int Cust1R = 255, Cust1G = 255, Cust1B = 255;  // custom primary RGB, 0..255
		int Cust2R = 255, Cust2G = 255, Cust2B = 255;  // custom secondary RGB, 0..255
		int NeonLights = 0;                              // all four sides, tick-applied
		int NeonR = 255, NeonG = 255, NeonB = 255;       // neon RGB, 0..255
		int SmokeR = 255, SmokeG = 255, SmokeB = 255;    // tyre smoke RGB, 0..255
		int XenonColour = 0;   // 0..12 xenon paint index (needs xenon upgrades)
		int WheelType   = 0;   // 0..12 = Features::WheelTypeLabel
		int WindowTint  = 0;   // 0..6  = Features::WindowTintLabel
		int PlateStyle  = 0;   // 0..12 = Features::PlateStyleLabel (6+ needs b3095+)
		int Livery      = 0;   // 0..count-1 of the current vehicle
		int DoorLock    = 0;   // 0 = leave alone, 1..10 = eVehicleLockState
		int DirtLevel   = 0;   // 0..15 (0 = clean)
		// eighth batch (row 271) - proofs, entity physics, area control
		int ProofBullet = 0, ProofFire = 0, ProofExplosion = 0;
		int ProofCollision = 0, ProofMelee = 0, ProofSteam = 0, ProofWater = 0;
		int NoCrit           = 0;
		int OnlyPlayerDamage = 0;
		int Transparency     = 255;  // 0..255 (255 = opaque; the game steps by 51)
		int NoCollision      = 0;
		int FreezePos        = 0;
		int WalkSpeed        = 100;  // percent, 10..1000 (100 = stock)
		int KeepWeapons      = 0;
		int HideCopBlips     = 0;
		int NoRandomCops     = 0;
		int ClearRadius      = 100;  // metres, 10..500 (clear-area actions)
		// overlay
		int Crosshair   = 0;
		int CrossStyle  = 0;        // 0 dot, 1 cross
		int CrossSize   = 6;        // px
		int FovCircle   = 1;
	};

	struct Prefs
	{
		int WindowX   = -1;      // -1 => never persisted, let ImGui place it
		int WindowY   = -1;
		int Tab       = 0;
		int ToggleKey = 0x2D;    // VK_INSERT
		bool Animations = true;  // open fade, sliding tab marker, switch easing
		bool Toasts     = true;  // non-blocking notifications (toasts.h)
		bool Hud        = true;  // FPS/frame-time line over the scene, overlay closed
		int  HudCorner  = 0;     // UI: row 148 - plate corner: 0 TL, 1 TR, 2 BL, 3 BR
		bool ShowWhitespace = false;  // editor whitespace dots
		int  ResourceTab    = 0;      // Resources sub-tab: 0 none, 1 browser, 2 triggers, 3 stopper
		int  ScalePercent   = 100;    // interface scale 70..200 (%), applied as style.FontScaleMain
		std::vector<std::string> Recent;  // last used editor files, newest first, cap 5
		std::string ResourceName;         // UI: row 154 - persisted dump-target resource

		// Menus tab run-request counts ([menus] in settings.ini), keyed by the
		// compiled menu name ("Lynx_10.0=3").  Name keys cannot drift when the
		// lists change: a new entry simply starts at no key (== 0), a removed
		// one leaves a harmless leftover.  The counts are what orders the two
		// lists - most requested first, ties keep the compiled order (row 261).
		std::map<std::string, int> MenuRuns;

		// Gameplay tab preferences; declared at namespace scope (above) so the
		// feature code can name the type as Settings::GameplayPrefs.
		GameplayPrefs Gameplay;
	};

	extern Prefs Current;        // defined in settings.cpp

	// Host window contents scale (GetDpiForWindow / 96), set once in InitImGui.
	// 1.0 on DPI-unaware hosts, i.e. the identity everywhere; 1.5/2.0/... on
	// per-monitor-aware ones, where the window is sized in physical pixels and
	// the compiled 900x540 layout would otherwise render small.  Environment-
	// derived, so it is not part of the persisted Prefs.
	extern float DpiScale;

	// UI: row 186 - ratio tracking for the style metrics this project never
	// sets explicitly (WindowPadding, ItemSpacing, IndentSpacing, scrollbar
	// and grab size): ApplyScale scales them by the change ratio, and
	// ApplyStyle() - which restores ImGui's defaults - publishes k = 1 here.
	inline float& StyleMetricK()
	{
		static float k = 1.0f;
		return k;
	}

	void Load();
	void Save();
	void SaveWindowPos(float x, float y);

	// Interface scale as a factor (1.0f == the compiled layout).  Inline because
	// the shell metrics in menu.h multiply their 100% base by it every frame.
	inline float ScaleFactor() { return (float)Current.ScalePercent / 100.0f * DpiScale; }

	// Explicit widget sizes (ImVec2(116, 30) and friends) do NOT follow
	// style.FontScaleMain on their own - only font-derived metrics such as
	// GetFrameHeight() do.  Every hardcoded pixel size in the tabs goes through
	// here so the layout stays proportional across the 70..200 % range; at the
	// compiled default (100 %) this is the identity and nothing moves.
	inline float Px(float v) { return v * ScaleFactor(); }

	// Writes ScalePercent into ImGui's global font scale factor and the window's
	// minimum size; the shell metrics in menu.h follow through ScaleFactor().
	// Clamps to 70..200 itself.  Call after Load() and whenever the value changes.
	void ApplyScale();

	// True once any settings.ini write has failed this session (read-only or
	// missing folder).  The first failure is answered with an activity entry
	// and a warn toast instead of staying silent.
	bool SaveFailed();

	// True once, on the first call after a Load() that found no settings.ini.
	// The toast cannot be pushed from Load() itself - toasts live four
	// seconds and the overlay opens later than that - so the menu consumes
	// this on its first visible frame.
	bool ConsumeFirstStartNotice();

	// Absolute path of the persisted settings.ini; the Config diagnostics
	// line reports it so a report names the file it should attach.
	std::string IniPath();

	// Human-readable name for a virtual key, for the capture button.
	const char* KeyName(int vk);
}
