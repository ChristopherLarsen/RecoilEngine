/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PNL-OP: the orders panel (code/LuaUI/Widgets/hud_orders.lua). Step argument: how many units the player sees as selected
// (an inspected enemy counts). Events: "dirty", "redraw", "click" position, "pickfire" index, "commanded" id and parameter
// count, "watch" order and units; "buttons", "mode", "firepopup", "lastrefusal", "silotile" read it.

#include "Game/KT1/Core/HudOrders/Grid.h"
#include "Game/KT1/Core/Input/Queue.h"
#include "Game/KT1/Core/HudBuild/Menu.h"
#include "Game/KT1/Core/HudUnitPanel/Tiles.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Toggles/ToggleCaps.h"
#include "Game/KT1/Core/HudKit/Beat.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Host/HudBeat.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "lib/lua/include/LuaInclude.h"
#include "Lua/SupComTargeting.h"
#include "Game/KT1/Core/Targeting/PreferredClass.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1 {
namespace {

namespace O = Core::HudOrders;
namespace M = HudMatch;
namespace U = HudUnits;
using HudKit::Class;

constexpr float REFRESH = 0.5f;           // DESIGN: seconds; states changed by other means
constexpr int DELAY = 3;                  // DESIGN: frames an order may need to reach its unit
constexpr std::array<const char*, 3> FIRE{"hold", "free", "ground"};   // ORD-010 v5 R1: the order's state indices

class HudOrders final: public HudKit::Panel {
public:
	HudOrders(): Panel(PanelInfo("HudOrders", "LuaUI/Widgets/hud_orders.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		HudKit::Entry entry = DoorList();
		static const std::vector<std::string> names = [] {   // Door holds const char*: the strings live as long as the program
			std::vector<std::string> out;
			for (const char* kind: O::ToggleKindList()) out.push_back(std::string("toggle_") + kind);
			return out;
		}();
		for (const std::string& name: names) entry.doors.push_back({"action", name.c_str(), name.c_str()});   // UI-T3
		return entry;
	}
	HudKit::Entry DoorList() const {
		return {-80, {   // DESIGN: the widget's layer
			{"lua", "orders", ""},
			{"step", "", "", {"#hud.Selection"}},
			{"on", "selection", "selection"},
			{"on", "hidden", "dirty"},
			{"on", "keys", "redraw"},
			{"on", "options", "redraw"},
			{"on", "layout", "redraw"},
			{"callin", "CommandNotify", "notified"},
			{"callin", "CommandsChanged", "dirty"},
			{"callin", "ViewResize", "redraw"},
			{"api", "hudOrders.Buttons", "buttons"},
			{"api", "hudOrders.Click", "click"},
			{"api", "hudOrders.FirePopupOpen", "firepopup"},
			{"api", "hudOrders.PickFire", "pickfire"},
			{"api", "hudOrders.ModeState", "mode"},
			{"api", "hudOrders.WatchAttack", "watched"},
			{"action", "toggleabilities", "abilities"},
			{"action", "toggle_cloakjammingstealth", "counterintel"},
			{"action", "toggle_intelshield", "intelshield"},
			{"action", "cycle_firestate", "cyclefire"},   // audit-order-panel op-19: the original's `[`
			{"action", "silobuild", "silobuild"},
			{"action", "select_drones", "selectdrones"},   // port 17-131
			{"action", "dive_all", "diveall"},        // port leaf 17-106
			{"action", "undive_all", "surfaceall"},
			{"action", "target_prefer_hover", "preferhover"},   // port leaf 17-199
			{"action", "target_prefer_reset", "preferreset"},
		}};
	}
	void Attach() override {
		OnClick("orders-more", [this] {
			ClosePopup();
			expanded = !expanded;
			PlaceTiles();
		});
	}
	void Taken() override {
		expanded = false;
		dirty = true;
		markup.reset();
		popup = false;
	}
	void Update(float dt) override {
		const auto mouse = U::Mouse();
		const bool pressed = mouse.left || mouse.right;
		if (expanded && pressed && !pointerDown) {
			auto* over = HudKit::Hover();
			while (over && over->GetId() != "orders") over = over->GetParentNode();
			if (!over) { expanded = false; PlaceTiles(); }
		}
		if (popup && pressed && !pointerDown) {
			bool inside = false;
			for (auto* e = HudKit::Hover(); e; e = e->GetParentNode()) {
				if (e->GetId() != "firepop" && e->GetAttribute<Rml::String>("data-action", "") != "firestate") continue;
				inside = true;
				break;
			}
			if (!inside) ClosePopup();
		}
		pointerDown = pressed;
		since += dt;
		shownSelected = static_cast<int>(ArgNumber(0));
		const auto active = U::ActiveId();
		if (active != lastActive) {
			lastActive = active;
			dirty = true;
		}
		if (since > REFRESH) {
			since = 0.0f;
			dirty = true;
		}
		if (dirty) Rebuild();
		// HudBuild updates after HudOrders. A tab change can return pause or
		// repeat to the orders grid without changing any command description.
		if (Bulkhead() && buildButtons != BuildButtons()) PlaceTiles();
		Animate(dt);
		Watch();
	}
	int Event(const std::string& name) override {
		if (name == "selection") {
			auto now = M::Selection();
			std::sort(now.begin(), now.end());
			if (!Core::Input::KeepArmed(chosen, now)) {   // a lost unit closes nothing; Rebuild closes a popup no unit has any more
				if (popup) ClosePopup();
				expanded = false;
			}
			chosen = std::move(now);
			markup.reset();
			readyFor.clear();
			dirty = true;
		} else if (name == "dirty") dirty = true;
		else if (name == "redraw") {
			markup.reset();
			dirty = true;
		} else if (name == "click") Click(static_cast<int>(ArgNumber(0)) - 1, ArgNumber(1) == 1);
		else if (name == "pickfire") PickFire(static_cast<int>(ArgNumber(0)) - 1);
		else if (name == "abilities") ToggleGroup(O::ToggleGroup::All);
		else if (name == "counterintel") ToggleGroup(O::ToggleGroup::CounterIntel);
		else if (name == "intelshield") ToggleGroup(O::ToggleGroup::IntelShield);
		else if (name.rfind("toggle_", 0) == 0) ApplyToggle(name.substr(7));
		else if (name == "cyclefire") CycleFire();
		else if (name == "silobuild") BuildMissile();
		else if (name == "selectdrones") SelectDrones();
		else if (name == "diveall" || name == "surfaceall") U::Give(L, M::Selection(), O::DIVE, {name == "diveall" ? 1.0f : 0.0f});   // DESIGN: the order's parameter
		else if (name == "preferhover") PreferHovered();
		else if (name == "preferreset") U::Give(L, M::Selection(), O::TARGET_PRIORITY, {0.0f});   // mode 0: the defaults
		else if (name == "commanded") Commanded(static_cast<int>(ArgNumber(0)), static_cast<int>(ArgNumber(1)));
		else if (name == "notified") {        // the call-in: the order, its parameters, its options
			int params = 0;
			while (!ArgNil(1 + params)) ++params;
			Commanded(static_cast<int>(ArgNumber(0)), params);
		} else if (name == "watched") {           // units, the order or none: the units come first
			watch = Watched{{}, M::Frame(), O::ATTACK};
			for (int i = 0; !ArgNil(i); ++i) watch->units.push_back(static_cast<int>(ArgNumber(i)));
		} else if (name == "watch") {
			watch = Watched{{}, M::Frame(), static_cast<int>(ArgNumber(0, O::ATTACK))};
			for (int i = 1; !ArgNil(i); ++i) watch->units.push_back(static_cast<int>(ArgNumber(i)));
		} else if (name == "buttons") return PushButtons();
		else if (name == "mode") {
			const auto m = ModeOf(static_cast<int>(ArgNumber(0)));
			if (m.value) lua_pushnumber(L, *m.value); else lua_pushnil(L);
			lua_pushboolean(L, m.mixed);
			return 2;                     // DESIGN: results
		} else if (name == "firepopup") {
			lua_pushboolean(L, popup);
			return 1;
		} else if (name == "lastrefusal" && refusal) {
			lua_pushlstring(L, refusal->reason.data(), refusal->reason.size());
			lua_pushlstring(L, refusal->text.data(), refusal->text.size());
			lua_pushnumber(L, refusal->frame);
			return 3;                     // DESIGN: results
		} else if (name == "silotile" && launch) {
			lua_pushnumber(L, launch->count);
			return 1;
		}
		return 0;
	}

private:
	O::Mode ModeOf(int id) const {
		O::Mode out;
		for (const int u: M::Selection()) {
			std::optional<float> v;
			if (id == O::FIRE_STATE) {
				// Even units without a state button have a default rules param.
				if (!U::HasButton(L, u, id)) continue;
				const auto name = M::String(U::Param(L, u, "fire_state"));
				for (size_t i = 0; i < FIRE.size(); ++i) if (name == FIRE[i]) v = static_cast<float>(i);
			} else v = U::ButtonState(L, u, id);
			out.Observe(v);
		}
		return out;
	}
	static std::vector<O::Spec> Customs() {
		std::vector<std::string> names;
		if (const auto* values = HudData::Table("gamedata/cmd_values"))
			if (const auto* upgrades = values->Find("upgrades")) names = upgrades->keys;
		std::sort(names.begin(), names.end());
		return O::Customs(names, HudData::Plain);
	}
	// a unit of the script switches, even while its list is empty (a structure upgrading): never the native on/off
	bool HasToggleList(int u) const { return !std::holds_alternative<std::monostate>(U::Param(L, u, "spc_toggles")); }
	// UI-T1: one tile per toggle kind among the selected units; a unit's state is spc_toggle_<kind>, else its on/off order
	std::vector<O::Toggle> Toggles() const {
		std::vector<O::Toggle> out;
		for (const int u: M::Selection()) {
			for (const auto& kind: O::ToggleKinds(M::String(U::Param(L, u, "spc_toggles")))) {
				auto it = std::find_if(out.begin(), out.end(), [&](const O::Toggle& t) { return t.kind == kind; });
				if (it == out.end()) it = out.insert(out.end(), O::Toggle{kind, {}});
				const auto v = U::Rule(u, ("spc_toggle_" + kind).c_str());
				const auto state = v ? v : U::ButtonState(L, u, O::ONOFF);
				it->mode.Observe(state);
			}
		}
		if (out.size() > static_cast<size_t>(O::TOGGLE_MAX)) out.resize(O::TOGGLE_MAX);
		return out;
	}
	void ClickToggle(int i, bool right) {              // flips every selected unit that has the kind: mixed goes on
		if (i < 0 || i >= static_cast<int>(grid.toggleKinds.size())) return;
		if (right && grid.toggleKinds[i] == "shield") {
			std::vector<int> units;
			for (const int u: M::Selection()) {
				if (U::TeamOf(u) != M::MyTeam()) continue;
				for (const auto& b: U::Buttons(u)) if (b.id == O::DISCHARGE && !b.disabled) {
					units.push_back(u);
					break;
				}
			}
			if (!units.empty()) U::Give(L, units, O::DISCHARGE);
			return;
		}
		ApplyToggle(grid.toggleKinds[i]);
	}
	void ToggleGroup(O::ToggleGroup group) {
		for (const auto& toggle: Toggles())
			if (O::InToggleGroup(group, toggle.kind)) ApplyToggle(toggle.kind);

		// Legacy units expose native switches instead of runtime script bits.
		for (const int command: {CMD_ONOFF, CMD_CLOAK}) {
			if (!O::InToggleGroup(group, command == CMD_CLOAK ? "cloak" : "generic")) continue;
			std::vector<int> units;
			bool anyOff = false;
			for (const int u: M::Selection()) {
				if (U::TeamOf(u) != M::MyTeam() || HasToggleList(u)) continue;
				const auto state = U::ButtonState(L, u, command);
				if (!state) continue;
				units.push_back(u);
				anyOff |= *state == 0.0f;
			}
			if (!units.empty()) U::Give(L, units, command, {anyOff ? 1.0f : 0.0f});
		}
		dirty = true;
	}
	void ApplyToggle(const std::string& kind) {
		const int bit = Core::Toggles::BitIndex(Core::Toggles::MaskFromKinds(kind));
		if (bit < 0) return;
		std::vector<int> units;
		bool anyOn = false, anyOff = false, anyParam = false;
		const std::string key = "spc_toggle_" + kind;
		for (const int u: M::Selection()) {
			if (U::TeamOf(u) != M::MyTeam()) continue;
			const auto kinds = O::ToggleKinds(M::String(U::Param(L, u, "spc_toggles")));
			if (std::find(kinds.begin(), kinds.end(), kind) == kinds.end()) continue;
			units.push_back(u);
			const auto v = U::Rule(u, key.c_str());
			anyParam = anyParam || v.has_value();
			const bool on = v ? *v > 0.0f : U::ButtonState(L, u, O::ONOFF).value_or(0.0f) > 0.0f;
			(on ? anyOn : anyOff) = true;
		}
		if (!units.empty()) {
			const float value = O::TogglePress(kind, anyOn, anyOff) ? 1.0f : 0.0f;
			if (!KT1::Toggles::Active() || !anyParam) U::Give(L, units, O::ONOFF, {value});
			else U::Give(L, units, Core::Orders::CUSTOM_TOGGLE, {static_cast<float>(bit), value});
		}
		dirty = true;
	}
	static std::string FireLabel(size_t i) { return HudData::T(std::string("hud.fire.") + FIRE[i]); }

	// a structure at work on its next tier, or with that order waiting
	bool Upgrading(int unit, const U::Def& d) const {
		return d.Structure() && U::Rule(unit, "eco_upgrade_state").value_or(0.0f) > 0.0f;
	}
	// the selected units the pause tile holds and lets go: builders, factories, missile launchers and upgrading structures
	std::vector<int> Pausable() const {
		auto units = M::Selection();
		std::erase_if(units, [this](int u) {
			const auto* d = U::Of(L, u);
			return d == nullptr || !U::HasButton(L, u, O::PAUSE)
				|| !(d->builder || d->factory || d->params.contains("spc_silo_kind") || Upgrading(u, *d));
		});
		return units;
	}
	bool Paused(int unit) const {
		const auto* d = U::Of(L, unit);
		const auto orders = d != nullptr && d->factory ? U::FactoryOrders(L, unit, 1) : U::Orders(L, unit, 1);
		return !orders.empty() && orders.front().id == U::CMD_WAIT_ID;
	}

	void Rebuild() {
		dirty = false;
		const bool spectating = M::Spectating();
		const bool any = shownSelected > 0 && !spectating;
		Show("orders", !spectating);          // INT-09, L2; with nothing selected ring 1 shows as a ghost (owner Q9)
		Class("orders", "ghost", !any);
		if (!any) ClosePopup();
		O::Input in;
		in.customs = Customs();
		std::vector<O::Silo> silos;
		if (any) {
			float need = 0.0f;                  // UI-T8: the special shot is greyed below the stored energy it needs
			if (const auto* values = HudData::Table("gamedata/cmd_values"))
				if (const auto* shot = values->Find("shot"))
					if (const auto* n = shot->Find("min_stored")) need = std::strtof(n->text.c_str(), nullptr);
			const auto stored = M::Resources(L, M::MyTeam(), false);
			const bool low = stored && stored->current < need;
			O::BlueprintOrders support;
			std::set<int> checked;
			bool locked = false, native = false;   // selected units with every switch withdrawn, or with the plain on/off
			for (const auto& b: U::ActiveButtons(true)) in.cmds.push_back({b.id, b.type, b.disabled || (low && b.id == O::MANUAL_FIRE), b.name, b.action, b.params});
			for (const int u: M::Selection()) {
				const auto* d = U::Of(L, u);
				if (d == nullptr) continue;
				if (checked.insert(d->id).second)
					support.Offer({d->params.contains("spc_accepts"), d->Param("spc_accepts"), d->speed > 0.0f, d->factory, d->builder,
						d->params.contains("spc_silo_kind")},
						[&](int id) { return U::HasButton(L, u, id); });
				if (Upgrading(u, *d))               // not once per type: one of them upgrades, another may not
					support.Offer({true, "", false, false, false, false, true}, [&](int id) { return U::HasButton(L, u, id); });
				if (!d->factory && d->speed > 0.0f && (d->builder || !d->weapons.empty())) in.mobile = true; // UI-124
				if (d->params.contains("spc_silo_kind"))
					silos.push_back({d->Param("spc_silo_manual") == "true", d->Param("spc_silo_kind") == "missile interceptor",
						U::Rule(u, "spc_silo_store").value_or(d->Number("spc_silo_storage_start").value_or(0.0f)),
						d->Param("spc_silo_kind") == "tactical missile" ? O::TACTICAL : O::STRATEGIC,
						static_cast<int>(d->Number("spc_silo_storage_max").value_or(1.0f))});
				else if (const auto fitted = U::Rule(u, "spc_silo_fitted"))   // a missile upgrade's launcher: 1 tactical, 2 strategic
					silos.push_back({true, false, U::Rule(u, "spc_silo_store").value_or(0.0f), *fitted == 1.0f ? O::TACTICAL : O::STRATEGIC,
						static_cast<int>(U::Rule(u, "spc_silo_capacity").value_or(1.0f))});
				if (!HasToggleList(u)) native |= U::HasButton(L, u, O::ONOFF);
				else locked |= M::String(U::Param(L, u, "spc_toggles")).empty();
			}
			// Installation and slot removal are already in the Upgrades tab. Secondary
			// commands stay available directly when the primary order isn't offered; a greyed primary
			// keeps its auto mode on its own tile (the right click and the corner mark).
			const auto has = [&](int id) {
				return std::any_of(in.cmds.begin(), in.cmds.end(), [id](const auto& c) { return c.id == id; });
			};
			const bool special = has(O::MANUAL_FIRE), dive = has(O::DIVE);
			if (has(O::AUTO_SHOT)) in.autoShot = ModeOf(O::AUTO_SHOT);
			if (has(O::AUTO_SURFACE)) in.autoSurface = ModeOf(O::AUTO_SURFACE);
			bool pods = false;
			const auto stations = Stations(pods);   // first: it says whether drones or stations are selected
			in.drones = O::DroneTiles(stations, pods);
			std::erase_if(in.cmds, [&](const auto& cmd) {
				return cmd.id == O::DRONE_ASSIST   // the drone tiles stand for it
					|| !support.Supports(cmd.id) || Core::HudBuild::SlotInstall(cmd.id) || Core::HudBuild::SlotRemoval(cmd.id)
					|| (special && cmd.id == O::AUTO_SHOT) || (dive && cmd.id == O::AUTO_SURFACE)
					|| (cmd.id == O::ONOFF && locked && !native);
			});
			in.ring1 = support.AnyCaps();
			if (support.Supports(O::PAUSE)) {
				const auto held = Pausable();
				const auto stopped = std::count_if(held.begin(), held.end(), [this](int u) { return Paused(u); });
				if (!held.empty()) in.paused = O::Mode{stopped > 0 ? 1.0f : 0.0f, stopped > 0 && stopped < static_cast<std::ptrdiff_t>(held.size())};
			}
			if (support.Supports(O::FIRE_STATE) && in.ring1 && std::none_of(in.cmds.begin(), in.cmds.end(), [](const auto& c) { return c.id == O::FIRE_STATE; }))
				in.cmds.push_back({O::FIRE_STATE, O::TYPE_ICON, true, "Fire control", "firestate", {}});
		}
		droneTiles = in.drones;
		if (popup && std::none_of(in.cmds.begin(), in.cmds.end(), [](const auto& b) { return b.id == O::FIRE_STATE && !b.disabled; })) ClosePopup();
		if (any) in.toggles = Toggles();
		if (any) in.autoDeploy = AutoDeployOf();   // port 13-093
		launch = in.launch = O::LaunchOf(silos);
		in.mode = [this](int id) { return ModeOf(id); };
		for (size_t i = 0; i < FIRE.size(); ++i) in.fire[i] = FireLabel(i);
		in.active = U::ActiveId();
		if (ProfileIs("keyletters", true)) in.letter = [](const std::string& action) -> std::string {   // UI-T5: the option, off by default
			std::string k = HudActions::KeyName(action);
			for (auto& c: k) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
			for (const auto& [from, to]: {std::pair<const char*, const char*>{"CTRL+", "C+"}, {"SHIFT+", "S+"}, {"ALT+", "A+"}}) for (size_t p; (p = k.find(from)) != std::string::npos;) k.replace(p, std::strlen(from), to);
			return k;
		};
		const auto scheme = M::Config("HudActionScheme");
		in.accents = scheme.empty() || scheme == "1";
		grid = O::Build(in);
		if (grid.rml == markup) { MarkPriorities(); return; }       // unchanged: keep the elements (hover state, no flicker)
		markup = grid.rml;
		drawn.clear();   // new elements
		if (auto* e = HudKit::El("orders-grid")) e->SetInnerRML(grid.rml);
		for (int i = 0; i < static_cast<int>(grid.toggleKinds.size()); ++i)
			On("tg-" + std::to_string(i + 1), "mousedown", [this, i](const Rml::Dictionary& p) {
				const bool right = Rml::Get<int>(p, "button", 0) == 1;
				if (right) Call("WG.sound.UI", {std::string("click")});   // PARITY: the document click cue is for the left button only
				ClickToggle(i, right);
			});
		PlaceTiles();
		for (int i = 0; i < grid.Size(); ++i) {
			const auto* slot = grid.At(i);
			if (slot == nullptr || !slot->cmd) continue;
			On("ob-" + std::to_string(i + 1), "mousedown", [this, i](const Rml::Dictionary& p) {
				const bool right = Rml::Get<int>(p, "button", 0) == 1;
				if (right) Call("WG.sound.UI", {std::string("click")});   // PARITY: the document click cue is for the left button only
				Click(i, right);
			});
		}
		MarkPriorities();
	}

	// ORD-034: the stations of the selected drones, else the selected stations with their drones
	std::vector<O::Station> Stations(bool& pods) const {
		std::vector<int> ids;
		const auto add = [&](int id) {
			if (std::find(ids.begin(), ids.end(), id) == ids.end() && U::TeamOf(id) == M::MyTeam() && U::HasButton(L, id, O::DRONE_ASSIST)) ids.push_back(id);
		};
		for (const int u: M::Selection())
			if (const auto owner = U::Rule(u, "spc_drone_owner"); owner && *owner >= 0.0f) add(static_cast<int>(*owner));
		pods = !ids.empty();
		if (!pods) for (const int u: M::Selection()) add(u);
		std::vector<O::Station> out;
		for (const int id: ids) out.push_back({id, {}, U::ButtonState(L, id, O::DRONE_ASSIST).value_or(0.0f)});
		if (!pods && !out.empty())
			for (const int unit: U::OfTeam(M::MyTeam())) {
				const auto owner = U::Rule(unit, "spc_drone_owner");
				if (!owner) continue;
				for (auto& s: out)
					if (s.id == static_cast<int>(*owner)) s.drones.push_back(unit);
			}
		return out;
	}
	void ClickDrone(int i, bool right) {
		if (i < 0 || i >= static_cast<int>(droneTiles.size())) return;
		const auto tile = droneTiles[i];   // a new selection rebuilds the tiles
		if (right) U::Give(L, tile.stations, O::DRONE_ASSIST, {O::AutoDeployNext(tile.mode)});   // all on goes off, else on
		else if (!tile.select.empty()) U::Select(L, tile.select);
		dirty = true;
	}

	// ORD-008, 022, 025: the glows, drawn by setting the rings' size and colour
	void Animate(float dt) {
		// KT1HudBeat: a step of the glow is a new HUD picture. New elements (drawn is empty) are lit at once.
		if (const auto step = HudKit::Beat()) {
			unshown += dt;
			if (!glowBeat.Due(*step) && !drawn.empty()) return;
			dt = std::exchange(unshown, 0.0f);
		}
		beat += dt;
		std::string over;
		for (auto* e = HudKit::Hover(); e; e = e->GetParentNode()) {
			const auto& id = e->GetId();
			if (std::any_of(grid.lit.begin(), grid.lit.end(), [&](const O::Lit& l) { return l.id == id; })) { over = id; break; }
		}
		if (over != hoverTile) {
			hoverTile = over;
			hoverFor = 0.0f;
		} else hoverFor += dt;
		std::map<std::string, float> ready;
		for (const auto& l: grid.lit) {
			O::Clocks clocks;
			if (l.id == hoverTile) clocks.hover = hoverFor;
			if (l.ready) {
				const auto was = readyFor.find(l.id);
				clocks.ready = ready[l.id] = was == readyFor.end() ? 0.0f : was->second + dt;
			}
			if (l.autoOn) clocks.automatic = beat;
			const auto glow = O::GlowOf(clocks);
			const auto colour = O::RingColour(glow);
			auto& last = drawn[l.id];   // style text is parsed on each set: a tile that looks the same is left alone
			const std::pair<std::string, int> now{colour, O::RingSize(0, glow)};
			if (last == now) continue;
			last = now;
			for (int i = 0; i < static_cast<int>(O::GLOW_RINGS.size()); ++i) {
				auto* ring = HudKit::El("og-" + l.id + "-" + std::to_string(i));
				if (ring == nullptr) continue;
				const int size = O::RingSize(i, glow);
				const auto side = std::to_string(size) + "dp", edge = std::to_string(-size / 2) + "dp";
				HudKit::Style(*ring, "left", edge);
				HudKit::Style(*ring, "top", edge);
				HudKit::Style(*ring, "width", side);
				HudKit::Style(*ring, "height", side);
				HudKit::Style(*ring, "border-radius", std::to_string(size / 2) + "dp");
				HudKit::Style(*ring, "background-color", colour);
			}
		}
		readyFor = std::move(ready);
	}

	Core::HudKit::OnBeat glowBeat;
	float unshown = 0.0f;   // seconds the glows have still to move
	bool expanded = false;
	std::vector<int> chosen;                   // the selection of the last event, sorted
	using Footer = std::pair<bool, bool>;
	Footer buildButtons{};
	static Footer BuildButtons() {
		const auto visible = [](const char* id) {
			const auto* e = HudKit::El(id);
			return e && !e->IsClassSet("hidden") && !e->IsClassSet("disabled");
		};
		if (!visible("build") || !visible("build-foot") || HudKit::El("build")->IsClassSet("deck-types")) return {};   // the types alone: no foot
		return {visible("bk-pause"), visible("bk-repeat")};
	}
	static void PlaceCount(Rml::Element& tile, int width) {
		for (int i = 0; i < tile.GetNumChildren(); ++i) {
			auto* count = tile.GetChild(i);
			if (!count->IsClassSet("lcount")) continue;
			// A drawn armed outline keeps the full badge width for both layouts.
			tile.SetClass("count-slot", true);
			// A footer change can resize the same tile without rebuilding the grid.
			auto original = count->GetAttribute<Rml::String>("data-full-count", "");
			if (original.empty()) {
				original = count->GetInnerRML();
				HudKit::Attribute(*count, "data-full-count", original);
			}
			const auto badge = O::FitDeckCount(original, width);
			if (!badge.split && !tile.IsClassSet("split-count")) return;
			tile.SetClass("split-count", badge.split);
			tile.SetClass("count-keyed", badge.split && count->GetLocalProperty("top") != nullptr);
			HudKit::Style(*count, "font-size", std::to_string(badge.font) + "dp");
			HudKit::Style(*count, "line-height", std::to_string(badge.line) + "dp");
			HudKit::Text(*count, badge.text);
			return;
		}
	}
	void PlaceTiles() {
		namespace P = Core::HudUnitPanel;
		auto* tiles = HudKit::El("orders-grid");
		if (!tiles) return;
		if (Bulkhead()) buildButtons = BuildButtons();
		std::vector<std::string> actions;
		std::vector<Rml::Element*> buttons;
		for (int i = 0; i < tiles->GetNumChildren(); ++i) {
			auto* tile = tiles->GetChild(i);
			const auto action = tile->GetAttribute<Rml::String>("data-action", "");
			if (Bulkhead() && ((action == "pauseunit" && buildButtons.first) || (action == "repeat" && buildButtons.second))) {
				tile->SetClass("pl", false);
				tile->SetClass("offpage", true);
				continue;
			}
			if (action == "reclaim" && (!grid.slots[O::RING1 - 1] || !grid.slots[O::RING1 - 1]->cmd)) {
				tile->SetClass("offpage", true);
				continue;
			}
			buttons.push_back(tile);
			actions.push_back(action);
		}
		if (Bulkhead()) {
			// Existing command and toggle callbacks still address their original
			// IDs. Only fold controls already offered on the current build tab.
			const auto deck = P::ArrangeDeck(actions);
			for (size_t i = 0; i < buttons.size(); ++i) {
				auto& tile = *buttons[i];
				tile.SetClass("pl", true);
				tile.SetClass("offpage", false);
				tile.SetClass("special", deck[i].special);
				HudKit::Style(tile, "left", std::to_string(deck[i].left) + "dp");
				HudKit::Style(tile, "top", std::to_string(deck[i].top) + "dp");
				HudKit::Style(tile, "width", std::to_string(deck[i].width) + "dp");
				HudKit::Style(tile, "font-size", std::to_string(deck[i].GlyphSize()) + "dp");
				if (launch) PlaceCount(tile, deck[i].width);
			}
			expanded = false;
			Class("orders-more", "hidden", true);
			Class("hud", "orders-expanded", false);
			return;
		}
		const auto positions = P::Arrange(actions);
		const bool overflow = P::HasOverflow(positions);
		if (!overflow) expanded = false;
		for (size_t i = 0; i < buttons.size(); ++i) {
			auto* tile = buttons[i];
			const int cell = positions[i];
			const bool visible = expanded || cell < P::CAPACITY;
			tile->SetClass("pl", visible);
			tile->SetClass("offpage", !visible);
			if (!visible) continue;
			HudKit::Style(*tile, "left", std::to_string(P::Left(cell)) + "dp");
			HudKit::Style(*tile, "top", std::to_string(P::Top(cell)) + "dp");
		}
		Class("orders-more", "hidden", !overflow);
		Class("hud", "orders-expanded", expanded);
		HudKit::Text("orders-more", expanded ? "Less" : "More");
	}

	// port 06-061 / 17-199: 1 every selected unit with guns on the snipe list, 0 none, 2 mixed, -1 no unit with guns
	int PrioritiesState() const {
		bool on = false, off = false;
		for (const int id: M::Selection()) {
			const int s = SupComTargeting::PrioritiesOf(id);
			if (s == 1) on = true; else if (s == 0) off = true;
		}
		return on ? (off ? 2 : 1) : (off ? 0 : -1);
	}
	// port 17-199: the selection prefers the class of the unit under the pointer; nothing under it: no change
	void PreferHovered() {
		const auto m = U::Mouse();
		const auto hit = U::UnitNear(L, static_cast<int>(m.x), static_cast<int>(m.y));   // OR11: the hovered unit, from the pick square
		if (!hit) return;
		const CUnit* t = unitHandler.GetUnit(*hit);
		if (t == nullptr || t->unitDef == nullptr) return;
		const unsigned mask = SupComTargeting::ClassMaskOf(t->unitDef->id);
		for (int c = 1; c < static_cast<int>(Core::Targeting::PREFERRED_CLASS_COUNT); ++c)
			if (mask & (1u << c)) {   // the first class the type is in (the order of the enum)
				U::Give(L, M::Selection(), O::TARGET_PRIORITY, {2.0f, static_cast<float>(c)});   // mode 2 and the class
				dirty = true;
				return;
			}
	}
	// port 13-093: the selected units flagged spc_auto_deploy, and their switch state (on: Rules/Exp launches at once)
	std::vector<int> Carriers() const {
		std::vector<int> out;
		for (const int u: M::Selection()) {
			const auto flag = M::String(U::Param(L, u, "spc_auto_deploy"));
			if (flag == "1" || flag == "true") out.push_back(u);   // as Rules/Exp reads it
		}
		return out;
	}
	std::optional<O::Mode> AutoDeployOf() const {
		const auto units = Carriers();
		if (units.empty()) return std::nullopt;
		O::Mode out;
		for (const int u: units) {
			const float v = U::ButtonState(L, u, O::ONOFF).value_or(0.0f);
			if (!out.value) out.value = v;
			else if (*out.value != v) out.mixed = true;
		}
		return out;
	}
	void ToggleAutoDeploy() {
		const auto m = AutoDeployOf();
		if (!m) return;
		U::Give(L, Carriers(), O::ONOFF, {O::AutoDeployNext(*m)});
		dirty = true;
	}
	void TogglePriorities() {   // the original: on goes to the defaults, off or mixed to the snipe list
		const int s = PrioritiesState();
		if (s < 0) return;
		U::Give(L, M::Selection(), O::TARGET_PRIORITY, {s == 1 ? 0.0f : 1.0f});
		dirty = true;
	}
	void MarkPriorities() {
		int at = -1;
		for (int i = 0; i < O::POSITIONS; ++i)
			if (grid.slots[i] && grid.slots[i]->cmd && grid.slots[i]->cmd->id == O::ATTACK) at = i;
		if (at < 0) return;
		auto* e = HudKit::El("ob-" + std::to_string(at + 1));
		if (e == nullptr) return;
		const int s = PrioritiesState();
		e->SetClass("prio-on", s == 1);
		e->SetClass("prio-mixed", s == 2);
	}

	void SelectDrones() {                  // port 17-131: the drones of the selected stations and carriers replace the selection
		const auto owners = M::Selection();
		if (owners.empty()) return;
		std::vector<int> drones;
		for (const int unit: U::OfTeam(U::TeamOf(owners.front()))) {
			const auto owner = U::Rule(unit, "spc_drone_owner");
			if (owner && std::find(owners.begin(), owners.end(), static_cast<int>(*owner)) != owners.end()) drones.push_back(unit);
		}
		if (!drones.empty()) U::Select(L, drones);
	}

	void ToggleMode(int id) {
		for (const auto& b: U::ActiveButtons(true)) {
			if (b.id != id || b.disabled || b.type != O::TYPE_MODE) continue;
			const auto mode = ModeOf(id);
			U::Give(L, M::Selection(), id, {mode.mixed || mode.value.value_or(0) == 0 ? 1.0f : 0.0f});
			dirty = true;
			break;
		}
	}

	void BuildMissile() {                  // ORD-025: one missile, by the button or its key
		auto units = M::Selection();
		std::erase_if(units, [this](int u) { return !U::HasButton(L, u, O::SILO_BUILD); });
		if (!units.empty()) U::Give(L, units, O::SILO_BUILD, {O::SILO_QUEUE_ONE});
		dirty = true;
	}

	void Click(int position, bool right) {
		const auto* slot = grid.At(position);
		if (slot == nullptr || !slot->cmd) return;
		const auto c = *slot->cmd;
		if (slot->drone >= 0) {
			ClosePopup();
			return ClickDrone(slot->drone, right);
		}
		if (right) if (const int flip = O::RightClickMode(c.id)) return ToggleMode(flip);
		if (c.disabled || (O::IsLaunch(c.id) && !(launch && launch->Enabled(c.id)))) return;   // no missile ready
		if (right && c.id == O::DOCK) { Call("WG.hudQueueEdit.DockDamaged"); return; }
		if (right && c.id == O::ATTACK) return TogglePriorities();
		if (right && c.id == O::TRANSPORT) {
			if (O::TransportRightClick(AutoDeployOf().has_value()) == O::TransportClick::Deploy) return ToggleAutoDeploy();
			Call("WG.hudQueueEdit.LoadSelected");
			return;
		}
		if (c.id == O::FIRE_STATE) {
			if (expanded) { expanded = false; PlaceTiles(); }
			if (popup) ClosePopup(); else OpenPopup();
			return;
		}
		ClosePopup();
		if (c.id == O::STOP) Call("WG.hudOrders.Stop");   // one Stop rule for every unit (hud_queueedit.lua)
		else if (c.id == O::PAUSE) {       // never turns a mixed selection round: it resumes the paused ones first
			const auto units = Core::HudBuild::PauseChanges(Pausable(), Core::HudBuild::PauseMode::Toggle, [this](int u) { return Paused(u); });
			if (!units.empty()) U::Give(L, units, O::PAUSE);
		}
		else if (O::GivenAtOnce(c)) U::Give(L, M::Selection(), c.id, {}, U::Keys().shift ? U::SHIFT : U::NONE);
		else if (c.id == O::SILO_BUILD) BuildMissile();
		else if (c.type == O::TYPE_MODE) U::Give(L, M::Selection(), c.id, {O::NextState(c, ModeOf(c.id))});
		else if (U::ActiveId() == c.id) U::Arm(-1);       // the armed button again cancels (RE UI-130)
		else for (const auto& b: U::ActiveButtons()) {
			if (b.id != c.id) continue;
			U::Arm(b.index);
			break;
		}
		dirty = true;
	}

	void ClosePopup() {
		popup = false;
		Class("firepop", "hidden", true);
	}
	void OpenPopup() {
		auto* e = HudKit::El("firepop");
		if (e == nullptr) return;
		const auto now = ModeOf(O::FIRE_STATE);
		std::string rml;
		for (const int i: O::FIRE_POPUP)
			rml += std::string("<div class=\"fpitem") + (!now.mixed && now.value == static_cast<float>(i) ? " current" : "") + "\" id=\"fp-" + std::to_string(i + 1)
				+ "\">" + Core::HudKit::Esc(FireLabel(i)) + "</div>";
		e->SetInnerRML(rml);
		for (int i = 0; i < static_cast<int>(FIRE.size()); ++i) OnClick("fp-" + std::to_string(i + 1), [this, i] { if (popup) PickFire(i); });
		popup = true;
		e->SetClass("hidden", false);
	}
	void CycleFire() {                     // op-19: every selected unit with a fire-state button moves to the next state
		auto units = M::Selection();
		std::erase_if(units, [this](int u) { return !U::HasButton(L, u, O::FIRE_STATE); });
		if (units.empty()) return;
		U::Give(L, units, O::FIRE_STATE, {O::NextFire(ModeOf(O::FIRE_STATE), static_cast<int>(FIRE.size()))});
		dirty = true;
	}
	void PickFire(int i) {
		if (i < 0 || i >= static_cast<int>(FIRE.size())) return;
		auto units = M::Selection();
		std::erase_if(units, [this](int u) { return !U::HasButton(L, u, O::FIRE_STATE); });
		if (!units.empty()) U::Give(L, units, O::FIRE_STATE, {static_cast<float>(i)});
		ClosePopup();
		dirty = true;
	}

	// Q99, CMB-018 R4 / CMB-019 R3: when every ordered unit refused, its reason shows once
	void Commanded(int id, int params) {
		constexpr int PLACE = 3;              // DESIGN: a place's parameters
		const bool target = (id == O::ATTACK || id == O::MANUAL_FIRE || id == O::RECLAIM || id == O::CAPTURE) && params == 1;
		const auto customs = Customs();
		const bool special = std::any_of(customs.begin(), customs.end(), [&](const O::Spec& s) { return s.id == id; });
		if (target || (id == O::FIGHT && params >= PLACE) || special) watch = Watched{M::Selection(), M::Frame(), id};
	}
	void Watch() {
		const int frame = M::Frame();
		if (!watch || frame == watchedAt) return;
		watchedAt = frame;
		std::string why;
		for (const int u: watch->units) {
			const auto reason = M::String(U::Param(L, u, "cmb_refused"));
			const auto at = U::Rule(u, "cmb_refused_frame");
			bool refused = false;
			if (at) refused = *at >= static_cast<float>(watch->frame);
			else {                            // frame not readable: the reason, and the watched order not at the front
				const auto orders = U::ShownOrders(L, u, 1);
				const int front = orders.empty() ? -1 : orders.front().id;
				refused = !reason.empty() && frame - watch->frame >= DELAY && front != watch->order && !(watch->order == O::FIGHT && front == U::CMD_AMOVE_ID);
			}
			if (!refused) {
				why.clear();
				break;
			}
			if (why.empty()) why = reason;
		}
		if (!why.empty()) {
			const auto text = HudData::T("hud.refused", {{"reason", HudData::T("hud.refused." + why)}});
			Call("WG.hudAlerts.Raise", {std::string("refused"), std::string("attack"), text, std::string("caution")});
			Call("WG.sound.Play", {std::string("ack_cant"), static_cast<float>(watch->units.front())});
			refusal = Refusal{why, text, frame};
			watch.reset();
		} else if (static_cast<float>(frame - watch->frame) > std::max(1.0f, std::floor(M::FramesPerSecond() + 0.5f))) watch.reset();   // DESIGN: a second
	}

	int PushButtons() const {                 // { position = { desc = { id, disabled, name, type }, spec = { label, action } } }, for the checks
		lua_newtable(L);
		for (int i = 0; i < grid.Size(); ++i) {
			if (!grid.At(i)) continue;
			const auto& s = *grid.At(i);
			auto row = std::make_shared<HudKit::Table>();
			if (s.cmd) {
				auto desc = std::make_shared<HudKit::Table>();
				desc->fields = {{"id", static_cast<float>(s.cmd->id)}, {"disabled", s.cmd->disabled}, {"name", s.cmd->name}, {"type", static_cast<float>(s.cmd->type)}};
				row->fields["desc"] = desc;
			}
			if (s.spec) {
				auto spec = std::make_shared<HudKit::Table>();
				spec->fields = {{"label", s.spec->label}, {"action", s.spec->action}};
				row->fields["spec"] = spec;
			}
			if (!s.sector.empty()) row->fields["sector"] = s.sector;
			HudKit::PushValue(L, row);
			lua_rawseti(L, -2, i + 1);        // DESIGN: the table under the row
		}
		return 1;
	}

	struct Watched { std::vector<int> units; int frame = 0, order = 0; };
	struct Refusal { std::string reason, text; int frame = 0; };
	O::Grid grid;
	std::optional<O::Launch> launch;
	std::optional<std::string> markup;
	std::optional<int> lastActive;
	std::vector<O::DroneTile> droneTiles;
	std::map<std::string, float> readyFor;   // tile id: seconds since it lit
	std::map<std::string, std::pair<std::string, int>> drawn;   // tile id: the glow's colour and size as set
	std::string hoverTile;
	float hoverFor = 0.0f, beat = 0.0f;
	std::optional<Watched> watch;
	std::optional<Refusal> refusal;
	int shownSelected = 0, watchedAt = -1;
	float since = 0.0f;
	bool dirty = true, popup = false, pointerDown = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudOrders, 8013, HudOrders)

} // namespace KT1
