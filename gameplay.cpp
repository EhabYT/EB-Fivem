#include "gameplay.h"

#include "activity.h"
#include "aimbot.h"
#include "esp.h"
#include "features.h"
#include "game_bridge.h"
#include "gui.h"
#include "menu.h"
#include "menu_style.h"
#include "settings.h"
#include "toasts.h"   // row 263 - action feedback on the new buttons

#include "imgui/imgui.h"

#include <Windows.h>
#include <cstdio>   // row 262 - snprintf for the stack row labels

#include <string>

// Tab implementation notes:
//
// * The bridge status line at the top is the honesty anchor for the whole
//   tab: it states exactly what the runtime self-test proved, and every
//   control below is inert while the bridge is not ready.  Nothing on this
//   tab claims a capability the build does not have.
// * Key-bind capture here allows mouse buttons (an aim key is naturally a
//   mouse button), unlike Config's toggle-key capture which refuses them -
//   the toggle must not flip on click, but the aim key may live on one.

namespace Gameplay
{
	static int*  g_captureSlot = nullptr;
	static double g_captureArmT = -1.0;

	bool IsCapturing()
	{
		return g_captureSlot != nullptr;
	}

	// ------------------------------------------------------------------
	// Small row helpers, mirroring the Config tab's label-then-frame rows
	// (row 259 pattern).
	// ------------------------------------------------------------------
	static bool ToggleInt(const char* label, int* v, const char* tip = nullptr)
	{
		bool b = *v != 0;
		const bool changed = Gui::Toggle(label, &b);
		if (changed)
			*v = b ? 1 : 0;
		if (tip != nullptr && ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", tip);
		return changed;
	}

	static bool SliderRow(const char* label, const char* id, int* v,
		int lo, int hi, const char* fmt)
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(label);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1);
		float f = (float)*v;
		const bool changed = ImGui::SliderFloat(id, &f, (float)lo, (float)hi, fmt);
		if (changed)
		{
			const float r = f >= 0.0f ? f + 0.5f : f - 0.5f;
			*v = (int)r;
		}
		return changed;
	}

	static bool ComboRow(const char* label, const char* id, int* v,
		const char* const* items, int count)
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(label);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1);
		return ImGui::Combo(id, v, items, count);
	}

	static void KeyBindRow(const char* label, const char* id, int* vk,
		const char* zeroLabel, const char* tip)
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(label);
		ImGui::SameLine();

		// Row 262 - one stack buffer per row: the std::string built and
		// appended on every frame of every key-bind row.
		const bool armed = (g_captureSlot == vk);
		const char* base = armed ? "press any key... (ESC)"
			: (*vk == 0 ? zeroLabel : Settings::KeyName(*vk));
		char text[96];
		snprintf(text, sizeof(text), "%s%s", base, id);

		if (ImGui::Button(text,
			ImVec2(ImGui::GetContentRegionAvail().x, Settings::Px(30.0f))))
		{
			if (armed)
			{
				g_captureSlot = nullptr;
			}
			else
			{
				g_captureSlot = vk;
				g_captureArmT = ImGui::GetTime();
				// Drain the pressed-since-last-read bits: the click that armed
				// this capture must not bind itself on the next scan.
				for (int k = 1; k < 256; ++k)
					GetAsyncKeyState(k);
			}
		}
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", armed
				? "Press the key to bind.\nESC clears the binding.\nMouse buttons can be bound here."
				: tip);
	}

	static void ColorRow(const char* label, const char* id, int* rgb)
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(label);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1);
		float col[3] = {
			(float)((*rgb >> 16) & 0xFF) / 255.0f,
			(float)((*rgb >> 8) & 0xFF) / 255.0f,
			(float)(*rgb & 0xFF) / 255.0f,
		};
		if (ImGui::ColorEdit3(id, col, ImGuiColorEditFlags_NoInputs))
		{
			const int r = (int)(col[0] * 255.0f + 0.5f);
			const int g = (int)(col[1] * 255.0f + 0.5f);
			const int b = (int)(col[2] * 255.0f + 0.5f);
			*rgb = (r << 16) | (g << 8) | b;
		}
	}

	// Row 263 - a one-shot action button: label left, button right carrying
	// its own stable id (the row-257 rule).
	static bool ActionRow(const char* label, const char* text, const char* id, const char* tip)
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(label);
		ImGui::SameLine();
		char btn[96];
		snprintf(btn, sizeof(btn), "%s%s", text, id);
		const bool clicked = ImGui::Button(btn,
			ImVec2(ImGui::GetContentRegionAvail().x, Settings::Px(30.0f)));
		if (tip && ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", tip);
		return clicked;
	}

	// Row 268 - a text input row: label left, input frame filling the rest.
	static bool InputRow(const char* label, const char* id, char* buf, size_t bufLen,
		const char* tip)
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(label);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1);
		const bool changed = ImGui::InputText(id, buf, bufLen);
		if (tip && ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", tip);
		return changed;
	}

	// Row 270: styling rows live-preview on the car - the setter runs while
	// the widget is active, the value persists on release, and the refusal
	// (on foot / no bridge) lands once at edit end instead of per frame.
	static void StyleFeedback(Features::ActionResult r)
	{
		if (r == Features::ActionResult::NoVehicle)
		{
			Activity::Push("Gameplay: style refused - you are on foot.");
			Toasts::Push(Toasts::Warn, "You are on foot - nothing to style.");
		}
		else if (r == Features::ActionResult::NoBridge)
		{
			Activity::Push("Gameplay: style refused - the bridge is not connected.");
			Toasts::Push(Toasts::Warn, "Native bridge not available.");
		}
	}

	static bool StyleSlider(const char* label, const char* id, int* v, int lo, int hi,
		const char* fmt, Features::ActionResult (*apply)(), const char* tip = nullptr)
	{
		if (!SliderRow(label, id, v, lo, hi, fmt))
			return false;
		const Features::ActionResult r = apply();
		if (ImGui::IsItemDeactivatedAfterEdit())
		{
			Settings::Save();
			StyleFeedback(r);
		}
		if (tip && ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", tip);
		return true;
	}

	static bool StyleCombo(const char* label, const char* id, int* v,
		const char* const* items, int count, Features::ActionResult (*apply)(),
		const char* tip = nullptr)
	{
		if (!ComboRow(label, id, v, items, count))
			return false;
		Settings::Save();
		StyleFeedback(apply());
		if (tip && ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", tip);
		return true;
	}

	// ------------------------------------------------------------------
	// Per-frame driver
	// ------------------------------------------------------------------
	void Tick()
	{
		Game::EnsureReady();

		// Row 266: the async model loads (spawn vehicle / change model)
		// report their outcome here, once the request completes.
		switch (Features::PollLoadStatus())
		{
		case Features::LoadStatus::Spawned:
			Activity::Push("Gameplay: vehicle spawned.");
			Toasts::Push(Toasts::Success, "Vehicle spawned.");
			break;
		case Features::LoadStatus::ModelChanged:
			Activity::Push("Gameplay: player model changed.");
			Toasts::Push(Toasts::Success, "Player model changed.");
			break;
		case Features::LoadStatus::Failed:
			Activity::Push("Gameplay: model failed to load.");
			Toasts::Push(Toasts::Warn, "Model failed to load.");
			break;
		default:
			break;
		}

		// Announce the bridge outcome once per session, so the activity log
		// records what this build could actually reach.
		static bool announcedReady = false;
		static bool announcedMissing = false;
		if (!announcedReady && Game::Ready())
		{
			announcedReady = true;
			Activity::Push(std::string("Gameplay: native bridge connected - ")
				+ Game::StateText());
		}
		if (!announcedMissing && Game::State() == Game::BridgeState::Missing)
		{
			announcedMissing = true;
			Activity::Push("Gameplay: native bridge unavailable on this build - features disabled.");
		}

		Esp::Tick();
		Aimbot::Tick();
		Features::Tick();
		Esp::Draw();
	}

	// ------------------------------------------------------------------
	// Tab body
	// ------------------------------------------------------------------
	void Render()
	{
		// Capture retirement: half a second without a Gameplay frame means the
		// user left the tab (same gap heuristic Config uses).
		static double lastHere = -1.0;
		const double hereNow = ImGui::GetTime();
		static double modalHere = 0.0;
		const double mNow = Gui::ModalSeconds();
		const double gapHere = (hereNow - lastHere) - (mNow - modalHere);
		modalHere = mNow;
		if (lastHere >= 0.0 && gapHere > 0.5)
			g_captureSlot = nullptr;
		lastHere = hereNow;

		// While a capture is armed, every press is a binding candidate.
		if (g_captureSlot != nullptr && hereNow - g_captureArmT > 0.25)
		{
			if ((GetAsyncKeyState(VK_ESCAPE) & 1) != 0)
			{
				*g_captureSlot = 0;
				g_captureSlot = nullptr;
				Settings::Save();
			}
			else
			{
				for (int vk = 1; vk < 256; ++vk)
				{
					if (vk == VK_ESCAPE)
						continue;
					if ((GetAsyncKeyState(vk) & 1) != 0)
					{
						*g_captureSlot = vk;
						g_captureSlot = nullptr;
						Settings::Save();
						break;
					}
				}
			}
		}

		Gui::SectionTitle("Gameplay", "##gameplay_seperator_0");

		// Honesty anchor: what the self-test proved, and nothing more.
		switch (Game::State())
		{
		case Game::BridgeState::Ready:
			ImGui::TextColored(ImColor(120, 220, 130, 255), "%s", Game::StateText());
			break;
		case Game::BridgeState::Missing:
			ImGui::TextColored(ImColor(255, 193, 7, 255), "%s", Game::StateText());
			break;
		default:
			ImGui::TextColored(ColMuted, "%s", Game::StateText());
			break;
		}
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip(
				"The bridge calls the game's own native functions from inside the\n"
				"process (fx::ScriptEngine::CallNativeHandler), resolved at runtime -\n"
				"no build-specific addresses.  When it is unavailable, every control\n"
				"below is inert and says so instead of pretending.");
		}
		ImGui::TextDisabled("Controls below drive live game state while a session is running.");
		ImGui::Spacing();

		const bool ready = Game::Ready();
		if (!ready)
			ImGui::BeginDisabled();

		Settings::GameplayPrefs& gp = Settings::Current.Gameplay;

		const ImVec2 avail = ImGui::GetContentRegionAvail();
		const float colW = (avail.x - Settings::Px(12.0f)) * 0.5f;

		ImGui::BeginChild("##gameplay_left", ImVec2(colW, avail.y), ImGuiChildFlags_None);
		{
			Gui::SectionTitle("Aimbot", "##gp_seperator_aim");
			if (ToggleInt("Enabled", &gp.Aimbot,
				"Steers your aim at the nearest valid player inside the FOV circle."))
			{
				Settings::Save();
				Activity::Push(gp.Aimbot ? "Gameplay: aimbot on." : "Gameplay: aimbot off.");
			}
			KeyBindRow("Activation key", "###gp_aimkey", &gp.AimKey, "Always on",
				"Hold this key to aim (0 / \"Always on\" keeps it active).\nESC while pressing clears the binding.");
			{
				static const char* const kModes[] = { "Camera write", "Mouse movement" };
				if (ComboRow("Steering", "###gp_aimmode", &gp.AimMode, kModes, 2))
					Settings::Save();
			}
			{
				static const char* const kBones[] = { "Head", "Chest", "Pelvis" };
				if (ComboRow("Target bone", "###gp_aimbone", &gp.AimBone, kBones, 3))
					Settings::Save();
			}
			if (SliderRow("Aim FOV", "###gp_aimfov", &gp.AimFov, 1, 50, "%.0f%% of screen"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Smoothing", "###gp_aimsmooth", &gp.AimSmooth, 1, 20, "%.0f"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Max distance", "###gp_aimdist", &gp.AimDistance, 25, 2000, "%.0f m"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (ToggleInt("Visible only", &gp.AimVisible,
				"Require a clear line of sight to the target."))
				Settings::Save();

			ImGui::Spacing();
			Gui::SectionTitle("ESP", "##gp_seperator_esp");
			if (ToggleInt("Enabled", &gp.Esp))
			{
				Settings::Save();
				Activity::Push(gp.Esp ? "Gameplay: ESP on." : "Gameplay: ESP off.");
			}
			if (ToggleInt("Boxes", &gp.EspBoxes)) Settings::Save();
			if (ToggleInt("Skeletons", &gp.EspSkeleton)) Settings::Save();
			if (ToggleInt("Names", &gp.EspNames)) Settings::Save();
			if (ToggleInt("Health bars", &gp.EspHealth)) Settings::Save();
			if (ToggleInt("Distances", &gp.EspDistance)) Settings::Save();
			if (ToggleInt("Vehicle tags", &gp.EspVehicles)) Settings::Save();
			if (SliderRow("Max distance", "###gp_espdistmax", &gp.EspDistanceMax, 25, 2000, "%.0f m"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Opacity", "###gp_espop", &gp.EspOpacity, 20, 100, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			ColorRow("Visible colour", "###gp_colvis", &gp.EspColorVisible);
			if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			ColorRow("Hidden colour", "###gp_colhid", &gp.EspColorHidden);
			if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
		}
		ImGui::EndChild();
		ImGui::SameLine();

		ImGui::BeginChild("##gameplay_right", ImVec2(0, avail.y), ImGuiChildFlags_None);
		{
			Gui::SectionTitle("Combat", "##gp_seperator_combat");
			if (ToggleInt("Triggerbot", &gp.Triggerbot,
				"Fires at the player the free-aim is on, with the shot delay below."))
			{
				Settings::Save();
				Activity::Push(gp.Triggerbot ? "Gameplay: triggerbot on." : "Gameplay: triggerbot off.");
			}
			if (ToggleInt("Triggerbot: visible only", &gp.TriggerVisible)) Settings::Save();
			if (SliderRow("Triggerbot: shot delay", "###gp_trigdelay", &gp.TriggerDelay, 0, 2000, "%.0f ms"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (ToggleInt("Godmode", &gp.Godmode, "You and your ped take no damage."))
			{
				Settings::Save();
				Activity::Push(gp.Godmode ? "Gameplay: godmode on." : "Gameplay: godmode off.");
			}
			if (ToggleInt("Vehicle invincibility", &gp.VehicleGod)) Settings::Save();
			if (SliderRow("Weapon damage", "###gp_dmg", &gp.WeaponDamage, 100, 1000, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (ToggleInt("Infinite ammo", &gp.InfiniteAmmo,
				"The weapon in hand never runs out.")) Settings::Save();
			if (ToggleInt("Infinite clip", &gp.InfiniteClip,
				"The magazine never runs out - no reloads.")) Settings::Save();
			if (ToggleInt("Explosive ammo", &gp.ExplosiveAmmo,
				"Shots explode on impact while this is on.")) Settings::Save();
			if (ToggleInt("Fire ammo", &gp.FireAmmo,
				"Shots set what they hit on fire while this is on.")) Settings::Save();
			if (ToggleInt("Explosive melee", &gp.ExplosiveMelee,
				"Melee hits explode while this is on.")) Settings::Save();
			if (SliderRow("Melee damage", "###gp_mdmg", &gp.MeleeDamage, 100, 1000, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Incoming damage", "###gp_idmg", &gp.IncomingDamage, 0, 200, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Vehicle damage", "###gp_vdmg", &gp.VehicleDamage, 100, 1000, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Incoming vehicle damage", "###gp_ivdmg", &gp.IncomingVehicleDamage, 0, 200, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();

			ImGui::Spacing();
			Gui::SectionTitle("Player", "##gp_seperator_player");
			if (ToggleInt("Never wanted", &gp.NeverWanted,
				"Wanted level stays at zero; the stock ceiling (5) returns when this goes off."))
			{
				Settings::Save();
				Activity::Push(gp.NeverWanted ? "Gameplay: never wanted on." : "Gameplay: never wanted off.");
			}
			if (SliderRow("Wanted level", "###gp_wanted", &gp.WantedLevel, 0, 5, "%.0f"))
			{
				Features::SetWantedLevel(gp.WantedLevel);   // applies while dragging
				if (ImGui::IsItemDeactivatedAfterEdit())
				{
					Settings::Save();
					char msg[64];
					snprintf(msg, sizeof(msg), "Gameplay: wanted level set to %d.", gp.WantedLevel);
					Activity::Push(msg);
				}
			}
			if (ToggleInt("Police ignore", &gp.PoliceIgnore)) Settings::Save();
			if (ToggleInt("Everyone ignore", &gp.EveryoneIgnore,
				"Everyone - not just the police - pretends you are not there."))
				Settings::Save();
			if (ToggleInt("Invisibility", &gp.Invisibility,
				"Your ped is not drawn - to you or anyone else.")) Settings::Save();
			if (ToggleInt("No ragdoll", &gp.NoRagdoll)) Settings::Save();
			if (ToggleInt("Never drown", &gp.NeverDrown,
				"You do not run out of breath or die underwater.")) Settings::Save();
			if (ToggleInt("Bullet proof", &gp.ProofBullet,
				"No bullet damage.")) Settings::Save();
			if (ToggleInt("Fire proof", &gp.ProofFire,
				"No fire damage.")) Settings::Save();
			if (ToggleInt("Explosion proof", &gp.ProofExplosion,
				"No explosion damage.")) Settings::Save();
			if (ToggleInt("Collision proof", &gp.ProofCollision,
				"No collision damage.")) Settings::Save();
			if (ToggleInt("Melee proof", &gp.ProofMelee,
				"No melee damage.")) Settings::Save();
			if (ToggleInt("Steam proof", &gp.ProofSteam,
				"No steam damage.")) Settings::Save();
			if (ToggleInt("Water proof", &gp.ProofWater,
				"Water damage, not drowning - Never drown covers the breath meter."))
				Settings::Save();
			if (ToggleInt("No critical hits", &gp.NoCrit,
				"Headshots hit like torso shots (the documented effect).")) Settings::Save();
			if (ToggleInt("Only player damage", &gp.OnlyPlayerDamage,
				"Only players can hurt you - NPCs and the world cannot.")) Settings::Save();
			StyleSlider("Transparency", "###gp_alpha", &gp.Transparency, 0, 255, "%.0f",
				[]() { return Features::SetTransparency(
					Settings::Current.Gameplay.Transparency); },
				"0 = invisible, 255 = opaque. The game updates alpha in steps of 51.");
			if (ToggleInt("No collision", &gp.NoCollision,
				"Walk through props and vehicles - physics stay on, so you do not fall through the world."))
				Settings::Save();
			if (ToggleInt("Freeze position", &gp.FreezePos,
				"Locks your coordinates; teleports still move you (the documented behaviour)."))
				Settings::Save();
			if (ToggleInt("Keep weapons on death", &gp.KeepWeapons,
				"Your ped drops no weapons when killed.")) Settings::Save();
			if (SliderRow("Walk speed", "###gp_wkspd", &gp.WalkSpeed, 10, 1000, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (ActionRow("Clean ped", "Clean", "###gp_cleanped",
				"Washes the blood and damage decals off your ped."))
			{
				switch (Features::CleanPed())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: ped cleaned.");
					Toasts::Push(Toasts::Success, "Ped cleaned.");
					break;
				default:
					Activity::Push("Gameplay: clean refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}

			if (ToggleInt("Zero gravity", &gp.ZeroGravity,
				"Gravity stops acting on you - you keep whatever momentum you have."))
				Settings::Save();
			if (SliderRow("Run speed", "###gp_runspeed", &gp.RunSpeed, 100, 300, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Fast swim", "###gp_swim", &gp.FastSwim, 100, 300, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Health regen", "###gp_hregen", &gp.HealthRegen, 0, 200, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Health regen limit", "###gp_hcap", &gp.HealthRegenCap, 0, 100, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Noise level", "###gp_noise", &gp.NoiseLevel, 0, 200, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Sneaking noise", "###gp_sneak", &gp.SneakNoise, 0, 200, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (ToggleInt("Infinite stamina", &gp.InfiniteStamina,
				"Stamina stays full while this is on.")) Settings::Save();
			if (ToggleInt("Auto revive", &gp.AutoRevive,
				"Brings you back to full health when you die - where you fell."))
				Settings::Save();
			{
				static const char* kModelLabels[6] = { nullptr };
				if (!kModelLabels[0])
					for (int i = 0; i < Features::PlayerModelCount(); ++i)
						kModelLabels[i] = Features::PlayerModelLabel(i);
				if (ComboRow("Model", "###gp_modelm", &gp.ModelPick,
					kModelLabels, Features::PlayerModelCount()))
					Settings::Save();
			}
			if (ActionRow("Change model", "Apply", "###gp_model",
				"Streams the model in, then swaps your ped over to it."))
			{
				switch (Features::ChangeModel(gp.ModelPick))
				{
				case Features::ActionResult::Ok:
				{
					char msg[96];
					snprintf(msg, sizeof(msg), "Gameplay: requesting model %s.",
						Features::PlayerModelLabel(gp.ModelPick));
					Activity::Push(msg);
					break;
				}
				case Features::ActionResult::BadArg:
					Activity::Push("Gameplay: model refused - invalid selection.");
					Toasts::Push(Toasts::Warn, "Invalid model selection.");
					break;
				default:
					Activity::Push("Gameplay: model refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Restore health", "Heal", "###gp_heal",
				"Sets your health back to maximum."))
			{
				switch (Features::Heal())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: health restored.");
					Toasts::Push(Toasts::Success, "Health restored.");
					break;
				default:
					Activity::Push("Gameplay: heal refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Restore armor", "Fill", "###gp_armor",
				"Sets your armour to 100."))
			{
				switch (Features::FillArmor())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: armor filled.");
					Toasts::Push(Toasts::Success, "Armor filled.");
					break;
				default:
					Activity::Push("Gameplay: armor refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Extinguish", "Out", "###gp_exting",
				"Puts out the flames on you."))
			{
				switch (Features::Extinguish())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: fire put out.");
					Toasts::Push(Toasts::Success, "Fire put out.");
					break;
				default:
					Activity::Push("Gameplay: extinguish refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Reset ped", "Reset", "###gp_resped",
				"Stops whatever animation or task your ped is stuck in."))
			{
				switch (Features::ResetPed())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: ped tasks cleared.");
					Toasts::Push(Toasts::Success, "Ped reset.");
					break;
				default:
					Activity::Push("Gameplay: reset refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Teleport forward", "Go", "###gp_tpforward",
				"Moves you 10 metres in the direction you face."))
			{
				switch (Features::TeleportForward())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: teleported 10 m forward.");
					Toasts::Push(Toasts::Success, "Teleported 10 m forward.");
					break;
				default:
					Activity::Push("Gameplay: teleport refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Set waypoint here", "Mark", "###gp_wpthere",
				"Drops a map waypoint where you are standing."))
			{
				switch (Features::SetWaypointHere())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: waypoint set at your position.");
					Toasts::Push(Toasts::Success, "Waypoint set here.");
					break;
				default:
					Activity::Push("Gameplay: waypoint refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Teleport to waypoint", "Teleport", "###gp_tpwp",
				"Moves you to the waypoint on the map."))
			{
				switch (Features::TeleportToWaypoint())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: teleported to the map waypoint.");
					Toasts::Push(Toasts::Success, "Teleported to the map waypoint.");
					break;
				case Features::ActionResult::NoWaypoint:
					Activity::Push("Gameplay: teleport refused - no waypoint on the map.");
					Toasts::Push(Toasts::Warn, "No waypoint set on the map.");
					break;
				default:
					Activity::Push("Gameplay: teleport refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}

			ImGui::Spacing();
			Gui::SectionTitle("Vehicle & Movement", "##gp_seperator_veh");
			KeyBindRow("Speed boost key", "###gp_boostkey", &gp.BoostKey, "Off",
				"Hold this key in a vehicle to push it to the boost speed.\nESC while pressing clears the binding.");
			if (SliderRow("Boost speed", "###gp_boostspeed", &gp.BoostSpeed, 20, 400, "%.0f km/h"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			KeyBindRow("Fly key", "###gp_flykey", &gp.FlyKey, "Off",
				"Hold this key to move in the direction you look - on foot or in\na vehicle. ESC while pressing clears the binding.");
			if (SliderRow("Fly speed", "###gp_flyspd", &gp.FlySpeed, 10, 500, "%.0f km/h"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Engine power", "###gp_engpow", &gp.EnginePower, 0, 200, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (ToggleInt("Super jump", &gp.SuperJump)) Settings::Save();
			if (ToggleInt("Seatbelt", &gp.Seatbelt,
				"Stay in the vehicle through collisions and hard stops."))
				Settings::Save();
			if (ToggleInt("Bulletproof tires", &gp.BulletproofTires,
				"Tyres do not burst on the vehicle you are in.")) Settings::Save();
			if (ToggleInt("Invisible vehicle", &gp.InvisibleVehicle,
				"The vehicle you are in is not drawn.")) Settings::Save();
			if (ToggleInt("Drift mode", &gp.DriftMode,
				"Less grip - the vehicle slides like it is on ice.")) Settings::Save();
			if (ToggleInt("No vehicle explosion", &gp.NoVehicleExplosion,
				"The vehicle you are in does not explode from heavy damage."))
				Settings::Save();
			if (ActionRow("Repair vehicle", "Repair", "###gp_repair",
				"Restores body, engine and wheels of the vehicle you are in."))
			{
				switch (Features::RepairVehicle())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: vehicle repaired.");
					Toasts::Push(Toasts::Success, "Vehicle repaired.");
					break;
				case Features::ActionResult::NoVehicle:
					Activity::Push("Gameplay: repair refused - you are on foot.");
					Toasts::Push(Toasts::Warn, "You are on foot - nothing to repair.");
					break;
				default:
					Activity::Push("Gameplay: repair refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Clean vehicle", "Clean", "###gp_clean",
				"Removes the dirt layer of the vehicle you are in."))
			{
				switch (Features::CleanVehicle())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: vehicle cleaned.");
					Toasts::Push(Toasts::Success, "Vehicle cleaned.");
					break;
				case Features::ActionResult::NoVehicle:
					Activity::Push("Gameplay: clean refused - you are on foot.");
					Toasts::Push(Toasts::Warn, "You are on foot - nothing to clean.");
					break;
				default:
					Activity::Push("Gameplay: clean refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Enter closest vehicle", "Enter", "###gp_enterveh",
				"Puts you in the driver seat of the nearest vehicle."))
			{
				switch (Features::EnterClosestVehicle())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: entered the closest vehicle.");
					Toasts::Push(Toasts::Success, "Entered the closest vehicle.");
					break;
				case Features::ActionResult::NoVehicle:
					Activity::Push("Gameplay: enter refused - no vehicle nearby.");
					Toasts::Push(Toasts::Warn, "No vehicle nearby.");
					break;
				default:
					Activity::Push("Gameplay: enter refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Bring closest vehicle", "Bring", "###gp_bringveh",
				"Moves the nearest vehicle in front of you."))
			{
				switch (Features::BringClosestVehicle())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: brought the closest vehicle.");
					Toasts::Push(Toasts::Success, "Vehicle brought to you.");
					break;
				case Features::ActionResult::NoVehicle:
					Activity::Push("Gameplay: bring refused - no vehicle nearby.");
					Toasts::Push(Toasts::Warn, "No vehicle nearby.");
					break;
				default:
					Activity::Push("Gameplay: bring refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Delete vehicle", "Delete", "###gp_delveh",
				"Removes the vehicle you are in from the world."))
			{
				switch (Features::DeleteVehicle())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: vehicle deleted.");
					Toasts::Push(Toasts::Success, "Vehicle deleted.");
					break;
				case Features::ActionResult::NoVehicle:
					Activity::Push("Gameplay: delete refused - you are on foot.");
					Toasts::Push(Toasts::Warn, "You are on foot - nothing to delete.");
					break;
				default:
					Activity::Push("Gameplay: delete refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Upright vehicle", "Upright", "###gp_upright",
				"Sets a flipped vehicle back on its wheels."))
			{
				switch (Features::UprightVehicle())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: vehicle set upright.");
					Toasts::Push(Toasts::Success, "Vehicle set upright.");
					break;
				case Features::ActionResult::NoVehicle:
					Activity::Push("Gameplay: upright refused - you are on foot.");
					Toasts::Push(Toasts::Warn, "You are on foot - nothing to upright.");
					break;
				default:
					Activity::Push("Gameplay: upright refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Max upgrades", "Upgrade", "###gp_upgrades",
				"Highest index in every mod slot, plus turbo and xenon lights."))
			{
				switch (Features::MaxUpgrades())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: vehicle upgraded.");
					Toasts::Push(Toasts::Success, "Vehicle upgraded.");
					break;
				case Features::ActionResult::NoVehicle:
					Activity::Push("Gameplay: upgrade refused - you are on foot.");
					Toasts::Push(Toasts::Warn, "You are on foot - nothing to upgrade.");
					break;
				default:
					Activity::Push("Gameplay: upgrade refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Explode closest vehicle", "Explode", "###gp_explode",
				"Blows up the nearest vehicle."))
			{
				switch (Features::ExplodeClosestVehicle())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: closest vehicle exploded.");
					Toasts::Push(Toasts::Success, "Vehicle exploded.");
					break;
				case Features::ActionResult::NoVehicle:
					Activity::Push("Gameplay: explode refused - no vehicle nearby.");
					Toasts::Push(Toasts::Warn, "No vehicle nearby.");
					break;
				default:
					Activity::Push("Gameplay: explode refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			{
				static char plateBuf[12] = "EBENGIN";
				InputRow("Plate text", "###gp_plate", plateBuf, sizeof(plateBuf),
					"Up to 8 characters. Session-only - not written to settings.");
				if (ActionRow("Set plate", "Apply", "###gp_setplate",
					"Puts the text above on the vehicle you are in."))
				{
					switch (Features::SetPlate(plateBuf))
					{
					case Features::ActionResult::Ok:
					{
						char msg[64];
						snprintf(msg, sizeof(msg), "Gameplay: plate set to %.8s.", plateBuf);
						Activity::Push(msg);
						Toasts::Push(Toasts::Success, "Plate updated.");
						break;
					}
					case Features::ActionResult::NoVehicle:
						Activity::Push("Gameplay: plate refused - you are on foot.");
						Toasts::Push(Toasts::Warn, "You are on foot - no plate to set.");
						break;
					default:
						Activity::Push("Gameplay: plate refused - the bridge is not connected.");
						Toasts::Push(Toasts::Warn, "Native bridge not available.");
						break;
					}
				}
			}
			{
				static const char* kSpawnLabels[12] = { nullptr };
				if (!kSpawnLabels[0])
					for (int i = 0; i < Features::SpawnModelCount(); ++i)
						kSpawnLabels[i] = Features::SpawnModelLabel(i);
			{
				static const char* kPaintLabels[161] = { nullptr };
				if (!kPaintLabels[0])
					for (int i = 0; i < Features::PaintCount(); ++i)
						kPaintLabels[i] = Features::PaintLabel(i);
				static const char* kTintLabels[7] = { nullptr };
				if (!kTintLabels[0])
					for (int i = 0; i < Features::WindowTintCount(); ++i)
						kTintLabels[i] = Features::WindowTintLabel(i);
				static const char* kWheelLabels[13] = { nullptr };
				if (!kWheelLabels[0])
					for (int i = 0; i < Features::WheelTypeCount(); ++i)
						kWheelLabels[i] = Features::WheelTypeLabel(i);
				static const char* kPlateLabels[13] = { nullptr };
				if (!kPlateLabels[0])
					for (int i = 0; i < Features::PlateStyleCount(); ++i)
						kPlateLabels[i] = Features::PlateStyleLabel(i);
				static const char* kLockLabels[11] = { nullptr };
				if (!kLockLabels[0])
					for (int i = 0; i < Features::DoorLockCount(); ++i)
						kLockLabels[i] = Features::DoorLockLabel(i);
				StyleCombo("Primary paint", "###gp_paint1", &gp.PaintPrimary,
					kPaintLabels, Features::PaintCount(),
					[]() { return Features::SetPaintColours(
						Settings::Current.Gameplay.PaintPrimary,
						Settings::Current.Gameplay.PaintSecondary); },
					"The game's documented paint table (index = paint index).");
				StyleCombo("Secondary paint", "###gp_paint2", &gp.PaintSecondary,
					kPaintLabels, Features::PaintCount(),
					[]() { return Features::SetPaintColours(
						Settings::Current.Gameplay.PaintPrimary,
						Settings::Current.Gameplay.PaintSecondary); });
				StyleSlider("Custom primary red", "###gp_c1r", &gp.Cust1R, 0, 255, "%.0f",
					[]() { return Features::SetCustomPrimary(
						Settings::Current.Gameplay.Cust1R,
						Settings::Current.Gameplay.Cust1G,
						Settings::Current.Gameplay.Cust1B); });
				StyleSlider("Custom primary green", "###gp_c1g", &gp.Cust1G, 0, 255, "%.0f",
					[]() { return Features::SetCustomPrimary(
						Settings::Current.Gameplay.Cust1R,
						Settings::Current.Gameplay.Cust1G,
						Settings::Current.Gameplay.Cust1B); });
				StyleSlider("Custom primary blue", "###gp_c1b", &gp.Cust1B, 0, 255, "%.0f",
					[]() { return Features::SetCustomPrimary(
						Settings::Current.Gameplay.Cust1R,
						Settings::Current.Gameplay.Cust1G,
						Settings::Current.Gameplay.Cust1B); });
				StyleSlider("Custom secondary red", "###gp_c2r", &gp.Cust2R, 0, 255, "%.0f",
					[]() { return Features::SetCustomSecondary(
						Settings::Current.Gameplay.Cust2R,
						Settings::Current.Gameplay.Cust2G,
						Settings::Current.Gameplay.Cust2B); });
				StyleSlider("Custom secondary green", "###gp_c2g", &gp.Cust2G, 0, 255, "%.0f",
					[]() { return Features::SetCustomSecondary(
						Settings::Current.Gameplay.Cust2R,
						Settings::Current.Gameplay.Cust2G,
						Settings::Current.Gameplay.Cust2B); });
				StyleSlider("Custom secondary blue", "###gp_c2b", &gp.Cust2B, 0, 255, "%.0f",
					[]() { return Features::SetCustomSecondary(
						Settings::Current.Gameplay.Cust2R,
						Settings::Current.Gameplay.Cust2G,
						Settings::Current.Gameplay.Cust2B); });
				if (ActionRow("Clear custom colours", "Clear", "###gp_clearcol",
					"Falls both sides back to the vehicle's own paint."))
				{
					switch (Features::ClearCustomColours())
					{
					case Features::ActionResult::Ok:
						Activity::Push("Gameplay: custom colours cleared.");
						Toasts::Push(Toasts::Success, "Custom colours cleared.");
						break;
					case Features::ActionResult::NoVehicle:
						Activity::Push("Gameplay: clear refused - you are on foot.");
						Toasts::Push(Toasts::Warn, "You are on foot - nothing to clear.");
						break;
					default:
						Activity::Push("Gameplay: clear refused - the bridge is not connected.");
						Toasts::Push(Toasts::Warn, "Native bridge not available.");
						break;
					}
				}
				if (ToggleInt("Neon lights", &gp.NeonLights,
					"All four sides (left, right, front, back); turns off with the toggle."))
					Settings::Save();
				StyleSlider("Neon colour red", "###gp_nnr", &gp.NeonR, 0, 255, "%.0f",
					[]() { return Features::SetNeonColour(
						Settings::Current.Gameplay.NeonR,
						Settings::Current.Gameplay.NeonG,
						Settings::Current.Gameplay.NeonB); });
				StyleSlider("Neon colour green", "###gp_nng", &gp.NeonG, 0, 255, "%.0f",
					[]() { return Features::SetNeonColour(
						Settings::Current.Gameplay.NeonR,
						Settings::Current.Gameplay.NeonG,
						Settings::Current.Gameplay.NeonB); });
				StyleSlider("Neon colour blue", "###gp_nnb", &gp.NeonB, 0, 255, "%.0f",
					[]() { return Features::SetNeonColour(
						Settings::Current.Gameplay.NeonR,
						Settings::Current.Gameplay.NeonG,
						Settings::Current.Gameplay.NeonB); });
				StyleSlider("Tyre smoke red", "###gp_smr", &gp.SmokeR, 0, 255, "%.0f",
					[]() { return Features::SetTyreSmokeColour(
						Settings::Current.Gameplay.SmokeR,
						Settings::Current.Gameplay.SmokeG,
						Settings::Current.Gameplay.SmokeB); });
				StyleSlider("Tyre smoke green", "###gp_smg", &gp.SmokeG, 0, 255, "%.0f",
					[]() { return Features::SetTyreSmokeColour(
						Settings::Current.Gameplay.SmokeR,
						Settings::Current.Gameplay.SmokeG,
						Settings::Current.Gameplay.SmokeB); });
				StyleSlider("Tyre smoke blue", "###gp_smb", &gp.SmokeB, 0, 255, "%.0f",
					[]() { return Features::SetTyreSmokeColour(
						Settings::Current.Gameplay.SmokeR,
						Settings::Current.Gameplay.SmokeG,
						Settings::Current.Gameplay.SmokeB); });
				StyleSlider("Xenon colour", "###gp_xenon", &gp.XenonColour, 0, 12, "%.0f",
					[]() { return Features::SetXenonColour(
						Settings::Current.Gameplay.XenonColour); },
					"Paint index 0-12; only visible on vehicles with xenon lights (Max upgrades).");
				StyleCombo("Window tint", "###gp_tint", &gp.WindowTint,
					kTintLabels, Features::WindowTintCount(),
					[]() { return Features::SetWindowTint(
						Settings::Current.Gameplay.WindowTint); });
				StyleCombo("Wheel type", "###gp_wheel", &gp.WheelType,
					kWheelLabels, Features::WheelTypeCount(),
					[]() { return Features::SetWheelType(
						Settings::Current.Gameplay.WheelType); });
				StyleCombo("Plate style", "###gp_pstyle", &gp.PlateStyle,
					kPlateLabels, Features::PlateStyleCount(),
					[]() { return Features::SetPlateStyle(
						Settings::Current.Gameplay.PlateStyle); },
					"Styles 6+ (eCola .. Sprunk) need game build b3095 or newer.");
				{
					const int lmax = Features::LiveryCount();
					StyleSlider("Livery", "###gp_liv", &gp.Livery, 0,
						lmax > 1 ? lmax - 1 : 1, "%.0f",
						[]() { return Features::SetLivery(
							Settings::Current.Gameplay.Livery); },
						"0..(count-1) of the vehicle you are in - every vehicle has its own set.");
				}
				StyleCombo("Door lock", "###gp_dlock", &gp.DoorLock,
					kLockLabels, Features::DoorLockCount(),
					[]() { return Features::SetDoorLock(
						Settings::Current.Gameplay.DoorLock); },
					"None (0) leaves the lock at the game's own behaviour.");
				StyleSlider("Dirt level", "###gp_dirt", &gp.DirtLevel, 0, 15, "%.0f",
					[]() { return Features::SetDirtLevel(
						(float)Settings::Current.Gameplay.DirtLevel); },
					"0 = clean, 15 = maximum dirt (the documented range).");
			}
				if (ComboRow("Spawn model", "###gp_spawnm", &gp.SpawnModel,
					kSpawnLabels, Features::SpawnModelCount()))
					Settings::Save();
			}
			if (ActionRow("Spawn vehicle", "Spawn", "###gp_spawn",
				"Streams the model in, then creates it in front of you and seats you."))
			{
				switch (Features::SpawnVehicle(gp.SpawnModel))
				{
				case Features::ActionResult::Ok:
				{
					char msg[96];
					snprintf(msg, sizeof(msg), "Gameplay: requesting vehicle %s.",
						Features::SpawnModelLabel(gp.SpawnModel));
					Activity::Push(msg);
					break;
				}
				case Features::ActionResult::BadArg:
					Activity::Push("Gameplay: spawn refused - invalid selection.");
					Toasts::Push(Toasts::Warn, "Invalid model selection.");
					break;
				default:
					Activity::Push("Gameplay: spawn refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}

			ImGui::Spacing();
			Gui::SectionTitle("World", "##gp_seperator_world");
			if (SliderRow("Time of day", "###gp_hour", &gp.TimeOfDay, 0, 23, "%.0f h"))
			{
				Features::SetTimeOfDay(gp.TimeOfDay);   // applies while dragging
				if (ImGui::IsItemDeactivatedAfterEdit())
					Settings::Save();
			}
			if (ToggleInt("Freeze time", &gp.FreezeTime,
				"Holds the clock at the hour above.")) Settings::Save();
			if (SliderRow("Slow motion", "###gp_slomo", &gp.SlowMotion, 0, 100, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Traffic density", "###gp_tdens", &gp.TrafficDensity, 0, 200, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Ped density", "###gp_pdens", &gp.PedDensity, 0, 200, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (SliderRow("Parked vehicle density", "###gp_parkd", &gp.ParkedDensity, 0, 200, "%.0f%%"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			{
				static const char* kWeatherLabels[12] = { nullptr };
				if (!kWeatherLabels[0])
					for (int i = 0; i <= Features::WeatherCount(); ++i)
						kWeatherLabels[i] = Features::WeatherLabel(i);
				if (ComboRow("Weather", "###gp_weather", &gp.Weather,
					kWeatherLabels, Features::WeatherCount() + 1))
				{
					Settings::Save();
					if (gp.Weather == 0)
						Activity::Push("Gameplay: weather back to automatic.");
					else
					{
						char msg[96];
						snprintf(msg, sizeof(msg), "Gameplay: weather set to %s.",
							Features::WeatherLabel(gp.Weather));
						Activity::Push(msg);
					}
				}
			}
			if (ActionRow("Random weather", "Roll", "###gp_randw",
				"Hands the weather back to the game's own random cycle."))
			{
				switch (Features::RandomWeather())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: random weather requested.");
					Toasts::Push(Toasts::Success, "Weather rerolled.");
					break;
				default:
					Activity::Push("Gameplay: weather refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ToggleInt("Hide police blips", &gp.HideCopBlips,
				"The police no longer show on the minimap (the documented effect)."))
				Settings::Save();
			if (ToggleInt("No random cops", &gp.NoRandomCops,
				"The game stops spawning random police patrols.")) Settings::Save();
			if (SliderRow("Clear radius", "###gp_crad", &gp.ClearRadius, 10, 500, "%.0f m"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (ActionRow("Clear peds in radius", "Clear", "###gp_clrpeds",
				"Removes every ped inside the radius above."))
			{
				switch (Features::ClearAreaPeds())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: area peds cleared.");
					Toasts::Push(Toasts::Success, "Peds cleared.");
					break;
				default:
					Activity::Push("Gameplay: clear refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Clear cops in radius", "Clear", "###gp_clrcops",
				"Removes every police unit inside the radius above."))
			{
				switch (Features::ClearAreaCops())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: area cops cleared.");
					Toasts::Push(Toasts::Success, "Cops cleared.");
					break;
				default:
					Activity::Push("Gameplay: clear refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}
			if (ActionRow("Clear vehicles in radius", "Clear", "###gp_clrvehs",
				"Removes every vehicle inside the radius above."))
			{
				switch (Features::ClearAreaVehicles())
				{
				case Features::ActionResult::Ok:
					Activity::Push("Gameplay: area vehicles cleared.");
					Toasts::Push(Toasts::Success, "Vehicles cleared.");
					break;
				default:
					Activity::Push("Gameplay: clear refused - the bridge is not connected.");
					Toasts::Push(Toasts::Warn, "Native bridge not available.");
					break;
				}
			}


			ImGui::Spacing();
			Gui::SectionTitle("Overlay", "##gp_seperator_ovl");
			if (ToggleInt("Crosshair", &gp.Crosshair)) Settings::Save();
			{
				static const char* const kStyles[] = { "Dot", "Cross" };
				if (ComboRow("Crosshair style", "###gp_crossstyle", &gp.CrossStyle, kStyles, 2))
					Settings::Save();
			}
			if (SliderRow("Crosshair size", "###gp_crosssize", &gp.CrossSize, 2, 24, "%.0f px"))
				if (ImGui::IsItemDeactivatedAfterEdit()) Settings::Save();
			if (ToggleInt("Aim FOV circle", &gp.FovCircle,
				"Draws the same FOV limit the aimbot filters against."))
				Settings::Save();
			if (ToggleInt("Night vision", &gp.NightVision)) Settings::Save();
			if (ToggleInt("Thermal vision", &gp.ThermalVision)) Settings::Save();
			if (ToggleInt("Hide HUD", &gp.HideHud,
				"HUD and radar stay hidden while this is on.")) Settings::Save();
			if (ToggleInt("Hide radar", &gp.HideRadar,
				"Only the radar stays hidden.")) Settings::Save();
			if (ToggleInt("Big map", &gp.BigMap)) Settings::Save();
		}
		ImGui::EndChild();

		if (!ready)
			ImGui::EndDisabled();
	}
}
