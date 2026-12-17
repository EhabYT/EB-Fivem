#pragma once

#include "gui.h"   // extern HWND window - the host window (defined in main.cpp)

#include <Windows.h>
#include <cstring>

// One shared Win32 clipboard writer: Config's "Copy diagnostics", the
// landing tab's session-log "Copy", the Resources dump-path copy and the
// Resources trigger copy all need exactly this, and keeping it header-only
// means no project-file change for a second translation unit.
//
// UI: row 259 - the clipboard needs an OWNER.  OpenClipboard(NULL) opens it
// without one, and EmptyClipboard() then sets the owner to NULL as well -
// and SetClipboardData() fails without an owner, so the copy published
// nothing at all while the UI reported success.  The owner is the host
// window (the same window every dialog of this UI belongs to); a hidden
// message-only window stands in for the rare case where the host window is
// not known yet.
//
// The writer also stops counting a half-finished copy as a success: the
// clipboard is emptied first (and a refusal aborts the copy), the Unicode
// format is published first, and only a published format counts as copied.

namespace Clipboard
{
	// The window that owns the clipboard while a copy is in flight.  Never
	// NULL - SetClipboardData() refuses to publish without an owner.
	inline HWND OwnerWindow()
	{
		if (window != NULL)
			return window;
		// No host window yet: a message-only window is enough.  The system
		// renders clipboard formats itself, so this window never has to
		// paint anything.  Created once, on the thread that copies - all
		// copies come from the render thread.
		static HWND fallback = NULL;
		if (fallback == NULL)
		{
			WNDCLASSA wc = { 0 };
			wc.lpfnWndProc = DefWindowProcA;
			wc.hInstance = GetModuleHandleA(NULL);
			wc.lpszClassName = "EBenginClipboardOwner";
			// "Already exists" is fine: the class is registered once per
			// process and the window below is what matters.
			RegisterClassA(&wc);
			fallback = CreateWindowExA(0, wc.lpszClassName, "", 0, 0, 0, 0, 0,
				HWND_MESSAGE, NULL, wc.hInstance, NULL);
		}
		return fallback;
	}
}

// CF_TEXT with a moveable global; the global is freed again when
// SetClipboardData refuses it (the clipboard owns it once it accepts).
inline bool CopyTextToClipboard(const char* text)
{
	// An empty string is not a copy: publishing it would wipe whatever the
	// user had on the clipboard and answer "copied" for nothing.  No caller
	// can reach this (every one of them has content), but the writer is
	// shared, so the guard belongs here.
	if (text == NULL || *text == '\0')
		return false;

	// UI: row 176 - the clipboard is one global lock: a single busy viewer
	// (Excel mid-copy, a clipboard manager syncing) made OpenClipboard fail
	// and the UI reported "clipboard busy" although a moment later the same
	// copy would have succeeded.  A short bounded retry turns that common
	// transient case into a copy instead of an error; five tries at 15ms
	// stay far below anything a user perceives as a stall.
	const HWND owner = Clipboard::OwnerWindow();
	bool opened = false;
	for (int attempt = 0; attempt < 5 && !opened; ++attempt)
	{
		if (attempt)
			Sleep(15);
		// UI: row 259 - the owner is a real window, never NULL: with a NULL
		// owner EmptyClipboard() leaves the clipboard ownerless and
		// SetClipboardData() then fails, so the copy published nothing.
		opened = OpenClipboard(owner) != FALSE;
	}
	if (!opened)
		return false;

	// Both formats are built BEFORE the clipboard is emptied: a conversion
	// or allocation failure must not cost the user what was already in the
	// clipboard.
	const size_t len = std::strlen(text) + 1;
	HGLOBAL gAnsi = GlobalAlloc(GMEM_MOVEABLE, len);
	if (gAnsi != NULL)
	{
		void* p = GlobalLock(gAnsi);
		if (p != NULL)
		{
			std::memcpy(p, text, len);
			GlobalUnlock(gAnsi);
		}
		else
		{
			GlobalFree(gAnsi);
			gAnsi = NULL;
		}
	}

	// UI: row 177 - CF_TEXT alone is ANSI: anything outside the active code
	// page (an umlaut in a path, a non-ASCII lua string) arrived mangled in
	// Unicode-aware targets, which is most of them.  Offer CF_UNICODETEXT as
	// well; a handle belongs to the clipboard once SetClipboardData accepts
	// it, so the second global follows the same free-on-refuse rule.
	// UI: row 255 - paths from GetModuleFileNameA/GetOpenFileNameA and key
	// names from GetKeyNameTextA are in CP_ACP (Windows ANSI), where umlauts
	// are single bytes that CP_UTF8 with dwFlags=0 silently turns into
	// U+FFFD.  Probe CP_UTF8 with MB_ERR_INVALID_CHARS first and fall back
	// to CP_ACP.
	UINT cp = CP_UTF8;
	DWORD mbFlags = MB_ERR_INVALID_CHARS;
	int wlen = MultiByteToWideChar(cp, mbFlags, text, -1, NULL, 0);
	if (wlen <= 0)
	{
		cp = CP_ACP;
		mbFlags = 0;
		wlen = MultiByteToWideChar(cp, mbFlags, text, -1, NULL, 0);
	}
	HGLOBAL gWide = NULL;
	if (wlen > 0)
	{
		gWide = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)wlen * sizeof(wchar_t));
		if (gWide != NULL)
		{
			wchar_t* pw = (wchar_t*)GlobalLock(gWide);
			if (pw != NULL)
			{
				MultiByteToWideChar(cp, mbFlags, text, -1, pw, wlen);
				GlobalUnlock(gWide);
			}
			else
			{
				GlobalFree(gWide);
				gWide = NULL;
			}
		}
	}

	// UI: row 259 - EmptyClipboard() is what makes the owner the real
	// clipboard owner, and it is the one step that can fail on its own.
	// If it does, nothing can be published: close the clipboard, drop the
	// handles and report the copy as failed instead of emptying the user's
	// clipboard for nothing.
	if (!EmptyClipboard())
	{
		if (gAnsi != NULL)
			GlobalFree(gAnsi);
		if (gWide != NULL)
			GlobalFree(gWide);
		CloseClipboard();
		return false;
	}

	// Publish.  The Unicode format goes first: it is the one every modern
	// target reads, and the ANSI one is a courtesy for the old ones (the
	// system converts CF_UNICODETEXT to CF_TEXT on demand, but only if the
	// owner can render it - ours cannot, so the format is offered here).
	bool okWide = false, okAnsi = false;
	if (gWide != NULL)
		okWide = SetClipboardData(CF_UNICODETEXT, gWide) != NULL;
	if (!okWide && gWide != NULL)
		GlobalFree(gWide);
	if (gAnsi != NULL)
		okAnsi = SetClipboardData(CF_TEXT, gAnsi) != NULL;
	if (!okAnsi && gAnsi != NULL)
		GlobalFree(gAnsi);

	CloseClipboard();

	// UI: row 259 - the old answer was "one of the two formats worked",
	// which reported success for a clipboard that held nothing a
	// Unicode-aware target could read.  A copy counts as copied when the
	// Unicode format is on the clipboard; the ANSI one is a bonus that
	// never turns a failed copy into a reported success.
	return okWide;
}
