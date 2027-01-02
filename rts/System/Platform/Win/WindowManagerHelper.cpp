/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "System/Platform/WindowManagerHelper.h"
#include <SDL_hints.h>
#include <SDL_syswm.h>
#include <windows.h>

#include <cassert>


namespace WindowManagerHelper {

void BlockCompositing(SDL_Window* window)
{
#ifndef HEADLESS
	// only available in WinVista+
	HMODULE dwmapiDllHandle = LoadLibrary(L"dwmapi.dll");

	if (dwmapiDllHandle != nullptr) {
		using DwmEnableCompositionFunction = HRESULT(*)(UINT uCompositionAction);
		auto DwmEnableComposition = (DwmEnableCompositionFunction) ::GetProcAddress(dwmapiDllHandle, "DwmEnableComposition");
		if (DwmEnableComposition != nullptr) {
			static const unsigned int DWM_EC_DISABLECOMPOSITION = 0U;
			DwmEnableComposition(DWM_EC_DISABLECOMPOSITION);
		}

		FreeLibrary(dwmapiDllHandle);
	}
#endif
}


int GetWindowState(SDL_Window* window)
{
	int state = 0;
#ifndef HEADLESS
	WINDOWPLACEMENT wp;
	wp.length = sizeof(WINDOWPLACEMENT);

	struct SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	SDL_GetWindowWMInfo(window, &info);

	if (GetWindowPlacement(info.info.win.window, &wp)) {
		if (wp.showCmd == SW_SHOWMAXIMIZED)
			state = SDL_WINDOW_MAXIMIZED;
		if (wp.showCmd == SW_SHOWMINIMIZED)
			state = SDL_WINDOW_MINIMIZED;
	}
#endif
	return state;
}


// taken from http://stackoverflow.com/questions/27116152
void SetWindowResizable(SDL_Window* window, bool resizable)
{
#ifndef HEADLESS
	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	SDL_GetWindowWMInfo(window, &info);

	HWND hwnd = info.info.win.window;
	DWORD style = GetWindowLong(hwnd, GWL_STYLE);
	if (resizable) {
		style |= (WS_THICKFRAME | WS_MAXIMIZEBOX);
	} else {
		style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
	}
	SetWindowLong(hwnd, GWL_STYLE, style);
#endif
}


void LowerWindow(SDL_Window* window)
{
#ifndef HEADLESS
	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if (!SDL_GetWindowWMInfo(window, &info))
		return;

	SetWindowPos(info.info.win.window, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
#endif
}


void SetNoInitialFocus(SDL_Window* window)
{
#ifndef HEADLESS
	// on Windows the hint alone keeps the focus away
	assert(SDL_GetHintBoolean(SDL_HINT_WINDOW_NO_ACTIVATION_WHEN_SHOWN, SDL_FALSE));
#endif
}


void DisableWindowGhosting()
{
#ifndef HEADLESS
	// affects the whole process, for the rest of its lifetime
	DisableProcessWindowsGhosting();
#endif
}


bool CloakWindow(SDL_Window* window, bool cloak)
{
#ifndef HEADLESS
	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if (!SDL_GetWindowWMInfo(window, &info))
		return false;

	HMODULE dwm = LoadLibrary(L"dwmapi.dll");
	if (dwm == nullptr)
		return false;

	using SetAttribute = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
	using Flush = HRESULT(WINAPI*)();
	const auto set = reinterpret_cast<SetAttribute>(::GetProcAddress(dwm, "DwmSetWindowAttribute"));
	const auto flush = reinterpret_cast<Flush>(::GetProcAddress(dwm, "DwmFlush"));

	// the picture just handed over is on the window's surface before the window appears
	if (!cloak && flush != nullptr)
		flush();

	constexpr DWORD CLOAK = 13; // DWMWA_CLOAK, Windows 8 and later
	const BOOL on = cloak;
	const bool done = (set != nullptr && SUCCEEDED(set(info.info.win.window, CLOAK, &on, sizeof(on))));
	FreeLibrary(dwm);
	return done;
#else
	return false;
#endif
}

}; // namespace WindowManagerHelper
