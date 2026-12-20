#include "game_bridge.h"

#include <Windows.h>
#include <tlhelp32.h>

#include <cstring>
#include <cmath>

// The in-process native bridge.  Read game_bridge.h first - it documents the
// whole approach (runtime export resolution, no offsets, honest degradation).
//
// Native hashes in this file were verified against the name->hash mirror of the
// native database before use.  The call route itself - fx::ScriptEngine::
// CallNativeHandler - is a real DLL export of FiveM's scripting-gta component
// (SCRT_EXPORT in code/components/scripting-gta/include/ScriptEngine.h); its
// argument context is the four-field fx::ScriptContext from the same header,
// which CallCtx below mirrors field for field.
//
// Vector3 returns use the raw RAGE convention: either written into the result
// buffer directly, or produced into a caller-supplied scrVector slot that the
// invoker copies back (SetVectorResults inside CallNativeHandler).  Which of
// the two applies is decided once by the self-test below, empirically, by
// asking for the camera position and rejecting every layout that cannot
// produce a plausible answer.

namespace Game
{
	// ------------------------------------------------------------------
	// fx::ScriptContext mirror (layout copied from ScriptEngine.h)
	// ------------------------------------------------------------------
	struct CallCtx
	{
		void*     argBuf;
		void*     retBuf;
		int       numArgs;
		int       numResults;
		uintptr_t storage[32];   // fx::ScriptContext::MaxArguments * ArgumentSize

		CallCtx()
			: argBuf(storage), retBuf(storage), numArgs(0), numResults(0)
		{
			std::memset(storage, 0, sizeof(storage));
		}

		void PushI(int64_t v)       { storage[numArgs++] = (uintptr_t)v; }
		void PushU(uint64_t v)      { storage[numArgs++] = (uintptr_t)v; }
		void PushP(void* p)         { storage[numArgs++] = (uintptr_t)p; }
		void PushF(float v)
		{
			uint32_t bits = 0;
			std::memcpy(&bits, &v, sizeof(bits));
			storage[numArgs++] = (uintptr_t)bits;
		}

		int32_t  ResultI32() const  { return *(const int32_t*)retBuf; }
		uint64_t ResultU64() const  { return *(const uint64_t*)retBuf; }
		float    ResultF32() const  { return *(const float*)retBuf; }
	};

	// scrVector as the raw layer sees it: each component in its own 8-byte
	// slot (rage::scrVector in rage-scripting-five/include/scrEngine.h).
	struct ScrVec
	{
		float    x; uint32_t pad0;
		float    y; uint32_t pad1;
		float    z; uint32_t pad2;
	};

	// ------------------------------------------------------------------
	// Verified native hashes
	// ------------------------------------------------------------------
	static const uint64_t HASH_PLAYER_ID                        = 0x4F8644AF03D0E0D6ULL;
	static const uint64_t HASH_PLAYER_PED_ID                    = 0xD80958FC74E988A6ULL;
	static const uint64_t HASH_GET_PLAYER_PED                   = 0x43A66C31C68491C0ULL;
	static const uint64_t HASH_GET_PLAYER_NAME                  = 0x6D0DE6A7B5DA71F8ULL;
	static const uint64_t HASH_IS_PLAYER_DEAD                   = 0x424D4687FA1E5652ULL;
	static const uint64_t HASH_GET_ENTITY_COORDS                = 0x3FEF770D40960D5AULL;
	static const uint64_t HASH_IS_ENTITY_VISIBLE                = 0x47D6F43D77935C75ULL;
	static const uint64_t HASH_IS_ENTITY_DEAD                   = 0x5F9532F3B5CC2551ULL;
	static const uint64_t HASH_GET_ENTITY_HEALTH                = 0xEEF059FAD016D209ULL;
	static const uint64_t HASH_GET_PED_MAX_HEALTH               = 0x4700A416E8324EF3ULL;
	static const uint64_t HASH_GET_ENTITY_BONE_INDEX_BY_NAME    = 0xFB71170B7E76ACBAULL;
	static const uint64_t HASH_GET_WORLD_POS_OF_ENTITY_BONE     = 0x44A8FCB8ED227738ULL;
	static const uint64_t HASH_HAS_ENTITY_CLEAR_LOS_TO_ENTITY   = 0xFCDFF7B72D23A1ACULL;
	static const uint64_t HASH_IS_ENTITY_ON_SCREEN              = 0xE659E47AF827484BULL;
	static const uint64_t HASH_IS_PED_A_PLAYER                  = 0x12534C348C6CB68BULL;
	static const uint64_t HASH_IS_PED_IN_ANY_VEHICLE            = 0x997ABD671D25CA0BULL;
	static const uint64_t HASH_IS_PED_SHOOTING                  = 0x34616828CD07F1A1ULL;
	static const uint64_t HASH_GET_VEHICLE_PED_IS_IN            = 0x9A9112A0FE9A4713ULL;
	static const uint64_t HASH_SET_VEHICLE_FORWARD_SPEED        = 0xAB54A438726D25D5ULL;
	static const uint64_t HASH_SET_VEHICLE_ENGINE_POWER_MULT    = 0x93A3996368C94158ULL;
	static const uint64_t HASH_SET_PED_CAN_BE_KNOCKED_OFF_VEH   = 0x7A6535691B477C48ULL;
	static const uint64_t HASH_SET_PED_CONFIG_FLAG              = 0x1913FE4CBF41C463ULL;
	static const uint64_t HASH_SET_PLAYER_INVINCIBLE            = 0x239528EACDC3E7DEULL;
	static const uint64_t HASH_SET_ENTITY_INVINCIBLE            = 0x3882114BDE571AD4ULL;
	static const uint64_t HASH_SET_PLAYER_WEAPON_DMG_MOD        = 0xCE07B9F7817AADA3ULL;
	static const uint64_t HASH_SET_SUPER_JUMP_THIS_FRAME        = 0x57FFF03E423A4C0BULL;
	static const uint64_t HASH_IS_PLAYER_FREE_AIMING            = 0x2E397FD2ECD37C87ULL;
	static const uint64_t HASH_GET_ENTITY_FREE_AIMING_AT        = 0x2975C866E6713290ULL;
	static const uint64_t HASH_GET_GAMEPLAY_CAM_COORD           = 0x14D6F5678D8F1B37ULL;
	static const uint64_t HASH_GET_GAMEPLAY_CAM_ROT             = 0x837765A25378F0BBULL;
	static const uint64_t HASH_GET_GAMEPLAY_CAM_FOV             = 0x65019750A0324133ULL;
	static const uint64_t HASH_SET_GAMEPLAY_CAM_RAW_PITCH       = 0x759E13EBC1C15C5AULL;
	static const uint64_t HASH_SET_GAMEPLAY_CAM_RAW_YAW         = 0x103991D4A307D472ULL;
	static const uint64_t HASH_WORLD3D_TO_SCREEN2D              = 0x34E82F05DF2974F5ULL;

	// Row 263 - gameplay additions.  Every hash verified against
	// alloc8or/gta5-nativedb-data AND citizenfx/natives (both lists agree).
	static const uint64_t HASH_GET_SELECTED_PED_WEAPON         = 0x0A6DB4965674D243ULL;
	static const uint64_t HASH_SET_PED_INFINITE_AMMO           = 0x3EDCB0505123623BULL;
	static const uint64_t HASH_SET_MAX_WANTED_LEVEL            = 0xAA5F02DB48D704B9ULL;
	static const uint64_t HASH_SET_PLAYER_WANTED_LEVEL         = 0x39FF19C64EF7DA5BULL;
	static const uint64_t HASH_SET_POLICE_IGNORE_PLAYER        = 0x32C62AA929C2DA6AULL;
	static const uint64_t HASH_SET_RUN_SPRINT_MULT_FOR_PLAYER  = 0x6DB47AA77FD94E09ULL;
	static const uint64_t HASH_SET_ENTITY_VISIBLE              = 0xEA1C610A04DB6BBBULL;
	static const uint64_t HASH_SET_PED_CAN_RAGDOLL             = 0xB128377056A54E2AULL;
	static const uint64_t HASH_SET_ENTITY_COORDS               = 0x06843DA7060A026BULL;
	static const uint64_t HASH_SET_VEHICLE_FIXED               = 0x115722B1B9C14C1CULL;
	static const uint64_t HASH_GET_FIRST_BLIP_INFO_ID          = 0x1BEDE233E6CD2A1FULL;
	static const uint64_t HASH_GET_BLIP_INFO_ID_COORD          = 0xFA7C7F0AADF25D09ULL;
	static const uint64_t HASH_SET_NIGHTVISION                 = 0x18F621F7A5B1F85DULL;
	static const uint64_t HASH_SET_SEETHROUGH                  = 0x7E08924259E08CE0ULL;

	// Row 264 - second batch.  Same dual-source verification as row 263.
	static const uint64_t HASH_SET_PED_INFINITE_AMMO_CLIP      = 0x183DADC6AA953186ULL;
	static const uint64_t HASH_SET_EXPLOSIVE_AMMO_THIS_FRAME   = 0xA66C71C98D5F2CFBULL;
	static const uint64_t HASH_SET_FIRE_AMMO_THIS_FRAME        = 0x11879CDD803D30F4ULL;
	static const uint64_t HASH_RESTORE_PLAYER_STAMINA          = 0xA352C1B864CAFD33ULL;
	static const uint64_t HASH_RESURRECT_PED                   = 0x71BC8E838B9C6035ULL;
	static const uint64_t HASH_SET_ENTITY_HEALTH               = 0x6B76DC1F3AE6E6A3ULL;
	static const uint64_t HASH_SET_PED_ARMOUR                  = 0xCEA04D83135264CCULL;
	static const uint64_t HASH_GET_ENTITY_FORWARD_VECTOR       = 0x0A794A5A57F8DF91ULL;
	static const uint64_t HASH_SET_VEHICLE_TYRES_CAN_BURST     = 0xEB9DC3C7D8596C46ULL;
	static const uint64_t HASH_SET_VEHICLE_DIRT_LEVEL          = 0x79D3B596FE44EE8BULL;

	// Row 265 - third batch.  Same dual-source verification as before.
	static const uint64_t HASH_SET_EXPLOSIVE_MELEE_THIS_FRAME  = 0xFF1BED81BFDC0FE0ULL;
	static const uint64_t HASH_SET_PLAYER_MELEE_WPN_DMG_MOD    = 0x4A3DC7ECCC321032ULL;
	static const uint64_t HASH_SET_PLAYER_WEAPON_DEFENSE_MOD   = 0x2D83BC011CA14A3CULL;
	static const uint64_t HASH_SET_EVERYONE_IGNORE_PLAYER      = 0x8EEDA153AD141BA4ULL;
	static const uint64_t HASH_SET_PED_DIES_IN_WATER           = 0x56CEF0AC79073BDEULL;
	static const uint64_t HASH_SET_SWIM_MULT_FOR_PLAYER        = 0xA91C6F0FF7D16A13ULL;
	static const uint64_t HASH_SET_PLAYER_WANTED_LEVEL_NOW     = 0xE0A7D1E497FFCD6FULL;
	static const uint64_t HASH_SET_VEHICLE_REDUCE_GRIP         = 0x222FF6A823D122E2ULL;
	static const uint64_t HASH_SET_CLOCK_TIME                  = 0x47C3B5848C3E45D8ULL;
	static const uint64_t HASH_SET_WEATHER_TYPE_NOW_PERSIST    = 0xED712CA327900C8AULL;
	static const uint64_t HASH_CLEAR_WEATHER_TYPE_PERSIST      = 0xCCC39339BEF76CF5ULL;

	// Row 266 - fourth batch.  Same dual-source verification as before.
	static const uint64_t HASH_GET_HASH_KEY                   = 0xD24D37CC275948CCULL;
	static const uint64_t HASH_REQUEST_MODEL                  = 0x963D27A58DF860ACULL;
	static const uint64_t HASH_HAS_MODEL_LOADED               = 0x98A4EB5D89A0C952ULL;
	static const uint64_t HASH_SET_MODEL_AS_NO_LONGER_NEEDED  = 0xE532F5D78798DAABULL;
	static const uint64_t HASH_CREATE_VEHICLE                 = 0xAF35D0D2583051B0ULL;
	static const uint64_t HASH_SET_PED_INTO_VEHICLE           = 0xF75B0D629E1C063DULL;
	static const uint64_t HASH_SET_VEHICLE_ON_GROUND_PROPERLY = 0x49733E92263139D1ULL;
	static const uint64_t HASH_GET_CLOSEST_VEHICLE            = 0xF73EB622C4F1689BULL;
	static const uint64_t HASH_DELETE_ENTITY                  = 0xAE3CBE5BF394C9C9ULL;
	static const uint64_t HASH_SET_VEH_EXPLODES_HIGH_EXPL     = 0x71B0892EC081D60AULL;
	static const uint64_t HASH_GET_ENTITY_HEADING             = 0xE83D4F9BA2A38914ULL;
	static const uint64_t HASH_SET_PLAYER_MODEL               = 0x00A1CADD00108836ULL;
	static const uint64_t HASH_SET_PED_DEFAULT_COMPONENT_VAR  = 0x45EEE61580806D63ULL;
	static const uint64_t HASH_SET_PED_GRAVITY                = 0x9FF447B6B6AD960AULL;
	static const uint64_t HASH_SET_PLAYER_VEH_DMG_MOD         = 0xA50E117CDDF82F0CULL;
	static const uint64_t HASH_SET_PLAYER_VEH_DEFENSE_MOD     = 0x4C60E6EFDAFF2462ULL;
	static const uint64_t HASH_HIDE_HUD_AND_RADAR_THIS_FRAME  = 0x719FF505F097FD20ULL;
	static const uint64_t HASH_SET_BIGMAP_ACTIVE              = 0x231C8F89D0539D8FULL;

	// Row 267 - fifth batch.  Same dual-source verification as before.
	// (MAX_PERCENT is SetPlayerHealthRechargeLimit in the CFX docs - same
	// hash in both databases.)
	static const uint64_t HASH_SET_PLAYER_HEALTH_RECHARGE_MUL = 0x5DB660B38DD98A31ULL;
	static const uint64_t HASH_SET_PLAYER_HEALTH_RECHARGE_MAX = 0xC388A0F065F5BC34ULL;
	static const uint64_t HASH_SET_PLAYER_NOISE_MULTIPLIER    = 0xDB89EF50FF25FCE9ULL;
	static const uint64_t HASH_CLEAR_PED_TASKS_IMMEDIATELY    = 0xAAA34F8A7CB32098ULL;
	static const uint64_t HASH_STOP_ENTITY_FIRE               = 0x7F0DD2EBBB651AFFULL;
	static const uint64_t HASH_SET_PED_DENSITY_MULT_THIS_FRAME = 0x95E3D6257B166CF2ULL;
	static const uint64_t HASH_SET_VEH_DENSITY_MULT_THIS_FRAME = 0x245A6883D966D537ULL;
	static const uint64_t HASH_SET_NEW_WAYPOINT               = 0xFE43368D2AA4F2FCULL;

	// Row 268 - sixth batch.  Same dual-source verification as before.
	static const uint64_t HASH_SET_TIME_SCALE                 = 0x1D408577D440E81EULL;
	static const uint64_t HASH_SET_RANDOM_WEATHER_TYPE        = 0x8B05F884CF7E8020ULL;
	static const uint64_t HASH_DISPLAY_RADAR                  = 0xA0EBB943C300E693ULL;
	static const uint64_t HASH_SET_PARKED_VEH_DENSITY_MULT    = 0xEAE6DCC7EEE3DB1DULL;
	static const uint64_t HASH_SET_PLAYER_SNEAK_NOISE_MULT    = 0xB2C1A29588A9F47CULL;
	static const uint64_t HASH_EXPLODE_VEHICLE                = 0xBA71116ADF5B514CULL;
	static const uint64_t HASH_SET_VEHICLE_NUMBER_PLATE_TEXT  = 0x95A88F0B409CDA47ULL;
	static const uint64_t HASH_SET_VEHICLE_MOD_KIT            = 0x1F2AA07F00B3217AULL;
	static const uint64_t HASH_SET_VEHICLE_MOD                = 0x6AF0636DDEDCB6DDULL;
	static const uint64_t HASH_GET_NUM_VEHICLE_MODS           = 0xE38E9162A2500646ULL;
	static const uint64_t HASH_TOGGLE_VEHICLE_MOD             = 0x2A1F4F37F95BAD08ULL;
	static const uint64_t HASH_SET_VEHICLE_COLOURS            = 0x4F1D4BE3A7F24601ULL;
	static const uint64_t HASH_SET_VEHICLE_CUSTOM_PRIMARY     = 0x7141766F91D15BEAULL;
	static const uint64_t HASH_SET_VEHICLE_CUSTOM_SECONDARY   = 0x36CED73BFED89754ULL;
	static const uint64_t HASH_CLEAR_VEHICLE_CUSTOM_PRIMARY   = 0x55E1D2758F34E437ULL;
	static const uint64_t HASH_CLEAR_VEHICLE_CUSTOM_SECONDARY = 0x5FFBDEEC3E8E2009ULL;
	static const uint64_t HASH_SET_VEHICLE_NEON_ENABLED       = 0x2AA720E4287BF269ULL;
	static const uint64_t HASH_SET_VEHICLE_NEON_COLOUR        = 0x8E0A582209A62695ULL;
	static const uint64_t HASH_SET_VEHICLE_TYRE_SMOKE_COLOR   = 0xB5BA80F839791C0FULL;
	static const uint64_t HASH_SET_VEHICLE_XENON_COLOR_INDEX  = 0xE41033B25D003A07ULL;
	static const uint64_t HASH_SET_VEHICLE_WINDOW_TINT        = 0x57C51E6BAD752696ULL;
	static const uint64_t HASH_SET_VEHICLE_WHEEL_TYPE         = 0x487EB21CC7295BA1ULL;
	static const uint64_t HASH_SET_VEHICLE_PLATE_TEXT_INDEX   = 0x9088EB5A43FFB0A1ULL;
	static const uint64_t HASH_GET_VEHICLE_LIVERY_COUNT       = 0x87B63E25A529D526ULL;
	static const uint64_t HASH_SET_VEHICLE_LIVERY             = 0x60BF608F1B8CD1B6ULL;
	static const uint64_t HASH_SET_VEHICLE_DOORS_LOCKED       = 0xB664292EAECF7FA6ULL;
	static const uint64_t HASH_SET_ENTITY_PROOFS              = 0xFAEE099C6F890BB8ULL;
	static const uint64_t HASH_SET_PED_SUFFERS_CRITS          = 0xEBD76F2359F190ACULL;
	static const uint64_t HASH_SET_ENTITY_ALPHA               = 0x44A0870B7E92D7C0ULL;
	static const uint64_t HASH_SET_ENTITY_COLLISION           = 0x1A9205C1B9EE827FULL;
	static const uint64_t HASH_FREEZE_ENTITY_POSITION         = 0x428CA6DBD1094446ULL;
	static const uint64_t HASH_SET_PED_MOVE_RATE_OVERRIDE     = 0x085BF80FA50A39D1ULL;
	static const uint64_t HASH_SET_POLICE_RADAR_BLIPS         = 0x43286D561B72B8BFULL;
	static const uint64_t HASH_SET_CREATE_RANDOM_COPS         = 0x102E68B2024D536DULL;
	static const uint64_t HASH_SET_PED_DROPS_WEAPONS_DEAD     = 0x476AE72C1D19D1A8ULL;
	static const uint64_t HASH_SET_ENTITY_ONLY_DMG_PLAYER     = 0x79F020FF9EDC0748ULL;
	static const uint64_t HASH_CLEAR_PED_BLOOD_DAMAGE         = 0x8FE22675A5A45817ULL;
	static const uint64_t HASH_CLEAR_AREA_OF_PEDS             = 0xBE31FD6CE464AC59ULL;
	static const uint64_t HASH_CLEAR_AREA_OF_COPS             = 0x04F8FC8FCF58F88DULL;
	static const uint64_t HASH_CLEAR_AREA_OF_VEHICLES         = 0x01C7B9B38428AEB6ULL;

	// ------------------------------------------------------------------
	// Bridge state
	// ------------------------------------------------------------------
	typedef bool (*CallNativeHandlerFn)(uint64_t, void*);

	static volatile LONG        g_callFn = 0;          // CallNativeHandlerFn stored as LONG_PTR bits
	static BridgeState          g_state = BridgeState::Untried;
	static int                  g_attempts = 0;
	static volatile LONG        g_callFaults = 0;
	static bool                 g_vecPacked = true;    // true = result buffer, false = out-pointer
	static bool                 g_vecOutFirst = false; // out-pointer goes before the other args
	static bool                 g_projectionNative = false;

	static CallNativeHandlerFn GetCall()
	{
		return (CallNativeHandlerFn)(uintptr_t)InterlockedCompareExchange(&g_callFn, 0, 0);
	}

	// ------------------------------------------------------------------
	// SEH-guarded invoke and string copy.  No C++ objects in these frames, so
	// __try stays legal (same rule as hkPresent in main.cpp).
	// ------------------------------------------------------------------
	static bool GuardedInvoke(void* fn, uint64_t hash, void* ctx)
	{
		__try
		{
			return ((CallNativeHandlerFn)fn)(hash, ctx);
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			InterlockedIncrement(&g_callFaults);
			return false;
		}
	}

	static bool GuardedCopyStr(char* dst, size_t dstLen, const char* src)
	{
		__try
		{
			size_t i = 0;
			for (; i + 1 < dstLen && src[i] != '\0'; ++i)
				dst[i] = src[i];
			dst[i] = '\0';
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			InterlockedIncrement(&g_callFaults);
			dst[0] = '\0';
			return false;
		}
	}

	static bool CallRaw(uint64_t hash, CallCtx& c)
	{
		void* fn = (void*)GetCall();
		if (fn == nullptr)
			return false;
		return GuardedInvoke(fn, hash, &c);
	}

	// ------------------------------------------------------------------
	// Export resolution.  fx::ScriptEngine::CallNativeHandler is exported from
	// whichever module compiled scripting-gta; the decorated name is stable
	// for the signature, and the prefix scan below also catches mangling
	// variants this file did not enumerate.
	// ------------------------------------------------------------------
	static const char kExportPrefix[] = "?CallNativeHandler@ScriptEngine@fx@@";

	static const char* const kExportNames[] = {
		"?CallNativeHandler@ScriptEngine@fx@@SA_N_KAEAVScriptContext@2@@Z",
		"?CallNativeHandler@ScriptEngine@fx@@SA_N_KAEAVScriptContext@fx@@@Z",
		"?CallNativeHandler@ScriptEngine@fx@@SA_N_KAEAVScriptContext@@@Z",
	};

	static void* ScanExportPrefix(HMODULE mod)
	{
		// Walk the PE export table of a module already mapped in this process.
		const uint8_t* base = (const uint8_t*)mod;
		__try
		{
			const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)base;
			if (dos->e_magic != IMAGE_DOS_SIGNATURE)
				return nullptr;
			const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
			if (nt->Signature != IMAGE_NT_SIGNATURE)
				return nullptr;
			const IMAGE_DATA_DIRECTORY& dir =
				nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
			if (dir.VirtualAddress == 0)
				return nullptr;
			const IMAGE_EXPORT_DIRECTORY* exp =
				(const IMAGE_EXPORT_DIRECTORY*)(base + dir.VirtualAddress);
			const DWORD* names = (const DWORD*)(base + exp->AddressOfNames);
			const WORD*  ords  = (const WORD*)(base + exp->AddressOfNameOrdinals);
			const DWORD* funcs = (const DWORD*)(base + exp->AddressOfFunctions);
			const size_t prefixLen = sizeof(kExportPrefix) - 1;
			for (DWORD i = 0; i < exp->NumberOfNames; ++i)
			{
				const char* name = (const char*)(base + names[i]);
				// The scan stays inside the export directory's name strings;
				// a malformed image faults into the guard below.
				size_t j = 0;
				while (j < prefixLen && name[j] == kExportPrefix[j])
					++j;
				if (j != prefixLen)
					continue;
				const DWORD rva = funcs[ords[i]];
				return (void*)(base + rva);
			}
			return nullptr;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return nullptr;
		}
	}

	static void* FindInModule(HMODULE mod)
	{
		if (mod == nullptr)
			return nullptr;
		for (size_t i = 0; i < sizeof(kExportNames) / sizeof(kExportNames[0]); ++i)
		{
			void* p = (void*)GetProcAddress(mod, kExportNames[i]);
			if (p != nullptr)
				return p;
		}
		return ScanExportPrefix(mod);
	}

	static bool TryResolve()
	{
		// Every loaded module first: which DLL hosts the export depends on how
		// the client was assembled, and this stays correct across that.
		HANDLE snap = CreateToolhelp32Snapshot(
			TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
		if (snap != INVALID_HANDLE_VALUE)
		{
			MODULEENTRY32 me;
			me.dwSize = sizeof(me);
			if (Module32First(snap, &me))
			{
				do
				{
					void* p = FindInModule(me.hModule);
					if (p != nullptr)
					{
						InterlockedExchange(&g_callFn, (LONG)(uintptr_t)p);
						CloseHandle(snap);
						return true;
					}
				} while (Module32Next(snap, &me));
			}
			CloseHandle(snap);
		}
		// Snapshot can fail under some injectors; try the likely hosts by name.
		static const char* const kHosts[] = {
			"scripting-gta.dll", "citizen-scripting-core.dll",
			"citizen-scripting-lua.dll", "citicore.dll",
		};
		for (size_t i = 0; i < sizeof(kHosts) / sizeof(kHosts[0]); ++i)
		{
			void* p = FindInModule(GetModuleHandleA(kHosts[i]));
			if (p != nullptr)
			{
				InterlockedExchange(&g_callFn, (LONG)(uintptr_t)p);
				return true;
			}
		}
		return false;
	}

	// ------------------------------------------------------------------
	// Self-test helpers
	// ------------------------------------------------------------------
	static bool PlausibleVec(float x, float y, float z)
	{
		// Reject NaN, absurd extents and the exact-zero axes a layout misread
		// produces (reading the padded slot layout as packed, or the reverse,
		// forces one axis to zero; a real camera position essentially never
		// has y == 0 or z == 0 exactly).
		return x == x && y == y && z == z
			&& x > -40000.0f && x < 40000.0f
			&& y > -40000.0f && y < 40000.0f
			&& z > -20000.0f && z < 20000.0f
			&& y != 0.0f && z != 0.0f;
	}

	static Vec3 ReadPacked(const CallCtx& c)
	{
		const float* f = (const float*)c.retBuf;
		Vec3 v;
		v.x = f[0];
		v.y = f[1];
		v.z = f[2];
		return v;
	}

	static bool TestVecPacked()
	{
		CallCtx c;
		if (!CallRaw(HASH_GET_GAMEPLAY_CAM_COORD, c))
			return false;
		const Vec3 v = ReadPacked(c);
		return PlausibleVec(v.x, v.y, v.z);
	}

	static bool TestVecOut(Vec3* out)
	{
		ScrVec sv;
		std::memset(&sv, 0, sizeof(sv));
		CallCtx c;
		// A zero-argument native: the out pointer is the only argument there
		// is.  The real first-vs-last decision is made with GET_ENTITY_COORDS
		// below.
		c.PushP(&sv);
		if (!CallRaw(HASH_GET_GAMEPLAY_CAM_COORD, c))
			return false;
		Vec3 v;
		v.x = sv.x;
		v.y = sv.y;
		v.z = sv.z;
		if (out != nullptr)
			*out = v;
		return PlausibleVec(v.x, v.y, v.z);
	}

	// Refines the out-pointer position using a native that takes arguments
	// AND returns a vector: GET_ENTITY_COORDS(ped, true).
	static bool TestVecOutPosition(int ped)
	{
		ScrVec sv;
		std::memset(&sv, 0, sizeof(sv));
		{
			CallCtx c;
			c.PushI(ped);
			c.PushI(1);
			c.PushP(&sv);
			if (CallRaw(HASH_GET_ENTITY_COORDS, c))
			{
				const Vec3 v = { sv.x, sv.y, sv.z };
				if (PlausibleVec(v.x, v.y, v.z))
				{
					g_vecOutFirst = false;
					return true;
				}
			}
		}
		std::memset(&sv, 0, sizeof(sv));
		{
			CallCtx c;
			c.PushP(&sv);
			c.PushI(ped);
			c.PushI(1);
			if (CallRaw(HASH_GET_ENTITY_COORDS, c))
			{
				const Vec3 v = { sv.x, sv.y, sv.z };
				if (PlausibleVec(v.x, v.y, v.z))
				{
					g_vecOutFirst = true;
					return true;
				}
			}
		}
		// The camera test already proved the out-pointer route works; keep the
		// append order (the scripting layer pushes return slots last) rather
		// than declaring the bridge dead over one native.
		g_vecOutFirst = false;
		return true;
	}

	// ------------------------------------------------------------------
	// Public state API
	// ------------------------------------------------------------------
	BridgeState State() { return g_state; }

	bool Ready() { return g_state == BridgeState::Ready; }

	const char* StateText()
	{
		switch (g_state)
		{
		case BridgeState::Ready:
			return g_projectionNative
				? "Native bridge connected (screen projection: game)."
				: "Native bridge connected (screen projection: approximate).";
		case BridgeState::Searching:
			return "Native bridge: searching for the scripting export...";
		case BridgeState::Missing:
			return "Native bridge unavailable on this build - gameplay features are disabled.";
		default:
			return "Native bridge: not initialised yet.";
		}
	}

	const char* ProjectionMode()
	{
		if (g_state != BridgeState::Ready)
			return "unavailable";
		return g_projectionNative ? "native" : "math (approximate)";
	}

	void EnsureReady()
	{
		if (g_state == BridgeState::Ready || g_state == BridgeState::Missing)
			return;

		if (g_state == BridgeState::Untried)
			g_state = BridgeState::Searching;

		++g_attempts;

		// Resolve the export.  One real scan per second; a too-early inject
		// still finds the scripting component once it is loaded.  Past two
		// minutes of misses, report the honest failure and stop retrying.
		if (GetCall() == nullptr)
		{
			if ((g_attempts % 60) != 1)
			{
				if (g_attempts > 120 * 60)
					g_state = BridgeState::Missing;
				return;
			}
			TryResolve();
			if (GetCall() == nullptr)
			{
				if (g_attempts > 120 * 60)
					g_state = BridgeState::Missing;
				return;
			}
		}

		// The call route resolved - prove it works before claiming Ready.
		// While the session is still loading, PLAYER_PED_ID is 0: defer rather
		// than judge the bridge from a loading screen.
		CallCtx pedC;
		if (!CallRaw(HASH_PLAYER_PED_ID, pedC))
		{
			// Handler missing for the probe native: nothing can be trusted.
			if (g_attempts > 120 * 60)
				g_state = BridgeState::Missing;
			return;
		}
		const int ped = pedC.ResultI32();
		if (ped == 0)
			return;   // still loading; try again next second

		CallCtx fovC;
		float fov = 0.0f;
		if (CallRaw(HASH_GET_GAMEPLAY_CAM_FOV, fovC))
			fov = fovC.ResultF32();
		if (!(fov >= 1.0f && fov <= 170.0f))
		{
			// Scalars do not round-trip: wrong symbol or wrong ABI.
			g_state = BridgeState::Missing;
			return;
		}

		// Vector3 return layout: packed in the result buffer, or produced into
		// a pushed scrVector slot.
		if (TestVecPacked())
		{
			g_vecPacked = true;
		}
		else if (TestVecOut(nullptr))
		{
			g_vecPacked = false;
			TestVecOutPosition(ped);
		}
		else
		{
			g_state = BridgeState::Missing;
			return;
		}

		// Screen projection: use the game's own mapper when its handler is
		// registered, otherwise the camera-math fallback.
		CallCtx w2s;
		g_projectionNative = CallRaw(HASH_WORLD3D_TO_SCREEN2D, w2s);

		g_state = BridgeState::Ready;
	}

	// ------------------------------------------------------------------
	// Vector-returning invoke through the validated convention
	// ------------------------------------------------------------------
	static Vec3 InvokeVec(uint64_t hash, CallCtx& c)
	{
		Vec3 zero = { 0.0f, 0.0f, 0.0f };
		if (g_vecPacked)
		{
			if (!CallRaw(hash, c))
				return zero;
			return ReadPacked(c);
		}
		ScrVec sv;
		std::memset(&sv, 0, sizeof(sv));
		if (g_vecOutFirst)
		{
			// Insert the out pointer in front of the already-pushed args.
			for (int i = c.numArgs; i > 0; --i)
				c.storage[i] = c.storage[i - 1];
			c.storage[0] = (uintptr_t)&sv;
			c.numArgs += 1;
		}
		else
		{
			c.PushP(&sv);
		}
		if (!CallRaw(hash, c))
			return zero;
		Vec3 v;
		v.x = sv.x;
		v.y = sv.y;
		v.z = sv.z;
		return v;
	}

	// ------------------------------------------------------------------
	// World -> screen
	// ------------------------------------------------------------------
	bool WorldToScreen(const Vec3& world, float& sx, float& sy,
		float displayW, float displayH)
	{
		if (!Ready())
			return false;

		if (g_projectionNative)
		{
			float px = 0.0f, py = 0.0f;
			CallCtx c;
			c.PushF(world.x);
			c.PushF(world.y);
			c.PushF(world.z);
			c.PushP(&px);
			c.PushP(&py);
			if (!CallRaw(HASH_WORLD3D_TO_SCREEN2D, c) || c.ResultI32() == 0)
				return false;
			if (px != px || py != py)
				return false;
			sx = px;
			sy = py;
			return true;
		}

		// Approximate projection from camera position/rotation/fov.  The fov
		// native is treated as vertical; the game mapper above is preferred
		// exactly because conventions like that cannot be proven from here.
		const Vec3 cam = GetGameplayCamCoord();
		const Vec3 rot = GetGameplayCamRot();
		const float fovDeg = GetGameplayCamFov();
		const float w = displayW, h = displayH;
		if (w <= 0.0f || h <= 0.0f || fovDeg <= 1.0f)
			return false;

		const float rx = rot.x * (3.14159265358979f / 180.0f);
		const float rz = rot.z * (3.14159265358979f / 180.0f);
		const float cy = std::cos(rx);
		Vec3 fwd;
		fwd.x = -std::sin(rz) * cy;
		fwd.y = std::cos(rz) * cy;
		fwd.z = std::sin(rx);
		Vec3 right;
		right.x = -fwd.y;
		right.y = fwd.x;
		right.z = 0.0f;
		const float rl = std::sqrt(right.x * right.x + right.y * right.y);
		if (rl < 0.0001f)
			return false;
		right.x /= rl;
		right.y /= rl;
		Vec3 up;
		up.x = right.y * fwd.z;
		up.y = -right.x * fwd.z;
		up.z = right.x * fwd.y - right.y * fwd.x;

		const float dx = world.x - cam.x;
		const float dy = world.y - cam.y;
		const float dz = world.z - cam.z;
		const float depth = dx * fwd.x + dy * fwd.y + dz * fwd.z;
		if (depth <= 0.05f)
			return false;
		const float rxv = dx * right.x + dy * right.y + dz * right.z;
		const float uyv = dx * up.x + dy * up.y + dz * up.z;
		const float tanHalf = std::tan(fovDeg * 0.5f * (3.14159265358979f / 180.0f));
		if (tanHalf <= 0.0001f)
			return false;
		sx = 0.5f + (rxv / (depth * tanHalf * (w / h))) * 0.5f;
		sy = 0.5f - (uyv / (depth * tanHalf)) * 0.5f;
		return true;
	}

	// ------------------------------------------------------------------
	// Typed wrappers
	// ------------------------------------------------------------------
	int PlayerId()
	{
		CallCtx c;
		return CallRaw(HASH_PLAYER_ID, c) ? c.ResultI32() : 0;
	}

	int PlayerPedId()
	{
		CallCtx c;
		return CallRaw(HASH_PLAYER_PED_ID, c) ? c.ResultI32() : 0;
	}

	int GetPlayerPed(int player)
	{
		CallCtx c;
		c.PushI(player);
		return CallRaw(HASH_GET_PLAYER_PED, c) ? c.ResultI32() : 0;
	}

	bool GetPlayerName(int player, char* out, size_t outLen)
	{
		if (out == nullptr || outLen == 0)
			return false;
		out[0] = '\0';
		CallCtx c;
		c.PushI(player);
		if (!CallRaw(HASH_GET_PLAYER_NAME, c))
			return false;
		const char* s = (const char*)(uintptr_t)c.ResultU64();
		if (s == nullptr)
			return false;
		return GuardedCopyStr(out, outLen, s);
	}

	bool IsPlayerDead(int player)
	{
		CallCtx c;
		c.PushI(player);
		return CallRaw(HASH_IS_PLAYER_DEAD, c) && c.ResultI32() != 0;
	}

	bool IsPedAPlayer(int ped)
	{
		CallCtx c;
		c.PushI(ped);
		return CallRaw(HASH_IS_PED_A_PLAYER, c) && c.ResultI32() != 0;
	}

	bool IsPedInAnyVehicle(int ped)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushI(0);
		return CallRaw(HASH_IS_PED_IN_ANY_VEHICLE, c) && c.ResultI32() != 0;
	}

	bool IsPedShooting(int ped)
	{
		CallCtx c;
		c.PushI(ped);
		return CallRaw(HASH_IS_PED_SHOOTING, c) && c.ResultI32() != 0;
	}

	int GetPedMaxHealth(int ped)
	{
		CallCtx c;
		c.PushI(ped);
		return CallRaw(HASH_GET_PED_MAX_HEALTH, c) ? c.ResultI32() : 0;
	}

	Vec3 GetEntityCoords(int entity)
	{
		CallCtx c;
		c.PushI(entity);
		c.PushI(1);   // BOOL alive
		return InvokeVec(HASH_GET_ENTITY_COORDS, c);
	}

	bool IsEntityVisible(int entity)
	{
		CallCtx c;
		c.PushI(entity);
		return CallRaw(HASH_IS_ENTITY_VISIBLE, c) && c.ResultI32() != 0;
	}

	bool IsEntityDead(int entity)
	{
		CallCtx c;
		c.PushI(entity);
		return CallRaw(HASH_IS_ENTITY_DEAD, c) && c.ResultI32() != 0;
	}

	int GetEntityHealth(int entity)
	{
		CallCtx c;
		c.PushI(entity);
		return CallRaw(HASH_GET_ENTITY_HEALTH, c) ? c.ResultI32() : 0;
	}

	int GetEntityBoneIndexByName(int entity, const char* name)
	{
		CallCtx c;
		c.PushI(entity);
		c.PushP((void*)name);
		return CallRaw(HASH_GET_ENTITY_BONE_INDEX_BY_NAME, c) ? c.ResultI32() : -1;
	}

	Vec3 GetWorldPositionOfEntityBone(int entity, int boneIndex)
	{
		CallCtx c;
		c.PushI(entity);
		c.PushI(boneIndex);
		return InvokeVec(HASH_GET_WORLD_POS_OF_ENTITY_BONE, c);
	}

	bool HasEntityClearLosToEntity(int from, int to, int traceType)
	{
		CallCtx c;
		c.PushI(from);
		c.PushI(to);
		c.PushI(traceType);
		return CallRaw(HASH_HAS_ENTITY_CLEAR_LOS_TO_ENTITY, c) && c.ResultI32() != 0;
	}

	bool IsEntityOnScreen(int entity)
	{
		CallCtx c;
		c.PushI(entity);
		return CallRaw(HASH_IS_ENTITY_ON_SCREEN, c) && c.ResultI32() != 0;
	}

	int GetVehiclePedIsIn(int ped)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushI(0);   // BOOL lastVehicle
		return CallRaw(HASH_GET_VEHICLE_PED_IS_IN, c) ? c.ResultI32() : 0;
	}

	void SetVehicleForwardSpeed(int vehicle, float speed)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushF(speed);
		CallRaw(HASH_SET_VEHICLE_FORWARD_SPEED, c);
	}

	void SetVehicleEnginePowerMultiplier(int vehicle, float percent)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushF(percent);
		CallRaw(HASH_SET_VEHICLE_ENGINE_POWER_MULT, c);
	}

	void SetPedCanBeKnockedOffVehicle(int ped, int state)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushI(state);
		CallRaw(HASH_SET_PED_CAN_BE_KNOCKED_OFF_VEH, c);
	}

	void SetPedConfigFlag(int ped, int flag, bool value)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushI(flag);
		c.PushI(value ? 1 : 0);
		CallRaw(HASH_SET_PED_CONFIG_FLAG, c);
	}

	void SetPlayerInvincible(int player, bool toggle)
	{
		CallCtx c;
		c.PushI(player);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_PLAYER_INVINCIBLE, c);
	}

	void SetEntityInvincible(int entity, bool toggle)
	{
		CallCtx c;
		c.PushI(entity);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_ENTITY_INVINCIBLE, c);
	}

	void SetPlayerWeaponDamageModifier(int player, float modifier)
	{
		CallCtx c;
		c.PushI(player);
		c.PushF(modifier);
		CallRaw(HASH_SET_PLAYER_WEAPON_DMG_MOD, c);
	}

	void SetSuperJumpThisFrame(int player)
	{
		CallCtx c;
		c.PushI(player);
		CallRaw(HASH_SET_SUPER_JUMP_THIS_FRAME, c);
	}

	bool IsPlayerFreeAiming(int player)
	{
		CallCtx c;
		c.PushI(player);
		return CallRaw(HASH_IS_PLAYER_FREE_AIMING, c) && c.ResultI32() != 0;
	}

	bool GetEntityPlayerIsFreeAimingAt(int player, int* entity)
	{
		if (entity == nullptr)
			return false;
		*entity = 0;
		int64_t out = 0;
		CallCtx c;
		c.PushI(player);
		c.PushP(&out);
		if (!CallRaw(HASH_GET_ENTITY_FREE_AIMING_AT, c) || c.ResultI32() == 0)
			return false;
		*entity = (int)out;
		return true;
	}

	Vec3 GetGameplayCamCoord()
	{
		CallCtx c;
		return InvokeVec(HASH_GET_GAMEPLAY_CAM_COORD, c);
	}

	Vec3 GetGameplayCamRot()
	{
		CallCtx c;
		return InvokeVec(HASH_GET_GAMEPLAY_CAM_ROT, c);
	}

	float GetGameplayCamFov()
	{
		CallCtx c;
		return CallRaw(HASH_GET_GAMEPLAY_CAM_FOV, c) ? c.ResultF32() : 0.0f;
	}

	void SetGameplayCamRawPitch(float pitch)
	{
		CallCtx c;
		c.PushF(pitch);
		CallRaw(HASH_SET_GAMEPLAY_CAM_RAW_PITCH, c);
	}

	void SetGameplayCamRawYaw(float yaw)
	{
		CallCtx c;
		c.PushF(yaw);
		CallRaw(HASH_SET_GAMEPLAY_CAM_RAW_YAW, c);
	}

	// ---- row 263: gameplay additions ---------------------------------

	uint64_t GetSelectedPedWeapon(int ped)
	{
		CallCtx c;
		c.PushI(ped);
		return CallRaw(HASH_GET_SELECTED_PED_WEAPON, c) ? c.ResultU64() : 0;
	}

	void SetPedInfiniteAmmo(int ped, bool toggle, uint64_t weaponHash)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushI(toggle ? 1 : 0);
		c.PushU(weaponHash);
		CallRaw(HASH_SET_PED_INFINITE_AMMO, c);
	}

	void SetMaxWantedLevel(int maxWantedLevel)
	{
		CallCtx c;
		c.PushI(maxWantedLevel);
		CallRaw(HASH_SET_MAX_WANTED_LEVEL, c);
	}

	void SetPlayerWantedLevel(int player, int level, bool disableNoMission)
	{
		CallCtx c;
		c.PushI(player);
		c.PushI(level);
		c.PushI(disableNoMission ? 1 : 0);
		CallRaw(HASH_SET_PLAYER_WANTED_LEVEL, c);
	}

	void SetPoliceIgnorePlayer(int player, bool toggle)
	{
		CallCtx c;
		c.PushI(player);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_POLICE_IGNORE_PLAYER, c);
	}

	void SetRunSprintMultiplierForPlayer(int player, float multiplier)
	{
		CallCtx c;
		c.PushI(player);
		c.PushF(multiplier);
		CallRaw(HASH_SET_RUN_SPRINT_MULT_FOR_PLAYER, c);
	}

	void SetEntityVisible(int entity, bool toggle)
	{
		CallCtx c;
		c.PushI(entity);
		c.PushI(toggle ? 1 : 0);
		c.PushI(0);   // BOOL p2 - unused in every documented call
		CallRaw(HASH_SET_ENTITY_VISIBLE, c);
	}

	void SetPedCanRagdoll(int ped, bool toggle)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_PED_CAN_RAGDOLL, c);
	}

	void SetEntityCoords(int entity, float x, float y, float z)
	{
		CallCtx c;
		c.PushI(entity);
		c.PushF(x);
		c.PushF(y);
		c.PushF(z);
		c.PushI(0);   // BOOL xAxis
		c.PushI(0);   // BOOL yAxis
		c.PushI(0);   // BOOL zAxis
		c.PushI(0);   // BOOL clearArea
		CallRaw(HASH_SET_ENTITY_COORDS, c);
	}

	void SetVehicleFixed(int vehicle)
	{
		CallCtx c;
		c.PushI(vehicle);
		CallRaw(HASH_SET_VEHICLE_FIXED, c);
	}

	int GetFirstBlipInfoId(int blipSprite)
	{
		CallCtx c;
		c.PushI(blipSprite);
		return CallRaw(HASH_GET_FIRST_BLIP_INFO_ID, c) ? c.ResultI32() : 0;
	}

	Vec3 GetBlipInfoIdCoord(int blip)
	{
		CallCtx c;
		c.PushI(blip);
		return InvokeVec(HASH_GET_BLIP_INFO_ID_COORD, c);
	}

	void SetNightvision(bool toggle)
	{
		CallCtx c;
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_NIGHTVISION, c);
	}

	void SetSeethrough(bool toggle)
	{
		CallCtx c;
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_SEETHROUGH, c);
	}

	// ---- row 264: second batch --------------------------------------

	void SetPedInfiniteAmmoClip(int ped, bool toggle)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_PED_INFINITE_AMMO_CLIP, c);
	}

	void SetExplosiveAmmoThisFrame(int player)
	{
		CallCtx c;
		c.PushI(player);
		CallRaw(HASH_SET_EXPLOSIVE_AMMO_THIS_FRAME, c);
	}

	void SetFireAmmoThisFrame(int player)
	{
		CallCtx c;
		c.PushI(player);
		CallRaw(HASH_SET_FIRE_AMMO_THIS_FRAME, c);
	}

	void RestorePlayerStamina(int player, float percentage)
	{
		CallCtx c;
		c.PushI(player);
		c.PushF(percentage);
		CallRaw(HASH_RESTORE_PLAYER_STAMINA, c);
	}

	void ResurrectPed(int ped)
	{
		CallCtx c;
		c.PushI(ped);
		CallRaw(HASH_RESURRECT_PED, c);
	}

	void SetEntityHealth(int entity, int health)
	{
		CallCtx c;
		c.PushI(entity);
		c.PushI(health);
		// alloc8or lists two trailing args (instigator, weaponType) the CFX
		// docs omit; pushing zeros satisfies both signatures (extras are
		// ignored by the invoker, missing args would not be).
		c.PushI(0);
		c.PushU(0);
		CallRaw(HASH_SET_ENTITY_HEALTH, c);
	}

	void SetPedArmour(int ped, int amount)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushI(amount);
		CallRaw(HASH_SET_PED_ARMOUR, c);
	}

	Vec3 GetEntityForwardVector(int entity)
	{
		CallCtx c;
		c.PushI(entity);
		return InvokeVec(HASH_GET_ENTITY_FORWARD_VECTOR, c);
	}

	void SetVehicleTyresCanBurst(int vehicle, bool toggle)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_VEHICLE_TYRES_CAN_BURST, c);
	}

	void SetVehicleDirtLevel(int vehicle, float dirtLevel)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushF(dirtLevel);
		CallRaw(HASH_SET_VEHICLE_DIRT_LEVEL, c);
	}

	// ---- row 265: third batch ---------------------------------------

	void SetExplosiveMeleeThisFrame(int player)
	{
		CallCtx c;
		c.PushI(player);
		CallRaw(HASH_SET_EXPLOSIVE_MELEE_THIS_FRAME, c);
	}

	void SetPlayerMeleeWeaponDamageModifier(int player, float modifier, bool p2)
	{
		CallCtx c;
		c.PushI(player);
		c.PushF(modifier);
		c.PushI(p2 ? 1 : 0);
		CallRaw(HASH_SET_PLAYER_MELEE_WPN_DMG_MOD, c);
	}

	void SetPlayerWeaponDefenseModifier(int player, float modifier)
	{
		CallCtx c;
		c.PushI(player);
		c.PushF(modifier);
		CallRaw(HASH_SET_PLAYER_WEAPON_DEFENSE_MOD, c);
	}

	void SetEveryoneIgnorePlayer(int player, bool toggle)
	{
		CallCtx c;
		c.PushI(player);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_EVERYONE_IGNORE_PLAYER, c);
	}

	void SetPedDiesInWater(int ped, bool toggle)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_PED_DIES_IN_WATER, c);
	}

	void SetSwimMultiplierForPlayer(int player, float multiplier)
	{
		CallCtx c;
		c.PushI(player);
		c.PushF(multiplier);
		CallRaw(HASH_SET_SWIM_MULT_FOR_PLAYER, c);
	}

	void SetPlayerWantedLevelNow(int player, bool p1)
	{
		CallCtx c;
		c.PushI(player);
		c.PushI(p1 ? 1 : 0);
		CallRaw(HASH_SET_PLAYER_WANTED_LEVEL_NOW, c);
	}

	void SetVehicleReduceGrip(int vehicle, bool toggle)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_VEHICLE_REDUCE_GRIP, c);
	}

	void SetClockTime(int hour, int minute, int second)
	{
		CallCtx c;
		c.PushI(hour);
		c.PushI(minute);
		c.PushI(second);
		CallRaw(HASH_SET_CLOCK_TIME, c);
	}

	void SetWeatherTypeNowPersist(const char* weatherType)
	{
		CallCtx c;
		c.PushP((void*)weatherType);
		CallRaw(HASH_SET_WEATHER_TYPE_NOW_PERSIST, c);
	}

	void ClearWeatherTypePersist()
	{
		CallCtx c;
		CallRaw(HASH_CLEAR_WEATHER_TYPE_PERSIST, c);
	}

	// ---- row 266: fourth batch --------------------------------------

	uint64_t GetHashKey(const char* str)
	{
		CallCtx c;
		c.PushP((void*)str);
		return CallRaw(HASH_GET_HASH_KEY, c) ? c.ResultU64() : 0;
	}

	void RequestModel(uint64_t model)
	{
		CallCtx c;
		c.PushU(model);
		CallRaw(HASH_REQUEST_MODEL, c);
	}

	bool HasModelLoaded(uint64_t model)
	{
		CallCtx c;
		c.PushU(model);
		return CallRaw(HASH_HAS_MODEL_LOADED, c) && c.ResultI32() != 0;
	}

	void SetModelAsNoLongerNeeded(uint64_t model)
	{
		CallCtx c;
		c.PushU(model);
		CallRaw(HASH_SET_MODEL_AS_NO_LONGER_NEEDED, c);
	}

	int CreateVehicle(uint64_t model, float x, float y, float z, float heading)
	{
		CallCtx c;
		c.PushU(model);
		c.PushF(x);
		c.PushF(y);
		c.PushF(z);
		c.PushF(heading);
		c.PushI(1);   // BOOL isNetwork - documented choice for networked sessions
		c.PushI(0);   // BOOL bScriptHostVeh
		c.PushI(0);   // BOOL p7
		return CallRaw(HASH_CREATE_VEHICLE, c) ? c.ResultI32() : 0;
	}

	void SetPedIntoVehicle(int ped, int vehicle, int seatIndex)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushI(vehicle);
		c.PushI(seatIndex);
		CallRaw(HASH_SET_PED_INTO_VEHICLE, c);
	}

	void SetVehicleOnGroundProperly(int vehicle)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushF(1.0f);   // p1 - the value every documented call passes
		CallRaw(HASH_SET_VEHICLE_ON_GROUND_PROPERLY, c);
	}

	int GetClosestVehicle(float x, float y, float z, float radius)
	{
		CallCtx c;
		c.PushF(x);
		c.PushF(y);
		c.PushF(z);
		c.PushF(radius);
		c.PushU(0);   // modelHash - 0 = any model
		c.PushI(0);   // flags - 0 = no type filter
		return CallRaw(HASH_GET_CLOSEST_VEHICLE, c) ? c.ResultI32() : 0;
	}

	void DeleteEntity(int entity)
	{
		CallCtx c;
		c.PushP(&entity);   // native takes Entity*
		CallRaw(HASH_DELETE_ENTITY, c);
	}

	void SetVehicleExplodesOnHighExplosionDamage(int vehicle, bool toggle)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_VEH_EXPLODES_HIGH_EXPL, c);
	}

	float GetEntityHeading(int entity)
	{
		CallCtx c;
		c.PushI(entity);
		return CallRaw(HASH_GET_ENTITY_HEADING, c) ? c.ResultF32() : 0.0f;
	}

	void SetPlayerModel(int player, uint64_t model)
	{
		CallCtx c;
		c.PushI(player);
		c.PushU(model);
		CallRaw(HASH_SET_PLAYER_MODEL, c);
	}

	void SetPedDefaultComponentVariation(int ped)
	{
		CallCtx c;
		c.PushI(ped);
		CallRaw(HASH_SET_PED_DEFAULT_COMPONENT_VAR, c);
	}

	void SetPedGravity(int ped, bool toggle)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_PED_GRAVITY, c);
	}

	void SetPlayerVehicleDamageModifier(int player, float modifier)
	{
		CallCtx c;
		c.PushI(player);
		c.PushF(modifier);
		CallRaw(HASH_SET_PLAYER_VEH_DMG_MOD, c);
	}

	void SetPlayerVehicleDefenseModifier(int player, float modifier)
	{
		CallCtx c;
		c.PushI(player);
		c.PushF(modifier);
		CallRaw(HASH_SET_PLAYER_VEH_DEFENSE_MOD, c);
	}

	void HideHudAndRadarThisFrame()
	{
		CallCtx c;
		CallRaw(HASH_HIDE_HUD_AND_RADAR_THIS_FRAME, c);
	}

	void SetBigmapActive(bool toggleBigMap, bool showFullMap)
	{
		CallCtx c;
		c.PushI(toggleBigMap ? 1 : 0);
		c.PushI(showFullMap ? 1 : 0);
		CallRaw(HASH_SET_BIGMAP_ACTIVE, c);
	}

	// ---- row 267: fifth batch ---------------------------------------

	void SetPlayerHealthRechargeMultiplier(int player, float regenRate)
	{
		CallCtx c;
		c.PushI(player);
		c.PushF(regenRate);
		CallRaw(HASH_SET_PLAYER_HEALTH_RECHARGE_MUL, c);
	}

	void SetPlayerHealthRechargeMaxPercent(int player, float limit)
	{
		CallCtx c;
		c.PushI(player);
		c.PushF(limit);
		CallRaw(HASH_SET_PLAYER_HEALTH_RECHARGE_MAX, c);
	}

	void SetPlayerNoiseMultiplier(int player, float multiplier)
	{
		CallCtx c;
		c.PushI(player);
		c.PushF(multiplier);
		CallRaw(HASH_SET_PLAYER_NOISE_MULTIPLIER, c);
	}

	void ClearPedTasksImmediately(int ped)
	{
		CallCtx c;
		c.PushI(ped);
		CallRaw(HASH_CLEAR_PED_TASKS_IMMEDIATELY, c);
	}

	void StopEntityFire(int entity)
	{
		CallCtx c;
		c.PushI(entity);
		CallRaw(HASH_STOP_ENTITY_FIRE, c);
	}

	void SetPedDensityMultiplierThisFrame(float multiplier)
	{
		CallCtx c;
		c.PushF(multiplier);
		CallRaw(HASH_SET_PED_DENSITY_MULT_THIS_FRAME, c);
	}

	void SetVehicleDensityMultiplierThisFrame(float multiplier)
	{
		CallCtx c;
		c.PushF(multiplier);
		CallRaw(HASH_SET_VEH_DENSITY_MULT_THIS_FRAME, c);
	}

	void SetNewWaypoint(float x, float y)
	{
		CallCtx c;
		c.PushF(x);
		c.PushF(y);
		CallRaw(HASH_SET_NEW_WAYPOINT, c);
	}

	// ---- row 268: sixth batch ---------------------------------------

	void SetTimeScale(float timeScale)
	{
		CallCtx c;
		c.PushF(timeScale);
		CallRaw(HASH_SET_TIME_SCALE, c);
	}

	void SetRandomWeatherType()
	{
		CallCtx c;
		CallRaw(HASH_SET_RANDOM_WEATHER_TYPE, c);
	}

	void DisplayRadar(bool toggle)
	{
		CallCtx c;
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_DISPLAY_RADAR, c);
	}

	void SetParkedVehicleDensityMultiplierThisFrame(float multiplier)
	{
		CallCtx c;
		c.PushF(multiplier);
		CallRaw(HASH_SET_PARKED_VEH_DENSITY_MULT, c);
	}

	void SetPlayerSneakingNoiseMultiplier(int player, float multiplier)
	{
		CallCtx c;
		c.PushI(player);
		c.PushF(multiplier);
		CallRaw(HASH_SET_PLAYER_SNEAK_NOISE_MULT, c);
	}

	void ExplodeVehicle(int vehicle, bool isAudible, bool isInvisible)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(isAudible ? 1 : 0);
		c.PushI(isInvisible ? 1 : 0);
		CallRaw(HASH_EXPLODE_VEHICLE, c);
	}

	void SetVehicleNumberPlateText(int vehicle, const char* plateText)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushP((void*)plateText);
		CallRaw(HASH_SET_VEHICLE_NUMBER_PLATE_TEXT, c);
	}

	void SetVehicleModKit(int vehicle, int modKit)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(modKit);
		CallRaw(HASH_SET_VEHICLE_MOD_KIT, c);
	}

	void SetVehicleMod(int vehicle, int modType, int modIndex, bool customTires)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(modType);
		c.PushI(modIndex);
		c.PushI(customTires ? 1 : 0);
		CallRaw(HASH_SET_VEHICLE_MOD, c);
	}

	int GetNumVehicleMods(int vehicle, int modType)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(modType);
		return CallRaw(HASH_GET_NUM_VEHICLE_MODS, c) ? c.ResultI32() : 0;
	}

	void ToggleVehicleMod(int vehicle, int modType, bool toggle)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(modType);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_TOGGLE_VEHICLE_MOD, c);
	}

	void SetVehicleColours(int vehicle, int colorPrimary, int colorSecondary)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(colorPrimary);
		c.PushI(colorSecondary);
		CallRaw(HASH_SET_VEHICLE_COLOURS, c);
	}

	void SetVehicleCustomPrimaryColour(int vehicle, int r, int g, int b)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(r);
		c.PushI(g);
		c.PushI(b);
		CallRaw(HASH_SET_VEHICLE_CUSTOM_PRIMARY, c);
	}

	void SetVehicleCustomSecondaryColour(int vehicle, int r, int g, int b)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(r);
		c.PushI(g);
		c.PushI(b);
		CallRaw(HASH_SET_VEHICLE_CUSTOM_SECONDARY, c);
	}

	void ClearVehicleCustomPrimaryColour(int vehicle)
	{
		CallCtx c;
		c.PushI(vehicle);
		CallRaw(HASH_CLEAR_VEHICLE_CUSTOM_PRIMARY, c);
	}

	void ClearVehicleCustomSecondaryColour(int vehicle)
	{
		CallCtx c;
		c.PushI(vehicle);
		CallRaw(HASH_CLEAR_VEHICLE_CUSTOM_SECONDARY, c);
	}

	void SetVehicleNeonEnabled(int vehicle, int index, bool toggle)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(index);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_VEHICLE_NEON_ENABLED, c);
	}

	void SetVehicleNeonColour(int vehicle, int r, int g, int b)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(r);
		c.PushI(g);
		c.PushI(b);
		CallRaw(HASH_SET_VEHICLE_NEON_COLOUR, c);
	}

	void SetVehicleTyreSmokeColor(int vehicle, int r, int g, int b)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(r);
		c.PushI(g);
		c.PushI(b);
		CallRaw(HASH_SET_VEHICLE_TYRE_SMOKE_COLOR, c);
	}

	void SetVehicleXenonLightColorIndex(int vehicle, int colorIndex)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(colorIndex);
		CallRaw(HASH_SET_VEHICLE_XENON_COLOR_INDEX, c);
	}

	void SetVehicleWindowTint(int vehicle, int tint)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(tint);
		CallRaw(HASH_SET_VEHICLE_WINDOW_TINT, c);
	}

	void SetVehicleWheelType(int vehicle, int wheelType)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(wheelType);
		CallRaw(HASH_SET_VEHICLE_WHEEL_TYPE, c);
	}

	void SetVehicleNumberPlateTextIndex(int vehicle, int plateIndex)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(plateIndex);
		CallRaw(HASH_SET_VEHICLE_PLATE_TEXT_INDEX, c);
	}

	int GetVehicleLiveryCount(int vehicle)
	{
		CallCtx c;
		c.PushI(vehicle);
		return CallRaw(HASH_GET_VEHICLE_LIVERY_COUNT, c) ? c.ResultI32() : 0;
	}

	void SetVehicleLivery(int vehicle, int livery)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(livery);
		CallRaw(HASH_SET_VEHICLE_LIVERY, c);
	}

	void SetVehicleDoorsLocked(int vehicle, int doorLockStatus)
	{
		CallCtx c;
		c.PushI(vehicle);
		c.PushI(doorLockStatus);
		CallRaw(HASH_SET_VEHICLE_DOORS_LOCKED, c);
	}

	void SetEntityProofs(int entity, bool bulletProof, bool fireProof,
		bool explosionProof, bool collisionProof, bool meleeProof,
		bool steamProof, bool waterProof)
	{
		CallCtx c;
		c.PushI(entity);
		c.PushI(bulletProof ? 1 : 0);
		c.PushI(fireProof ? 1 : 0);
		c.PushI(explosionProof ? 1 : 0);
		c.PushI(collisionProof ? 1 : 0);
		c.PushI(meleeProof ? 1 : 0);
		c.PushI(steamProof ? 1 : 0);
		c.PushI(1);   // dontResetOnCleanup - the value the docs' sample uses
		c.PushI(waterProof ? 1 : 0);
		CallRaw(HASH_SET_ENTITY_PROOFS, c);
	}

	void SetPedSuffersCriticalHits(int ped, bool toggle)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_PED_SUFFERS_CRITS, c);
	}

	void SetEntityAlpha(int entity, int alphaLevel, bool skin)
	{
		CallCtx c;
		c.PushI(entity);
		c.PushI(alphaLevel);
		c.PushI(skin ? 1 : 0);
		CallRaw(HASH_SET_ENTITY_ALPHA, c);
	}

	void SetEntityCollision(int entity, bool toggle, bool keepPhysics)
	{
		CallCtx c;
		c.PushI(entity);
		c.PushI(toggle ? 1 : 0);
		c.PushI(keepPhysics ? 1 : 0);
		CallRaw(HASH_SET_ENTITY_COLLISION, c);
	}

	void FreezeEntityPosition(int entity, bool toggle)
	{
		CallCtx c;
		c.PushI(entity);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_FREEZE_ENTITY_POSITION, c);
	}

	void SetPedMoveRateOverride(int ped, float value)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushF(value);
		CallRaw(HASH_SET_PED_MOVE_RATE_OVERRIDE, c);
	}

	void SetPoliceRadarBlips(bool toggle)
	{
		CallCtx c;
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_POLICE_RADAR_BLIPS, c);
	}

	void SetCreateRandomCops(bool toggle)
	{
		CallCtx c;
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_CREATE_RANDOM_COPS, c);
	}

	void SetPedDropsWeaponsWhenDead(int ped, bool toggle)
	{
		CallCtx c;
		c.PushI(ped);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_PED_DROPS_WEAPONS_DEAD, c);
	}

	void SetEntityOnlyDamagedByPlayer(int entity, bool toggle)
	{
		CallCtx c;
		c.PushI(entity);
		c.PushI(toggle ? 1 : 0);
		CallRaw(HASH_SET_ENTITY_ONLY_DMG_PLAYER, c);
	}

	void ClearPedBloodDamage(int ped)
	{
		CallCtx c;
		c.PushI(ped);
		CallRaw(HASH_CLEAR_PED_BLOOD_DAMAGE, c);
	}

	void ClearAreaOfPeds(float x, float y, float z, float radius, int flags)
	{
		CallCtx c;
		c.PushF(x);
		c.PushF(y);
		c.PushF(z);
		c.PushF(radius);
		c.PushI(flags);
		CallRaw(HASH_CLEAR_AREA_OF_PEDS, c);
	}

	void ClearAreaOfCops(float x, float y, float z, float radius, int flags)
	{
		CallCtx c;
		c.PushF(x);
		c.PushF(y);
		c.PushF(z);
		c.PushF(radius);
		c.PushI(flags);
		CallRaw(HASH_CLEAR_AREA_OF_COPS, c);
	}

	void ClearAreaOfVehicles(float x, float y, float z, float radius)
	{
		CallCtx c;
		c.PushF(x);
		c.PushF(y);
		c.PushF(z);
		c.PushF(radius);
		// The six trailing toggles the docs' examples pass as false; the
		// trailing Any is left 0.
		c.PushI(0);
		c.PushI(0);
		c.PushI(0);
		c.PushI(0);
		c.PushI(0);
		c.PushI(0);
		c.PushI(0);
		CallRaw(HASH_CLEAR_AREA_OF_VEHICLES, c);
	}
}
