/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PNL-OP: the orders panel's tiles (code/LuaUI/Widgets/hud_orders.lua, LuaUI/config/custom_orders.lua, action_colours.lua,
// silo_state.lua's launch tile). No engine include.

#ifndef KT1_CORE_HUD_ORDERS_GRID_H
#define KT1_CORE_HUD_ORDERS_GRID_H

#include "../HudKit/Format.h"
#include "../Toggles/ToggleCaps.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <functional>
#include <optional>

namespace KT1::Core::HudOrders {

constexpr int POSITIONS = 16, RING1 = 7, PIP_CAP = 5;   // DESIGN: the bar's tiles, its basic set; PLACEHOLDER: pips
// DESIGN: order ids, the engine's (static_assert in Host/HudUnitReads.cpp) and the game's own
constexpr int STOP = 0, MOVE = 10, PATROL = 15, FIGHT = 16, ATTACK = 20, GUARD = 25, REPAIR = 40, MOVE_STATE = 50, RECLAIM = 90;   // DESIGN: ids
constexpr int MANUAL_FIRE = 105, CAPTURE = 130, FIRE_STATE = 39405, DRONE_ASSIST = 39531, TACTICAL = 39510, STRATEGIC = 39511;   // DESIGN: ids
constexpr int TYPE_ICON = 0, TYPE_MODE = 5, TYPE_NEXT = 17, TYPE_PREV = 18;   // DESIGN: the engine's command types
// shown elsewhere or not player orders: fire state (repeat shows as a mode tile, UI-T7), waits, self-destruct, load onto
inline constexpr std::array<int, 7> SKIPPED{45, 65, 76, 6, 7, 8, 9};   // DESIGN: ids

struct Spec {
	int id = 0;
	std::string label, action, icon = {};
	int pos = 0;                          // 0: after the known ones, in order
	bool state = false, custom = false;
};
constexpr int PAUSE = 5;      // DESIGN: the engine's wait order (UI-T7)
constexpr int REPEAT = 115;   // DESIGN: the engine's repeat order (UI-T7)
constexpr int LOAD = 75, UNLOAD = 80, FERRY = 39402;   // DESIGN: the engine's load and unload orders, the ferry order
constexpr int FERRY_PLACE = 8;                        // DESIGN: A13 13-030/031/032 the transport sector place after the known ones
inline const std::array<Spec, RING1>& Basic() {   // PLACEHOLDER labels
	static const std::array<Spec, RING1> list{{{FIGHT, "Attack-move", "fight", "fight"}, {MOVE, "Move", "move", "move"}, {ATTACK, "Attack", "attack", "attack"},
		{PATROL, "Patrol", "patrol", "patrol"}, {STOP, "Stop", "stop", "stop"}, {GUARD, "Assist", "guard", "guard"}, {RECLAIM, "Reclaim", "reclaim", "reclaim"}}};
	return list;
}
inline const std::array<Spec, 11>& Extra() {       // PLACEHOLDER labels; DESIGN: the places in their sector
	static const std::array<Spec, 11> list{{{REPAIR, "Repair", "repair", "repair", 1}, {CAPTURE, "Capture", "capture", "capture", 3},   // DESIGN: places
		{MANUAL_FIRE, "Special", "manualfire", "manualfire", 4}, {FIRE_STATE, "Fire", "firestate", "firestate", 1, true},             // DESIGN: places
		{MOVE_STATE, "Move state", "", "movestate", 2, true}, {TACTICAL, "Launch", "missilelaunch", "manualfire", 5},                 // DESIGN: places
		{STRATEGIC, "Launch", "strategiclaunch", "manualfire", 5}, {REPEAT, "Repeat", "repeat", "repeat", 6, true},
		{PAUSE, "Pause", "pauseunit", "pauseunit", 7, true},
		{LOAD, "", "loadunits", "", FERRY_PLACE}, {UNLOAD, "", "unloadunits", "", FERRY_PLACE}}};   // A13 13-030: load, unload and ferry side by side   // UI-T7: the engine's wait order, shown as a mode tile                                                                 // DESIGN: places
	return list;
}
constexpr int ONOFF = 85, TOGGLE_MAX = 9;   // DESIGN: the engine's on/off order; UI-T1: kinds shown
constexpr int AUTO_SHOT = 39100, AUTO_SURFACE = 39411; // DESIGN: secondary mode orders
constexpr int DIVE = 39403;               // DESIGN: the dive order's id
constexpr int TARGET_PRIORITY = 39409;    // DESIGN: port 06-061 / 17-199 the target-priority order (0 default, 1 snipe)
constexpr int TRANSPORT = 81;             // DESIGN: the engine's unload order, the transport tile (port 13-093)// every custom order with its label and key slot; upgrades: the command unit's upgrade names, sorted
inline std::vector<Spec> Customs(const std::vector<std::string>& upgrades) {
	std::vector<Spec> out{{39100, "Auto special shot", "cmd_shot_auto"}, {39260, "Teleport", "cmd_teleport"}, {39300, "Upgrade", "eco_upgrade"},   // DESIGN: ids
		{39301, "Enhance", "eco_enhance"}, {FERRY, "Ferry", "ferry", "ferry", FERRY_PLACE}, {39403, "Dive", "dive"}, {39411, "Auto-surface", "autosurface"}, {39404, "Attack-move", "ord_attack_move"}, {39405, "Fire state", "firestate"},   // DESIGN: ids
		{39500, "Dock", "dock"}, {39501, "Call transport", "callcarrier"}, {39510, "Launch", "missilelaunch"}, {39511, "Launch", "strategiclaunch"},   // DESIGN: ids
		{39512, "Build missiles", "silobuild"}, {39520, "Sacrifice", "sacrifice"}, {39530, "Drone rebuild", "drone_rebuild"},                         // DESIGN: ids
		{39531, "Drone auto-assist", "drone_assist"}};                                                                                               // DESIGN: ids
	int id = 39200;                       // DESIGN: the install orders' base
	for (const auto& name: upgrades) out.push_back({++id, "Install " + name, "cmd_upgrade_" + HudKit::Lower(name)});
	id = 39250;                           // DESIGN: the remove orders' base
	for (const char* slot: {"left", "right", "back"}) out.push_back({++id, std::string("Remove ") + slot, std::string("cmd_upgrade_remove_") + slot});
	for (auto& s: out) s.custom = true;
	return out;
}

struct Cmd { int id = 0, type = 0; bool disabled = false; std::string name, action; std::vector<std::string> params; };
struct Mode { std::optional<float> value; bool mixed = false; };
struct Launch { int count = 0; bool Enabled() const { return count > 0; } };
struct Silo { bool manual = false, interceptor = false; float store = 0.0f; };
inline std::optional<Launch> LaunchOf(const std::vector<Silo>& silos) {   // nothing: no launch silo selected
	std::optional<Launch> out;
	for (const auto& s: silos) {
		if (!s.manual || s.interceptor) continue;
		if (!out) out = Launch{};
		out->count += std::max(0, static_cast<int>(std::floor(s.store + 1e-6f)));   // DESIGN: silo_state.lua's tolerance
	}
	return out;
}
inline bool IsLaunch(int id) { return id == TACTICAL || id == STRATEGIC; }

inline std::string Accent(const std::string& action, bool disabled) {   // DESIGN (owner 2026-11-10): action_colours.lua
	const char* colour = nullptr;
	for (const char* a: {"attack", "fight", "manualfire", "missilelaunch", "strategiclaunch"}) if (action == a) colour = "#FF5A4D";   // DESIGN: offence
	if (action == "stop") colour = "#F5B83D";                                                                                      // DESIGN: caution
	for (const char* a: {"guard", "repair", "reclaim"}) if (action == a) colour = "#EBDCB2";                                       // DESIGN: support
	return colour == nullptr ? std::string() : std::string(" style=\"image-color: ") + colour + (disabled ? "66" : "") + ";\"";
}

// UI-T1: a toggle kind (shield, stealth, cloak, jamming, intel, production, weapon, special, generic) and its on/off/mixed state
struct Toggle { std::string kind; Mode mode; };
inline const std::array<const char*, 9>& ToggleKindList() {   // DESIGN: UI-T1/T3, the kinds a unit may name, each a bindable action toggle_<kind>
	static const std::array<const char*, 9> list{"shield", "stealth", "cloak", "jamming", "intel", "production", "weapon", "special", "generic"};
	return list;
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

struct Input {
	std::vector<Cmd> cmds;                // empty without a selection
	std::vector<Spec> customs;
	std::function<Mode(int)> mode;        // of the selection
	std::array<std::string, 3> fire;      // the fire states' names
	std::optional<Launch> launch;
	std::optional<int> active;            // the armed order
	bool mobile = false;                  // something selected moves and is no factory (UI-124)
	bool droneMixed = false, accents = true;
	std::function<std::string(const std::string&)> letter;   // UI-T5: an action's key as a short text; empty function: no key letters
	std::vector<Toggle> toggles;          // UI-T1: one per kind among the selection, in order
	std::optional<Mode> autoDeploy;       // port 13-093: the selected carriers' auto-deploy; nothing: no carrier selected
};
struct Slot { std::optional<Cmd> cmd; std::optional<Spec> spec; std::string sector; };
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
	std::string rml, toggleRml;
};

inline std::string Label(const Cmd& c, const std::optional<Spec>& spec, bool droneMixed) {
	if (spec && !spec->label.empty()) return spec->label;
	if (c.id == DRONE_ASSIST && droneMixed) return "Auto-assist mixed";
	if (c.type == TYPE_MODE && !c.params.empty()) {
		const int at = std::atoi(c.params[0].c_str()) + 1;
		if (at >= 0 && at < static_cast<int>(c.params.size())) return c.params[at];
	}
	return c.name;
}

inline Grid Build(const Input& in) {
	Grid out;
	const auto with = [&](int id) -> std::optional<Cmd> {
		if (id == FIGHT && !in.mobile) return std::nullopt;
		std::optional<Cmd> found;
		for (const auto& c: in.cmds) if (c.id == id) found = c;
		return found;
	};
	for (int i = 0; i < RING1; ++i) out.slots[i] = Slot{with(Basic()[i].id), Basic()[i], ""};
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
	int at = RING1;
	for (auto* list: {&unit, &state}) {
		std::stable_sort(list->begin(), list->end(), [](const Ranked& a, const Ranked& b) { return a.rank < b.rank; });
		for (auto& r: *list) {
			if (r.slot.cmd && r.slot.cmd->id == ONOFF && !in.toggles.empty()) continue;   // UI-T1: the toggle row replaces the shared tile
			if (at < POSITIONS) out.slots[at++] = std::move(r.slot);
			else out.extra.push_back(std::move(r.slot));   // UI-T2: kept, shown after the grid
		}
	}
	for (const auto& t: in.toggles) {      // UI-T1
		std::string cls = "obtn tgl" + std::string(t.mode.mixed ? " mixed" : t.mode.value.value_or(0.0f) > 0.0f ? " on" : "");
		const std::string label = ToggleLabel(t.kind);
		out.toggleRml += "<div tip=\"" + HudKit::Esc(label) + "\" class=\"" + cls + "\" id=\"tg-" + std::to_string(out.toggleKinds.size() + 1) + "\" data-name=\"" + HudKit::Esc(label)
			+ "\" data-action=\"toggle_" + t.kind + "\"><div class=\"tc\"><div class=\"ti ic-toggle-" + t.kind + "\"></div></div></div>";
		out.toggleKinds.push_back(t.kind);
	}
	for (int i = 0; i < out.Size(); ++i) {
		const Slot* sp = out.At(i);
		if (sp == nullptr) continue;
		const auto& [c, spec, sector] = *sp;
		std::string cls = i < RING1 ? "obtn" : "obtn r2t sec-" + sector;
		std::string label = spec && !spec->label.empty() ? spec->label : c ? Label(*c, spec, in.droneMixed) : "";
		std::string icon = spec ? spec->icon : "";
		std::string extra;
		bool disabled = !c || c->disabled;
		if (disabled) cls += " disabled";
		if (c && in.active == c->id) cls += " armed";
		if (c && c->id == TRANSPORT && in.autoDeploy)     // port 13-093: the ring marks auto-deploy on
			cls += in.autoDeploy->mixed ? " deploy-mixed" : in.autoDeploy->value.value_or(0.0f) > 0.0f ? " deploy-on" : "";
		if (c && c->type == TYPE_MODE) {
			const auto m = in.mode(c->id);
			if (m.mixed) cls += " mixed";
			else if (c->id == FIRE_STATE) {
				const int v = m.value ? static_cast<int>(*m.value) : 1;
				label = in.fire[v >= 0 && v < static_cast<int>(in.fire.size()) ? v : 1];
				if (m.value == 0.0f) icon = "holdfire";   // the state shows by icon
			} else if (c->id != MOVE_STATE) {
				if (m.value.value_or(0.0f) > 0.0f) cls += " on";
				label = Label(*c, std::nullopt, in.droneMixed);
			}
		}
		if (c && IsLaunch(c->id) && in.launch) {          // the count as pips and a label state; disabled when empty
			label = "Launch \xC2\xB7 " + std::to_string(in.launch->count);
			if (!in.launch->Enabled() && !disabled) {
				cls += " disabled";
				disabled = true;
			}
			const int pips = std::min(in.launch->count, PIP_CAP);
			if (pips > 0) {
				extra = "<div style=\"display: block; height: 5dp; margin-top: 2dp; text-align: center;\">";
				for (int k = 0; k < pips; ++k)
					extra += "<span style=\"display: inline-block; width: 4dp; height: 4dp; margin: 0dp 1dp; background-color: #e6a03c;\"></span>";   // PLACEHOLDER look
				extra += "</div>";
			}
		}
		const std::string action = spec ? spec->action : "";
		if (in.letter && !action.empty()) {
			const auto k = in.letter(action);
			if (!k.empty()) extra += "<div class=\"tk\">" + HudKit::Esc(k) + "</div>";
		}
		const std::string tip = action.empty() ? std::string() : "tip=\"" + HudKit::Esc(label) + "\" tipaction=\"" + action + "\" ";   // port 18-118
		out.rml += "<div " + tip + "class=\"" + cls + "\" id=\"ob-" + std::to_string(i + 1) + "\" data-name=\"" + HudKit::Esc(label) + "\" data-action=\"" + action
			+ "\"><div class=\"tc\"><div class=\"ti ic-" + (icon.empty() ? "other" : icon) + "\"" + (in.accents ? Accent(action, disabled) : "") + "></div>" + extra + "</div></div>";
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

} // namespace KT1::Core::HudOrders

#endif
