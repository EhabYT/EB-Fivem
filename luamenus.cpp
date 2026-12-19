#include "luamenus.h"
#include "gui.h"
#include "font_awesome.h"
#include "activity.h"
#include "toasts.h"
#include "settings.h"   // row 261 - Settings::Current.MenuRuns, the order counters

#include "imgui/imgui.h"

#include <Windows.h>
#include <algorithm>    // std::stable_sort - row 261, order by run requests
#include <string>
#include <vector>

// Menu names shown on the Menus tab.  These used to be `static` definitions in
// luamenus.h, i.e. a fresh copy of both vectors for every translation unit that
// included it.  Nothing outside this tab reads them, so they live here.
static const std::vector<const char*> FreeMenus = {
	"HoaX_2.0",
	"Lynx_8.1",
	"Lynx_10.0",
	"InSec_1.0",
	"SkidMenu_1.0",
	"TiagoMenu_3.0",
	"TiagoMenu_4.0",
	"TiagoMenu_4.1",
	"Strata_1.0",
	"Lydia_Enterprise"
};

static const std::vector<const char*> PremMenus = {
	"Lux",
	"Dopamine",
	"Absolute",
	"Reaper",
	"Fallout",
};

static int SelectedFreeMenu = 0;   // was `= NULL` on an int
static int SelectedPremMenu = 0;

namespace Menus
{
	// Row 261 - the run-request counter for one compiled menu name.  Stored in
	// Settings::Current.MenuRuns ([menus] in settings.ini, keyed by name), so
	// the counts survive a re-inject and cannot drift when the lists change.
	static int RunCount(const char* name)
	{
		const auto it = Settings::Current.MenuRuns.find(name);
		return it == Settings::Current.MenuRuns.end() ? 0 : it->second;
	}

	// Draws one of the two menu lists and its "Run <name>" button.
	// The two blocks were near-identical copies that had already drifted apart.
	static void RenderMenuList(const char* childId, const char* listBoxId, const char* title,
		float width, const std::vector<const char*>& items, int& selected)
	{
		ImGui::BeginChild(childId, ImVec2(width, ImGui::GetContentRegionAvail().y), ImGuiChildFlags_None);

		ImGui::Text("%s", title);
		char sepId[64];   // row 262 - stack id, was a per-frame string concat
		snprintf(sepId, sizeof(sepId), "##%s_sep", childId);
		Gui::Seperator(sepId);

		// Row 261 - the lists are ordered by the user's own run requests: most
		// requested first, and equal counts keep the compiled order (stable
		// sort over the compiled indices), so a fresh install shows the lists
		// exactly as compiled until usage starts to separate the rows.  Every
		// row shows its count, so the order is visible data instead of a
		// guess.  `selected` keeps the *compiled* index - the rows move, the
		// selection sticks to its name.
		// Row 262 - one reused buffer for both lists: it keeps its capacity
		// between frames and across calls, so the per-frame rebuild sorts in
		// place instead of allocating a fresh vector every time.  (The sort
		// itself is 10-15 ints; the allocation churn was the cost.)
		static std::vector<int> order;
		order.resize(items.size());
		for (int i = 0; i < (int)items.size(); ++i)
			order[i] = i;
		std::stable_sort(order.begin(), order.end(), [&](int a, int b)
			{ return RunCount(items[a]) > RunCount(items[b]); });

		// EndListBox() may only be called when BeginListBox() returned true.
		// (ListBoxHeader/ListBoxFooter were removed in ImGui 1.89.)
		if (ImGui::BeginListBox(listBoxId,
			ImVec2(ImGui::GetContentRegionAvail().x, Settings::Px(300.0f))))
		{
			for (int j = 0; j < (int)order.size(); ++j)
			{
				const int i = order[j];
				char row[160];
				snprintf(row, sizeof(row), "%s (%d)", items[i], RunCount(items[i]));
				// The count in the label changes with every Run click - keep
				// the row id on the compiled index (the row-257 class of bug).
				ImGui::PushID(i);
				if (ImGui::Selectable(row, selected == i))
					selected = i;
				ImGui::PopID();
			}
			ImGui::EndListBox();
		}

		if (!items.empty())
		{
			if (selected < 0 || selected >= (int)items.size())
				selected = 0;

			// UI: row 257 - "Run <name>" changes with the selection, and the
			// label is the widget id: the id changed with every selection, so
			// the keyboard focus was dropped.  "###" keeps the id stable and
			// stays out of the drawn text.
			char label[128];   // row 262 - stack label, was a per-frame concat
			snprintf(label, sizeof(label), "Run %s###run_menu", items[selected]);
			if (Gui::PrimaryButton(label,
				ImVec2(ImGui::GetContentRegionAvail().x, Settings::Px(33.0f))))
			{
				// Row 261 - a run request is what orders these lists: count it
				// and persist it first, then report as before.
				Settings::Current.MenuRuns[items[selected]] += 1;
				Settings::Save();

				// Empty body before: clicking "Run Lux" did nothing at all, with no
				// indication that it was a stub.
				Gui::ModalBoxA(
					(std::string("'") + items[selected] + "' is not bundled with this build.").c_str(),
					"EBengin", MB_OK | MB_ICONINFORMATION);
				Activity::Push(std::string("Run requested for '") + items[selected]
					+ "' (not bundled).");
				Toasts::Push(Toasts::Info, std::string("Run requested for '") + items[selected]
					+ "' (not bundled).");
			}
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Reports only - this menu is not bundled\nwith this build.");
		}

		ImGui::EndChild();
	}

	void Render()
	{
		Gui::SectionTitle("Menus", "##menus_seperator_1");
		// UI: row 232 - the same provenance as the Resources list (row 230): both
		// name vectors are compile-time constants; nothing is fetched, bundled or
		// launched.  The Run tooltip says "not bundled", but only on hover - until
		// then the two lists read like an installed catalogue.  The tab itself now
		// says so up front, with the same muted token.
		ImGui::TextColored(ColMuted, "%s",
			"Compiled-in name list - nothing here is bundled or launched.\n"
			"Ordered by your run requests - most requested first (counts in settings.ini).");
		ImGui::NewLine();

		const float halfWidth = ImGui::GetContentRegionAvail().x / 2.0f;

		RenderMenuList("##freemenus_side", "##freemenusbox",
			ICON_FA_HOME " Free Menus " ICON_FA_HOME,
			halfWidth - 2.0f, FreeMenus, SelectedFreeMenu);

		ImGui::SameLine();
		Gui::Seperator("##splitter_2", 1, ImGui::GetContentRegionAvail().y, false);
		ImGui::SameLine();

		RenderMenuList("##premmenus_side", "##premmenusbox",
			ICON_FA_STAR " Premium Menus " ICON_FA_STAR,
			ImGui::GetContentRegionAvail().x, PremMenus, SelectedPremMenu);
	}
}
