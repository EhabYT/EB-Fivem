#include "aimbot.h"
#include "esp.h"
#include "game_bridge.h"
#include "menu.h"
#include "settings.h"

#include "imgui/imgui.h"

#include <Windows.h>

#include <cmath>

extern HWND window;   // main.cpp: the host swap-chain window

namespace
{
	bool GameWindowActive()
	{
		return window != NULL && GetForegroundWindow() == window;
	}

	// Screen position of an entity's head bone in 0..1 fractions, from the
	// list Esp::Tick() built this frame.
	bool TargetScreen(const Esp::Entity& e, float& sx, float& sy)
	{
		if (!e.boneOk[Esp::Bone_Head])
			return false;
		sx = e.boneX[Esp::Bone_Head];
		sy = e.boneY[Esp::Bone_Head];
		return true;
	}
}

namespace Aimbot
{
	// Probe state: measures screen-fraction-per-degree for yaw and pitch once
	// per aim activation, by nudging the camera 2 degrees and watching where
	// the target's head lands.  The servo then divides the measured error by
	// the measured sensitivity - the sign of every correction follows from the
	// measurement, never from an assumed rotation convention.
	enum class Probe
	{
		Idle,
		ArmYaw,
		MeasureYaw,
		ArmPitch,
		MeasurePitch,
		Done,
	};

	static Probe g_probe = Probe::Idle;
	static int   g_probePed = 0;
	static float g_probeS0x = 0.0f, g_probeS0y = 0.0f;
	static float g_probeYaw0 = 0.0f, g_probePitch0 = 0.0f;
	static float g_kx = 0.0f, g_ky = 0.0f;   // screen fraction per degree

	static int   g_target = 0;               // sticky target ped handle

	static void ReleaseTarget()
	{
		g_target = 0;
		g_probe = Probe::Idle;
		g_kx = 0.0f;
		g_ky = 0.0f;
	}

	static void InjectMouse(float dx, float dy)
	{
		INPUT in;
		ZeroMemory(&in, sizeof(in));
		in.type = INPUT_MOUSE;
		in.mi.dx = (LONG)dx;
		in.mi.dy = (LONG)dy;
		in.mi.dwFlags = MOUSEEVENTF_MOVE;
		SendInput(1, &in, sizeof(INPUT));
	}

	void Tick()
	{
		const Settings::GameplayPrefs& gp = Settings::Current.Gameplay;

		const bool active = gp.Aimbot != 0
			&& Game::Ready()
			&& !Menu::IsMenuOpen
			&& GameWindowActive()
			&& (gp.AimKey == 0 || (GetAsyncKeyState(gp.AimKey) & 0x8000) != 0);

		if (!active)
		{
			ReleaseTarget();
			return;
		}

		const ImVec2 disp = ImGui::GetIO().DisplaySize;
		if (disp.x <= 0.0f || disp.y <= 0.0f)
			return;

		const float radiusPx = disp.y * ((float)gp.AimFov / 100.0f) * 0.5f;
		const float cx = disp.x * 0.5f;
		const float cy = disp.y * 0.5f;

		// ---- target selection (sticky while valid) ----
		const std::vector<Esp::Entity>& list = Esp::List();
		const Esp::Entity* best = nullptr;
		float bestD = 0.0f;

		for (const Esp::Entity& e : list)
		{
			if (e.dead || e.dist > (float)gp.AimDistance)
				continue;
			if (gp.AimVisible && !e.visible)
				continue;
			float sx = 0.0f, sy = 0.0f;
			if (!TargetScreen(e, sx, sy))
				continue;
			const float px = sx * disp.x - cx;
			const float py = sy * disp.y - cy;
			const float d = std::sqrt(px * px + py * py);
			if (d > radiusPx)
				continue;

			if (e.ped == g_target)
			{
				best = &e;
				bestD = d;
				break;   // keep the sticky target
			}
			if (best == nullptr || d < bestD)
			{
				best = &e;
				bestD = d;
			}
		}

		if (best == nullptr)
		{
			ReleaseTarget();
			return;
		}
		if (best->ped != g_target)
		{
			// New target: re-run the sensitivity probe for it.
			g_target = best->ped;
			g_probe = Probe::ArmYaw;
			g_kx = 0.0f;
			g_ky = 0.0f;
		}

		float sx = 0.0f, sy = 0.0f;
		if (!TargetScreen(*best, sx, sy))
		{
			ReleaseTarget();
			return;
		}

		if (gp.AimMode == 1)
		{
			// ---- mouse movement mode: proportional, screen-error driven ----
			const float gain = 2.2f / (float)gp.AimSmooth;
			float dx = (sx * disp.x - cx) * gain;
			float dy = (sy * disp.y - cy) * gain;
			if (dx > 240.0f) dx = 240.0f;
			if (dx < -240.0f) dx = -240.0f;
			if (dy > 240.0f) dy = 240.0f;
			if (dy < -240.0f) dy = -240.0f;
			if (dx != 0.0f || dy != 0.0f)
				InjectMouse(dx, dy);
			return;
		}

		// ---- camera write mode: probe once per activation, then servo ----
		switch (g_probe)
		{
		case Probe::ArmYaw:
		{
			g_probeS0x = sx;
			g_probeS0y = sy;
			g_probeYaw0 = Game::GetGameplayCamRot().z;
			Game::SetGameplayCamRawYaw(g_probeYaw0 + 2.0f);
			g_probe = Probe::MeasureYaw;
			return;
		}
		case Probe::MeasureYaw:
		{
			g_kx = (sx - g_probeS0x) / 2.0f;
			g_probeS0x = sx;
			g_probeS0y = sy;
			g_probePitch0 = Game::GetGameplayCamRot().x;
			Game::SetGameplayCamRawPitch(g_probePitch0 + 2.0f);
			g_probe = Probe::MeasurePitch;
			return;
		}
		case Probe::MeasurePitch:
		{
			g_ky = (sy - g_probeS0y) / 2.0f;
			g_probe = Probe::Done;
			return;
		}
		default:
			break;
		}

		if (g_probe != Probe::Done || g_kx == 0.0f || g_ky == 0.0f)
			return;

		const float errX = sx - 0.5f;
		const float errY = sy - 0.5f;
		const float gain = 1.0f / (float)gp.AimSmooth;

		float dYaw = -(errX / g_kx) * gain;
		float dPitch = -(errY / g_ky) * gain;
		if (dYaw > 6.0f) dYaw = 6.0f;
		if (dYaw < -6.0f) dYaw = -6.0f;
		if (dPitch > 6.0f) dPitch = 6.0f;
		if (dPitch < -6.0f) dPitch = -6.0f;

		const Game::Vec3 rot = Game::GetGameplayCamRot();
		if (dYaw != 0.0f)
			Game::SetGameplayCamRawYaw(rot.z + dYaw);
		if (dPitch != 0.0f)
			Game::SetGameplayCamRawPitch(rot.x + dPitch);
	}
}
