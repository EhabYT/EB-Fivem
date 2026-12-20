#pragma once

// Live gameplay features beyond aimbot and ESP:
//
//   triggerbot          - fires at the player the free-aim is actually on
//                         (GET_ENTITY_PLAYER_IS_FREE_AIMING_AT), with a
//                         cooldown and an optional visible-only filter
//   godmode             - player + ped invincibility, re-asserted per frame
//   vehicle invincible  - the current vehicle takes no damage
//   weapon damage       - damage multiplier (100% = stock)
//   infinite ammo       - the selected weapon never runs out (row 263)
//   never wanted        - wanted level held at zero (row 263)
//   police ignore       - the police pretend the player does not exist (row 263)
//   invisibility        - the player ped is not drawn (row 263)
//   no ragdoll          - collisions never ragdoll the ped (row 263)
//   run speed           - sprint speed multiplier, 100% = stock (row 263)
//   speed boost         - hold a key to push the vehicle to a set speed
//   engine power        - engine power multiplier while in a vehicle
//   super jump          - SET_SUPER_JUMP_THIS_FRAME while toggled on
//   seatbelt            - stay in the vehicle through collisions
//   night / thermal     - SET_NIGHTVISION / SET_SEETHROUGH overlays (row 263)
//   repair vehicle      - one-shot SET_VEHICLE_FIXED (row 263)
//   teleport to waypoint - one-shot move to the map waypoint blip (row 263)
//   infinite clip       - the weapon never reloads (row 264)
//   explosive / fire ammo - SET_EXPLOSIVE_AMMO_THIS_FRAME / SET_FIRE_AMMO_THIS_FRAME
//                         re-asserted per frame; both expire on their own
//                         when the switch goes off (row 264)
//   infinite stamina    - RESTORE_PLAYER_STAMINA re-asserted per frame (row 264)
//   auto revive         - RESURRECT_PED + full health when the ped dies (row 264)
//   bulletproof tyres   - SET_VEHICLE_TYRES_CAN_BURST off while in a vehicle (row 264)
//   heal / armor        - one-shot health to max / armour to 100 (row 264)
//   teleport forward    - one-shot 10 m along the facing direction (row 264)
//   clean vehicle       - one-shot SET_VEHICLE_DIRT_LEVEL 0 (row 264)
//   explosive melee     - SET_EXPLOSIVE_MELEE_THIS_FRAME re-asserted (row 265)
//   melee damage        - melee damage multiplier, 100% = stock (row 265)
//   incoming damage     - weapon defense multiplier, 100% = stock (row 265)
//   everyone ignore     - not just the police: nobody reacts (row 265)
//   never drown         - SET_PED_DIES_IN_WATER off, restored on disable (row 265)
//   fast swim           - swim speed multiplier, 100% = stock (row 265)
//   wanted level        - one-shot set 0-5 via SET_PLAYER_WANTED_LEVEL_NOW (row 265)
//   invisible vehicle   - the vehicle you are in is not drawn (row 265)
//   drift mode          - SET_VEHICLE_REDUCE_GRIP, restored on disable (row 265)
//   time of day / freeze - SET_CLOCK_TIME one-shot, re-asserted when frozen (row 265)
//   weather             - SET_WEATHER_TYPE_NOW_PERSIST per frame while set;
//                         CLEAR_WEATHER_TYPE_PERSIST when back to auto (row 265)
//   spawn vehicle       - REQUEST_MODEL -> CREATE_VEHICLE -> SET_PED_INTO_VEHICLE,
//                         completed asynchronously across frames (row 266)
//   change model        - REQUEST_MODEL -> SET_PLAYER_MODEL, same async shape (row 266)
//   enter closest       - one-shot GET_CLOSEST_VEHICLE + SET_PED_INTO_VEHICLE (row 266)
//   delete vehicle      - one-shot DELETE_ENTITY on the vehicle you are in (row 266)
//   no vehicle explosion - SET_VEHICLE_EXPLODES_ON_HIGH_EXPLOSION_DAMAGE off (row 266)
//   zero gravity        - SET_PED_GRAVITY off, restored on disable (row 266)
//   vehicle damage      - vehicle damage multiplier, 100% = stock (row 266)
//   incoming veh damage - vehicle defense multiplier, 100% = stock (row 266)
//   hide HUD            - HIDE_HUD_AND_RADAR_THIS_FRAME re-asserted (row 266)
//   big map             - SET_BIGMAP_ACTIVE, restored on disable (row 266)
//   health regen        - regen rate and regen limit multipliers, 100% = stock (row 267)
//   noise level         - noise multiplier, 100% = stock (row 267)
//   traffic / ped density - SET_*_DENSITY_MULTIPLIER_THIS_FRAME re-asserted (row 267)
//   set waypoint here   - one-shot SET_NEW_WAYPOINT at the player position (row 267)
//   bring closest vehicle - one-shot: nearest vehicle moved in front of you (row 267)
//   upright vehicle     - one-shot SET_VEHICLE_ON_GROUND_PROPERLY (row 267)
//   reset ped           - one-shot CLEAR_PED_TASKS_IMMEDIATELY (row 267)
//   extinguish          - one-shot STOP_ENTITY_FIRE (row 267)
//   fly key             - hold a key to move where you look, on foot or in a
//                         vehicle; speed in km/h, frame-time integrated (row 268)
//   slow motion         - SET_TIME_SCALE re-asserted per frame, 1.0 on disable (row 268)
//   sneaking noise      - sneaking noise multiplier, 100% = stock (row 268)
//   parked density      - SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME (row 268)
//   hide radar          - DISPLAY_RADAR off, restored on disable (row 268)
//   random weather      - one-shot SET_RANDOM_WEATHER_TYPE (row 268)
//   explode closest     - one-shot EXPLODE_VEHICLE on the nearest vehicle (row 268)
//   license plate       - one-shot SET_VEHICLE_NUMBER_PLATE_TEXT (row 268)
//   max upgrades        - one-shot: highest index in every mod slot + turbo
//                         and xenon lights (row 268)
//
// Since row 268 the teleport actions (and the fly key) move the vehicle the
// player is seated in, not just the ped - moving the ped alone leaves the
// vehicle behind.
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

	// One-shot actions behind the tab's buttons (row 263).  They run one
	// native call and answer for themselves - the caller turns the result
	// into activity and toast feedback.
	enum class ActionResult
	{
		Ok,
		NoBridge,     // bridge not connected
		NoVehicle,    // repair: the player is on foot
		NoWaypoint,   // teleport: the map carries no waypoint blip
		BadArg,       // spawn / change: the model index is out of range
	};
	ActionResult RepairVehicle();
	ActionResult TeleportToWaypoint();
	ActionResult Heal();            // row 264
	ActionResult FillArmor();       // row 264
	ActionResult TeleportForward(); // row 264
	ActionResult CleanVehicle();    // row 264
	ActionResult SetWantedLevel(int level);  // row 265
	ActionResult SetTimeOfDay(int hour);     // row 265
	ActionResult SpawnVehicle(int modelIndex);      // row 266 - queues the request
	ActionResult ChangeModel(int modelIndex);       // row 266 - queues the request
	ActionResult EnterClosestVehicle();             // row 266
	ActionResult DeleteVehicle();                   // row 266
	ActionResult SetWaypointHere();                 // row 267
	ActionResult BringClosestVehicle();             // row 267
	ActionResult UprightVehicle();                  // row 267
	ActionResult ResetPed();                        // row 267
	ActionResult Extinguish();                      // row 267
	ActionResult RandomWeather();                   // row 268
	ActionResult ExplodeClosestVehicle();           // row 268
	ActionResult SetPlate(const char* text);        // row 268
	ActionResult MaxUpgrades();                     // row 268

	// Vehicle colours & styling (row 270).  All of these act on the vehicle
	// the player is seated in and return NoVehicle on foot.
	ActionResult SetPaintColours(int primary, int secondary);   // row 270
	ActionResult SetCustomPrimary(int r, int g, int b);         // row 270
	ActionResult SetCustomSecondary(int r, int g, int b);       // row 270
	ActionResult ClearCustomColours();                          // row 270
	ActionResult SetNeonColour(int r, int g, int b);            // row 270
	ActionResult SetTyreSmokeColour(int r, int g, int b);       // row 270
	ActionResult SetXenonColour(int index);                     // row 270
	ActionResult SetWindowTint(int tint);                       // row 270
	ActionResult SetWheelType(int type);                        // row 270
	ActionResult SetPlateStyle(int index);                      // row 270
	ActionResult SetLivery(int livery);                         // row 270
	ActionResult SetDoorLock(int state);                        // row 270
	ActionResult SetDirtLevel(float level);                     // row 270

	// Proofs, entity physics and area control (row 270/271): SetTransparency
	// and CleanPed act on the player ped, the clear actions on the world
	// around the player using the Clear radius setting.
	ActionResult SetTransparency(int alpha);                   // row 271
	ActionResult CleanPed();                                   // row 271
	ActionResult ClearAreaPeds();                              // row 271
	ActionResult ClearAreaCops();                              // row 271
	ActionResult ClearAreaVehicles();                          // row 271

	// Weather combo backing (row 265): index 0 is "Auto" (no override), 1..N
	// are the weather types the game documents.  Label for the UI, native
	// name for the call - one table, one length.
	int          WeatherCount();               // N (without the Auto entry)
	const char*  WeatherLabel(int index);      // 0 = "Auto"
	const char*  WeatherNativeName(int index); // 0 = "" (auto)

	// Model combo backing (row 266): same label/native split as weather.
	int          SpawnModelCount();
	const char*  SpawnModelLabel(int index);
	const char*  SpawnModelNative(int index);
	int          PlayerModelCount();
	const char*  PlayerModelLabel(int index);
	const char*  PlayerModelNative(int index);

	// Styling combo backing (row 270): documented label tables for the
	// cosmetics rows.  Paint labels are the game's paint table (the DurtyFree
	// dump the native docs cite, index = paint index); the others mirror the
	// enums the natives document (eVehicleLockState, WindowTints, wheel types,
	// eVehiclePlateIndicies).
	int          PaintCount();                 // 161 documented paint indexes
	const char*  PaintLabel(int index);        // 0..160
	int          WheelTypeCount();             // 0..12
	const char*  WheelTypeLabel(int index);
	int          WindowTintCount();            // 0..6
	const char*  WindowTintLabel(int index);
	int          PlateStyleCount();            // 0..12 (6+ needs game build b3095+)
	const char*  PlateStyleLabel(int index);
	int          DoorLockCount();              // 0..10 (0 = leave the lock alone)
	const char*  DoorLockLabel(int index);
	int          LiveryCount();                // per vehicle; 0 on foot

	// Async model-load status (row 266).  SpawnVehicle / ChangeModel queue
	// one request; Tick advances it (model loads take several frames).  The
	// caller polls once per frame - the status clears when read.
	enum class LoadStatus
	{
		None,
		Queued,       // request accepted (returned by the button, not the poll)
		Spawned,      // vehicle created and occupied
		ModelChanged, // SET_PLAYER_MODEL completed
		Failed,       // the model did not load before the timeout
	};
	LoadStatus PollLoadStatus();
}
