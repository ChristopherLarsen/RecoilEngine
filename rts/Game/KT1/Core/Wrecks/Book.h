/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core: the rule's state and its calls, ported from eco_wrecks.lua as it is (REQ ECO-009, ORD-014; what looks
// wrong is listed in game-build docs/engine/rules/wrecks.md). Every container is walked in ascending order. A reference
// into the state is never held across a World call: a write may raise a call-in that calls back in. No engine include.
//
// A step is resumable, as the Lua gadget's GameFrame needs Lua in its middle: Begin(frame), then Next() until it says
// None. Poses is answered by Poses(), Pose by Pose().
#ifndef KT1_CORE_WRECKS_BOOK_H
#define KT1_CORE_WRECKS_BOOK_H

#include <cstdint>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Common/DueWheel.h"
#include "Game/KT1/Core/Ident/UnitIdent.h"
#include "Types.h"

namespace KT1::Core::Wrecks {

enum class Made : uint8_t { Unknown, None, Held, Placed };

// a wreck just placed, for the Lua that keeps its records
struct Placed {
	Wreck wreck;
	int feature = NONE;
	bool posed = false;
	Angles laid{};        // the rotation given (posed)
	Angles readBack{};    // the rotation read back after it (posed)
};

struct Pause {
	enum class Kind : uint8_t { None, Poses, Pose, Placed };
	Kind kind = Kind::None;
	int unit = NONE;                   // Pose
	std::span<const int> features;     // Poses: valid until the next call
	Placed placed;                     // Placed
};

// PARITY:09-013 a new structure takes away a wreck on its exact spot when the wreck is of a kind of its own line: the kind
// itself or one it upgrades into (the original's RebuildBonusIds; its CUnitMobileBuildTask neither reclaims such a wreck nor
// keeps it). next(d): the kind d upgrades into, -1 none; own: def takes its own kind alone (RebuildsOwnKindOnly). Health is given
// for the same kind alone (Book::RebuildShare).
template<typename Next>
bool RebuildsOver(int def, float x, float z, int sourceDef, float wx, float wz, const Next& next, bool own = false) {
	if (x != wx || z != wz)
		return false;
	if (own)
		return def == sourceDef;
	constexpr int LONGEST_LINE = 8;   // DESIGN: no line is longer; ends a loop in the data
	for (int d = def, i = 0; d >= 0 && i < LONGEST_LINE; d = next(d), i++) {
		if (d == sourceDef)
			return true;
	}
	return false;
}

// V10 Economy. PARITY: Economy.RebuildBonusIds names the line on radar (UEB3101_unit.bp:98), sonar and shields, but the kind alone
// on factories (UEB0101), support factories (ZEB9501), extractors (UEB1103_unit.bp:83), the first Cybran station (XRB0104) and the
// Cybran T3 shield (URB4206), which the T2 shield's list still names.
// Those take no wreck of their upgrades: the engineer reclaims it first and its mass is paid.
inline bool RebuildsOwnKindOnly(const Ident::Unit& is) {
	if (is.Factory() || is.Is(Ident::Role::Extractor)) return true;
	return is.race == Ident::Race::Arachnid && is.variant == 1
		&& ((is.tier == 2 && is.Is(Ident::Role::EngineeringStation)) || (is.tier == 3 && is.Is(Ident::Domain::Building, Ident::Role::Shield)));
}

class Book {
public:
	// a new game or a Lua reload: nothing is kept. frame: the current step.
	void Reset(const Settings& settings, std::vector<DefFacts> defs, bool hasWreckFeature, int frame);
	void SetValues(Values v) { values = std::move(v); }
	const Values& Current() const { return values; }

	// the health before the hit; unset: a paralyzer or no unit
	Hit Damaged(int unit, float damage, bool paralyzer, World& world);
	Result Died(const Death& death, World& world);
	// REQ ORD-014 R2, R8: a held wreck's death sequence starts at step `contact` at x, y, z. False: none held.
	bool Release(int unit, float x, float y, float z, int contact, World& world, Wreck& out);
	bool Drop(int unit);       // a held wreck that will never be placed

	void MarkNoWreck(int unit) { Set(noWreck, unit, true); }        // cleared on death before reuse of this ID
	void MarkNoOverkill(int unit) { Set(noOverkill, unit, true); }

	// PARITY:fa-lua SimUtils.lua: an unfinished unit no army has room for leaves what was spent on it, if more than half is
	// built: cost x progress in metal, no energy, no factors, structures and giants too. For the death that follows at once.
	void MarkRefund(int unit) { refund = unit; }

	// REQ ECO-009 R5: returns the damage the feature takes
	float FeatureDamaged(int feature, float damage, bool byWeapon, World& world);
	void FeatureDestroyed(int feature);

	void Begin(int frame);                 // a step's pass; a second call for the same step changes nothing
	Pause Next(World& world);
	void Poses(std::span<const PoseNow> answers, World& world);     // in the order of Pause::features
	void Pose(const DeathPose& pose, World& world);

	Made MadeOf(int unit, int& feature) const;
	bool Ours(int feature) const { return Get(ours, feature); }
	bool Holds(int unit) const;
	bool PendingFor(int unit) const;
	int DueOf(int unit) const;                      // the step its waiting wreck appears; NONE: none waits
	// PARITY:09-013 same blueprint, same site. Remaining reclaim grants initial health only.
	float RebuildShare(int def, float x, float z, int sourceDef, float wx, float wz,
		float remaining, float maximum, float left, World& world) const;
	size_t Pending() const { return pending.size(); }
	size_t Posed() const { return posed.size(); }
	// eco_wrecks.lua's s_to_frames, at least 1
	int Steps(float seconds) const;

private:
	friend struct SaveAccess;   // a saved game (WrecksSave.h)
	enum class Stage : uint8_t { Done, Keep, KeepAsked, Collect, Make, PoseAsked, Report };
	struct Lying {
		int feature;
		int born;
		bool young;
	};
	struct MadeRecord {
		Made kind = Made::Unknown;
		int feature = NONE;
	};

	static bool Get(const std::vector<uint8_t>& flags, int id);
	static void Set(std::vector<uint8_t>& flags, int id, bool value);

	Outcome Decide(const Death& death, World& world, Result& result);
	void Place(Wreck& wreck, float x, float z, bool inWater) const;
	int DeathSteps(const DefFacts& def, const DeathVariants::Played& played, bool airborne) const;
	int ShipSteps(const DefFacts& def, const DeathVariants::Played& played, const Wreck& wreck, World& world) const;   // 0: no ship delay
	int CargoSteps() const;
	void Add(const Wreck& wreck);
	void Record(int unit, Made kind, int feature = NONE);
	void Cap(int newest, World& world);
	void StartWheel(int step);   // empty, its last step taken `step`
	void Collect();
	void StartWreck(int32_t seq, World& world);
	bool AskPoses(Pause& pause);

	Settings settings;
	Values values;
	std::vector<DefFacts> defs;
	bool hasWreckFeature = false;

	int refund = NONE;                              // the unit MarkRefund named, until the next death; never saved
	std::vector<Hit> hits;                          // by unit id
	std::vector<std::pair<int, Wreck>> held;        // by unit id, ascending
	std::vector<std::pair<int32_t, Wreck>> pending; // in the order made: the Lua's list
	int32_t serial = 0;
	DueWheel wheel;                                 // the pending wrecks' numbers by their step
	std::vector<uint8_t> ours, noWreck, noOverkill;
	std::vector<MadeRecord> made;                   // by unit id
	std::vector<Lying> posed;                       // by feature id, ascending
	std::vector<int32_t> placedAt;                  // by feature id: the order it was placed in, 0 none (port 02-041 cap tie-break)
	int32_t placeSerial = 0;                        // the last placement number given

	// the pass under way
	Stage stage = Stage::Done;
	int passFrame = 0;
	bool begun = false;
	bool passAll = false;
	std::vector<int> asked;                         // Poses: the features
	std::vector<int32_t> due;
	size_t next = 0;
	Placed current;
	Creation creation;
};

} // namespace KT1::Core::Wrecks

#endif
