#include "exec.h"
#include "gui.h"

#include <Windows.h>
#include <commdlg.h>   // GetOpenFileNameA
#include <cstdio>
#include <cstring>
#include <string>
#include <algorithm>   // std::remove in PushRecent

#pragma comment(lib, "comdlg32.lib")

// Shared with the Resources tab (file browser + stopper), which selects into the
// same `resources` / `selectedResource` pair.
#include "resources.h"
#include "activity.h"
#include "toasts.h"

std::vector<const char*> resources = {
	"_cfx_internal","fivem","hardcap","anti-cheese","esx_mafia","esx_gopostal","esx_jail","mysql-async","es_admin2",
	"async","es_extended","esx_barbershop","esx_clotheshop","esx_datastore","esx_garage","esx_identity","esx_lscustom",
	"esx_menu_default","esx_menu_dialog","esx_menu_list","esx_property","esx_shops","esx_sit","esx_vehicleshop","esx_weashops",
	"es_camera","instance","skinchanger","mellotrainer","bob74_ipl","coordsaver","loadingscreen"
};

int selectedResource = 0;   // was `static int selectedResource = NULL;`

namespace Executor
{
	TextEditor editor;

	// Last file the buffer came from or went to.  After a second load the
	// origin of the text on screen was simply gone; the status line keeps it.
	static std::string g_lastFile;
	// Last-write time of the file behind the buffer, stored at every successful
	// Load/Save/Revert, so a Save can see whether something else edited the file
	// in between - the one loss path the file workflow had no guard for.
	static FILETIME g_fileTime = { 0, 0 };
	static bool g_haveFileTime = false;

	static std::string BaseName(const std::string& path)
	{
		const size_t i = path.find_last_of("\\/");
		return i == std::string::npos ? path : path.substr(i + 1);
	}

	// UI: row 212 - PushRecent had been inserted between ReadFileText's
	// contract comment and ReadFileText itself, so the "Returns 0 on success,
	// 1 open failure, 2 empty, 3 oversized" block documented a function with
	// no return codes at all.  Each comment sits on its own function again.
	// Recent-files list: newest first, de-duplicated, capped at five, and
	// persisted with the rest of the prefs ([recent] in settings.ini), so a
	// re-inject still offers yesterday's script for one-click reload.
	static void PushRecent(const std::string& path)
	{
		auto& r = Settings::Current.Recent;
		r.erase(std::remove(r.begin(), r.end(), path), r.end());
		r.insert(r.begin(), path);
		if (r.size() > 5)
			r.resize(5);
		Settings::Save();
	}

	// UTF-16 (BOM marked) -> UTF-8.  Windows-only, so it lives next to the
	// reader that needs it.
	// UI: row 257 - Windows editors and PowerShell 5.1 write UTF-16LE with a
	// BOM (Out-File, ">" redirection, Notepad's "UTF-16 LE").  Read as bytes,
	// every second character was a NUL: the editor showed the script as
	// mojibake and saving wrote that mojibake back over the file.  Detect
	// the BOM and convert the text once, on the way in.
	static bool ConvertUtf16ToUtf8(std::string& text, bool littleEndian)
	{
		if (text.size() < 2)
			return false;
		const size_t units = (text.size() - 2) / 2;   // the BOM is not text
		if (units == 0)
			return false;
		std::wstring wide;
		wide.resize(units);
		const unsigned char* p = (const unsigned char*)text.data() + 2;
		for (size_t i = 0; i < units; ++i)
		{
			const unsigned lo = p[i * 2];
			const unsigned hi = p[i * 2 + 1];
			wide[i] = (wchar_t)(littleEndian ? (lo | (hi << 8)) : (hi | (lo << 8)));
		}
		const int need = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(),
			NULL, 0, NULL, NULL);
		if (need <= 0)
			return false;
		std::string utf8;
		utf8.resize((size_t)need);
		if (WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(),
			&utf8[0], need, NULL, NULL) <= 0)
			return false;
		text.swap(utf8);
		return true;
	}

	// Shared read path for Load-from-file and Revert: the size cap, the
	// empty check and the UTF-8 BOM strip live in one place so the two
	// cannot drift apart the way the old menu-list copies did.
	// Returns 0 on success, 1 open failure, 2 empty, 3 oversized; on 0,
	// out holds the file text after the BOM strip.  *converted is set when
	// the file was UTF-16 and had to be transcoded (row 257).
	static int ReadFileText(const char* file, std::string& out, bool* converted = NULL)
	{
		if (converted)
			*converted = false;
		FILE* fp = NULL;
		if (fopen_s(&fp, file, "rb") != 0 || fp == NULL)
			return 1;
		fseek(fp, 0, SEEK_END);
		const long size = ftell(fp);
		fseek(fp, 0, SEEK_SET);
		if (size <= 0)
		{
			fclose(fp);
			return 2;
		}
		if (size >= 4 * 1024 * 1024)
		{
			fclose(fp);
			return 3;
		}
		out.assign((size_t)size, '\0');
		const size_t read = fread(&out[0], 1, (size_t)size, fp);
		fclose(fp);
		out.resize(read);
		if (read >= 3 && (unsigned char)out[0] == 0xEF
			&& (unsigned char)out[1] == 0xBB && (unsigned char)out[2] == 0xBF)
		{
			out.erase(0, 3);
		}
		// UI: row 257 - UTF-16 with a BOM (PowerShell 5.1 redirection, Notepad
		// "UTF-16 LE") is not UTF-8 and not empty: it used to reach the editor
		// as raw code units.  Transcode it, and say so in the log.
		else if (read >= 2)
		{
			const unsigned char b0 = (unsigned char)out[0];
			const unsigned char b1 = (unsigned char)out[1];
			const bool littleEndian = (b0 == 0xFF && b1 == 0xFE);
			const bool bigEndian = (b0 == 0xFE && b1 == 0xFF);
			if ((littleEndian || bigEndian) && ConvertUtf16ToUtf8(out, littleEndian))
			{
				if (converted)
					*converted = true;
			}
		}
		return 0;
	}

	// The write path, single-sourced the way the read path is (ReadFileText
	// above): open, fwrite, short-write check.  Returns 0 on success, 1 when the
	// file would not open, 2 when the write stopped early - `written` then holds
	// how far it got, for the message.
	static int WriteFileText(const char* file, const std::string& text, size_t& written)
	{
		written = 0;
		FILE* fp = NULL;
		if (fopen_s(&fp, file, "wb") != 0 || fp == NULL)
			return 1;
		written = fwrite(text.data(), 1, text.size(), fp);
		fclose(fp);
		return written == text.size() ? 0 : 2;
	}

	// Last-write time via GetFileAttributesEx - no open, no handle, cheap.
	static bool FileMTime(const char* path, FILETIME& out)
	{
		WIN32_FILE_ATTRIBUTE_DATA attr;
		if (GetFileAttributesExA(path, GetFileExInfoStandard, &attr) == 0)
			return false;
		out = attr.ftLastWriteTime;
		return true;
	}

	void Init()
	{
		editor.SetReadOnly(false);
		// Was hardcoded false; the visibility of whitespace dots is a preference
		// and is persisted with the rest of the interface settings.
		ApplyPrefs();
		editor.SetPalette(TextEditor::GetDarkPalette());

		// This is a Lua editor; the widget defaults to C++.  Setting it here (once)
		// rather than in Render() also stops the document being re-tokenised every
		// frame, which was the single biggest per-frame cost in the menu.
		editor.SetLanguageDefinition(TextEditor::LanguageDefinition::Lua());
	}

	void ApplyPrefs()
	{
		editor.SetShowWhitespaces(Settings::Current.ShowWhitespace);
	}

	void Render()
	{
		Gui::SectionTitle("Executor", "##under_text1");

		// UI: row 253 - TextEditor::Render clears mTextChanged on entry, not
		// exit, so toolbar actions before Render (Undo, Redo, Paste, Clear,
		// Revert) and file loads after the post-Render poll had their
		// mTextChanged flag wiped before the poll ever ran (leaving bufEmpty
		// stale and leaving the old `suppress = 1` counter armed to swallow the
		// user's first edit after Load/Clear/Revert).  Track toolbar edits
		// explicitly and update bufEmpty/dirty directly in Clear, Revert and
		// loadFile.
		static bool dirty = false;
		bool toolbarEdited = false;

		// Mouse-reachable editor actions.  The Ctrl+Z/Y/C/V shortcuts work
		// inside the editor, but with keyboard-nav focus a button is the only
		// path, and icon buttons make the actions discoverable in the first
		// place.  The tooltips name the shortcut each button mirrors.
		const float tb = Settings::Px(26.0f);
		// IsClipboardFormatAvailable needs no OpenClipboard, and the buffer is
		// only sampled once per frame here, so both checks stay cheap.
		const bool clipAvail = ::IsClipboardFormatAvailable(CF_UNICODETEXT) != 0
			|| ::IsClipboardFormatAvailable(CF_TEXT) != 0;
		// Asking "empty?" used to copy the whole buffer into a std::string every
		// frame.  The answer now rides a cache that the text-changed poll after
		// Render maintains, so steady frames allocate nothing; a change (typing,
		// paste, or one of our own SetText calls) refreshes it in the same frame
		// it happens, one frame ahead of the toolbar that reads it.
		static bool bufEmpty = true;
		// The actions that need something to work on now say so: on a fresh
		// buffer undo/redo/copy are greyed instead of clicking into a no-op, paste
		// waits for clipboard text and clear for buffer text - the
		// same "dead control reads as broken" family as the old silent stubs, just
		// smaller.  BeginDisabled is ImGui's own state (alpha + item flags), so
		// hover, click and keyboard focus all stop on their own; the tooltip
		// explains why, which needs AllowWhenDisabled because IsItemHovered()
		// ignores disabled items by default.
		ImGui::BeginDisabled(!editor.CanUndo());
		if (ImGui::Button(ICON_FA_UNDO "##ed_undo", ImVec2(tb, tb)))
		{
			editor.Undo();
			toolbarEdited = true;
		}
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip(editor.CanUndo() ? "Undo (Ctrl+Z)" : "Nothing to undo");
		ImGui::SameLine();
		ImGui::BeginDisabled(!editor.CanRedo());
		if (ImGui::Button(ICON_FA_REDO "##ed_redo", ImVec2(tb, tb)))
		{
			editor.Redo();
			toolbarEdited = true;
		}
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip(editor.CanRedo() ? "Redo (Ctrl+Y)" : "Nothing to redo");
		ImGui::SameLine();
		ImGui::BeginDisabled(!editor.HasSelection());
		if (ImGui::Button(ICON_FA_COPY "##ed_copy", ImVec2(tb, tb)))
			editor.Copy();
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip(editor.HasSelection()
				? "Copy selection (Ctrl+C)" : "Nothing selected");
		ImGui::SameLine();
		ImGui::BeginDisabled(!clipAvail);
		if (ImGui::Button(ICON_FA_PASTE "##ed_paste", ImVec2(tb, tb)))
		{
			editor.Paste();
			toolbarEdited = editor.IsTextChanged();
		}
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip(clipAvail ? "Paste (Ctrl+V)" : "Clipboard is empty");
		ImGui::SameLine();
		ImGui::BeginDisabled(bufEmpty);
		if (ImGui::Button(ICON_FA_ERASER "##ed_clear", ImVec2(tb, tb)))
		{
			// SetText wipes the undo buffer, so a mis-click on an unsaved
			// buffer is unrecoverable - ask first whenever there is anything
			// to lose, and drop the file reference with the text.
			const std::string cur = editor.GetText();
			const bool go = cur.empty()
				|| Gui::ModalBoxA( (std::string("Discard the current buffer (")
					+ std::to_string(cur.size())
					+ " bytes)?\nThis cannot be undone.").c_str(),
					"EBengin", MB_OKCANCEL | MB_ICONQUESTION) == IDOK;
			if (go)
			{
				editor.SetText("");
				g_lastFile.clear();
				g_haveFileTime = false;
				bufEmpty = true;
				dirty = false;
				if (!cur.empty())
					Activity::Push("Editor buffer cleared ("
						+ std::to_string(cur.size()) + " bytes).");
			}
			else
				Activity::Push("Clear cancelled - buffer kept.");
		}
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip(bufEmpty ? "Nothing to clear" : "Clear the buffer");
		ImGui::SameLine();
		// Save grew a fast path: once a file reference exists the button writes
		// straight to it - the dialog becomes Save As, reached with Shift+click or
		// on a first save - and Ctrl+S mirrors the button for keyboard flow.  The
		// write itself lives in WriteFileText above, so both call sites share one
		// open/write/short-write path the way Load and Revert share ReadFileText.
		auto saveBuffer = [&]()
		{
			std::string target = g_lastFile;
			if (target.empty() || ImGui::GetIO().KeyShift)
			{
				char file[MAX_PATH] = { 0 };
				// Save As starts from the current name in the current folder, so
				// renaming is an edit, not a retype; a first save has neither.
				std::string initDir;
				if (!g_lastFile.empty())
				{
					strncpy_s(file, BaseName(g_lastFile).c_str(), _TRUNCATE);
					const size_t slash = g_lastFile.find_last_of("\\/");
					if (slash != std::string::npos)
						initDir = g_lastFile.substr(0, slash);
				}
				OPENFILENAMEA ofn;
				ZeroMemory(&ofn, sizeof(ofn));
				ofn.lStructSize = sizeof(ofn);
				// UI: row 211 - was FindWindowA(NULL, "FiveM"): a title guess that
				// answers NULL (unowned dialog behind a fullscreen game, reading
				// as a hang) whenever the host titles its window differently.
				// The hook resolved the real swap-chain window long ago.
				ofn.hwndOwner = window;
				ofn.lpstrFilter = "Lua / text files\0*.lua;*.txt\0All files\0*.*\0";
				ofn.lpstrFile = file;
				ofn.nMaxFile = MAX_PATH;
				ofn.lpstrDefExt = "lua";
				ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
				ofn.lpstrInitialDir = initDir.empty() ? NULL : initDir.c_str();
				// UI: row 254 - GetSaveFileNameA spins a modal Win32 message loop;
				// route it through Gui::BeginModal/EndModal so ModalActive,
				// ModalSeconds and the key-edge drain cover the Save dialog too.
				const ULONGLONG t0 = Gui::BeginModal();
				const BOOL saved = GetSaveFileNameA(&ofn);
				Gui::EndModal(t0);
				if (!saved)
					return;
				target = file;
			}
			// Another editor may have written the file since the stamp was taken:
			// saving would silently bury those edits under the buffer, so ask -
			// the same loss family the rest of the workflow confirms for.  Only
			// the quick path and Save As onto the very same file can do it.
			if (!g_lastFile.empty() && target == g_lastFile && g_haveFileTime)
			{
				FILETIME nowTime;
				if (FileMTime(target.c_str(), nowTime)
					&& (nowTime.dwLowDateTime != g_fileTime.dwLowDateTime
						|| nowTime.dwHighDateTime != g_fileTime.dwHighDateTime)
					&& Gui::ModalBoxA( "The file changed on disk since it was loaded or saved.\n"
						"Overwrite it with the buffer?", "EBengin",
						MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
				{
					Activity::Push("Save cancelled - the file changed on disk.");
					return;
				}
			}
			const std::string text = editor.GetText();
			size_t written = 0;
			const int rc = WriteFileText(target.c_str(), text, written);
			if (rc == 1)
			{
				Gui::ModalBoxA( (std::string("Could not write:\n") + target).c_str(),
					"EBengin", MB_OK | MB_ICONERROR);
				Activity::Push(std::string("Save failed: ") + target);
				Toasts::Push(Toasts::Warn, std::string("Save failed: ") + target);
			}
			else if (rc == 2)
			{
				Gui::ModalBoxA( (std::string("Write stopped after "
					+ std::to_string(written) + " of "
					+ std::to_string(text.size()) + " bytes:\n") + target).c_str(),
					"EBengin", MB_OK | MB_ICONERROR);
				Activity::Push(std::string("Save incomplete: ") + target);
				Toasts::Push(Toasts::Warn, "Save incomplete - disk full?");
			}
			else
			{
				g_lastFile = target;
				PushRecent(target);
				dirty = false;
				g_haveFileTime = FileMTime(target.c_str(), g_fileTime);
				Activity::Push("Saved " + std::to_string(written)
					+ " bytes to " + target + ".");
				Toasts::Push(Toasts::Success, "Saved "
					+ std::to_string(written) + " bytes.");
			}
		};
		if (ImGui::Button(ICON_FA_SAVE "##ed_save", ImVec2(tb, tb)))
			saveBuffer();
		// UI: row 213 - the dynamic path was the tooltip's printf format: a
		// '%' in a filename (legal on Windows) is the same UB runtime-fix #15
		// removed from the list texts.  Pass it as an argument instead.
		if (ImGui::IsItemHovered())
		{
			if (g_lastFile.empty())
				ImGui::SetTooltip("Save the buffer to a file (Ctrl+S)");
			else
			{
				const std::string tip = "Save to " + BaseName(g_lastFile)
					+ " (Ctrl+S; Shift+click or Ctrl+Shift+S: save as...)";
				ImGui::SetTooltip("%s", tip.c_str());
			}
		}
		// Ctrl+S: the editor owns Ctrl+Z/Y/C/V but not S or O, so both shortcuts
		// are free here.  Repeat off, and tab-local because the checks live in
		// this tab.  Ctrl+Shift+S falls out of saveBuffer's KeyShift read.
		// UI: row 254 - guard against KeyAlt so AltGr+S (Ctrl+Alt on European
		// Windows layouts) does not trigger Save.
		if (ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt && ImGui::IsKeyPressed(ImGuiKey_S, false))
			saveBuffer();
		ImGui::SameLine();
		// Revert reloads the file behind the buffer - the counterpart to
		// the dirty mark: once it shows, one click takes the edits back.
		// Grey without a file reference; with one, it compares first, so an
		// unchanged buffer gets a plain info toast, not a scary question.
		ImGui::BeginDisabled(g_lastFile.empty());
		if (ImGui::Button(ICON_FA_HISTORY "##ed_revert", ImVec2(tb, tb)))
		{
			std::string fileText;
			bool converted = false;
			const int rc = ReadFileText(g_lastFile.c_str(), fileText, &converted);
			if (rc != 0)
			{
				Gui::ModalBoxA( (std::string("Revert could not read:\n")
					+ g_lastFile).c_str(), "EBengin", MB_OK | MB_ICONERROR);
				Activity::Push(std::string("Revert failed: ") + g_lastFile);
				Toasts::Push(Toasts::Warn, "Revert failed - file unreadable.");
			}
			else if (fileText == editor.GetText())
			{
				dirty = false;
				g_haveFileTime = FileMTime(g_lastFile.c_str(), g_fileTime);
				Toasts::Push(Toasts::Info, "Buffer already matches the file.");
			}
			else
			{
				const bool go = !dirty
					|| Gui::ModalBoxA( (std::string("Discard the current edits and revert to\n")
						+ g_lastFile + "?").c_str(),
						"EBengin", MB_OKCANCEL | MB_ICONQUESTION) == IDOK;
				if (go)
				{
					editor.SetText(fileText);
					g_haveFileTime = FileMTime(g_lastFile.c_str(), g_fileTime);
					bufEmpty = editor.GetText().empty();
					dirty = false;
					// UI: row 257 - same transcode note as the load path.
					const std::string encNote = converted ? " (converted from UTF-16)" : "";
					Activity::Push("Reverted to " + g_lastFile + encNote + ".");
					Toasts::Push(Toasts::Success,
						"Reverted to " + BaseName(g_lastFile) + encNote + ".");
				}
				else
					Activity::Push("Revert cancelled - buffer kept.");
			}
		}
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		{
			// UI: row 213 - same format-string family as the Save tooltip.
			if (g_lastFile.empty())
				ImGui::SetTooltip("Nothing to revert to - no file behind the buffer");
			else
			{
				const std::string tip = "Revert to " + BaseName(g_lastFile);
				ImGui::SetTooltip("%s", tip.c_str());
			}
		}
		ImGui::SameLine();
		if (Gui::Toggle("Whitespace##ed_ws", &Settings::Current.ShowWhitespace))
		{
			ApplyPrefs();
			Settings::Save();
		}
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip(Settings::Current.ShowWhitespace
				? "Whitespace dots in the editor: on" : "Whitespace dots in the editor: off");
		ImGui::Spacing();

		// The Resource stopper can shrink `resources`, so keep the selection in range.
		if (!resources.empty() && selectedResource >= (int)resources.size())
			selectedResource = (int)resources.size() - 1;
		if (selectedResource < 0)
			selectedResource = 0;

		// Was ImVec2(GetWindowWidth(), GetWindowHeight()) - the *whole window*,
		// measured before the sidebar column was accounted for, so the editor
		// overflowed past the right edge and under the button row.
		const ImVec2 avail = ImGui::GetContentRegionAvail();
		const float statusH = ImGui::GetTextLineHeightWithSpacing();
		editor.Render("##Null", ImVec2(avail.x - 16.0f,
			avail.y - Settings::Px(52.0f) - statusH - tb - Settings::Px(4.0f)), true);
		// UI: row 254 - capture the editor's top-left corner immediately after
		// Render() so BeginPopupContextItem still attaches to the editor item,
		// then update bufEmpty/dirty before drawing the empty-buffer hint on the
		// very same frame.
		const ImVec2 editorMin = ImGui::GetItemRectMin();

		// Right-click context menu: toolbar and shortcuts cover these actions,
		// but the mouse-native route was missing - a right click in the editor
		// did nothing at all.  Same disabled family as the toolbar: cut/copy
		// grey without a selection, paste without clipboard text, and every
		// label names the shortcut it mirrors.
		if (ImGui::BeginPopupContextItem("##ed_ctx"))
		{
			if (ImGui::MenuItem("Undo\tCtrl+Z", NULL, false, editor.CanUndo()))
			{
				editor.Undo();
				toolbarEdited = true;
			}
			if (ImGui::MenuItem("Redo\tCtrl+Y", NULL, false, editor.CanRedo()))
			{
				editor.Redo();
				toolbarEdited = true;
			}
			ImGui::Separator();
			if (ImGui::MenuItem("Cut\tCtrl+X", NULL, false, editor.HasSelection()))
			{
				editor.Cut();
				toolbarEdited = true;
			}
			if (ImGui::MenuItem("Copy\tCtrl+C", NULL, false, editor.HasSelection()))
				editor.Copy();
			if (ImGui::MenuItem("Paste\tCtrl+V", NULL, false, clipAvail))
			{
				editor.Paste();
				toolbarEdited = true;
			}
			ImGui::Separator();
			if (ImGui::MenuItem("Select All\tCtrl+A"))
				editor.SelectAll();
			ImGui::EndPopup();
		}

		if (toolbarEdited || editor.IsTextChanged())
		{
			bufEmpty = editor.GetText().empty();
			dirty = true;
		}

		// Empty-state hint: a fresh buffer is a blank rectangle, and its three ways
		// in (type, paste, load) stay invisible until something names them.  Muted
		// placeholder text in the editor's own top-left does that; it rides on the
		// window draw list so it never eats a click, and the first character - or
		// any load/paste - removes it with the frame that fills the buffer.
		if (bufEmpty)
		{
			// UI: row 253 - align the placeholder with line 1 column 1 (past
			// WindowPadding and TextEditor's " 1 " + mLeftMargin gutter) instead of
			// drawing at p.x + 8 directly over line number 1.
			const ImVec2 pad = ImGui::GetStyle().WindowPadding;
			const float gutterW = ImGui::CalcTextSize(" 1 ").x + 10.0f;
			ImGui::GetWindowDrawList()->AddText(
				ImVec2(editorMin.x + pad.x + gutterW, editorMin.y + pad.y),
				ImGui::GetColorU32(ImGuiCol_TextDisabled),
				"Empty buffer - start typing, Ctrl+V pastes, Ctrl+O loads a file.");
		}

		// Status line: the editor widget shows neither cursor position nor
		// document size, so a 400-line paste looked identical to an empty buffer.
		// Row 262 - one stack buffer with clamped appends: the std::string
		// version allocated on every append every frame, and BaseName copied
		// the file name again.  The basename below is the same
		// last-separator scan BaseName does, by pointer.  (The selected-text
		// length still measures through the editor's temporary string - one
		// allocation, and only while a selection exists.)
		const TextEditor::Coordinates cur = editor.GetCursorPosition();
		char statusLine[256];
		int n = snprintf(statusLine, sizeof(statusLine), "Ln %d, Col %d  |  %d lines  |  Lua%s",
			cur.mLine + 1, cur.mColumn + 1, editor.GetTotalLines(),
			editor.IsReadOnly() ? "  |  read-only" : "");
		if (n < 0)
			n = 0;
		if (n > (int)sizeof(statusLine) - 1)
			n = (int)sizeof(statusLine) - 1;
		if (!g_lastFile.empty())
		{
			const char* base = g_lastFile.c_str();
			for (const char* p = base; *p; ++p)
				if (*p == '\\' || *p == '/')
					base = p + 1;
			n += snprintf(statusLine + n, sizeof(statusLine) - (size_t)n, "  |  file: %s", base);
			if (n > (int)sizeof(statusLine) - 1)
				n = (int)sizeof(statusLine) - 1;
		}
		if (dirty)
		{
			n += snprintf(statusLine + n, sizeof(statusLine) - (size_t)n, "  |  modified");
			if (n > (int)sizeof(statusLine) - 1)
				n = (int)sizeof(statusLine) - 1;
		}
		if (editor.HasSelection())
			snprintf(statusLine + n, sizeof(statusLine) - (size_t)n, "  |  %d selected",
				(int)editor.GetSelectedText().size());
		ImGui::TextColored(ColMuted, "%s", statusLine);
		ImGui::Spacing();

		if (Gui::PrimaryButton(ICON_FA_CODE " Execute",
			ImVec2(Settings::Px(116.0f), Settings::Px(30.0f))))
		{
			if (resources.empty())
			{
				Gui::ModalBoxA( "No resource selected.", "EBengin", MB_OK | MB_ICONERROR);
			}
			// UI: row 229 - the _cfx_internal special case answered a click on
			// Execute with an error box ("You can't execute in _cfx_internal."),
			// which implied execution exists for every OTHER resource: it does
			// not, this build reports only (the modal below says so out loud).
			// The internal context now takes the same honest report-only path
			// as any other target - no capability claim, no payload, unchanged.
			// UI: row 244 - removing the _cfx_internal branch in row 229 dropped
			// the `else` keyword, so an empty `resources` vector showed "No
			// resource selected." and then fell straight into the block below,
			// reading `resources[selectedResource]` out of bounds.
			else
			{
				// Not implemented in this build.  The button used to be silently dead,
				// which reads as a crash/hang to the user.
				const std::string script = editor.GetText();
				Gui::ModalBoxA(
					(std::string("Execution is not implemented in this build.\n\nTarget: ")
						+ resources[selectedResource]
						+ "\nScript: " + std::to_string(script.size()) + " bytes").c_str(),
					"EBengin", MB_OK | MB_ICONINFORMATION);
				Activity::Push(std::string("Execute requested for ")
					+ resources[selectedResource] + " (not implemented).");
				Toasts::Push(Toasts::Info, std::string("Execute requested for ")
					+ resources[selectedResource] + " (not implemented).");
			}
		}
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("Reports only: executing code is not implemented in this build.");

		ImGui::SameLine();
		// Ctrl+O mirrors the Load button for keyboard flow, the way Ctrl+S
		// mirrors Save - and with Shift held, the same Save press routes through
		// the dialog as Save As, because saveBuffer already reads KeyShift.
		auto loadFile = [&](const char* preset = NULL)
		{
			// Was an empty `// load file code` stub.  Wire up a real Win32 file
			// dialog: picking a .lua/.txt file loads it into the editor.
			char file[MAX_PATH] = { 0 };
			// The dialog reopens where the last file lives, so loading a second
			// script from the same folder is not a directory trek each time.
			std::string initDir;
			const size_t slash = g_lastFile.find_last_of("\\/");
			if (slash != std::string::npos)
				initDir = g_lastFile.substr(0, slash);
			OPENFILENAMEA ofn;
			ZeroMemory(&ofn, sizeof(ofn));
			ofn.lStructSize = sizeof(ofn);
			ofn.hwndOwner = window;   // UI: row 211 - real host window, not a title guess
			ofn.lpstrFilter = "Lua / text files\0*.lua;*.txt\0All files\0*.*\0";
			ofn.lpstrFile = file;
			ofn.nMaxFile = MAX_PATH;
			ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
			ofn.lpstrInitialDir = initDir.empty() ? NULL : initDir.c_str();

			// With a preset path (Recent popup) the dialog is skipped entirely;
			// strncpy_s into the same buffer keeps one code path below.
			// UI: row 254 - route GetOpenFileNameA through Gui::BeginModal/EndModal
			// so the modal file dialog reports ModalActive/ModalSeconds and drains
			// stale key edges on close.
			bool haveFile = false;
			if (preset)
			{
				haveFile = (strncpy_s(file, preset, _TRUNCATE) == 0);
			}
			else
			{
				const ULONGLONG t0 = Gui::BeginModal();
				haveFile = (GetOpenFileNameA(&ofn) != 0);
				Gui::EndModal(t0);
			}
			if (haveFile)
			{
				// Every failure path used to be silent: pick an unreadable, empty
				// or oversized file and the button simply did nothing, which is
				// indistinguishable from the old dead stub.  Say what happened.
				std::string text;
				bool converted = false;
				const int rc = ReadFileText(file, text, &converted);
				if (rc == 1)
				{
					Gui::ModalBoxA( (std::string("Could not open:\n") + file).c_str(),
						"EBengin", MB_OK | MB_ICONERROR);
					Activity::Push(std::string("Load failed: ") + file);
				}
				else if (rc == 2)
				{
					Gui::ModalBoxA( "The selected file is empty.",
						"EBengin", MB_OK | MB_ICONERROR);
					Activity::Push(std::string("Load failed (empty): ") + file);
				}
				else if (rc == 3)
				{
					Gui::ModalBoxA( "The selected file is larger than 4 MB and was not loaded.",
						"EBengin", MB_OK | MB_ICONERROR);
					Activity::Push(std::string("Load refused (>4 MB): ") + file);
				}
				else
				{
					// Same lossiness as Clear: SetText wipes undo, so replacing
					// a non-empty buffer throws away whatever was not saved.
					const std::string curBuf = editor.GetText();
					const bool replace = curBuf.empty()
						|| Gui::ModalBoxA( (std::string("Replace the current buffer (")
							+ std::to_string(curBuf.size()) + " bytes) with\n"
							+ file + "?\nUnsaved changes cannot be undone.").c_str(),
							"EBengin", MB_OKCANCEL | MB_ICONQUESTION) == IDOK;
					if (replace)
					{
						editor.SetText(text);
						g_lastFile = file;
						PushRecent(file);
						g_haveFileTime = FileMTime(file, g_fileTime);
						bufEmpty = editor.GetText().empty();
						dirty = false;
						// Reported size is what the editor holds, i.e. after the BOM
						// strip, not what the file occupied on disk.
						// UI: row 257 - name the transcode: a UTF-16 file that is
						// silently rewritten as UTF-8 on the next save is worth a
						// word in the trace.
						const std::string encNote = converted ? ", converted from UTF-16" : "";
						Activity::Push("Loaded " + std::string(file) + " ("
							+ std::to_string(text.size()) + " bytes" + encNote + ") into the editor.");
						Toasts::Push(Toasts::Success, "Loaded " + std::string(file)
							+ " (" + std::to_string(text.size()) + " bytes" + encNote + ").");
					}
					else
					{
						Activity::Push(std::string("Load cancelled - buffer kept: ") + file);
						Toasts::Push(Toasts::Info, "Load cancelled - buffer kept.");
					}
				}
			}
		};
		if (ImGui::Button(ICON_FA_FILE " Load from File",
			ImVec2(Settings::Px(180.0f), Settings::Px(30.0f))))
			loadFile();
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("Load from File (Ctrl+O)");
		// UI: row 254 - guard against KeyAlt so AltGr+O (Ctrl+Alt on European
		// Windows layouts) does not trigger Load from File.
		if (ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt && ImGui::IsKeyPressed(ImGuiKey_O, false))
			loadFile();

		ImGui::SameLine();
		// Recent files: the five last loaded/saved paths, newest first, from
		// [recent] in settings.ini - reloading an old script is one click
		// instead of a dialog trek.  Grey while the list is empty; the popup
		// rows show the base name and tooltip the full path.
		ImGui::BeginDisabled(Settings::Current.Recent.empty());
		if (ImGui::Button(ICON_FA_LIST_UL " Recent", ImVec2(Settings::Px(90.0f), Settings::Px(30.0f))))
			ImGui::OpenPopup("##ed_recent_popup");
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("The five last used files, newest first.\nRight-click an entry to remove it.");
		ImGui::EndDisabled();
		if (ImGui::BeginPopup("##ed_recent_popup"))
		{
			for (int i = 0; i < (int)Settings::Current.Recent.size(); ++i)
			{
				// UI: row 256 - the entry used to be bound by reference into the
				// vector that this very loop mutates: the right-click branch
				// erases the element, and loadFile() -> PushRecent() erases it
				// again and inserts it at the front.  The reference then
				// pointed at the neighbouring path (or at freed memory after a
				// reallocation), so the activity log named a file that was
				// never removed and the tooltip showed a path that was never
				// clicked.  Work on a copy of the path.
				const std::string r = Settings::Current.Recent[i];
				// UI: row 256 - MenuItemEx does PushID(label), so the label was
				// the widget id: two recent files with the same base name
				// (C:\a\load.lua and D:\b\load.lua) shared one id, and a
				// single click then fired both rows - the second file was
				// loaded instead of the first.  The row index gives every
				// entry its own id.
				ImGui::PushID(i);
				if (ImGui::MenuItem(BaseName(r).c_str()))
					loadFile(r.c_str());
				else if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
				{
					// UI: row 149 - a renamed or moved file used to sit in the list
					// until it failed on use; right-click drops the entry now.
					Settings::Current.Recent.erase(Settings::Current.Recent.begin() + i);
					Settings::Save();
					Activity::Push("Removed " + r + " from the recent list.");
					Toasts::Push(Toasts::Info, "Removed from recent files.");
					ImGui::PopID();
					break;   // indices shifted; the next frame redraws the popup
				}
				if (ImGui::IsItemHovered())
				{
					// UI: row 213 - same format-string family: r is a full user path.
					const std::string tip = r + "\nRight-click removes the entry.";
					ImGui::SetTooltip("%s", tip.c_str());
				}
				ImGui::PopID();
			}
			ImGui::EndPopup();
		}

		ImGui::SameLine();
		ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x);
		// items_count is an int: size_t has no implicit conversion (C2664).
		if (!resources.empty())
		{
			if (ImGui::Combo("##resources", &selectedResource, resources.data(), (int)resources.size()))
			{
				// UI: row 154 - persist by name, not index: the stopper erases
				// entries, so an index from settings.ini could name a stranger.
				Settings::Current.ResourceName = resources[selectedResource];
				Settings::Save();
			}
			// UI: row 230 - the Executor's target combo offers the same compiled-in
			// sample names; the hover tooltip says so where the selection happens.
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("%s",
					"Compiled-in sample names - nothing is read from a server.");
		}
		else
			// The stopper can erase the last entry; without a fallback the row
			// would just be empty where a selection used to be.
			ImGui::TextColored(ColMuted, "No resources left to select.");
		ImGui::PopItemWidth();
	}
}
