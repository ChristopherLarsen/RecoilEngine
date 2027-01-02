/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "System/Platform/MessageBox.h"
#include <windows.h>
#include <nowide/convert.hpp>


namespace Platform {

// KT1: the game's window is kept off the display until its first picture, and a box that belongs to it would be too:
// an error before that picture would wait for a click nobody can give
static HWND Owner()
{
	const HWND window = GetActiveWindow();
	DWORD cloaked = 0;

	if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll"); dwm != nullptr) {
		using GetAttribute = HRESULT(WINAPI*)(HWND, DWORD, PVOID, DWORD);
		const auto get = reinterpret_cast<GetAttribute>(GetProcAddress(dwm, "DwmGetWindowAttribute"));

		constexpr DWORD CLOAKED = 14; // DWMWA_CLOAKED, Windows 8 and later
		if (window != nullptr && get != nullptr && FAILED(get(window, CLOAKED, &cloaked, sizeof(cloaked))))
			cloaked = 0;
		FreeLibrary(dwm);
	}

	return (cloaked != 0)? nullptr: window;
}

/**
 * @brief message box function
 */
void MsgBox(const char* message, const char* caption, unsigned int flags)
{
	// Translate spring flags to corresponding win32 dialog flags
	unsigned int winFlags = MB_TOPMOST | MB_OK;
	if (flags & MBF_EXCL)  winFlags |= MB_ICONEXCLAMATION;
	if (flags & MBF_INFO)  winFlags |= MB_ICONINFORMATION;
	if (flags & MBF_CRASH) winFlags |= MB_ICONERROR;

	::MessageBox(Owner(), nowide::widen(message).c_str(), nowide::widen(caption).c_str(), winFlags);
}

}; //namespace Platform
