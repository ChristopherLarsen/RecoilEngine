/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U07 build menu: the menu's rules (hud/menu_logic.lua), the quantities and queue edits (lib/build_qty.lua), the card's
// rules (hud/card_rules.lua), the unit groups and the markup of hud_build.lua. No engine include.

#pragma once

#include "../HudKit/Strings.h"
#include "../HudKit/CardFacts.h"
#include "../HudKit/UnitText.h"

#include <algorithm>
#include <optional>
#include <cmath>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace KT1::Core::HudBuild {

using HudKit::Def;

// Alt-clicking an upgrade clears the factory's orders in a separate command, so the click has to know first that the
// upgrade will be taken: an unfinished factory refuses it unless it may queue while being built (eco_frame's rule).
// `built` is the factory's own progress, not its product's; empty: not readable. nullptr: the click may go on.
inline const char* AltUpgradeRefusal(bool queuesUnbuilt, std::optional<float> built) {
	if (queuesUnbuilt || (built && *built >= 1.0f)) return nullptr;
	return built ? "Finish the factory first" : "Cannot verify factory upgrade";
}

constexpr int COLS = 10, ROWS = 2, QUEUE_MAX = 6; // DESIGN: KT1 glass grid and compact queue
enum Type { BUILD, SELECTION, UPGRADES, TYPES };  // REQ UI-202
enum Tier { T1, T2, T3, SUPER, TEMPLATES, TIERS }; // REQ UI-209, UI-210
inline constexpr std::array TYPE_ID{"build", "selection", "upgrades"};
inline constexpr std::array TYPE_LABEL{"Build", "Selection", "Upgrades"};
inline constexpr std::array TIER_LABEL{"T1", "T2", "T3", "T4", "Templates"};
inline constexpr std::array SLOT_LABEL{"Left", "Right", "Back"};
inline constexpr std::array SLOT_NAMES{"left", "right", "back"};
constexpr int SMALL = 5, STEP_LIMIT = 10;                // UI-SPEC 11.2 default and exclusive option bound
inline constexpr std::string_view KEYS = "qwertyuiop";   // the letters after B, by place (owner 2026-10-30)
inline constexpr std::string_view ORIG_LETTERS = "acdefghijklmnopqrstuvwxyz";   // REQ BATCH4 #12

using Usable = std::array<std::array<int, TIERS>, TYPES>;   // item counts
inline bool TypeUsable(const Usable& u, int type) {
	return std::any_of(u[type].begin(), u[type].end(), [](int n) { return n > 0; });
}
inline int Largest(const Usable& u) {
	int out = 0;
	for (const auto& row: u) for (const int n: row) out = std::max(out, n);
	return out;
}
struct Choice { std::optional<int> type, tier; };
// PARITY:UI20 construction.lua:469: the upgrades open on the back slot, else on the left arm's, else on the right one's
inline std::optional<int> StartSlot(const Usable& u) {
	for (const int slot: {2, 0, 1}) if (u[UPGRADES][slot] > 0) return slot;   // places in SLOT_NAMES
	return std::nullopt;
}
inline Choice Pick(const Usable& u, std::optional<int> type, std::optional<int> tier) {
	if (!type || !TypeUsable(u, *type)) {
		type.reset();
		for (int t = 0; t < TYPES && !type; ++t) if (TypeUsable(u, t)) type = t;
	}
	if (!type) return {};
	if (tier && u[*type][*tier] > 0) return {type, tier};
	// UI-210: prefer a normal tier
	if (type == BUILD) {
		for (int t = T3; t >= T1; --t) if (u[*type][t] > 0) return {type, t};
	}
	if (type == UPGRADES) if (const auto slot = StartSlot(u)) return {type, slot};
	for (int t = 0; t < TIERS; ++t) if (u[*type][t] > 0) return {type, t};
	return {};
}
// owner 2026-11-14: a commander opens on its remembered tier, else its lowest; others on the highest (nothing here)
inline std::optional<int> StartTier(const Usable& u, std::optional<int> type, bool commander, std::optional<int> remembered) {
	if (!commander || !type) return std::nullopt;
	if (remembered && *remembered != TEMPLATES && u[*type][*remembered] > 0) return remembered;
	if (type == UPGRADES) return StartSlot(u);
	for (int t = 0; t < TIERS; ++t) if (u[*type][t] > 0) return t;
	return std::nullopt;
}
inline int TierCount(const Usable& u, int type) {
	return static_cast<int>(std::count_if(u[type].begin(), u[type].end(), [](int n) { return n > 0; }));
}
inline constexpr int PAGE_SIZE = COLS * ROWS;
struct PageOf { int page = 1, pages = 1, first = 1, last = 0; };   // from 1
inline std::string Shortcut(int place, bool original) {
	const auto letters = original ? ORIG_LETTERS : KEYS;
	if (place < 1 || static_cast<size_t>(place) > letters.size()) return {};
	return std::string(1, static_cast<char>(letters[place - 1] - 'a' + 'A'));
}
inline PageOf Page(int total, int n, int page) {
	PageOf out;
	out.pages = std::max(1, (total + n - 1) / n);
	out.page = std::max(1, std::min(page, out.pages));
	out.first = (out.page - 1) * n + 1;
	out.last = std::min(total, out.page * n);
	return out;
}
// the original's keys: B, then 1-5 for the tier, A-Z for the item (from 1)
struct OrigKey { bool off = false; int tier = 0, item = 0; };
inline std::optional<OrigKey> Original(char ch) {
	if (ch >= '1' && ch <= '5') return OrigKey{false, ch - '0', 0};
	if (ch == 'b') return OrigKey{true, 0, 0};
	const auto at = ORIG_LETTERS.find(ch);
	if (at == std::string_view::npos) return std::nullopt;
	return OrigKey{false, 0, static_cast<int>(at) + 1};
}

// PARITY: lua.nx2:lua/ui/game/buildmodedata.lua (OR14, KEY-046, CUR-045): with the original scheme each item has its own letter
// (gamedata/build_letters), the same under every builder. An item without one takes the first letter of ORIG_LETTERS, in place
// order, that no item of the tier holds (DESIGN); of two items with one letter the first keeps it. NO_LETTER: a divider. Lower
// case out, 0: none. U is the upgrade's (lua.nx2:lua/ui/game/buildmode.lua:88-95): never given to an item without a letter.
inline constexpr char NO_LETTER = '-', UPGRADE_LETTER = 'u';
inline std::vector<char> OriginalLetters(const std::vector<char>& fixed) {
	std::vector<char> out(fixed.size(), 0);
	std::string used;
	for (size_t i = 0; i < fixed.size(); ++i) {
		const char c = fixed[i] >= 'A' && fixed[i] <= 'Z' ? static_cast<char>(fixed[i] - 'A' + 'a') : fixed[i];
		if (c == 0 || ORIG_LETTERS.find(c) == std::string_view::npos || used.find(c) != std::string::npos) continue;
		out[i] = c;
		used += c;
	}
	size_t next = 0;
	for (size_t i = 0; i < fixed.size(); ++i) {
		if (out[i] != 0 || fixed[i] == NO_LETTER) continue;
		while (next < ORIG_LETTERS.size() && (ORIG_LETTERS[next] == UPGRADE_LETTER || used.find(ORIG_LETTERS[next]) != std::string::npos)) ++next;
		if (next == ORIG_LETTERS.size()) break;
		out[i] = ORIG_LETTERS[next];
		used += ORIG_LETTERS[next++];
	}
	return out;
}

// PARITY: lua.nx2:lua/ui/game/buildmode.lua:49-69 (OR14, CUR-046): an item key with no selection, or units of more than one type,
// is refused. A refused key plays the error sound and leaves the build mode (buildmode.lua:29-33)
template <typename Kind>
inline bool OneKind(const std::vector<Kind>& kinds) {
	return !kinds.empty() && std::all_of(kinds.begin(), kinds.end(), [&](const Kind& k) { return k == kinds.front(); });
}

// A visible, editable queue belongs to a sole selection, including during a change of selection.
inline bool SingleQueue(size_t selectionSize) { return selectionSize == 1; }
// The class a queue cell takes for the digits of its count, which stand beside the unit: "" for one unit, which shows no count.
inline const char* CountClass(int count) { return count <= 1 ? "" : count < 10 ? " n1" : count < 100 ? " n2" : " n3"; }   // DESIGN: digits
// PARITY:26-037. Right-click removes a whole stack unless fine deselection is on.
// The option "improvedesel" as stored (off until set) and the RmlUi button: only the right one takes part of a stack.
inline bool FineDrop(std::optional<bool> improved, int button) { return button == 1 && improved.value_or(false); }
inline size_t StackDrop(size_t count, bool fine, bool shift, bool ctrl) {
	if (!fine || !(shift || ctrl)) return count;
	const size_t step = ctrl ? (shift ? 10 : 5) : 1;   // PARITY:26-037
	return std::min(count, step);
}
// BLD-QTY and BLD-QUEUE
// small: the Shift (or Ctrl) step, SMALL unless the game sets it (BLD-007 v5 fixture: 4)
inline int Decrease(bool ctrl, bool shift, int small = SMALL) { return ctrl || shift ? small : 1; }
// the step from mod option hud_queue_step: a whole number 1 to STEP_LIMIT - 1, else SMALL
inline int StepOf(const std::string& text) {
	if (text.empty() || text.size() > 2 || !std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; })) return SMALL;   // DESIGN: two digits
	const int n = std::stoi(text);
	return n >= 1 && n < STEP_LIMIT ? n : SMALL;
}
// REQ UI-219, UI-222, UI-225: keep each run's own order tags, even when the type occurs again.
struct TaggedRun { int def = 0; std::vector<float> tags; };
// The row can outlive the orders it displayed. Even another run of the same type
// at the same position must not inherit a pending click or drag.
struct QueueCell {
	int unit = 0, run = 0, def = 0, tag = -1;
	float first = 0, last = 0;
	size_t count = 0;

	static QueueCell Production(int factory, int index, const TaggedRun& group) {
		return {factory, index, group.def, -1, group.tags.front(), group.tags.back(), group.tags.size()};
	}
	bool Matches(const std::vector<TaggedRun>& runs) const {
		if (run < 1 || static_cast<size_t>(run) > runs.size()) return false;
		const auto& group = runs[run - 1];
		return def == group.def && count != 0 && count == group.tags.size()
			&& first == group.tags.front() && last == group.tags.back();
	}
	// where the run stands now, by its own orders: one of its units may have been finished since. 0: it is gone
	int Locate(const std::vector<TaggedRun>& runs) const {
		if (count == 0) return 0;
		for (size_t i = 0; i < runs.size(); ++i)
			if (runs[i].def == def) for (const float tag: runs[i].tags) if (tag == first || tag == last) return static_cast<int>(i) + 1;
		return 0;
	}
};
inline bool QueueButton(int button) { return button == 0 || button == 1; } // DESIGN: RmlUi left and right
inline constexpr int REMOVE_BASE = 39250; // DESIGN: Abilities::REMOVE followed by one command per slot
inline constexpr int INSTALL_BASE = 39200; // DESIGN: Abilities::INSTALL followed by one command per upgrade name
inline bool SlotInstall(int id) { return id > INSTALL_BASE && id < REMOVE_BASE; }
inline bool SlotRemoval(int id) { return id > REMOVE_BASE && id <= REMOVE_BASE + static_cast<int>(SLOT_LABEL.size()); }
// 17-013. WAIT flips an order queue, so explicit pause and resume affect only units in the opposite state.
enum class PauseMode { Toggle, Pause, Resume };
template<class IsPaused>
std::vector<int> PauseChanges(const std::vector<int>& units, PauseMode mode, IsPaused isPaused) {
	std::vector<int> active, paused;
	for (int unit: units) (isPaused(unit) ? paused : active).push_back(unit);
	// DS-000250. FAF shows the control on when any unit is paused and applies the opposite state to the whole selection:
	// from a mixed selection a toggle resumes the paused units and leaves the running ones alone.
	if (mode == PauseMode::Resume || (mode == PauseMode::Toggle && !paused.empty())) return paused;
	return active;
}
// DS-000250: the pause control shows on when any selected unit is paused
template<class IsPaused>
bool AnyPaused(const std::vector<int>& units, IsPaused isPaused) {
	return std::any_of(units.begin(), units.end(), isPaused);
}
inline bool Pausable(const Def& def) {
	return def.factory || def.builder || def.CommandUnit() || def.MobileFactory() || !def.Param("eco_upgrade_to").empty();
}
// what the pause key holds: the build panel's units, and the missile launchers that have only the order button
inline bool PauseKeyHolds(const Def& def) { return Pausable(def) || !def.Param("spc_silo_kind").empty(); }
// SPC-015: mobile factories use a shifted build at a shared point beside
// the producer. Mirror the accepted 40-elmo offset at the map boundary.
inline float ProductSiteX(float x, float width) {
	constexpr float side = 40.0f;
	return std::clamp(x + (x + side < width ? side : -side), 0.0f, width);
}
inline void AppendBuild(std::vector<TaggedRun>& runs, int order, unsigned tag) {
	if (order >= 0) return;   // WAIT and voided entries are not builds
	if (runs.empty() || runs.back().def != -order) runs.push_back({-order, {}});
	runs.back().tags.push_back(static_cast<float>(tag));
}
inline int LastRun(const std::vector<TaggedRun>& runs, int def) {
	for (int i = static_cast<int>(runs.size()); i > 0; --i)
		if (runs[i - 1].def == def) return i;
	return 0;
}
inline std::vector<float> RemoveTags(const std::vector<TaggedRun>& runs, int index, int n) {
	if (index < 1 || index > static_cast<int>(runs.size()) || n <= 0) return {};
	const auto& tags = runs[index - 1].tags;
	// Take the tail first so a partial decrement keeps the job in progress.
	return {tags.rbegin(), tags.rbegin() + std::min(n, static_cast<int>(tags.size()))};
}
// DS-000249. FAF ResetOrderQueue spares the front order only when the factory's work progress is above 0;
// a job still at 0 (waiting for resources) is cancelled with the rest. progress: the buildee's progress, none when idle.
inline bool KeepsActive(std::optional<float> progress) { return progress.has_value() && *progress > 0.0f; }
// keepActive: all but the front order, the unit being built
inline std::vector<float> ClearTags(const std::vector<TaggedRun>& runs, bool keepActive = false) {
	std::vector<float> tags;
	for (auto it = runs.rbegin(); it != runs.rend(); ++it)
		tags.insert(tags.end(), it->tags.rbegin(), it->tags.rend());
	if (keepActive && !tags.empty()) tags.pop_back();
	return tags;
}
// PARITY: a click with Alt first resets the queue of every selected factory, also of one that cannot build the item (UI-218);
// only the factories that offer it take the order
struct OptionClick { std::vector<int> reset, order; };
template<typename Offers>
OptionClick OptionTargets(const std::vector<int>& factories, bool replace, Offers offers) {
	OptionClick out;
	if (replace) out.reset = factories;
	for (const int f: factories) if (offers(f)) out.order.push_back(f);
	return out;
}
struct Run { int def = 0, n = 0; };
struct Plan { std::map<int, int> drop; std::vector<int> requeue; };
// run `from` (from 1) dragged to the place of run `to`; the job in progress stays first
inline std::optional<Plan> Reorder(const std::vector<Run>& runs, int from, int to) {
	const int size = static_cast<int>(runs.size());
	if (from < 1 || to < 1 || from > size || to > size || from == to) return std::nullopt;
	auto list = runs;
	list.front().n -= 1;
	const auto flat = [](const std::vector<Run>& rs) {
		std::vector<int> out;
		for (const auto& r: rs) out.insert(out.end(), std::max(0, r.n), r.def);
		return out;
	};
	const auto old = flat(list);
	const Run moved = list[from - 1];
	list.erase(list.begin() + from - 1);
	list.insert(list.begin() + to - 1, moved);
	const auto now = flat(list);
	size_t first = 0;
	while (first < old.size() && old[first] == now[first]) ++first;
	Plan plan;
	for (size_t k = first; k < old.size(); ++k) {
		++plan.drop[old[k]];
		plan.requeue.push_back(now[k]);
	}
	return plan;
}
inline Plan Add(const std::vector<Run>& runs, int index, int n) {
	Plan plan;
	plan.requeue.assign(n, runs[index - 1].def);
	for (size_t i = index; i < runs.size(); ++i) {
		plan.drop[runs[i].def] += runs[i].n;
		plan.requeue.insert(plan.requeue.end(), runs[i].n, runs[i].def);
	}
	return plan;
}
inline std::vector<int> DragOrder(int n, int from, int over) {   // from 1
	std::vector<int> out;
	for (int i = 1; i <= n; ++i) out.push_back(i);
	if (from >= 1 && from <= n && over >= 1 && over <= n) {
		out.erase(out.begin() + from - 1);
		out.insert(out.begin() + over - 1, from);
	}
	return out;
}

// groups and tiers
inline int MenuTab(std::optional<float> t) {     // a tier's menu tab, 0..3
	if (t && *t == 4.0f) return SUPER;       // REQ RE UI-209: tier 4 is the super-unit tier
	if (t && *t >= 1.0f && *t <= 3.0f) return static_cast<int>(*t) - 1;   // REQ RE UI-209: tech tiers 1-3
	return 0;
}
// 10-096: the super-unit tab is separate in the HUD. A buildable T4
// design still needs the same final engineering suite as T3.
inline int RequiredSuite(std::optional<float> tier) {
	const int tab = MenuTab(tier);
	return tab == SUPER ? T3 : tab;
}
// customParams.cmd_suite: the original marks some tier 1 structures BUILTBYTIER2COMMANDER, so a command unit gets them with its
// tier 2 suite, though an engineer builds them from the start. It never opens a unit earlier than its tier does.
inline int RequiredSuite(std::optional<float> tier, std::optional<float> suite) {
	return std::max(RequiredSuite(tier), suite ? RequiredSuite(suite) : T1);
}
inline int MenuTier(const Def& def) {            // 0..3
	auto t = def.Number("tier");
	if (!def.params.contains("tier")) t = def.Number("eco_tier");
	if (!def.params.contains("tier") && !def.params.contains("eco_tier")) t = def.Number("techlevel");
	return MenuTab(t);
}
inline int CommanderSuite(const Def& def) {      // 0..2: the suite a command unit needs to be offered this
	return RequiredSuite(static_cast<float>(MenuTier(def) + 1), def.Number("cmd_suite"));
}
// UI-212: a factory-only selection shows the next factory one tab lower, beside what it can build now. Everything else, the
// engineers too, is under its own tier (owner 2026-12-31; the original lists them one tab lower).
inline int OptionTab(const Def& def, bool factoryOnly) {
	const int tier = MenuTier(def);
	return factoryOnly && tier > T1 && def.factory && def.Structure() ? tier - 1 : tier;
}
// owner 2027-01-01, PARITY: a factory offers only its next tier; what lies behind that comes once it has upgraded, so a tab
// above the factory's own tier stays locked
inline bool StepOffered(const Def& source, const Def& step) { return !source.factory || MenuTier(step) <= MenuTier(source) + 1; }
inline int UpgradeTab(const Def& target, bool factoryOnly, bool builderLed) {
	return factoryOnly || builderLed ? OptionTab(target, factoryOnly) : T1;
}
// UI-214, UI-215: the cap is transient and must stay visible. Match the
// restriction and dependency descriptions supplied by EconomyRules::Reasons.
inline bool HiddenOption(bool disabled, std::string_view reason, bool showRestricted) {
	return disabled && !showRestricted && (reason == "Restricted in this game"
		|| (reason.starts_with("Needs a tier ") && reason.ends_with(" factory")));
}
// PARITY: construction.lua's DecreaseBuildCountInQueue override: the queue never cancels an upgrade into a tech 3 support factory
inline bool UpgradeLocked(const Def* target) {
	return target != nullptr && target->Param("eco_code").starts_with("T3-SFAC-");
}
// UI-247, UI-248: share the same traversal between display and command routing.
// PARITY (construction.lua:2061-2079): a step the match took out is not offered, nor one that is reached through it.
template<typename Lookup, typename Taken>
inline std::vector<const Def*> UpgradeChain(const Def& source, Lookup named, Taken taken) {
	constexpr size_t LIMIT = 8; // DESIGN: guard against a broken definition chain
	std::vector<const Def*> result;
	const auto alternate = source.Param("eco_support_to");
	if (!alternate.empty()) {
		if (const auto* step = named(alternate); step && step != &source && !taken(*step)) result.push_back(step);
	}
	const Def* current = &source;
	while (result.size() < LIMIT) {
		const auto next = current->Param("eco_upgrade_to");
		if (next.empty()) break;
		current = named(next);
		if (current == nullptr || current == &source || std::find(result.begin(), result.end(), current) != result.end()) break;
		if (taken(*current)) break;
		result.push_back(current);
	}
	return result;
}
template<typename Lookup>
inline std::vector<const Def*> UpgradeChain(const Def& source, Lookup named) {
	return UpgradeChain(source, named, [](const Def&) { return false; });
}
// the selection panel's order (port leaf 17-189, as the reference): tech 1, 2, 3, the super-unit tier 4, then units with no tier
inline int TechRank(const Def& def) {
	auto t = def.Number("tier");
	if (!def.params.contains("tier")) t = def.Number("eco_tier");
	if (!def.params.contains("tier") && !def.params.contains("eco_tier")) t = def.Number("techlevel");
	return t && *t >= 1.0f && *t <= 4.0f ? static_cast<int>(*t) : 5;
}
inline std::string TierLabel(const Def& def) {
	auto t = def.Number("tier");
	if (!def.params.contains("tier")) t = def.Number("eco_tier");
	if (!def.params.contains("tier") && !def.params.contains("eco_tier")) t = def.Number("techlevel");
	if (t && *t == 4.0f) return "S";             // REQ RE UI-209
	return std::to_string(MenuTier(def) + 1);
}
inline bool Naval(const Def& def) { return def.minWaterDepth > 0.0f; }
// a mobile unit's rank in a factory's list: builders, combat, support, air, naval
inline int GroupRank(const Def& def, bool split) {
	enum { STRUCTURE, BUILDER, COMBAT, SUPPORT, AIR, NAVAL };
	if (def.Structure()) return STRUCTURE;
	if (split && def.canFly) return AIR;
	if (split && Naval(def)) return NAVAL;
	const auto role = def.Param("ui_role");
	if (role == "builder") return BUILDER;
	if (role == "combat") return COMBAT;
	if (role == "support") return SUPPORT;
	if (def.builder && def.options > 0) return BUILDER;
	return def.weapons.empty() ? SUPPORT : COMBAT;
}
inline bool SplitDomains(const std::vector<const Def*>& defs) {
	bool fly = false, sea = false, land = false;
	for (const auto* d: defs) (d->canFly ? fly : Naval(*d) ? sea : land) = true;
	return fly + sea + land > 1;
}
// leaf 17-220: a structure's place within its tier: construction, economy, defence, strategic, intel, other, uncategorised last
inline int RoleRank(const Def& def) {
	constexpr std::array ORDER{"construction", "economy", "defence", "strategic", "intel", "other"};
	const auto role = def.Param("ui_role");
	for (size_t i = 0; i < ORDER.size(); ++i) if (role == ORDER[i]) return static_cast<int>(i);
	return static_cast<int>(ORDER.size());
}
// first-minute 7: the land factory leads the construction group (the first build of a match), then the other
// factories; the rest keep their order. Bound by the unit's own eco code, so it holds for every faction.
inline int ConstructionRank(const Def& def) {
	const auto code = def.Param("eco_code");
	if (code.find("FAC-LAND") != std::string::npos) return 0;
	return code.find("FAC-") != std::string::npos ? 1 : 2;
}
inline bool Before(const Def& a, const Def& b, bool split) {
	const int ga = GroupRank(a, split), gb = GroupRank(b, split);
	if (ga != gb) return ga < gb;
	if (a.Structure() && b.Structure() && RoleRank(a) != RoleRank(b)) return RoleRank(a) < RoleRank(b);
	if (a.Structure() && b.Structure() && ConstructionRank(a) != ConstructionRank(b)) return ConstructionRank(a) < ConstructionRank(b);
	// PARITY: construction.lua FormatData sorts each group by ascending BuildIconSortPriority (CM-06); no value sorts last
	constexpr float NONE = 1.0e9f;
	const float sa = a.Number("sort_priority").value_or(NONE), sb = b.Number("sort_priority").value_or(NONE);
	if (sa != sb) return sa < sb;
	return a.id < b.id;
}

// the commander's upgrades (config/upgrades_view.lua)
inline constexpr int UPGRADE_FIELDS = 10;    // five words then five numbers from HudHost/GlueData
struct Upgrade {
	std::string name, slot, requires_;
	std::string kind, effect;                    // UI-171: the card's title words and its effect line
	float work = 0, mass = 0, energy = 0, shield = 0;   // 0 shield: none
	float rate = 0;                              // installed engineering suite's replacement build rate
};
// UI-171: cmd_values has both additive changes and absolute replacements. Range is already in map units.
struct UpgradeEffects {
	std::string text;
	void Append(const std::string& words) {
		if (!text.empty()) text += ", ";
		text += words;
	}
	void Change(const std::string& name, float v, const char* unit = "") {
		if (v != 0.0f) Append(name + (v > 0.0f ? " +" : " ") + HudKit::CardNumber(v) + unit);
	}
	void Targets(float range, float rate) {
		if (range > 0.0f) Append("gun range " + HudKit::CardNumber(range));
		if (rate > 0.0f) Append("build rate " + HudKit::CardNumber(rate));
	}
	void Buff(std::string name, float add, float mult) {
		if (name.empty()) return;
		if (name == "rate_of_fire") name = "reload time";   // Core/Buffs::ApplyReload
		else std::replace(name.begin(), name.end(), '_', ' ');
		Change(name, add);
		if (mult != 1.0f) Append(name + " x" + HudKit::CardNumber(mult));
	}
};
class Upgrades {
public:
	std::vector<Upgrade> all;                    // sorted by name
	const Upgrade* Find(const std::string& name) const {
		for (const auto& u: all) if (u.name == name) return &u;
		return nullptr;
	}
	std::vector<std::string> Chain(const std::string& name) const {   // base first
		std::vector<std::string> out;
		for (std::string n = name; !n.empty() && out.size() <= all.size();) {
			out.insert(out.begin(), n);
			const auto* u = Find(n);
			n = u == nullptr ? std::string() : u->requires_;
		}
		return out;
	}
	bool PrerequisiteOf(const std::string& a, const std::string& name) const {
		if (a == name) return false;
		const auto chain = Chain(name);
		return std::find(chain.begin(), chain.end(), a) != chain.end();
	}
	bool NeedsConfirm(const std::string& installed, const std::string& name) const {
		return !installed.empty() && installed != name && !PrerequisiteOf(installed, name);
	}
	// The owner 2027-01-01 (playtest of 1291, item 21): what must be installed first; empty: `name` is open. Queued is not enough.
	std::string Locked(const std::string& name, const std::string& installed) const {
		const auto* u = Find(name);
		if (u == nullptr || u->requires_.empty() || installed == name || PrerequisiteOf(name, installed)) return {};
		for (const auto& step: Chain(name)) {
			if (step == name) break;
			if (installed != step && !PrerequisiteOf(step, installed)) return step;
		}
		return {};
	}
	// UI-252: a restricted item has no install button. Never start a replacement that cannot finish.
	bool Offered(const std::string& name, const std::set<std::string>& buttons) const {
		const auto chain = Chain(name);
		return !chain.empty() && chain.size() <= all.size() && std::all_of(chain.begin(), chain.end(),
			[&](const std::string& step) { return buttons.contains(step); });
	}
	bool Conflict(const std::string& name, const std::set<std::string>& queued) const {
		const Upgrade* target = Find(name);
		if (target == nullptr) return true;
		for (const auto& step: queued) {
			const Upgrade* other = Find(step);
			if (other != nullptr && other->slot == target->slot && !PrerequisiteOf(step, name)) return true;
		}
		return false;
	}
	std::vector<std::string> Steps(const std::string& name, const std::string& installed, const std::set<std::string>& queued) const {
		std::vector<std::string> out;
		for (const auto& step: Chain(name)) {
			if (installed == step || queued.contains(step) || (!installed.empty() && PrerequisiteOf(step, installed))) continue;
			out.push_back(step);
		}
		return out;
	}
	std::vector<std::string> Listed(const std::string& slot) const {   // each chain of a slot, base first
		std::vector<std::string> out;
		const auto append = [&](auto& self, const std::string& parent) -> void {
			for (const auto& u: all) {
				if (u.slot != slot || u.requires_ != parent || std::find(out.begin(), out.end(), u.name) != out.end()) continue;
				out.push_back(u.name);
				self(self, u.name);
			}
		};
		append(append, {});
		return out;
	}
};

// UI-214, UI-253: replay slot changes in order. A removal clears both the
// installed chain and any pending steps before it, leaving later installs intact.
struct UpgradeQueue {
	std::set<std::string> pending, cleared;
	void Observe(int order, const Upgrades& set, const std::vector<std::string>& names) {
		if (SlotRemoval(order)) {
			const std::string slot = SLOT_NAMES[order - REMOVE_BASE - 1];
			cleared.insert(slot);
			std::erase_if(pending, [&](const std::string& name) {
				const auto* u = set.Find(name);
				return u != nullptr && u->slot == slot;
			});
		} else if (SlotInstall(order)) {
			const size_t i = order - INSTALL_BASE - 1;
			if (i < names.size() && set.Find(names[i]) != nullptr) pending.insert(names[i]);
		}
	}
	bool Has(const Upgrade& u, const std::string& installed) const {
		return pending.contains(u.name) || (!cleared.contains(u.slot) && installed == u.name);
	}
};

struct UpgradeOrder {
	bool append = false, remove = false;
	std::string confirm;
	std::vector<std::string> steps;
	bool Authorized(const std::string& previouslyConfirmed) const { return confirm == previouslyConfirmed; }
};
inline UpgradeOrder PlanUpgrade(const Upgrades& set, const Upgrade& target, const std::string& installed,
	const UpgradeQueue& queue, bool append, bool toggleInstalled) {
	if (set.Conflict(target.name, queue.pending)) return {};
	UpgradeOrder order;
	const bool clearing = queue.cleared.contains(target.slot);
	order.append = append || clearing;
	for (const auto& step: queue.pending) if (set.PrerequisiteOf(step, target.name)) order.append = true;
	const std::string held = clearing ? std::string() : installed;
	if (target.name == held) {
		order.remove = toggleInstalled;
		return order;
	}
	if (set.NeedsConfirm(held, target.name)) {
		order.remove = true;
		order.confirm = held;
	}
	order.steps = set.Steps(target.name, order.remove ? std::string() : held, queue.pending);
	return order;
}

// markup
inline std::string Tab(const std::string& id, bool current, bool usable, const std::string& text, const char* tip) {
	return std::string("<div class=\"tab") + (current ? " current" : "") + (usable ? "" : " disabled") + "\" id=\"" + id + "\""
		+ (tip == nullptr ? std::string() : " tip=\"" + HudKit::Esc(tip) + "\"") + ">" + HudKit::Esc(text) + "</div>";
}
// PARITY:UI20 lua/ui/game/construction.lua:572-592, 672-675, 1049-1072: every picture of a unit carries its strategic icon, 16 of the
// picture's 48 wide, in the upper left corner; with the option bigger (1, 2) twice as wide in the upper right one, 2 with the tier
// Owner 2026-12-31 (playtest 1290, 38): a quarter of the picture, not the original's third, in the top right corner, where most pictures are empty; the option's
// bigger ones stay, the player asks for those. Owner 2027-01-01 (playtest 1291, 2): in Bulkhead half as large again.
constexpr int CornerSize(int picture, int level, bool bulkhead) {   // DESIGN: 12 and 32 of 48, Bulkhead 18 and 32
	if (level > 0) return (picture * 2 + 1) / 3;
	return bulkhead ? picture / 4 * 3 / 2 : picture / 4;
}
inline std::string CornerRml(const std::string& icon, int level, int tier) {
	if (icon.empty()) return {};
	return std::string("<div class=\"cico") + (level > 0 ? " big" : "") + "\">" + icon
		+ (level > 1 ? HudKit::Fmt("<div class=\"ctech\">T%d</div>", tier) : std::string()) + "</div>";
}
struct Cell {
	bool divider = false;
	std::string shortcut;
	bool empty = true, grouped = false, off = false, some = false, option = false;
	int count = 0;
	std::string label, image;                    // image: markup
	std::string corner;                          // the strategic icon over the picture (CornerRml)
	std::string letter;                          // leaf 17-081: the bound group key, shown on the tile; empty: none
	bool tpl = false, showName = false;          // leaf 17-032: optionally show the template name under the icon
	int nameCut = 0;                             // option tplnamecut: characters of a template's name left out (CutName)
};
// PARITY:UI20 construction.lua:82-90, 1036-1044, faf-re SCR_String.cpp:270: a template's name on its tile leaves out the first `skip`
// characters (UTF-8 aware) and shows the next skip + 7; a name that is no longer than what is left out shows nothing
inline std::string CutName(const std::string& name, int skip) {
	constexpr int SHOWN = 7;
	int chars = 0;
	size_t from = name.size(), to = name.size();
	for (size_t i = 0; i < name.size(); ++i) {
		if ((static_cast<unsigned char>(name[i]) & 0xC0) == 0x80) continue;
		if (chars == skip) from = i;
		if (chars++ == skip + skip + SHOWN) { to = i; break; }
	}
	return name.substr(from, to - from);
}
inline std::string CellRml(const Cell& c, int index, int place) {
	if (c.empty) return HudKit::Fmt("<div class=\"bcell empty\" id=\"bc-e%d\"></div>", place);
	if (c.divider) return HudKit::Fmt("<div class=\"bcell chain-step\" id=\"bc-%d\">&gt;</div>", index);
	std::string image = c.image;
	if (image.empty()) image = "<div class=\"blabel\">" + HudKit::Esc(c.label) + "</div>";
	else if (c.tpl) { if (c.showName && !c.label.empty()) image += "<div class=\"plabel\">" + HudKit::Esc(CutName(c.label, c.nameCut)) + "</div>"; }
	else if (c.option && image.find("class=\"bicon pic\"") == std::string::npos) image += "<div class=\"plabel\">" + HudKit::Esc(c.label) + "</div>";
	return std::string("<div class=\"bcell") + (c.count > 1 || !c.letter.empty() || (c.tpl && c.showName) ? " captioned" : "") + (c.grouped ? " grp" : "") + (c.off ? " off" : "")
		+ "\" id=\"bc-" + std::to_string(index) + "\">" + c.corner
		+ (c.shortcut.empty() ? std::string() : "<span class=\"gkey\">" + HudKit::Esc(c.shortcut) + "</span>")
		+ (c.letter.empty() ? std::string() : "<span class=\"klet\">" + HudKit::Esc(c.letter) + "</span>")
		+ (c.count > 1 ? HudKit::Fmt("<span class=\"count\">%d</span>", c.count) : std::string())
		+ (c.some ? "<span class=\"some\"></span>" : "") + image + "</div>";
}

struct CardContext {
	bool builder = false;                        // the hovering builder's cost and time
	float buildSpeed = 0;
	std::string key, why, mode = "full", description;
	int some = 0, of = 0;                        // builder kinds that can build it, of how many; 0: not counted
	HudKit::UnitValues values;
	bool armament = true;
	const Def* from = nullptr;                   // an upgrade's source: a target flagged differential costs the difference (PARITY: GetConstructEconomyModel)
	// Item 11/16 of the first-minute plan. tr: the localized text of a key, empty: none (the English fallback is used).
	std::function<std::string(const std::string&, const HudKit::TextArgs&)> tr;
	std::string upgradeTitle;                    // the localized name of the def customParams.eco_upgrade_to names, empty: none
	std::string name, callSign;                  // its own name, empty: the title; the call sign line, ready markup
	std::string presetUpgrades;                  // the upgrades the def starts with (customParams.cmd_preset), named
	std::string armourKind, armourLine;          // its armour class and the damage types it does not take in full
};
inline std::string MinutesSeconds(float t) {
	// audit-unit-rollover: as the original's build card, whole seconds rounded down, never under one, mm:ss
	const int s = std::max(1, static_cast<int>(std::floor(t)));
	return HudKit::Fmt("%02d:%02d", s / 60, s % 60);
}
// the text of a key: the language's, else the English fallback; {name} in either is filled from args
inline std::string Tx(const CardContext& c, const char* key, const char* fallback, const HudKit::TextArgs& args = {}) {
	std::string text;
	if (c.tr) text = c.tr(key, args);
	const bool missing = text.empty() || text == key || text.rfind("[!", 0) == 0;
	if (missing) {
		text = fallback;
		for (const auto& [name, value]: args) {
			const std::string mark = "{" + name + "}";
			for (size_t at = text.find(mark); at != std::string::npos; at = text.find(mark, at + value.size())) text.replace(at, mark.size(), value);
		}
	}
	return text;
}
inline float CardParam(const Def& def, const char* key) { return def.Number(key).value_or(0.0f); }
// "6.3%" for 0.0625; the card says whole or one-decimal per cent
inline std::string Percent(float fraction) {
	// half up to one decimal: printf rounds 6.25 (0.0625, exact in a float) to even, "6.2"
	const float v = std::round(fraction * 1000.0f) / 10.0f;
	return std::abs(v - std::round(v)) < 0.05f ? HudKit::Fmt("%.0f%%", v) : HudKit::Fmt("%.1f%%", v);
}
// One line for an adj_* list (a fraction for each receiver size class): the largest to the smallest non-zero share.
inline std::string AdjacencyRange(const Def& def, const char* key) {
	const std::string list = def.Param(key);
	if (list.empty()) return {};
	std::vector<float> v;
	for (size_t at = 0; at < list.size();) {
		const size_t comma = list.find(',', at);
		const std::string part = list.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
		char* end = nullptr;
		const float x = std::strtof(part.c_str(), &end);
		if (end != part.c_str() && x > 0.0f) v.push_back(x);
		if (comma == std::string::npos) break;
		at = comma + 1;
	}
	if (v.empty()) return {};
	const auto [low, high] = std::minmax_element(v.begin(), v.end());
	return *low == *high ? Percent(*high) : Percent(*high) + " - " + Percent(*low);
}
// UI-171: hovering a command-unit upgrade shows its name and slot, cost and time, shield if any, and its effect; a
// removal entry shows no economy figures. buildSpeed: the command unit's build rate (0: unknown, no time shown).
inline std::string UpgradeCard(const Upgrade& u, bool removal, float buildSpeed, const std::string& mode, const std::string& locked = {}) {
	using HudKit::CardNumber;
	using HudKit::Esc;
	if (mode == "off") return {};
	std::string rml = "<div class=\"dc-name\">" + Esc(u.name) + (u.kind.empty() ? std::string() : "  \xC2\xB7 " + Esc(u.kind))
		+ "  (" + Esc(u.slot) + " slot)</div>";
	if (removal) return rml + "<div class=\"dc-why\">Removes the installed upgrade.</div>";
	rml += "<div class=\"dc-cost\">Material " + CardNumber(u.mass) + " \xC2\xB7 Power " + CardNumber(u.energy) + "</div>";
	if (buildSpeed > 0.0f && u.work > 0.0f) rml += "<div>Time " + MinutesSeconds(u.work / buildSpeed) + "</div>";
	if (u.shield > 0.0f) rml += "<div>Shield " + CardNumber(u.shield) + "</div>";
	if (!locked.empty()) rml += "<div class=\"dc-why\">" + Esc(locked) + "</div>";
	else if (!u.requires_.empty()) rml += "<div class=\"dc-desc\">Needs " + Esc(u.requires_) + "</div>";
	if (!u.effect.empty() && mode != "limited") rml += "<div class=\"dc-desc\">" + Esc(u.effect) + "</div>";
	return rml;
}
// the build card; empty: the option turns it off
inline std::string Card(const Def& def, const CardContext& c) {
	using HudKit::CardNumber;
	using HudKit::Esc;
	if (c.mode == "off") return {};
	const bool full = c.mode != "limited";
	std::string rml = "<div class=\"dc-name\">" + Esc(c.name.empty() ? def.title : c.name) + "  (T" + TierLabel(def) + ")";
	if (c.builder) {
		std::string upper = c.key;
		for (auto& ch: upper) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
		if (!upper.empty()) rml += "  [" + Esc(upper) + "]";
	}
	rml += "</div>" + c.callSign;
	const auto div = [&](const char* cls, const std::string& text) {
		rml += (*cls == '\0' ? std::string("<div>") : std::string("<div class=\"") + cls + "\">") + text + "</div>";
	};
	if (c.builder) {
		// PARITY (nx2 game.lua:50-74, unitviewDetail.lua:836-866): only a target flagged differential takes the source's
		// mass and energy off; the build time is always the target's whole. The match charges the same (Upgrade.cpp).
		const bool differential = c.from != nullptr && def.Param("eco_upgrade_differential") == "1";
		const auto less = [&](float v, float source) { return differential ? std::max(0.0f, v - source) : v; };
		// a structure upgrades at its own eco_build_rate (game.lua:52, :73); extractors and radar have no engine build speed
		const float own = c.from != nullptr ? CardParam(*c.from, "eco_build_rate") : 0.0f;
		const float speed = own > 0.0f ? own : c.buildSpeed;
		const float t = speed > 0.0f ? std::max(1.0f, def.buildTime / speed) : 0.0f;   // audit-unit-rollover: the original clamps to 1 s
		const auto cost = [&](float v) { return CardNumber(v) + (t > 0.0f ? " (" + CardNumber(v / t) + "/s)" : ""); };
		div("dc-cost", Tx(c, "hud.card.material", "Material") + " " + cost(less(def.metalCost, c.from ? c.from->metalCost : 0.0f))
			+ " \xC2\xB7 " + Tx(c, "hud.card.power", "Power") + " " + cost(less(def.energyCost, c.from ? c.from->energyCost : 0.0f)));
		if (t > 0.0f) div("", Tx(c, "hud.card.build_time", "Build time") + " " + MinutesSeconds(t));
		if (c.some > 0 && c.some < c.of) div("dc-desc", Tx(c, "hud.card.some", "Yellow mark: only {some} of the {of} selected kinds of builder can build this",
			{{"some", std::to_string(c.some)}, {"of", std::to_string(c.of)}}));
	}
	if (!c.why.empty()) div("dc-why", Esc(c.why));
	if (const auto line = HudKit::ClassLine(def); !line.empty()) div("dc-desc", Esc(line));
	const auto& description = c.description.empty() ? def.tooltip : c.description;
	if (full && !description.empty()) div("dc-desc", Esc(description));
	div("", Tx(c, "hud.card.health", "Health") + " " + CardNumber(def.health));   // PARITY: every detail card
	float shield = 0.0f;
	for (const auto& w: def.weapons) shield += std::max(0.0f, w.shield);
	if (shield > 0.0f) div("", Tx(c, "hud.card.shield", "Shield") + " " + CardNumber(shield));
	// production, upkeep and storage, each its own line apart from the cost; a building's rates come from its customParams
	const float powerMake = def.energyMake + CardParam(def, "eco_production_energy");
	const float materialMake = def.metalMake + CardParam(def, "eco_production_mass");
	const float powerUse = def.energyUpkeep + CardParam(def, "eco_upkeep_energy");
	const float materialUse = def.metalUpkeep + CardParam(def, "eco_upkeep_mass");
	const auto rate = [&](const char* cls, const char* key, const char* fallback, const char* sign, const char* what, const char* whatFallback, float v) {
		if (v > 0.0f) div(cls, Tx(c, key, fallback, {{"amount", sign + CardNumber(v)}, {"what", Tx(c, what, whatFallback)}}));
	};
	rate("dc-yield", "hud.card.produces", "Produces {what} {amount}/s", "+", "hud.card.power", "Power", powerMake);
	rate("dc-yield", "hud.card.produces", "Produces {what} {amount}/s", "+", "hud.card.material", "Material", materialMake);
	rate("dc-cost", "hud.card.upkeep", "Upkeep {what} {amount}/s", "-", "hud.card.power", "Power", powerUse);
	rate("dc-cost", "hud.card.upkeep", "Upkeep {what} {amount}/s", "-", "hud.card.material", "Material", materialUse);
	if (def.metalStorage > 0.0f) div("", Tx(c, "hud.card.stores", "Stores {what} {amount}", {{"what", Tx(c, "hud.card.material", "Material")}, {"amount", CardNumber(def.metalStorage)}}));
	if (def.energyStorage > 0.0f) div("", Tx(c, "hud.card.stores", "Stores {what} {amount}", {{"what", Tx(c, "hud.card.power", "Power")}, {"amount", CardNumber(def.energyStorage)}}));
	// adjacency: only the bonuses this unit carries (an unset adj_* list shows nothing)
	const struct { const char* param; const char* key; const char* fallback; } adjacency[] = {
		{"adj_upkeep_energy", "hud.card.adj_upkeep", "Neighbours: power upkeep -{range}"},
		{"adj_build_energy", "hud.card.adj_build_power", "Neighbours: power build cost -{range}"},
		{"adj_build_mass", "hud.card.adj_build_material", "Neighbours: material build cost -{range}"},
		{"adj_reload", "hud.card.adj_reload", "Neighbours: reload -{range}"},
		{"adj_energy_production", "hud.card.adj_power_output", "Neighbours: power output +{range}"},
		{"adj_mass_production", "hud.card.adj_material_output", "Neighbours: material output +{range}"},
	};
	for (const auto& a: adjacency) {
		const std::string range = AdjacencyRange(def, a.param);
		if (!range.empty()) div("dc-desc", Tx(c, a.key, a.fallback, {{"range", range}}));
	}
	if (!c.upgradeTitle.empty()) div("dc-desc", Tx(c, "hud.card.upgrades_to", "Upgrades to {name}", {{"name", Esc(c.upgradeTitle)}}));
	if (!full) return rml;
	// PARITY:lua ui/game/unitviewDetail.lua:459-486: a preset's card lists its upgrades where another lists abilities
	if (!c.presetUpgrades.empty()) {
		div("dc-desc dc-upgrade", Esc(Tx(c, "hud.card.upgrades", "Upgrades") + ": " + c.presetUpgrades));
	} else {
		for (const auto& line: HudKit::AbilityLines(def, [&](const std::string& key, const std::string& fallback) { return Tx(c, key.c_str(), fallback.c_str()); }))
			div("dc-desc dc-ability", Esc(line));
	}
	for (const auto& line: HudKit::EngineeringLines(def)) div("dc-desc dc-eng", Esc(line));
	// PARITY:lua ui/game/unitviewDetail.lua:511-555: armour and weapons both behind the armament option
	if (c.armament) {
		if (!c.armourKind.empty()) {
			div("dc-desc dc-armour", Esc(Tx(c, "hud.card.armour", "Armour") + ": " + c.armourKind));
			if (!c.armourLine.empty()) div("dc-desc dc-armour", Esc(Tx(c, "hud.card.damage_taken", "Damage taken") + ": " + c.armourLine));
		}
		for (const auto& line: HudKit::WeaponLines(def))
			div((std::string("dc-") + HudKit::LineClass(line.kind)).c_str(), Esc(line.text));
	}
	for (const auto& line: HudKit::MoveLines(def)) div("dc-desc", Esc(line));
	for (const auto& line: HudKit::MetaLines(def, c.values)) div("dc-desc dc-meta", Esc(line));
	return rml;
}

} // namespace KT1::Core::HudBuild
