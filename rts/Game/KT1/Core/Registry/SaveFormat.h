/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 whole-save format version (ZERO-LUA-ENGINE-PLAN, risks: "Saves"). The save header's version string carries
// " kt1-save-v<N>" after the engine sync version. A save with no stamp or an older one is refused with a readable
// message before CREG reads anything. Standard library only (engine-free tests: Test/SaveFormat).

#ifndef KT1_CORE_REGISTRY_SAVE_FORMAT_H
#define KT1_CORE_REGISTRY_SAVE_FORMAT_H

#include <string>
#include <string_view>

namespace KT1::Core::Registry {

// DESIGN: 2 = zero-Lua saves (no LuaRules synced state); 1 = every save before the stamp existed (no stamp).
// Bump when the whole-save layout changes in a way old saves cannot load.
inline constexpr int SAVE_FORMAT_VERSION = 2;
inline constexpr char SAVE_FORMAT_TAG[] = " kt1-save-v";

inline std::string SaveFormatStamp() {
	return std::string(SAVE_FORMAT_TAG) + std::to_string(SAVE_FORMAT_VERSION);
}

// the version a save header's version string records: 1 when it has no stamp (or a malformed one)
inline int SaveFormatOf(std::string_view version) {
	const size_t at = version.rfind(SAVE_FORMAT_TAG);
	if (at == std::string_view::npos)
		return 1;
	size_t i = at + sizeof(SAVE_FORMAT_TAG) - 1;
	int n = 0;
	bool any = false;
	while (i < version.size() && version[i] >= '0' && version[i] <= '9' && n < 100000) {
		n = n * 10 + (version[i++] - '0');
		any = true;
	}
	return any ? n : 1;
}

// empty when the save can load; otherwise the message shown to the player
inline std::string SaveFormatRefusal(std::string_view version) {
	const int v = SaveFormatOf(version);
	if (v == SAVE_FORMAT_VERSION)
		return {};
	if (v < SAVE_FORMAT_VERSION)
		return "This saved game was made by an older version of Kardashev Type One (save format " + std::to_string(v)
			+ ", this version needs " + std::to_string(SAVE_FORMAT_VERSION) + ") and can no longer be loaded.";
	return "This saved game was made by a newer version of Kardashev Type One (save format " + std::to_string(v)
		+ ", this version reads " + std::to_string(SAVE_FORMAT_VERSION) + "). Update the game to load it.";
}

} // namespace KT1::Core::Registry

#endif
