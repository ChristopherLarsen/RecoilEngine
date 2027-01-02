/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Selection rules and control groups (LuaUI/lib/sel_rank.lua, ctrl_groups.lua, hud_select.lua). No engine include.

#pragma once

#include "../HudKit/UnitText.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace KT1::Core::HudSelect {

// PARITY:faf-re UserUnit.cpp:2669-2675 (OR6a): a unit still being built cannot be selected, unless it is a factory or
// takes orders while it is built (customParams ord_queue_unbuilt). A drone carrier is no factory in the original.
inline bool UnfinishedSelectable(bool factory, bool carrier, bool queues) { return queues || (factory && !carrier); }

using Units = std::vector<int>;

// DESIGN: Bulkhead groups show the five largest types. Stable ties matter when
// a group is refreshed in a different membership order while the pointer rests.
struct GroupMix {
	static constexpr size_t LIMIT = 5;
	int count = 0;
	std::map<int, int> byDef;
	bool Wide() const { return count >= 1000; }   // DESIGN: four digits need the small type

	void Add(int def) { ++count; ++byDef[def]; }
	template<class Name>
	std::string Tip(Name name) const {
		std::vector<std::pair<int, int>> types(byDef.begin(), byDef.end());
		const auto n = std::min(LIMIT, types.size());
		std::partial_sort(types.begin(), types.begin() + n, types.end(), [](const auto& a, const auto& b) {
			return a.second != b.second ? a.second > b.second : a.first < b.first;
		});
		std::string out;
		for (size_t i = 0; i < n; ++i) {
			if (i) out += ", ";
			out += std::to_string(types[i].second) + " x " + name(types[i].first);
		}
		return types.size() > n ? out + ", ..." : out;
	}
};

// DESIGN: Glass uses the space above the card and the open order tray.
// The top 160dp, two 3dp insets and the fixed 24dp arrow precede 42dp rows.
constexpr int GLASS_PAIRED = 2, GLASS_PACKED = 4;
constexpr float GLASS_TOP = 160.0f, GLASS_HEAD = 30.0f, GLASS_PITCH = 42.0f, GLASS_GAP = 4.0f;
inline size_t GlassGroupRows(size_t count, int columns) { return (count + columns - 1) / columns; }
inline bool GlassGroupsFit(size_t rows, float lowerEdge, float top) {
	return top + GLASS_HEAD + GLASS_PITCH * static_cast<float>(rows) + GLASS_GAP <= lowerEdge;
}
inline int GlassGroupColumns(size_t count, float lowerEdge, float top = GLASS_TOP) {
	if (GlassGroupsFit(count, lowerEdge, top)) return 1;
	return GlassGroupsFit(GlassGroupRows(count, GLASS_PAIRED), lowerEdge, top) ? GLASS_PAIRED : GLASS_PACKED;   // DESIGN: four columns stay left of the economy details
}
// The overview map is open from the start (owner 2026-12-31) and its first place is the groups' own. Where the two would meet,
// the groups stand under the map; with no room there, beside it. All in dp; count 0: the bar is folded to its arrow.
struct GlassBox { float left = 0, top = 0, right = 0, bottom = 0; };
struct GlassRail { float left = 0, top = GLASS_TOP; int columns = 1; };
inline GlassRail PlaceGlassGroups(size_t count, float lowerEdge, const std::optional<GlassBox>& map) {
	constexpr float CLEAR = 8.0f;        // DESIGN: between the map and the groups
	GlassRail home{0.0f, GLASS_TOP, GlassGroupColumns(count, lowerEdge)};
	if (!map) return home;
	const float width = home.columns == GLASS_PACKED ? 212.0f : home.columns == GLASS_PAIRED ? 112.0f : 60.0f;   // hud_glass.rcss #groups
	const float bottom = GLASS_TOP + GLASS_HEAD + GLASS_PITCH * static_cast<float>(GlassGroupRows(count, home.columns));
	if (map->left >= width || map->right <= 0.0f || map->top >= bottom || map->bottom <= GLASS_TOP) return home;
	const float below = map->bottom + CLEAR;
	const int columns = GlassGroupColumns(count, lowerEdge, below);
	if (GlassGroupsFit(GlassGroupRows(count, columns), lowerEdge, below)) return {0.0f, below, columns};
	home.left = map->right + CLEAR;
	return home;
}

// Quiet scripted changes name the actual resulting selection. If a player
// clicks before the next SelectionChanged callback, their click still speaks.
class SelectionCue {
public:
	void Quiet(const Units& units) {
		quiet = std::set<int>(units.begin(), units.end());
		if (*quiet == previous) quiet.reset();
	}
	std::optional<int> Changed(const Units& units) {
		std::set<int> next;
		std::optional<int> first;
		for (const int unit: units) {
			next.insert(unit);
			if (!first && !previous.contains(unit)) first = unit;
		}
		if (quiet == next) first.reset();
		quiet.reset();
		previous = std::move(next);
		return first;
	}
private:
	std::set<int> previous;
	std::optional<std::set<int>> quiet;
};

// The engine's own box-selection sample: only where the KT1 sound manager does not answer the selection itself
// (it is off, or the viewer has no units of their own), so a box makes one sound.
inline bool StockSelectSound(bool managed, bool spectating) { return !managed || spectating; }

// PARITY: faf-re ui/SelectionDragger.cpp:399-419, lua.nx2:lua/ui/game/gamemain.lua:697: a box selects once, what it keeps. The
// engine's own box has all in it selected by the time the button is up; the change is told after HudSelect has put its own in place.
inline bool SelectionWaits(bool pressHeld, bool buttonDown) { return pressHeld && !buttonDown; }

// An armed left click can issue and disarm before the first selection update.
// Its ownership lives on the button event, so a release and new press between
// polls do not leave a stale latch behind. Other exclusions latch as before.
class BandGesture {
public:
	enum class Phase { Idle, Begin, Holding, Released, Cancelled };
	Phase Sample(bool left, bool orderPress, bool noBand) {
		if (left && orderPress) {
			if (!down) return Phase::Idle;
			down = false;
			return Phase::Cancelled;
		}
		if (left == down) return left ? Phase::Holding : Phase::Idle;
		down = left;
		if (!left) return Phase::Released;
		return noBand ? Phase::Idle : Phase::Begin;
	}
private:
	bool down = false;
};

// The replay camera setting scales its own click tolerance. Both the engine
// preview and HUD release use displacement from the press, never path length.
inline float DragThreshold(float pixels, float scale, float multiplier = 1.0f) {
	return std::clamp(pixels, 1.0f, 30.0f) * scale * std::clamp(multiplier, 0.5f, 6.0f);
}
inline bool Dragged(float dx, float dy, float threshold) {
	return std::max(std::abs(dx), std::abs(dy)) > threshold;
}
// PARITY: faf-re ui/SelectionDragger.cpp:31-37,513-526: a box starts once the cursor is more than 4 px from the press in a
// straight line, whatever the click tolerance (OR11, ui-scan SEL-015)
inline constexpr float BOX_LATCH = 4.0f;
inline bool BoxLatched(float dx, float dy, float latch = BOX_LATCH) { return dx * dx + dy * dy > latch * latch; }
// the pick square's half side: the click tolerance option (lua.nx2:lua/options/options.lua:754-786 selection_threshold_regular
// 10, _reclaim 10, _replay 20), at the UI scale; the replay camera setting widens it as before
inline constexpr float PICK_REGULAR = 10.0f;   // PARITY: lua.nx2:lua/options/options.lua:756 selection_threshold_regular
inline constexpr float PICK_REPLAY = 20.0f;    // PARITY: lua.nx2:lua/options/options.lua selection_threshold_replay
inline float PickHalf(float pixels, float scale, float multiplier = 1.0f) {
	return std::clamp(pixels, 1.0f, 80.0f) * scale * std::clamp(multiplier, 0.5f, 6.0f);   // DESIGN: the options' own range
}
// PARITY: faf-re ui/UiRuntimeTypes.cpp:20932-21110 (CUIWorldView::UpdateSelection): of the units inside the square of +-half px
// round the cursor, the one whose position lies nearest the cursor on screen is hovered and clicked; the first of a tie
// PARITY: faf-re sim/CWldSession.cpp:10674-10679,10705-10710 (OR12): a click on another army's unit keeps the selection only with
// Shift or Ctrl; a plain one empties it
// PARITY: lua.nx2:lua/keymap/misckeyactions.lua:187-203 (OR13, SEL-047): acu_select_cg and acu_append_cg, unbound by default, also move the
// camera to the commander on a second press within one second; the bound commander keys only select
inline constexpr float COMMANDER_LOOK = 1.0f;
inline bool CommanderLooks(bool lookingAction, float sinceLast) { return lookingAction && sinceLast >= 0.0f && sinceLast <= COMMANDER_LOOK; }
inline bool KeepOnForeignClick(bool shift, bool ctrl) { return shift || ctrl; }
struct PickCandidate { int unit = -1; float x = 0.0f, y = 0.0f; };   // a unit in the square and its position on screen
inline std::optional<int> NearestPick(const std::vector<PickCandidate>& in, float x, float y) {
	std::optional<int> best;
	float bestSq = 0.0f;
	for (const auto& c: in) {
		const float sq = (c.x - x) * (c.x - x) + (c.y - y) * (c.y - y);
		if (!best || sq < bestSq) {
			best = c.unit;
			bestSq = sq;
		}
	}
	return best;
}
inline bool Has(const Units& list, int u) { return std::find(list.begin(), list.end(), u) != list.end(); }
inline Units Toggled(const Units& list, int u) {
	Units out;
	for (const int v: list) if (v != u) out.push_back(v);
	if (!Has(list, u)) out.push_back(u);
	return out;
}

// SEL-003: Shift adds the missing units, or removes the group if all are already selected.
inline Units Band(const Units& own, const Units& before, bool shift) {
	if (!shift) return own;
	if (own.empty()) return before;
	const std::set<int> had(before.begin(), before.end()), band(own.begin(), own.end());
	const bool all = std::all_of(own.begin(), own.end(), [&](int u) { return had.contains(u); });
	Units out;
	for (const int u: before) if (!all || !band.contains(u)) out.push_back(u);
	if (!all) for (const int u: own) if (!had.contains(u)) out.push_back(u);
	return out;
}

// SEL-001 and SEL-003. A normal drag keeps ties at the best rank. Shift operates
// on the entire eligible set, before any rank filtering.
struct BandRanks {
	// DESIGN: relative ordering for builds without the internal rank table.
	int combat = 0, scout = 0, transport = 1, builder = 2, structure = 3, drone = 4;
	std::map<std::string, int> kinds;

	// PARITY:faf-re ui/SelectionDragger.cpp:379-417 (OR6a): a unit being built that has LOWSELECTPRIO ranks behind everything.
	// Ours of UEL0401, UES0401 and UAS0401, the ones that can be selected while built
	int Rank(const HudKit::Def& d, float build) const {
		constexpr int BEHIND_ALL = 6;   // PARITY: the original's priority for it
		const auto code = d.Param("eco_code");
		if (build < 1.0f && (code == "T4-LAND-MEGA-X" || code == "T4-NAV-MEGA-A" || code == "T4-NAV-MEGA-Y")) return BEHIND_ALL;
		return Rank(d);
	}

	int Rank(const HudKit::Def& d) const {
		// a def's own rank comes first: a deputy's loadouts share one eco_code but not one rank
		if (const auto own = d.Number("sel_rank")) return static_cast<int>(*own);
		const auto code = d.Param("eco_code");
		const auto alias = d.Param("parity_code");
		for (const auto* key: {&code, &alias}) {
			if (const auto kind = kinds.find(*key); kind != kinds.end()) return kind->second;
		}
		if (d.Structure()) return structure;
		if (d.CommandUnit() || d.Param("spc_eng_drone") == "1") return builder;
		if (d.Param("low_priority") == "1") return scout;
		// The ship roster omits the reference table. Use KT1 roles before engine
		// flags: carriers have cargo slots, and mobile factories can build.
		if (code.find("-LAND-DEPUTY-") != std::string::npos) return combat;
		if (code == "T4-LAND-MEGA-X") return structure;
		if (code == "T3-AIR-DRONE-A" || alias == "T3-AIR-DRONE-A" || alias == "T0-AIR-POD-A") return drone;
		if (code.find("-AIR-TRANS-") != std::string::npos) return transport;
		if (code.find("-ENG-") != std::string::npos || code.find("-AIR-DRONE-") != std::string::npos) return builder;
		if (d.MobileFactory() || (!code.empty() && code.front() == 'T')) return combat;
		if (d.transportCapacity > 0) return transport;
		return d.builder ? builder : combat;
	}
};

template<class EligibleRank>
Units Boxable(const Units& list, bool shift, EligibleRank rank) {
	Units out;
	int best = 0;
	for (const int u: list) {
		const auto r = rank(u);
		if (!r) continue;
		if (!shift) {
			if (!out.empty() && *r > best) continue;
			if (out.empty() || *r < best) out.clear();
			best = *r;
		}
		out.push_back(u);
	}
	return out;
}

// PARITY:gamemain.lua DeselectSelens (OR6b): only a mixed selection loses low-priority units.
template<class Low>
Units NonBox(const Units& list, Low low) {
	Units keep;
	for (const int u: list) if (!low(u)) keep.push_back(u);
	if (keep.empty()) return list;
	return keep;
}

// SEL-002 v1, SEL-004 v1: a click on an own unit. kind(unit): its kind; all, shown: own units of the clicked kind, everywhere and in view
struct Mods { bool shift = false, ctrl = false; };
template<class Kind>
Units Click(const Units& before, int u, Mods mods, bool twice, Kind kind, const Units& all, const Units& shown) {
	if (twice && !mods.ctrl) {
		if (!mods.shift) return shown;
		Units out = before;   // the first Shift click already toggled u
		for (const int v: shown) if (v != u && !Has(before, v)) out.push_back(v);
		return out;
	}
	if (mods.ctrl && mods.shift) {
		Units out;
		if (Has(before, u)) {                                     // R4
			for (const int v: before) if (kind(v) != kind(u)) out.push_back(v);
			return out;
		}
		out = before;                                             // R5
		for (const int v: all) if (!Has(before, v)) out.push_back(v);
		return out;
	}
	if (mods.ctrl) return all;                                    // R3
	return mods.shift ? Toggled(before, u) : Units{u};            // R2, R1
}

// SEL-002 R3, SEL-004-H: Ctrl+click takes the clicked kind across the map, the units a transport carries too.
struct KindFact { bool same = false, selectable = false, carried = false; float build = 1.0f; };
inline bool KindAcrossMap(const KindFact& f) {
	return f.same && f.selectable && f.build >= 1.0f;   // PARITY: faf-re CWldSession Ctrl-click skips units being built, not carried ones
}

// Two clicks on one unit within the player's double click time are a double click. The pair is used up by it: a third
// click is a first one again. A box, an empty place, another army's unit or one that cannot be selected ends the pair.
class ClickPair {
public:
	bool Twice(int unit, float now, float gap) {
		const bool twice = last && last->first == unit && now - last->second <= gap;
		if (twice) last.reset();
		else last = {unit, now};
		return twice;
	}
	void End() { last.reset(); }
private:
	std::optional<std::pair<int, float>> last;
};

// A double click takes the clicked unit and those of its kind that stand in the picture, in any part. Upgrading structures
// count; unfinished units that take no selection yet and carried ones do not.
struct ViewFact { bool same = false, selectable = false, inView = false, carried = false; };
inline bool KindInView(const ViewFact& f) { return f.same && f.selectable && f.inView && !f.carried; }

// REQ UI-HANDOFF v7 UI-109/110: drone stations are stationary builders too, but do not produce units.
inline bool GroupFactory(const HudKit::Def& d) {
	return d.ProductionFactory() && d.Structure();
}

// "add" and "combine" take the whole group; a plain recall leaves the factories out unless there is nothing else
template<class Kind>
Units RecallUnits(const Units& members, std::string_view mode, Kind kind) {
	if (mode == "add" || mode == "combine") return members;
	Units others, factories;
	for (const int u: members) {
		const auto* d = kind(u);
		(d != nullptr && GroupFactory(*d) ? factories : others).push_back(u);
	}
	if (mode == "factories" || others.empty()) return factories;
	return others;
}

// PARITY:DS-000213 which recalls keep the selection they replace for "previous selection": the plain one and the factories,
// not Shift's add or combine
inline bool KeepsPrevious(std::string_view mode) { return mode != "add" && mode != "combine"; }

// PARITY: lua.nx2:lua/ui/game/controlgroups.lua:131-142 (OR16, SEL-037): the modifiers come before the button. Shift+Ctrl with
// either button selects the group's factories, Shift adds the group to the selection, a right click alone appends the selection.
inline std::string_view BarAction(int button, Mods mods) {
	if (mods.shift) return mods.ctrl ? "factories" : "add";
	return button == 1 ? "append" : "recall";   // DESIGN: RmlUi right button
}

// PARITY: faf-re sim/CCommandLuaFunctionRegistrations.cpp:590-627 (OR16, SEL-026): Ctrl+Z keeps the selection and adds every own
// unit of a kind in it, but never a wall
template <typename KindOf, typename IsWall>
inline Units Expanded(const Units& selected, const Units& own, KindOf kindOf, IsWall wall) {
	std::set<decltype(kindOf(0))> kinds;
	for (const int u: selected) kinds.insert(kindOf(u));
	Units out = selected;
	for (const int u: own)
		if (!wall(u) && kinds.contains(kindOf(u)) && std::find(out.begin(), out.end(), u) == out.end()) out.push_back(u);
	return out;
}

class Groups {
public:
	void Assign(int g, const Units& units, bool steal) {
		sets.erase(g);
		named = false;
		Add(g, units, steal);
	}
	void Add(int g, const Units& units, bool steal) {
		named = false;
		for (const int u: units) {
			if (steal) for (auto& [n, set]: sets) if (n != g) set.erase(u);
			sets[g].insert(u);
		}
	}
	template<class Alive>
	Units Members(int g, Alive alive) {
		const auto found = sets.find(g);
		if (found == sets.end()) return {};
		if (std::erase_if(found->second, [&](int u) { return !alive(u); }) > 0) named = false;
		Units out(found->second.begin(), found->second.end());
		if (out.empty()) sets.erase(found);
		return out;
	}
	// those of them in the army in view; the others stay in the group
	template<class Alive, class Shown>
	Units Members(int g, Alive alive, Shown shown) {
		Units out = Members(g, alive);
		std::erase_if(out, [&](int u) { return !shown(u); });
		return out;
	}
	Units Of(int u) const {
		Units out;
		for (const auto& [n, set]: sets) if (set.contains(u)) out.push_back(n);
		return out;
	}
	// Both label options follow the HUD's own groups in hotkey order (1 through 9, then 0). Drawn every frame, so the
	// texts are kept until a group changes; the reference holds until then.
	const std::map<int, std::string>& LabelsByUnit(int count) const {
		if (named && namedCount == count) return names;
		names.clear();
		named = true;
		namedCount = count;
		for (int n = 1; n <= count; ++n) {
			const int key = n % count;
			const auto found = sets.find(key);
			if (found == sets.end()) continue;
			for (const int u: found->second) {
				auto& text = names[u];
				if (!text.empty()) text += ' ';
				text += std::to_string(key);
			}
		}
		return names;
	}
	Units Forget(int u) {
		const auto was = Of(u);
		if (!was.empty()) named = false;
		for (const int n: was) if (auto& set = sets[n]; set.erase(u) > 0 && set.empty()) sets.erase(n);
		return was;
	}
	// Unlike destruction during an upgrade, a handover must not leave a
	// replacement record behind, even if that unit later returns.
	void Transferred(int u, bool stillSelectable, std::optional<Units>& previous) {
		if (stillSelectable) return;
		Forget(u);
		if (previous) std::erase(*previous, u);
	}
	void Join(int u, const Units& groups) {
		if (!groups.empty()) named = false;
		for (const int n: groups) sets[n].insert(u);
	}
	// A finished upgrade takes the old unit's groups when that one was selected as it went: the original hands the
	// selection and the groups over in one step (PARITY:faf-re UserUnit.cpp:1976-1993; seen in 3840, 2026-12-23). A factory's
	// upgrade keeps them whatever the selection, as a structure made by a factory (PARITY: lua.nx2:lua/ui/game/selection.lua:210-237,
	// OR16, SEL-034).
	void Upgraded(int unit, const Units& groups, bool wasSelected, bool fromFactory = false) {
		if (wasSelected || fromFactory) Join(unit, groups);
	}
	// REQ UI-HANDOFF v7 UI-111. Inheritance copies all memberships without stealing from the factory.
	void Produced(int unit, int factory, bool own, bool inherit) {
		if (own && inherit) Join(unit, Of(factory));
	}
	const std::map<int, std::set<int>>& All() const { return sets; }
	void Clear() {
		sets.clear();
		named = false;
	}

private:
	std::map<int, std::set<int>> sets;
	mutable std::map<int, std::string> names;   // LabelsByUnit's, while `named`
	mutable bool named = false;
	mutable int namedCount = 0;
};

// REQ UI-HANDOFF v7 UI-112. Both the bar and the number keys use this timer.
class RecallTaps {
public:
	bool Tap(int group, float now, float windowMs) {
		if (last && last->group == group && now - last->at <= windowMs / 1000.0f) {
			last.reset();
			return true;
		}
		last = Press{group, now};
		return false;
	}
	void Clear() { last.reset(); }   // the previous selection came back: the next press recalls the group, it does not jump

private:
	struct Press { int group; float at; };
	std::optional<Press> last;
};

// the group tile's face: command unit, then an experimental, then the highest tier, then a factory (owner 2026-10-26)
inline float FaceScore(const HudKit::Def& d) {
	constexpr float COST = 10000.0f;      // DESIGN: cost breaks a tie
	if (d.CommandUnit()) return 1000.0f;                                                       // DESIGN: first
	if (GroupFactory(d)) return 0.0f;                                                         // REQ UI-HANDOFF v7 UI-113: factories last, even at tier 4
	int tier = 1;
	if (const auto own = d.params.contains("tier") ? d.Number("tier") : d.Number("eco_tier")) tier = static_cast<int>(*own);
	else if (const auto code = d.Param("eco_code"); code.size() > 1 && code[0] == 'T' && code[1] >= '0' && code[1] <= '9') tier = code[1] - '0';
	if (d.Param("experimental") == "1" || tier >= 4) return 500.0f + d.metalCost / COST;       // DESIGN: second
	return 10.0f * static_cast<float>(tier) + d.metalCost / COST;                             // DESIGN: by tier
}

// As the original: one second into the match the camera glides to the commander over one second, once, while it still arrives.
constexpr float START_CAMERA_AT = 1.0f, START_CAMERA_GLIDE = 1.0f;   // REQ audit-match-start: seconds
inline bool StartCameraDue(int frame, float fps, bool moved) { return !moved && static_cast<float>(frame) >= START_CAMERA_AT * fps; }

} // namespace KT1::Core::HudSelect
