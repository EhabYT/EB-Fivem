#pragma once

#include "game_bridge.h"

#include <vector>

// World-space ESP for players: boxes, skeletons, names, health bars and
// vehicle tags, plus the crosshair and aim-FOV circle overlay.  Everything is
// drawn on ImGui's background draw list, i.e. over the game scene and under
// the menu windows, the same layer the HUD plate uses.
//
// Tick() rebuilds the per-frame entity list (the only place that talks to the
// bridge for world data); Draw() paints from that list.  The aimbot reads the
// same list, so targeting and drawing can never disagree about a position.

namespace Esp
{
	// Named ped bones, resolved through GET_ENTITY_BONE_INDEX_BY_NAME so no
	// build-specific numeric ids are assumed.  index -1 (lookup failed) simply
	// skips the bone for that entity.
	enum Bone
	{
		Bone_Head = 0,
		Bone_Neck,
		Bone_Spine3,
		Bone_Spine2,
		Bone_Spine1,
		Bone_Spine0,
		Bone_SpineRoot,
		Bone_L_UpperArm,
		Bone_R_UpperArm,
		Bone_L_Forearm,
		Bone_R_Forearm,
		Bone_L_Hand,
		Bone_R_Hand,
		Bone_L_Thigh,
		Bone_R_Thigh,
		Bone_L_Calf,
		Bone_R_Calf,
		Bone_L_Foot,
		Bone_R_Foot,
		Bone_Count
	};

	struct Entity
	{
		int   ped = 0;
		int   playerIdx = -1;
		int   vehicle = 0;
		char  name[48] = {};
		float dist = 0.0f;         // metres from the local player
		float hpFrac = 1.0f;       // 0..1
		bool  visible = false;     // clear line of sight + not hidden
		bool  dead = false;

		Game::Vec3 head = { 0.0f, 0.0f, 0.0f };
		bool  hasBones = false;
		Game::Vec3 boneW[Bone_Count] = {};
		float boneX[Bone_Count] = {};
		float boneY[Bone_Count] = {};
		bool  boneOk[Bone_Count] = {};
	};

	// Rebuilds the entity list for this frame (players in scope, filtered by
	// the ESP distance setting).  Needs a ready bridge and a spawned player;
	// otherwise the list is empty.
	void Tick();

	const std::vector<Entity>& List();

	// Paints ESP + overlay for this frame from the list.  No-op when the list
	// is empty or ESP is off.
	void Draw();
}
