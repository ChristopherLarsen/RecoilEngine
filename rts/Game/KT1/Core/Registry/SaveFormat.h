/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 whole-save format version (ZERO-LUA-ENGINE-PLAN, risks: "Saves"). The save header's version string carries
// " kt1-save-v<N>" after the engine sync version. A save with no stamp or an older one is refused with a readable
// message before CREG reads anything. Standard library only (engine-free tests: Test/SaveFormat).

#ifndef KT1_CORE_REGISTRY_SAVE_FORMAT_H
#define KT1_CORE_REGISTRY_SAVE_FORMAT_H

#include "../Common/StampRate.h"

#include <optional>
#include <string>
#include <string_view>

namespace KT1::Core::Registry {

// DESIGN: 18 = the economy's new scale (docs/engine/rules/ecoscale.md): the same layout, but an older save holds stores, costs and incomes of the old scale beside this version's prices; 17 = the 1258 field: the frame of the Arachnid command unit's last aim (CKT1AraCommanderScript::lastAim); 16 = the 1253 field: someone stood on the goal of this move (CSupComGroundMoveType::coverTaken); 15 = the 1252 field: the unit stepped aside for from far off (CSupComGroundMoveType::headOnTo); 14 = the 1250 fields: where a unit waits beside a gap's lane and the wall it keeps to in a corridor (CSupComGroundMoveType::gqAside, gqStand, laneOn, lanePt, laneDir), how far a crowd on the goal reaches (CSupComGroundMoveType::coverReach), an aircraft's take-off run and whether it gains speed by KMove (CSupComAirMoveType::takeoffRun, gainsByKMove), where a builder last got on (CBuilderCAI::kt1StandFrom); 13 = the 1248 field: since when a unit has been at rest (CSupComGroundMoveType::scRestSince); 12 = the 1243 field: a step onto the line of a gap (CSupComGroundMoveType::linedUp); 11 = the 1242 fields: the standing unit last slid round and the best facing on a held leg (CSupComGroundMoveType::scSlideAt, scSlideHalf, holdBestAlign); 10 = the 1241 field: whether a unit presses on to a taken goal (CSupComGroundMoveType::coverPresses); 9 = the 1239 fields: whether a gone unit counts as lost (CUnit::countsAsLost); 8 = the 1238 fields: the push of a unit in the way and the frame of arrival at a path point (CSupComGroundMoveType), the pushes of CGroundMoveType; 7 = what an order became when its target went, and where the target of an attack was last (IN2); 6 = the 1237 fields: the hover lean shares the recoil spring's tilt, which keeps where its tick began; 5 = the 1236 fields: the pressed line's goal, a wreck's sea bed, sight at an effect's start, an upgrade's work, guns that share a clock, whether a gun's target is an order's (kt1OrderTarget); 4 = a factory's next ask for its pad, an aircraft's kept goal and its turn are saved (RR-13, RR-12, N49); 3 = each unit's idle and sleep run and its formation priority are saved (L21615); 2 = zero-Lua saves (no
// LuaRules synced state); 1 = every save before the stamp existed (no stamp).
// Bump when the whole-save layout changes in a way old saves cannot load. CREG's own checksum covers members only: bytes that a
// CR_SERIALIZER adds (CUnit::SerializeSupComState) pass it, so with LoadBadSaves on, this number is what refuses an older save.
inline constexpr int SAVE_FORMAT_VERSION = 18;
inline constexpr char SAVE_FORMAT_TAG[] = " kt1-save-v";

// The RNG serializer and the ground movement post-load callbacks run
// inside CREG on this thread and must use the same layout as the caller.
class LayoutScope {
public:
	explicit LayoutScope(bool full) : previous(current) { current = full; }
	~LayoutScope() { current = previous; }
	LayoutScope(const LayoutScope&) = delete;
	LayoutScope& operator=(const LayoutScope&) = delete;
	static std::optional<bool> Current() { return current; }
private:
	inline static thread_local std::optional<bool> current;
	std::optional<bool> previous;
};

// Historical v2 files used the same stamp for both byte layouts. They
// still need the original setting. New files declare the layout explicitly.
enum class SaveLayout { Unmarked, Full, Stock, Invalid };
inline constexpr std::string_view LAYOUT_TAG = " kt1-state=";

inline std::string SaveFormatStamp(SaveLayout layout = SaveLayout::Unmarked) {
	std::string s = std::string(SAVE_FORMAT_TAG) + std::to_string(SAVE_FORMAT_VERSION);
	if (layout == SaveLayout::Full || layout == SaveLayout::Stock) {
		s += LAYOUT_TAG;
		s += layout == SaveLayout::Full ? "full" : "stock";
	}
	return s;
}

inline SaveLayout SaveLayoutOf(std::string_view version) {
	const size_t at = version.rfind(SAVE_FORMAT_TAG);
	if (at == std::string_view::npos) return SaveLayout::Unmarked;
	version.remove_prefix(at + sizeof(SAVE_FORMAT_TAG) - 1);
	const size_t end = version.find_first_not_of("0123456789");
	if (end == std::string_view::npos) return SaveLayout::Unmarked;
	version.remove_prefix(end);
	if (!version.starts_with(LAYOUT_TAG))
		return version.starts_with(" kt1-state") ? SaveLayout::Invalid : SaveLayout::Unmarked;
	version.remove_prefix(LAYOUT_TAG.size());
	const auto value = version.substr(0, version.find(' '));
	if (value == "full") return SaveLayout::Full;
	if (value == "stock") return SaveLayout::Stock;
	return SaveLayout::Invalid;
}

inline bool LoadFullState(SaveLayout layout, bool configured) {
	return layout == SaveLayout::Full || (layout == SaveLayout::Unmarked && configured);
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
	if (v == SAVE_FORMAT_VERSION) {
		if (SaveLayoutOf(version) == SaveLayout::Invalid)
			return "This saved game has an unknown simulation state layout and cannot be loaded.";
		return {};
	}
	if (v < SAVE_FORMAT_VERSION)
		return "This saved game was made by an older version of Kardashev Type One (save format " + std::to_string(v)
			+ ", this version needs " + std::to_string(SAVE_FORMAT_VERSION) + ") and can no longer be loaded.";
	return "This saved game was made by a newer version of Kardashev Type One (save format " + std::to_string(v)
		+ ", this version reads " + std::to_string(SAVE_FORMAT_VERSION) + "). Update the game to load it.";
}

// empty when the save was made at this engine's sim rate; otherwise the message shown to the player. A save holds step numbers and
// step counts, so one of another rate never loads, LoadBadSaves or not. mine: this engine's sync version
inline std::string SaveRateRefusal(std::string_view version, std::string_view mine) {
	const int saved = StampRate(version.substr(0, version.rfind(SAVE_FORMAT_TAG))), ours = StampRate(mine);
	if (saved == ours) return {};
	return "This saved game was made by a version of Kardashev Type One that runs " + std::to_string(saved)
		+ " simulation steps a second. This version runs " + std::to_string(ours) + " and cannot load it.";
}

} // namespace KT1::Core::Registry

#endif
