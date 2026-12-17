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

	void Tick()
	{
		const Settings::GameplayPrefs& gp = Settings::Current.Gameplay;

		if (!Game::Ready())
		{
			// Bridge lost after having been on: undo what can be undone.
			if (g_godWasOn || g_vgodWasOn || g_dmgWasOn || g_seatbeltWasOn || g_engineWasOn)
			{
				g_godWasOn = g_vgodWasOn = g_dmgWasOn = g_seatbeltWasOn = g_engineWasOn = false;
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
}
