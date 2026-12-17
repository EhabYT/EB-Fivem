#include "esp.h"
#include "settings.h"
#include "menu.h"

#include "imgui/imgui.h"

#include <cmath>
#include <cstdio>

// Implementation notes live in esp.h.  One rule repeated here because it is
// easy to violate: nothing in this file may fake data.  A bone that failed to
// resolve is skipped, a projection that failed is skipped, and an entity with
// nothing left to draw disappears - the overlay never invents a position.

namespace Esp
{
	static std::vector<Entity> g_entities;

	static const char* const kBoneNames[Bone_Count] = {
		"SKEL_Head", "SKEL_Neck_1", "SKEL_Spine3", "SKEL_Spine2",
		"SKEL_Spine1", "SKEL_Spine0", "SKEL_Spine_Root",
		"SKEL_L_UpperArm", "SKEL_R_UpperArm", "SKEL_L_Forearm", "SKEL_R_Forearm",
		"SKEL_L_Hand", "SKEL_R_Hand",
		"SKEL_L_Thigh", "SKEL_R_Thigh", "SKEL_L_Calf", "SKEL_R_Calf",
		"SKEL_L_Foot", "SKEL_R_Foot",
	};

	static const struct { Bone a, b; } kBoneLinks[] = {
		{ Bone_Head, Bone_Neck },
		{ Bone_Neck, Bone_Spine3 },
		{ Bone_Spine3, Bone_Spine2 },
		{ Bone_Spine2, Bone_Spine1 },
		{ Bone_Spine1, Bone_Spine0 },
		{ Bone_Spine0, Bone_SpineRoot },
		{ Bone_Spine3, Bone_L_UpperArm },
		{ Bone_Spine3, Bone_R_UpperArm },
		{ Bone_L_UpperArm, Bone_L_Forearm },
		{ Bone_R_UpperArm, Bone_R_Forearm },
		{ Bone_L_Forearm, Bone_L_Hand },
		{ Bone_R_Forearm, Bone_R_Hand },
		{ Bone_SpineRoot, Bone_L_Thigh },
		{ Bone_SpineRoot, Bone_R_Thigh },
		{ Bone_L_Thigh, Bone_L_Calf },
		{ Bone_R_Thigh, Bone_R_Calf },
		{ Bone_L_Calf, Bone_L_Foot },
		{ Bone_R_Calf, Bone_R_Foot },
	};

	const std::vector<Entity>& List()
	{
		return g_entities;
	}

	void Tick()
	{
		g_entities.clear();
		if (!Game::Ready())
			return;

		const int myPed = Game::PlayerPedId();
		if (myPed == 0)
			return;

		const Game::Vec3 myPos = Game::GetEntityCoords(myPed);
		const float dispW = ImGui::GetIO().DisplaySize.x;
		const float dispH = ImGui::GetIO().DisplaySize.y;
		const float maxDist = (float)Settings::Current.Gameplay.EspDistanceMax;

		for (int i = 0; i < 256; ++i)
		{
			const int ped = Game::GetPlayerPed(i);
			if (ped == 0 || ped == myPed)
				continue;

			Entity e;
			e.ped = ped;
			e.playerIdx = i;

			e.head = Game::GetEntityCoords(ped);
			const float dx = e.head.x - myPos.x;
			const float dy = e.head.y - myPos.y;
			const float dz = e.head.z - myPos.z;
			e.dist = std::sqrt(dx * dx + dy * dy + dz * dz);
			if (e.dist > maxDist)
				continue;

			e.dead = Game::IsPlayerDead(i) || Game::IsEntityDead(ped);
			if (e.dead)
				continue;

			Game::GetPlayerName(i, e.name, sizeof(e.name));

			const int hp = Game::GetEntityHealth(ped);
			const int maxHp = Game::GetPedMaxHealth(ped);
			// GTA health runs 0..200 with 100 as "full spawn health"; the bar
			// is drawn against the ped's own maximum so it reads correctly for
			// any server-side health scale.
			e.hpFrac = (maxHp > 0) ? (float)hp / (float)maxHp : 1.0f;
			if (e.hpFrac < 0.0f) e.hpFrac = 0.0f;
			if (e.hpFrac > 1.0f) e.hpFrac = 1.0f;

			e.vehicle = Game::IsPedInAnyVehicle(ped) ? Game::GetVehiclePedIsIn(ped) : 0;
			e.visible = Game::IsEntityVisible(ped)
				&& Game::HasEntityClearLosToEntity(myPed, ped, 17);

			// Bones: resolve by name, project each; failed lookups simply stay
			// empty and their links are skipped.
			e.hasBones = true;
			for (int b = 0; b < Bone_Count; ++b)
			{
				const int idx = Game::GetEntityBoneIndexByName(ped, kBoneNames[b]);
				if (idx < 0)
				{
					e.boneOk[b] = false;
					continue;
				}
				e.boneW[b] = Game::GetWorldPositionOfEntityBone(ped, idx);
				float sx = 0.0f, sy = 0.0f;
				e.boneOk[b] = Game::WorldToScreen(e.boneW[b], sx, sy, dispW, dispH);
				e.boneX[b] = sx;
				e.boneY[b] = sy;
			}

			// The head bone doubles as the aim point; without it the entity is
			// still drawn (box from foot bones) but not targetable.
			if (e.boneOk[Bone_Head])
				e.head = e.boneW[Bone_Head];

			g_entities.push_back(e);
		}
	}

	// ------------------------------------------------------------------
	// Drawing
	// ------------------------------------------------------------------
	static ImU32 WithAlpha(ImU32 col, float mul)
	{
		int a = (int)((col >> 24) & 0xFF);
		a = (int)((float)a * mul);
		if (a < 0) a = 0;
		if (a > 255) a = 255;
		return (col & 0x00FFFFFFu) | ((ImU32)a << 24);
	}

	static void TextShadowed(ImDrawList* dl, const ImVec2& pos, ImU32 col, const char* text)
	{
		const ImU32 shadow = IM_COL32(0, 0, 0, (int)((col >> 24) & 0xFF));
		dl->AddText(ImVec2(pos.x + 1.0f, pos.y + 1.0f), shadow, text);
		dl->AddText(pos, col, text);
	}

	void Draw()
	{
		const Settings::GameplayPrefs& gp = Settings::Current.Gameplay;
		if (!gp.Esp && !gp.Crosshair && !gp.FovCircle)
			return;

		ImDrawList* dl = ImGui::GetBackgroundDrawList();
		const ImVec2 disp = ImGui::GetIO().DisplaySize;
		const float opacity = (float)gp.EspOpacity / 100.0f;

		const ImU32 colVisible = WithAlpha(
			IM_COL32((gp.EspColorVisible >> 16) & 0xFF, (gp.EspColorVisible >> 8) & 0xFF,
				gp.EspColorVisible & 0xFF, 255), opacity);
		const ImU32 colHidden = WithAlpha(
			IM_COL32((gp.EspColorHidden >> 16) & 0xFF, (gp.EspColorHidden >> 8) & 0xFF,
				gp.EspColorHidden & 0xFF, 255), opacity);
		const ImU32 colText = WithAlpha(IM_COL32(255, 255, 255, 255), opacity);

		if (gp.Esp)
		{
			for (const Entity& e : g_entities)
			{
				const ImU32 col = e.visible ? colVisible : colHidden;

				// Box: from the projected head/foot span.  Both foot bones and
				// the head must project; anything less is not enough geometry
				// to invent a box from.
				float topY = 0.0f, botY = 0.0f, cx = 0.0f;
				bool boxOk = e.boneOk[Bone_Head];
				if (boxOk)
				{
					topY = e.boneY[Bone_Head];
					cx = e.boneX[Bone_Head];
					botY = topY;
					int feet = 0;
					float footY = 0.0f;
					if (e.boneOk[Bone_L_Foot]) { footY += e.boneY[Bone_L_Foot]; ++feet; }
					if (e.boneOk[Bone_R_Foot]) { footY += e.boneY[Bone_R_Foot]; ++feet; }
					if (feet > 0)
						botY = footY / (float)feet;
					else
						boxOk = false;
				}
				if (boxOk)
				{
					const float h = (botY - topY) * 1.18f;
					if (h > 4.0f)
					{
						const float w = h * 0.52f;
						const ImVec2 mn(cx - w * 0.5f, topY - h * 0.06f);
						const ImVec2 mx(cx + w * 0.5f, topY - h * 0.06f + h);
						if (gp.EspBoxes)
							dl->AddRect(mn, mx, col, 0.0f, 0, 1.5f);

						if (gp.EspHealth)
						{
							const float barW = 3.0f;
							const ImVec2 b0(mn.x - barW - 2.0f, mx.y);
							const ImVec2 b1(mn.x - 2.0f, mn.y);
							dl->AddRectFilled(b0, b1, IM_COL32(0, 0, 0, (int)(160 * opacity)));
							const float fh = (b1.y - b0.y) * e.hpFrac;
							const int r = (int)(255.0f * (1.0f - e.hpFrac));
							const int g = (int)(220.0f * e.hpFrac);
							dl->AddRectFilled(ImVec2(b0.x + 1.0f, b1.y - fh),
								ImVec2(b1.x - 1.0f, b1.y),
								WithAlpha(IM_COL32(r, g, 60, 255), opacity));
						}

						if (gp.EspNames || gp.EspDistance || gp.EspVehicles)
						{
							char line[96];
							line[0] = '\0';
							if (gp.EspNames && e.name[0] != '\0')
								snprintf(line, sizeof(line), "%s", e.name);
							char tail[48];
							tail[0] = '\0';
							if (gp.EspDistance)
								snprintf(tail, sizeof(tail), " [%.0fm]", e.dist);
							char veh[16];
							veh[0] = '\0';
							if (gp.EspVehicles && e.vehicle != 0)
								snprintf(veh, sizeof(veh), " (vehicle)");
							char text[160];
							snprintf(text, sizeof(text), "%s%s%s", line, tail, veh);
							if (text[0] != '\0')
							{
								const ImVec2 ts = ImGui::CalcTextSize(text);
								TextShadowed(dl, ImVec2(cx - ts.x * 0.5f, mn.y - ts.y - 2.0f),
									colText, text);
							}
						}
					}
				}

				if (gp.EspSkeleton && e.hasBones)
				{
					for (const auto& link : kBoneLinks)
					{
						if (!e.boneOk[link.a] || !e.boneOk[link.b])
							continue;
						dl->AddLine(ImVec2(e.boneX[link.a], e.boneY[link.a]),
							ImVec2(e.boneX[link.b], e.boneY[link.b]),
							col, 1.5f);
					}
				}
			}
		}

		// Crosshair: a dot or a short cross at the exact screen centre.
		if (gp.Crosshair)
		{
			const ImVec2 c(disp.x * 0.5f, disp.y * 0.5f);
			const float s = (float)gp.CrossSize;
			const ImU32 col = WithAlpha(IM_COL32(255, 255, 255, 230), opacity);
			if (gp.CrossStyle == 0)
			{
				dl->AddCircleFilled(c, s * 0.5f, IM_COL32(0, 0, 0, 180), 16);
				dl->AddCircleFilled(c, s * 0.5f - 1.0f, col, 16);
			}
			else
			{
				dl->AddLine(ImVec2(c.x - s, c.y), ImVec2(c.x - s * 0.35f, c.y), col, 2.0f);
				dl->AddLine(ImVec2(c.x + s * 0.35f, c.y), ImVec2(c.x + s, c.y), col, 2.0f);
				dl->AddLine(ImVec2(c.x, c.y - s), ImVec2(c.x, c.y - s * 0.35f), col, 2.0f);
				dl->AddLine(ImVec2(c.x, c.y + s * 0.35f), ImVec2(c.x, c.y + s), col, 2.0f);
			}
		}

		// Aim-assist FOV circle: the same limit the aimbot filters against,
		// drawn as a circle around the screen centre.
		if (gp.FovCircle)
		{
			const ImVec2 c(disp.x * 0.5f, disp.y * 0.5f);
			const float radius = disp.y * ((float)gp.AimFov / 100.0f) * 0.5f;
			if (radius > 1.0f)
				dl->AddCircle(c, radius, WithAlpha(IM_COL32(93, 156, 214, 160), opacity), 64, 1.5f);
		}
	}
}
