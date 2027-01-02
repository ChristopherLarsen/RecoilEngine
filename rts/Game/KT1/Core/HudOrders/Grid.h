/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PNL-OP: the orders panel's tiles (code/LuaUI/Widgets/hud_orders.lua, LuaUI/config/custom_orders.lua, action_colours.lua,
// silo_state.lua's launch tile). No engine include.

#ifndef KT1_CORE_HUD_ORDERS_GRID_H
#define KT1_CORE_HUD_ORDERS_GRID_H

#include "../HudKit/Format.h"
#include "../Orders/DefFacts.h"
#include "../Orders/OrderTypes.h"
#include "../Toggles/ToggleCaps.h"
#include "Glow.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <functional>
#include <optional>

namespace KT1::Core::HudOrders {

constexpr int POSITIONS = 16, RING1 = 7;   // DESIGN: the bar's tiles, its basic set
// DESIGN: order ids, the engine's (static_assert in Host/HudUnitReads.cpp) and the game's own
constexpr int STOP = 0, MOVE = 10, PATROL = 15, FIGHT = 16, ATTACK = 20, GUARD = 25, REPAIR = 40, MOVE_STATE = 50, RECLAIM = 90;   // DESIGN: ids
constexpr int MANUAL_FIRE = 105, CAPTURE = 130, FIRE_STATE = 39405, DRONE_ASSIST = 39531, TACTICAL = 39510, STRATEGIC = 39511, SILO_BUILD = 39512;   // DESIGN: ids
constexpr int TYPE_ICON = 0, TYPE_MODE = 5, TYPE_NEXT = 17, TYPE_PREV = 18;   // DESIGN: the engine's command types
// shown elsewhere or not player orders: move state (the original has no movement stance), fire state (repeat shows as a mode tile, UI-T7), waits, self-destruct, load onto
inline constexpr std::array<int, 8> SKIPPED{45, 65, 76, 6, 7, 8, 9, MOVE_STATE};   // DESIGN: ids

// 17-136, playtest 1257 bug 22: the orders a selection offers come from each unit's command caps (customParams spc_accepts, the
// original's CommandCaps), the selection's union of them (faf-re CCommandLuaFunctionRegistrations.cpp:124, GetUnitCommandData).
// A structure without a list has none (the original's power generators, walls and stores state no CommandCaps); a mobile unit
// without one (development units) offers what the engine gives it. Repeat is a factory's: the original's endless build is on a
// factory's build panel. Pause is a builder's or a missile silo's; another structure's holds its upgrade, so it has one while it upgrades.
// The HUD fire mode uses GameFireState, handled separately from native FireState.
constexpr int REPEAT = 115;   // DESIGN: the engine's repeat order (UI-T7)
constexpr int PAUSE = 5;      // DESIGN: the engine's wait order (UI-T7)
struct BlueprintOrders {
	struct Def {
		bool listed = false;          // the def has spc_accepts, even an empty one
		std::string_view list;
		bool mobile = false, factory = false, builder = false;
		bool silo = false;            // it builds missiles (spc_silo_kind): its pause holds the missile
		bool upgrading = false;       // a structure at work on its next tier, or about to be: its pause holds that (owner 2026-12-31)
	};
	static constexpr std::array<std::pair<int, std::string_view>, 10> CAPS{{{MOVE, "move"}, {STOP, "stop"}, {ATTACK, "attack"},
		{PATROL, "patrol"}, {GUARD, "guard"}, {RECLAIM, "reclaim"}, {REPAIR, "repair"}, {CAPTURE, "capture"},
		{FIRE_STATE, "fire_state"}, {PAUSE, "pause"}}};   // DESIGN: the spc_accepts words (tools/data spc_helpers.lua)
	static constexpr uint32_t REPEAT_BIT = uint32_t(1) << CAPS.size();
	uint32_t allowed = 0;                 // bits by CAPS place, and REPEAT_BIT
	uint32_t pauseBit = 0;                // pause alone draws no ring 1
	bool restricted = false;              // a selected unit states its caps
	bool others = false;                  // something selected is no factory: no repeat then, as for its key and the build panel's button (RE UI-232)
	static bool Lists(std::string_view list, std::string_view word) {
		while (!list.empty()) {
			const size_t comma = list.find(',');
			if (HudKit::Trim(list.substr(0, comma)) == word) return true;
			if (comma == std::string_view::npos) break;
			list.remove_prefix(comma + 1);
		}
		return false;
	}
	template<class Has>
	void Offer(const Def& d, Has has) {
		const bool open = !d.listed && d.mobile;
		restricted |= !open;
		for (size_t i = 0; i < CAPS.size(); ++i) {
			const auto [id, word] = CAPS[i];
			if (!open && !Lists(d.list, word) && !(id == PAUSE && d.upgrading)) continue;
			if (id == PAUSE && !(d.builder || d.factory || d.silo || d.upgrading)) continue;
			if (id == PAUSE) pauseBit = uint32_t(1) << i;
			if (has(id)) allowed |= uint32_t(1) << i;
		}
		if (d.factory && has(REPEAT)) allowed |= REPEAT_BIT;
		others |= !d.factory && !d.upgrading;   // the second word of a unit at work on its next tier: a factory keeps its repeat
	}
	// the list alone, as a mobile unit's (an empty list: none stated)
	template<class Has>
	void Offer(std::string_view list, Has has) { Offer(Def{!list.empty(), list, true, false, true, false}, has); }
	// bug 22: the original draws its common orders greyed for any selection; a selection of structures without caps
	// (the original's radar, power, stores, walls) shows none of them, only its toggles and upgrade
	bool AnyCaps() const { return !restricted || (allowed & ~REPEAT_BIT & ~pauseBit) != 0; }
	bool Supports(int id) const {
		if (id == REPEAT) return (allowed & REPEAT_BIT) != 0 && !others;
		for (size_t i = 0; i < CAPS.size(); ++i)
			if (id == CAPS[i].first) return (!restricted && id != PAUSE) || (allowed & (uint32_t(1) << i)) != 0;
		return true;
	}
};

struct Spec {
	int id = 0;
	std::string label, action, icon = {};
	int pos = 0;                          // 0: after the known ones, in order
	bool state = false, custom = false;
};
constexpr int LOAD = 75, UNLOAD = 80, FERRY = 39402;   // DESIGN: the engine's load and unload orders, the ferry order
constexpr int FERRY_PLACE = 8;                        // DESIGN: A13 13-030/031/032 the transport sector place after the known ones
inline const std::array<Spec, RING1>& Basic() {   // PLACEHOLDER labels
	static const std::array<Spec, RING1> list{{{FIGHT, "Attack-move", "fight", "fight"}, {MOVE, "Move", "move", "move"}, {ATTACK, "Attack", "attack", "attack"},
		{PATROL, "Patrol", "patrol", "patrol"}, {STOP, "Stop", "stop", "stop"}, {GUARD, "Assist", "guard", "guard"}, {RECLAIM, "Reclaim", "reclaim", "reclaim"}}};
	return list;
}
inline const std::array<Spec, 10>& Extra() {       // PLACEHOLDER labels; DESIGN: the places in their sector
	static const std::array<Spec, 10> list{{{REPAIR, "Repair", "repair", "repair", 1}, {CAPTURE, "Capture", "capture", "capture", 3},   // DESIGN: places
		{MANUAL_FIRE, "Special", "manualfire", "manualfire", 4}, {FIRE_STATE, "Fire", "firestate", "firestate", 1, true},             // DESIGN: places
		{TACTICAL, "Launch", "missilelaunch", "tactical", 5},                 // DESIGN: places
		{STRATEGIC, "Launch", "strategiclaunch", "strategiclaunch", 5}, {REPEAT, "Repeat", "repeat", "repeat", 6, true},
		{PAUSE, "Pause", "pauseunit", "pauseunit", 7, true},
		{LOAD, "", "loadunits", "load", FERRY_PLACE}, {UNLOAD, "", "unloadunits", "unload", FERRY_PLACE}}};   // A13 13-030: load, unload and ferry side by side   // UI-T7: the engine's wait order, shown as a mode tile                                                                 // DESIGN: places
	return list;
}
constexpr int ONOFF = 85, TOGGLE_MAX = 9;   // DESIGN: the engine's on/off order; UI-T1: kinds shown
constexpr int DOCK = 39500, DISCHARGE = 39560;   // DESIGN: existing command ids
constexpr int AUTO_SHOT = 39100, AUTO_SURFACE = 39411; // DESIGN: secondary mode orders
constexpr int DIVE = 39403;               // DESIGN: the dive order's id
constexpr int TARGET_PRIORITY = 39409;    // DESIGN: port 06-061 / 17-199 the target-priority order (0 default, 1 snipe)
constexpr int TRANSPORT = 81;             // DESIGN: the engine's unload order, the transport tile (port 13-093)// every custom order with its label and key slot; upgrades: the command unit's upgrade names, sorted
// Install ids depend on the selected data set. Never put arbitrary unit data in a CSS class.
inline std::string InstallIcon(std::string_view key) {
	for (const char* known: {"aura", "aura_adv", "blast", "cloak", "drone1", "drone2", "eng2", "eng3",
			"gun", "pulse", "repair", "res", "sensor", "shield", "stealth", "tele"})
		if (key == known) return std::string("mod-") + known;
	return "upgrade";
}

// what the player reads for an upgrade: the text "hud.upgrade.<id in lower case>" (game/strings/<lang>.toml), else the id
using TextOf = std::function<std::string(const std::string& key)>;   // empty: no such text
inline std::string UpgradeName(std::string_view id, const TextOf& text = {}) {
	auto name = text ? text("hud.upgrade." + HudKit::Lower(id)) : std::string();
	return name.empty() ? std::string(id) : name;
}
// a list of ids with commas between
inline std::string UpgradeNames(std::string_view ids, const TextOf& text) {
	std::string out;
	while (!ids.empty()) {
		const size_t comma = ids.find(',');
		if (const auto id = HudKit::Trim(ids.substr(0, comma)); !id.empty()) out += (out.empty() ? "" : ", ") + UpgradeName(id, text);
		if (comma == std::string_view::npos) break;
		ids.remove_prefix(comma + 1);
	}
	return out;
}

// The installed list is already filtered to the viewer and ordered by slot.
// Use the same family of icons as the installation grid, retaining readable names.
inline std::string InstalledRow(std::string_view installed, const TextOf& text = {}) {
	std::string out;
	while (!installed.empty()) {
		const size_t comma = installed.find(',');
		const auto name = HudKit::Trim(installed.substr(0, comma));
		if (!name.empty()) {
			out += "<span style=\"display: inline-block; margin-right: 6dp; white-space: nowrap;\">"
				"<span class=\"ti ic-" + InstallIcon(HudKit::Lower(name)) +
				"\" style=\"display: inline-block; vertical-align: middle; margin-right: 2dp;\"></span>" + HudKit::Esc(UpgradeName(name, text)) + "</span>";
		}
		if (comma == std::string_view::npos) break;
		installed.remove_prefix(comma + 1);
	}
	if (out.empty()) return {};
	return "<div class=\"ic-desc\" id=\"ic-upgrades\" style=\"clear: both;\" tip=\"Installed upgrades\">" + out + "</div>";
}

inline std::vector<Spec> Customs(const std::vector<std::string>& upgrades, const TextOf& text = {}) {
	std::vector<Spec> out{   // DESIGN: KT1 command ids
		{39100, "Auto special shot", "cmd_shot_auto", "autoshot"}, {39260, "Teleport", "cmd_teleport", "teleport"},
		{39300, "Upgrade", "eco_upgrade", "upgrade"}, {39301, "Enhance", "eco_enhance", "enhance"},
		{FERRY, "Ferry", "ferry", "ferry", FERRY_PLACE}, {DIVE, "Dive", "dive", "dive"},
		{39411, "Auto-surface", "autosurface", "autosurface"}, {39404, "Attack-move", "ord_attack_move", "fight"},
		{Orders::CUSTOM_GUARD_GROUND, "Guard", "ord_guard_ground", "guard"},
		{FIRE_STATE, "Fire state", "firestate", "firestate"}, {DOCK, "Dock", "dock", "dock"},
		{DISCHARGE, "Discharge shield", "shielddischarge", "discharge"},
		{39501, "Call transport", "callcarrier", "callcarrier"}, {TACTICAL, "Launch", "missilelaunch", "tactical"},
		{STRATEGIC, "Launch", "strategiclaunch", "strategiclaunch"}, {SILO_BUILD, "Build missiles", "silobuild", "silobuild"},
		{39520, "Sacrifice", "sacrifice", "sacrifice"}, {39530, "Drone rebuild", "drone_rebuild", "rebuild"},
		{DRONE_ASSIST, "Drone auto-assist", "drone_assist", "droneassist"},
		{Orders::CUSTOM_FACTORY_RALLY, "Rally point", "factory_rally", "waypoint"},   // SP5a; PLACEHOLDER icon
		{Orders::CUSTOM_FACTORY_PATROL, "Rally patrol", "factory_patrol", "waypoint"}   // SP5a; PLACEHOLDER icon
	};
	int id = 39200;                       // DESIGN: the install orders' base
	for (const auto& name: upgrades) {
		const auto key = HudKit::Lower(name);
		out.push_back({++id, "Install " + UpgradeName(name, text), "cmd_upgrade_" + key, InstallIcon(key)});
	}
	id = 39250;                           // DESIGN: the remove orders' base
	for (const char* slot: {"left", "right", "back"})
		out.push_back({++id, std::string("Remove ") + slot, std::string("cmd_upgrade_remove_") + slot, std::string("remove-") + slot});
	for (auto& s: out) s.custom = true;
	return out;
}

struct Cmd { int id = 0, type = 0; bool disabled = false; std::string name, action; std::vector<std::string> params; };
struct Mode {
	std::optional<float> value;
	bool mixed = false;
	void Observe(std::optional<float> next) {
		if (!next) return;
		if (!value) value = next;
		else if (value != next) mixed = true;
	}
};
struct Stock {
	int count = 0, capacity = 0;
	std::string Label() const { return std::to_string(count) + (capacity > 0 ? "/" + std::to_string(capacity) : ""); }
};
struct Launch {
	int count = 0, capacity = 0;
	Stock tactical{}, strategic{};
	Stock For(int id) const {
		const Stock other = id == TACTICAL ? strategic : id == STRATEGIC ? tactical : Stock{};
		return {count - other.count, capacity - other.capacity};
	}
	bool Enabled(int id) const { return For(id).count > 0; }
};
struct Silo { bool manual = false, interceptor = false; float store = 0.0f; int action = 0, capacity = 0; };
inline std::optional<Launch> LaunchOf(const std::vector<Silo>& silos) {   // nothing: no launch silo selected
	std::optional<Launch> out;
	for (const auto& s: silos) {
		if (!s.manual || s.interceptor) continue;
		if (!out) out = Launch{};
		const int count = std::max(0, static_cast<int>(std::floor(s.store + 1e-6f)));   // DESIGN: silo_state.lua's tolerance
		out->count += count;
		out->capacity += s.capacity;
		if (s.action == TACTICAL || s.action == STRATEGIC) {
			auto& category = s.action == TACTICAL ? out->tactical : out->strategic;
			category.count += count;
			category.capacity += s.capacity;
		}
	}
	return out;
}
inline bool IsLaunch(int id) { return id == TACTICAL || id == STRATEGIC; }

// Descriptors without a ranked spec still appear in ActiveButtons. Match by id even
// when the action is empty (pickup). Unknown extensions get a real command glyph.
inline std::string Icon(const Cmd& c, const std::optional<Spec>& spec) {
	constexpr std::string_view prefix = "cmd_upgrade_";
	if (c.id > 39200 && c.id < 39250 && c.action.starts_with(prefix))
		return InstallIcon(std::string_view(c.action).substr(prefix.size()));
	if (spec && !spec->icon.empty()) return spec->icon;
	switch (c.id) {   // DESIGN: engine Command.h and KT1 order ids
		case 21: return "areaattack";
		case 35: return "groupselect";
		case 36: return "groupadd";
		case 37: return "groupclear";
		case 55: return "setbase";
		case TRANSPORT: return "transport";
		case ONOFF: return "toggle-generic";
		case 95: return "toggle-cloak";
		case 100: return "stockpile";
		case 110: return "restore";
		case 120: return "trajectory";
		case 125: return "resurrect";
		case 135: return "autorepair";
		case 145: return "idle";
		case 39401: return "waypoint";
		case 39406: return "pickup";
		case 39407: return "staywater";
		case 39408: return "give";
		case TARGET_PRIORITY: return "priority";
		case 39410: return "formation";
		case 39412: return "toggle-generic";
		case DISCHARGE: return "discharge";
		case 39570: return "remoteview";
		default: return c.type == TYPE_MODE ? "mode" : "command";
	}
}

inline std::string Accent(const std::string& action) {   // DESIGN (owner 2026-11-10): action_colours.lua
	const char* colour = nullptr;
	for (const char* a: {"attack", "fight", "ord_attack_move", "manualfire", "missilelaunch", "strategiclaunch"}) if (action == a) colour = "#FF5A4D";   // DESIGN: offence
	if (action == "stop") colour = "#F5B83D";                                                                                      // DESIGN: caution
	for (const char* a: {"guard", "repair", "reclaim"}) if (action == a) colour = "#EBDCB2";                                       // DESIGN: support
	return colour == nullptr ? std::string() : std::string(" style=\"image-color: ") + colour + ";\"";
}

// UI-T1: a toggle kind (shield, stealth, cloak, jamming, intel, production, weapon, special, generic) and its on/off/mixed state
struct Toggle { std::string kind; Mode mode; };
inline const std::array<const char*, 9>& ToggleKindList() {   // DESIGN: UI-T1/T3, the kinds a unit may name, each a bindable action toggle_<kind>
	static const std::array<const char*, 9> list{"shield", "stealth", "cloak", "jamming", "intel", "production", "weapon", "special", "generic"};
	return list;
}
// 17-117: each kind retains its own mixed-state decision.
enum class ToggleGroup { All, CounterIntel, IntelShield };
inline bool InToggleGroup(ToggleGroup group, std::string_view kind) {
	if (group == ToggleGroup::CounterIntel) return kind == "cloak" || kind == "jamming" || kind == "stealth";
	if (group == ToggleGroup::IntelShield) return kind == "intel" || kind == "shield";
	return true;
}
// PARITY:orders.lua (OR3b): what one press gives a selection; true: the switch works. Units that differ all go on, but a weapon or
// special mode goes back to its first mode.
inline bool TogglePress(std::string_view kind, bool anyOn, bool anyOff) {
	if (anyOn && anyOff) return kind != "weapon" && kind != "special";
	return anyOff;
}
inline std::string ToggleLabel(const std::string& kind) {
	std::string out = kind.empty() ? "Toggle" : kind;
	if (!kind.empty()) out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
	return out;
}
// kinds in a unit's spc_toggles string (comma or space separated), "generic" when none is named; names are the short
// lower-case ones the rule publishes, so a RULEUTC_*Toggle spelling and a capitalised name still match a tile
inline std::vector<std::string> ToggleKinds(const std::string& list) {
	std::vector<std::string> out;
	std::string cur;
	for (const char ch: list + ",") {
		if (ch == ',' || ch == ' ' || ch == ';') {
			if (!cur.empty()) {
				const std::string name = KT1::Core::Toggles::Name(KT1::Core::Toggles::KindFrom(cur));
				if (!name.empty() && std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
			}
			cur.clear();
		} else cur += ch;
	}
	return out;
}

// PARITY:lua.nx2 lua/ui/game/orders.lua (CreateAltOrders, DroneBehavior): a drone station and its drones
struct Station { int id = 0; std::vector<int> drones; float automatic = 0.0f; };
struct DroneTile {
	std::vector<int> select;     // a left click takes these
	std::vector<int> stations;   // a right click switches these stations' auto assist
	Mode mode;
};
// One station alone has a tile for each of its first two drones; several stations share one for all their drones. With drones
// selected (podsSelected: the stations are their owners) the one tile takes the stations. A station without a drone has none.
inline std::vector<DroneTile> DroneTiles(const std::vector<Station>& stations, bool podsSelected) {
	DroneTile all;
	std::vector<int> drones;
	for (const auto& s: stations) {
		all.stations.push_back(s.id);
		all.mode.Observe(s.automatic);
		drones.insert(drones.end(), s.drones.begin(), s.drones.end());
	}
	if (stations.empty()) return {};
	if (podsSelected) {
		all.select = all.stations;
		return {all};
	}
	if (drones.empty()) return {};
	if (stations.size() == 1 && drones.size() > 1) return {{{drones[0]}, all.stations, all.mode}, {{drones[1]}, all.stations, all.mode}};
	all.select = drones;
	return {all};
}
inline bool IsOn(const Mode& m) { return !m.mixed && m.value.value_or(0.0f) > 0.0f; }

struct Input {
	std::vector<Cmd> cmds;                // empty without a selection
	std::vector<Spec> customs;
	std::function<Mode(int)> mode;        // of the selection
	std::array<std::string, 3> fire;      // the fire states' names
	std::optional<Launch> launch;
	std::optional<int> active;            // the armed order
	bool mobile = false;                  // something selected moves and is no factory (UI-124)
	bool ring1 = true;                    // bug 22: something selected takes a ring-1 order; else ring 1 is not drawn
	bool accents = true;
	std::function<std::string(const std::string&)> letter;   // UI-T5: an action's key as a short text; empty function: no key letters
	std::vector<Toggle> toggles;          // UI-T1: one per kind among the selection, in order
	std::optional<Mode> autoDeploy;       // port 13-093: the selected carriers' auto-deploy; nothing: no carrier selected
	std::optional<Mode> autoShot;         // the special shot's auto mode; nothing: no unit with such a shot selected
	std::optional<Mode> autoSurface;      // nothing: no unit with auto-surface selected
	std::vector<DroneTile> drones;
	std::optional<Mode> paused;           // the units the pause tile holds: 1 paused, 0 at work
};
struct Slot { std::optional<Cmd> cmd; std::optional<Spec> spec; std::string sector; int drone = -1; };   // drone: its place in Input::drones
// a tile that can glow: the pointer on it; lit: it pulses as ready; autoOn: it pulses as building or surfacing on its own
struct Lit { std::string id; bool ready = false, autoOn = false; };
struct Grid {
	int Size() const { return POSITIONS + static_cast<int>(extra.size()); }
	const Slot* At(int i) const {
		if (i < 0 || i >= Size()) return nullptr;
		if (i >= POSITIONS) return &extra[i - POSITIONS];
		return slots[i] ? &*slots[i] : nullptr;
	}
	std::array<std::optional<Slot>, POSITIONS> slots;
	std::vector<Slot> extra;              // UI-T2: orders past the 16 tiles, never dropped; ids ob-17 and up
	std::vector<std::string> toggleKinds; // UI-T1: the toggle row's tiles, ids tg-1 and up
	std::vector<Lit> lit;                 // the enabled tiles
	std::string rml;
};

// audit-order-panel op-25: a right-click on the transport tile. The original loads the selected units into the selected
// transports; port 13-093: with an auto-deploying carrier selected it flips that switch instead.
enum class TransportClick { Load, Deploy };
inline TransportClick TransportRightClick(bool carrierSelected) { return carrierSelected ? TransportClick::Deploy : TransportClick::Load; }

inline std::string Label(const Cmd& c, const std::optional<Spec>& spec) {
	if (spec && !spec->label.empty()) return spec->label;
	if (c.type == TYPE_MODE && !c.params.empty()) {
		const int at = std::atoi(c.params[0].c_str()) + 1;
		if (at >= 0 && at < static_cast<int>(c.params.size())) return c.params[at];
	}
	return c.name;
}

// audit-order-panel op-12: the original puts a question mark in the corner of a button whose units differ
inline std::string MixedMark() {   // DESIGN: the text mark, its corner and colour (the mixed ring's)
	return "<div class=\"mixmark\" style=\"position: absolute; right: 1dp; top: 0dp; font-size: 11dp; line-height: 12dp; color: #f5cd7e;\">?</div>";
}

// an auto mode is on: a mark in the four corners
inline std::string AutoMark() {   // DESIGN: the mark's shape and colour
	std::string out = "<div class=\"acast\" style=\"position: absolute; left: 0dp; top: 0dp; width: 100%; height: 100%; pointer-events: none;\">";
	for (const char* corner: {"left: 1dp; top: 1dp; border-left: 2dp #6fe08a; border-top: 2dp #6fe08a;",
			"right: 1dp; top: 1dp; border-right: 2dp #6fe08a; border-top: 2dp #6fe08a;",
			"left: 1dp; bottom: 1dp; border-left: 2dp #6fe08a; border-bottom: 2dp #6fe08a;",
			"right: 1dp; bottom: 1dp; border-right: 2dp #6fe08a; border-bottom: 2dp #6fe08a;"})
		out += std::string("<div style=\"display: block; position: absolute; width: 7dp; height: 7dp; ") + corner + "\"></div>";
	return out + "</div>";
}

// PARITY:lua.nx2 lua/ui/game/orders.lua (NukeBtnText, TacticalBtnText): the missiles on a launch tile, stored over capacity,
// orange with none. DESIGN: several launchers show their total; the original shows a yellow question mark there (owner,
// playtest 1257 bug 24: a number, never a question mark).
struct Count { std::string text, colour; };
inline Count LaunchCount(const Stock& stock) {   // DESIGN: the colours
	return {std::to_string(stock.count) + "/" + std::to_string(stock.capacity), stock.count > 0 ? "#ffffff" : "#ff8a1e"};
}

struct DeckCount {
	std::string text;
	bool split = false;
	int font = 12, line = 12;   // DESIGN: match the normal launcher badge
};
inline DeckCount FitDeckCount(const std::string& text, int width) {
	// Barlow Semi Condensed at 100–200%: budget 0.55 em per digit, 0.40
	// for the slash. Split only the badge, never widen a command's hit area.
	const auto slash = text.find('/');
	if (slash == std::string::npos) return {text};
	constexpr int EM = 20, DIGIT = 11, SLASH = 8, SIMPLE = 12, STACKED = 11;   // DESIGN: twentieths of an em and dp
	const int first = static_cast<int>(slash) * DIGIT + SLASH;
	const int last = static_cast<int>(text.size() - slash - 1) * DIGIT;
	if ((first + last) * SIMPLE <= width * EM) return {text};
	const int font = std::clamp((width - 1) * EM / std::max(first, last), 1, STACKED);
	return {text.substr(0, slash + 1) + "<br/>" + text.substr(slash + 1), true, font, STACKED};
}

inline Grid Build(const Input& in) {
	Grid out;
	const auto with = [&](int id) -> std::optional<Cmd> {
		if (id == FIGHT && !in.mobile) return std::nullopt;
		std::optional<Cmd> found;
		for (const auto& c: in.cmds) if (c.id == id) found = c;
		return found;
	};
	if (in.ring1) for (int i = 0; i < RING1; ++i) out.slots[i] = Slot{with(Basic()[i].id), Basic()[i], ""};
	// ring 2: what the selection adds, in two sectors, known orders first in their own order
	struct Ranked { Slot slot; int rank; };
	std::vector<Ranked> unit, state;
	for (const auto& c: in.cmds) {
		const bool fixed = std::any_of(Basic().begin(), Basic().end(), [&](const Spec& s) { return s.id == c.id; });
		const bool skipped = std::find(SKIPPED.begin(), SKIPPED.end(), c.id) != SKIPPED.end();
		if (c.id < 0 || fixed || skipped || c.type == TYPE_NEXT || c.type == TYPE_PREV || (IsLaunch(c.id) && !in.launch)) continue;
		std::optional<Spec> spec;
		for (const auto& s: in.customs) if (s.id == c.id) spec = s;
		for (const auto& s: Extra()) if (s.id == c.id) spec = s;
		const bool isState = (spec && spec->state) || ((!spec || spec->custom) && c.type == TYPE_MODE);
		auto& list = isState ? state : unit;
		const int rank = spec && spec->pos > 0 ? spec->pos : 100 + static_cast<int>(list.size());   // DESIGN: after the known ones
		list.push_back({{c, spec, isState ? "state" : "unit"}, rank});
	}
	for (int k = 0; k < static_cast<int>(in.drones.size()); ++k) {
		constexpr int PLACE = 5;   // DESIGN: with the launch tiles
		const std::string action = k == 0 ? "drone_assist" : "drone_assist_" + std::to_string(k + 1);
		unit.push_back({{Cmd{DRONE_ASSIST, TYPE_ICON, false, "Drone", action, {}}, Spec{DRONE_ASSIST, "Drone", action, "droneassist", PLACE}, "unit", k}, PLACE});
	}
	int at = RING1;
	for (auto* list: {&unit, &state}) {
		std::stable_sort(list->begin(), list->end(), [](const Ranked& a, const Ranked& b) { return a.rank < b.rank; });
		for (auto& r: *list) {
			if (r.slot.cmd && r.slot.cmd->id == ONOFF && !in.toggles.empty()) continue;   // UI-T1: the toggle row replaces the shared tile
			if (at < POSITIONS) out.slots[at++] = std::move(r.slot);
			else out.extra.push_back(std::move(r.slot));   // UI-T2: kept, shown after the grid
		}
	}
	for (int i = 0; i < out.Size(); ++i) {
		const Slot* sp = out.At(i);
		if (sp == nullptr) continue;
		const auto& [c, spec, sector, drone] = *sp;
		std::string cls = i < RING1 ? "obtn" : "obtn r2t sec-" + sector;
		std::string label = spec && !spec->label.empty() ? spec->label : c ? Label(*c, spec) : "";
		std::string icon = c ? Icon(*c, spec) : spec->icon;
		std::string extra;
		const bool disabled = !c || c->disabled || (IsLaunch(c->id) && in.launch && !in.launch->Enabled(c->id));
		if (disabled) cls += " disabled";
		if (c && in.active == c->id) cls += " armed";
		if (c && c->id == TRANSPORT && in.autoDeploy)     // port 13-093: the ring marks auto-deploy on
			cls += in.autoDeploy->mixed ? " deploy-mixed" : in.autoDeploy->value.value_or(0.0f) > 0.0f ? " deploy-on" : "";
		if (c && c->id == TRANSPORT && !disabled && in.autoDeploy && in.autoDeploy->mixed) extra += MixedMark();
		if (c && c->id == PAUSE && in.paused && !disabled) {   // on when one is paused: a click then resumes (DS-000250)
			const bool held = in.paused->mixed || IsOn(*in.paused);
			if (held) cls += " on";
			if (held) label = "Resume";
			if (in.paused->mixed) extra += MixedMark();
		}
		if (c && c->type == TYPE_MODE) {
			const auto m = in.mode(c->id);
			if (!disabled && m.mixed) {
				cls += " mixed";
				extra += MixedMark();
				label = (spec ? spec->label : c->name) + " (mixed)";
			} else if (c->id == FIRE_STATE) {
				const int v = m.value ? static_cast<int>(*m.value) : 1;
				label = in.fire[v >= 0 && v < static_cast<int>(in.fire.size()) ? v : 1];
				if (v == 0) icon = "holdfire";
				if (v == 2) icon = "groundfire";
			} else {
				if (c->id == DIVE && m.value == 0.0f) icon = "surface";
				if (c->id == 145 && m.value == 1.0f) icon = "land";
				if (c->id == 135 && m.value && *m.value >= 0 && *m.value <= 3)
					icon = "autorepair" + std::to_string(static_cast<int>(*m.value));
				if (m.value.value_or(0.0f) > 0.0f) cls += " on";
				label = c->id == SILO_BUILD ? (spec ? spec->label : c->name) + (IsOn(m) ? " (auto)" : "") : Label(*c, std::nullopt);
			}
		}
		if (c && (IsLaunch(c->id) || c->id == SILO_BUILD) && in.launch) {
			const auto stock = in.launch->For(c->id);
			label = (c->id == SILO_BUILD ? label : "Launch") + " \xC2\xB7 " + stock.Label();
		}
		const std::string action = spec ? spec->action : c->action;
		if (in.letter && !action.empty() && drone < 0) {   // no key does a drone tile's click: drone_assist is its right click
			const auto k = in.letter(action);
			if (!k.empty()) extra += "<div class=\"tk\">" + HudKit::Esc(k) + "</div>";
		}
		// what lies over the icon: the marks of an auto mode, the missile count, the glow
		std::string over;
		Lit lit{"ob-" + std::to_string(i + 1)};
		if (c && drone >= 0) {
			const auto& m = in.drones[drone].mode;
			if (m.mixed) { cls += " mixed"; extra += MixedMark(); }
			else if (IsOn(m)) { cls += " on"; over += AutoMark(); }
		}
		if (c && c->id == MANUAL_FIRE && in.autoShot) {
			lit.ready = !disabled;
			if (IsOn(*in.autoShot)) over += AutoMark();
		}
		if (c && c->id == DIVE && in.autoSurface && IsOn(*in.autoSurface)) {
			lit.autoOn = true;
			over += AutoMark();
		}
		if (c && c->id == SILO_BUILD && IsOn(in.mode(c->id))) {
			lit.autoOn = true;
			over += AutoMark();
		}
		if (c && IsLaunch(c->id) && in.launch) {
			const auto count = LaunchCount(in.launch->For(c->id));
			const bool keyed = in.letter && !action.empty() && !in.letter(action).empty();   // the key letter is below
			over += std::string("<div class=\"lcount\" style=\"display: block; position: absolute; left: 0dp; width: 100%; text-align: center; font-size: 12dp; line-height: 12dp; ")
				+ (keyed ? "top: 0dp" : "bottom: 0dp") + "; color: " + count.colour + ";\">" + count.text + "</div>";
		}
		if (!disabled || lit.autoOn) {
			over += GlowMarkup(lit.id);
			out.lit.push_back(lit);
		}
		const std::string tipAction = drone >= 0 ? "drone_assist" : action;
		std::string tip = "tip=\"" + HudKit::Esc(label) + "\" ";
		if (!action.empty()) tip += "tipaction=\"" + HudKit::Esc(tipAction) + "\" ";
		if (c && c->id == TRANSPORT) tip += TransportRightClick(in.autoDeploy.has_value()) == TransportClick::Deploy
			? "tipdesc=\"Right-click this button to toggle automatic deployment.\" "
			: "tipdesc=\"Right-click this button to load the selected units into the selected transports. Hold Shift to queue.\" ";
		out.rml += "<div " + tip + "class=\"" + cls + "\" id=\"ob-" + std::to_string(i + 1) + "\" data-name=\"" + HudKit::Esc(label) + "\" data-action=\"" + HudKit::Esc(action)
			+ "\"><div class=\"tc\"><div class=\"ti ic-" + icon + "\"" + (in.accents ? Accent(action) : "") + "></div>" + extra + "</div>" + over + "</div>";
	}
	// Use the normal placement pass for toggles too. Absolute children of a separate row stack at one origin.
	for (const auto& t: in.toggles) {      // UI-T1
		std::string cls = "obtn r2t sec-state tgl" + std::string(t.mode.mixed ? " mixed" : t.mode.value.value_or(0.0f) > 0.0f ? " on" : "");
		const std::string label = ToggleLabel(t.kind);
		const auto key = in.letter ? in.letter("toggle_" + t.kind) : std::string();
		const auto shortcut = key.empty() ? std::string() : "<div class=\"tk\">" + HudKit::Esc(key) + "</div>";
		const std::string tile = "tg-" + std::to_string(out.toggleKinds.size() + 1);
		out.lit.push_back({tile});
		out.rml += "<div tip=\"" + HudKit::Esc(label) + "\" tipaction=\"toggle_" + t.kind + "\" class=\"" + cls + "\" id=\"tg-" + std::to_string(out.toggleKinds.size() + 1) + "\" data-name=\"" + HudKit::Esc(label)
			+ "\" data-action=\"toggle_" + t.kind + "\"><div class=\"tc\"><div class=\"ti ic-toggle-" + t.kind + "\"></div>" + (t.mode.mixed ? MixedMark() : "") + shortcut + "</div>" + GlowMarkup(tile) + "</div>";
		out.toggleKinds.push_back(t.kind);
	}
	return out;
}

// the state a click on a mode order gives: mixed goes on (RE UI-128)
inline float NextState(const Cmd& c, const Mode& m) {
	const int n = std::max(1, static_cast<int>(c.params.size()) - 1);
	return m.mixed ? 1.0f : static_cast<float>((static_cast<int>(m.value.value_or(0.0f)) + 1) % n);
}
// port 13-093: a right-click on the transport tile flips the selected carriers' auto-deploy (their on/off switch, which
// Rules/Exp reads); all on goes off, anything else (off, mixed) goes on
inline float AutoDeployNext(const Mode& m) { return !m.mixed && m.value.value_or(0.0f) > 0.0f ? 0.0f : 1.0f; }   // DESIGN: off / on

// audit-order-panel op-19, audit-fire-states: the `[` key (the original's "mode" action, CycleRetaliateStateUp) steps the
// fire state in the original's order, free (return fire), hold, ground, free; a mixed or unknown selection starts at free.
// Values are the button's: 0 hold, 1 free, 2 ground. A button with other than three states steps up and wraps.
inline float NextFire(const Mode& m, int states = 3) {
	if (states != 3) return m.mixed || !m.value ? 0.0f : static_cast<float>((static_cast<int>(*m.value) + 1) % std::max(1, states));
	if (m.mixed || !m.value) return 1.0f;
	switch (static_cast<int>(*m.value)) {
		case 1: return 0.0f;   // free -> hold
		case 0: return 2.0f;   // hold -> ground
		default: return 1.0f;  // ground -> free
	}
}
// a left click on the tile gives the order at once, no target asked. PARITY: lua/ui/game/orders.lua DockOrderBehavior: a dock
// is one, and each aircraft finds its own platform
inline bool GivenAtOnce(const Cmd& c) { return c.type == TYPE_ICON || c.id == DOCK; }

// PARITY:lua.nx2 lua/ui/game/orders.lua (retaliateStateInfo, CreateFirestatePopup): the fire popup stacks its states upwards
// as the walk over that table gives them. Its keys -1, 0, 1, 2 lie in the 8 hash nodes at 0, 4, 1, 3 (faf-re lua/LuaObject.cpp
// luaH_mainposition: the bits of key + 1 as a float, modulo 7), so the walk is hold fire, hold ground, return fire, and from the
// top it reads return fire, hold ground, hold fire. The values are the button's (0 hold, 1 free, 2 ground)
constexpr std::array<int, 3> FIRE_POPUP{1, 2, 0};
// ORD-025: a left click on the missile build tile queues one missile (Core/Silo BUILD_QUEUE_ONE); the right click is the auto switch
constexpr float SILO_QUEUE_ONE = 2.0f;   // DESIGN: the order's third value

// op-23: the mode order a right-click on a tile flips (the auto mode behind it); 0: the tile has none
inline int RightClickMode(int id) {
	switch (id) {
		case MANUAL_FIRE: return AUTO_SHOT;
		case DIVE: return AUTO_SURFACE;
		case SILO_BUILD: return SILO_BUILD;       // the silo's build switch is its auto mode (Rules/Silo: automatic)
		default: return 0;
	}
}

} // namespace KT1::Core::HudOrders

#endif
