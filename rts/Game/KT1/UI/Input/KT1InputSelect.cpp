/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Split commands, category selection and the command unit's select and order path (code/LuaUI/Widgets/hud_split.lua,
// ui_select_command_unit.lua).

#include "Game/KT1/Core/Input/CatExpr.h"
#include "Game/KT1/Core/Input/Pick.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace I = Core::Input;
namespace M = HudMatch;
namespace U = HudUnits;

constexpr char NAME[] = "InputSelect";

class InputSelect final: public HudKit::Panel {
public:
	InputSelect(): Panel(PanelInfo(NAME, "LuaUI/input/input_select.lua (hud_split, ui_select_command_unit)")) {}

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On) return {};
		HudKit::Entry doors{-49, {   // DESIGN: the widget's layer
			{"step", "", ""},
			{"on", "selection", "selection"},
			{"callin", "UnitDestroyed", "lost"},
			{"callin", "UnitTaken", "taken"},
			{"action", "split_next", "split", {"=next"}},
			{"action", "split_long", "split", {"=long"}},
			{"action", "split_short", "split", {"=short"}},
			{"action", "split_tech", "split", {"=tech"}},
			{"action", "split_perpendicular", "split", {"=perpendicular"}},
			{"action", "split_grid", "split", {"=grid"}},
			{"action", "split_tier", "split", {"=tier"}},
			{"action", "split_layer", "split", {"=layer"}},
			{"action", "split_two", "split", {"=two"}},
			{"action", "split_four", "split", {"=four"}},
			{"action", "split_mouse", "split", {"=mouse"}},                  // leaf 17-197
			{"action", "split_groups_1", "split", {"=groups", "=1"}},       // PARITY:keyactions.lua:484-501 (OR5d) units at a time
			{"action", "split_groups_2", "split", {"=groups", "=2"}},
			{"action", "split_groups_4", "split", {"=groups", "=4"}},
			{"action", "split_groups_8", "split", {"=groups", "=8"}},
			{"action", "split_groups_16", "split", {"=groups", "=16"}},
			{"action", "selall_role", "all", {"=role"}},
			{"action", "selall_tier", "all", {"=tier"}},
			{"action", "selall_engineers", "all", {"=engineers"}},
			{"action", "selall_type", "all", {"=type"}},
			{"action", "selzoom_role", "all", {"=role", "nil", "=zoom"}},   // leaf 17-186: the category, then the camera to the result
			{"action", "selzoom_tier", "all", {"=tier", "nil", "=zoom"}},
			{"action", "selzoom_engineers", "all", {"=engineers", "nil", "=zoom"}},
			{"action", "selzoom_type", "all", {"=type", "nil", "=zoom"}},
			{"action", "cmdselect", "commander"},
			{"callin", "CommandNotify", "order", {"~3"}},
			{"lua", "commandunit", ""},
			{"api", "commandUnit.Select", "commander"},
			{"api", "commandUnit.Selected", "chosen"},
			{"api", "commandUnit.Order", "give"},
			{"api", "hudSplit.Split", "split"},
			{"api", "hudSplit.Parts", "parts"},
			{"action", "pick_nextextractor", "nextextractor"},
			{"api", "hudSplit.Category", "all"},
			{"api", "hudSplit.CatSelect", "catexpr"},   // ports 17-181, 17-198: (expression)
		}};
		struct Names { std::string map, view, pass; };
		static const auto names = [] {   // a door keeps pointers to its words
			std::array<Names, I::PICKS.size()> out;
			for (size_t i = 0; i < out.size(); ++i) out[i] = {std::string("pick_") + I::PICKS[i], std::string("pickview_") + I::PICKS[i], std::string("=") + I::PICKS[i]};
			return out;
		}();
		for (const auto& n: names) {   // pick_<name>: the whole map; pickview_<name>: what is on screen
			doors.doors.push_back({"action", n.map.c_str(), "pick", {n.pass.c_str(), "=map"}});
			doors.doors.push_back({"action", n.view.c_str(), "pick", {n.pass.c_str(), "=view"}});
		}
		static const auto slots = [] {   // catselect_<n>: the expression the player saved in profile catexpr<n> (17-198)
			std::array<std::pair<std::string, std::string>, I::CATEGORY_SLOTS> out;
			for (size_t i = 0; i < out.size(); ++i) out[i] = {"catselect_" + std::to_string(i + 1), "=" + std::to_string(i + 1)};
			return out;
		}();
		for (const auto& n: slots) doors.doors.push_back({"action", n.first.c_str(), "catslot", {n.second.c_str()}});
		return doors;
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		if (name == "selection") {
			PruneSplit();
			splitter.Selected(M::Selection());
		} else if (name == "lost" || name == "taken") {
			constexpr int NEW_TEAM = 3;   // UnitTaken: unit, def, oldTeam, newTeam
			if (name == "lost" || !U::CanSelectTeam(static_cast<int>(ArgNumber(NEW_TEAM)))) {
				const int unit = static_cast<int>(ArgNumber(0));
				splitter.Prune([unit](int id) { return id != unit; });
			}
		} else if (name == "split") return Split(ArgString(0));
		else if (name == "parts") return Parts();
		else if (name == "all") return All(ArgString(0), ArgNil(1) ? U::Keys().shift : ArgBool(1), ArgBool(2));
		else if (name == "pick") return PickKey(ArgString(0), ArgString(1) == "view");
		else if (name == "nextextractor") return NextExtractorKey();
		else if (name == "catexpr") return CatSelect(ArgString(0));
		else if (name == "catslot") return CatSelect(ProfileString(("catexpr" + ArgString(0)).c_str()));
		else if (name == "commander") {
			Choose();
			return Number(chosen);
		} else if (name == "chosen") return Number(Chosen());
		else if (name == "order" || name == "give") {
			const bool taken = name == "give" ? Order() : Hidden(Chosen()) && M::Selection().empty() && Order();
			lua_pushboolean(L, taken);
			return 1;
		}
		return 0;
	}

private:
	static std::optional<I::Mode> ModeOf(const std::string& name) {
		for (size_t i = 0; i < I::MODES.size(); ++i) if (name == I::MODES[i]) return static_cast<I::Mode>(i);
		return std::nullopt;
	}
	static std::optional<I::Category> CategoryOf(const std::string& name) {
		if (name == "role") return I::Category::Role;
		if (name == "tier") return I::Category::Tier;
		if (name == "engineers") return I::Category::Engineers;
		return name == "type" ? std::optional<I::Category>(I::Category::Type) : std::nullopt;
	}
	std::optional<I::Kind> KindOf(int unit) const {
		const auto* d = U::Of(L, unit);
		return d == nullptr ? std::nullopt : std::optional<I::Kind>(I::KindOf(*d, {Input::CanAssist(d->id)}));
	}
	I::Members Seen(const I::Units& units) const {
		I::Members out;
		for (const int u: units) {
			const auto at = HudSites::Place(L, u).value_or(U::Spot{});
			if (const auto kind = KindOf(u)) out.push_back({u, at.x, at.z, *kind});
		}
		return out;
	}
	int PushUnits(const I::Units& list) const {
		lua_createtable(L, static_cast<int>(list.size()), 0);
		int i = 0;
		for (const int u: list) {
			lua_pushnumber(L, u);
			lua_rawseti(L, -2, ++i);       // DESIGN: the table under the value
		}
		return 1;
	}
	int Number(int unit) const {
		if (unit < 0) return 0;
		lua_pushnumber(L, unit);
		return 1;
	}

	void PruneSplit() {
		splitter.Prune([](int u) { return U::Selectable(u) && U::CanSelectTeam(U::TeamOf(u)); });
	}
	int Split(const std::string& name) {
		PruneSplit();
		const auto mode = ModeOf(name);
		const auto selection = Seen(M::Selection());
		if (!mode || selection.empty()) return 0;
		I::Arg arg;
		if (*mode == I::Mode::Groups) arg.n = std::clamp(std::atoi(ArgString(1).c_str()), 1, 16);   // PARITY:keyactions.lua:484-501
		if (*mode == I::Mode::Mouse || *mode == I::Mode::Perpendicular || *mode == I::Mode::Grid || *mode == I::Mode::Groups || *mode == I::Mode::Next) {   // the pointer, and its side of the group's centre
			float cx = 0.0f, cz = 0.0f;
			for (const auto& m: selection) {
				cx += m.x;
				cz += m.z;
			}
			cx /= static_cast<float>(selection.size());
			cz /= static_cast<float>(selection.size());
			arg.x = cx;                    // DESIGN: no ground under the pointer: from the middle
			arg.z = cz;
			const auto pointer = Input::Mouse();
			if (const auto hit = Input::TraceAt(pointer.x, pointer.y); hit.kind != Input::Hit::None) {
				arg.x = hit.at.x;
				arg.z = hit.at.z;
				arg.dx = hit.at.x - cx;
				arg.dz = hit.at.z - cz;
			}
		}
		const auto part = splitter.Press(*mode, selection, arg);
		if (!part) {
			Call("WG.sound.UI", {std::string("denied")});
			return 0;
		}
		U::Select(L, *part);
		return PushUnits(*part);
	}
	int Parts() {                          // checks: (mode, unit...) the parts of those units, or of the selection
		const auto mode = ModeOf(ArgString(0));
		if (!mode) return 0;
		I::Units units;
		for (int i = 1; !ArgNil(i); ++i) units.push_back(static_cast<int>(ArgNumber(i)));
		const auto parts = I::PartsOf(*mode, Seen(units.empty() ? M::Selection() : units));
		lua_createtable(L, static_cast<int>(parts.size()), 0);
		int i = 0;
		for (const auto& p: parts) {
			PushUnits(p);
			lua_rawseti(L, -2, ++i);       // DESIGN: the table under the list
		}
		return 1;
	}
	// leaf 17-182: a same-type match also needs the same installed enhancements (the three slots Abilities publishes)
	static bool SameInstalled(int ref, int unit) {
		static constexpr const char* SLOTS[] = {"cmd_slot_left", "cmd_slot_right", "cmd_slot_back"};   // DESIGN: Abilities' slot rules params
		if (ref < 0) return true;
		for (const char* slot: SLOTS) if (U::Rule(ref, slot).value_or(0.0f) != U::Rule(unit, slot).value_or(0.0f)) return false;
		return true;
	}
	int All(const std::string& name, bool append, bool zoom = false) {
		const auto category = CategoryOf(name);
		if (!category) return 0;
		const auto pointer = Input::Mouse();
		const auto under = Input::TraceAt(pointer.x, pointer.y);
		const auto selection = M::Selection();
		int ref = selection.empty() ? -1 : selection.front();
		if (under.kind == Input::Hit::Unit && U::TeamOf(under.id) == M::MyTeam()) ref = under.id;
		const auto kind = ref < 0 ? std::nullopt : KindOf(ref);
		I::Units out;
		if (*category != I::Category::Engineers && !kind) return PushUnits(out);
		for (const int u: U::OfTeam(M::MyTeam())) if (const auto k = KindOf(u); k && I::Matches(*category, kind ? &*kind : nullptr, *k) && (*category != I::Category::Type || SameInstalled(ref, u))) out.push_back(u);
		U::Select(L, out, append);
		if (zoom && !out.empty()) {            // leaf 17-186: explicit zoom to the selection, independent of group taps
			std::vector<HudKit::Value> args;
			for (const int u: out) args.emplace_back(static_cast<float>(u));
			Call("WG.hudSelect.JumpTo", args);
		}
		return PushUnits(out);
	}

	I::PickFacts FactsOf(int unit, const Core::HudKit::Def& d) const {
		I::PickFacts f = I::DefinitionPicks(d, {Input::CanAssist(d.id)});
		// A stationary factory's ordinary orders are rally orders. Check the production queue for idle selection.
		f.idle = d.factory ? U::FactoryOrders(L, unit, 1).empty() : U::Orders(L, unit, 1).empty();
		f.working = U::Building(L, unit).has_value();
		f.upgrading = M::Float(U::Param(L, unit, "eco_upgrade_state"), 0.0f) == 2.0f;   // DESIGN: eco_upgrade's running state
		const auto flows = U::Resources(L, unit);
		f.spending = flows && (flows->metalUsed > 0.0f || flows->energyUsed > 0.0f);
		return f;
	}
	int PickKey(const std::string& name, bool inView) {
		size_t at = 0;
		while (at < I::PICKS.size() && name != I::PICKS[at]) ++at;
		if (at == I::PICKS.size()) return 0;
		I::Units out;
		for (const int u: U::OfTeam(M::MyTeam())) {
			const auto* d = U::Of(L, u);
			if (d == nullptr || (inView && !U::OnScreen(L, u))) continue;
			if (I::Picked(static_cast<I::Pick>(at), FactsOf(u, *d))) out.push_back(u);
		}
		U::Select(L, out, U::Keys().shift);
		return PushUnits(out);
	}
	// ports 17-181, 17-198: select own units matching a category expression ("AIR MOBILE +idle -TRANSPORTATION")
	int CatSelect(const std::string& text) {
		const auto expr = I::ParseCatExpr(text);
		I::Units out;
		if (expr.valid) for (const int u: U::OfTeam(M::MyTeam())) {
			const auto* d = U::Of(L, u);
			if (d == nullptr || !U::Selectable(u) || (expr.inView && !U::OnScreen(L, u))) continue;
			if (I::Matches(expr, FactsOf(u, *d))) out.push_back(u);
		}
		if (!out.empty() && expr.nearest) {
			const auto at = PointerGround();
			if (!at) return PushUnits({});
			I::Members candidates;
			for (const int u: out) if (const auto pos = HudSites::Place(L, u)) candidates.push_back({u, pos->x, pos->z, {}});
			out = I::NearestCategory(candidates, at->x, at->z);
		}
		if (!out.empty()) {
			U::Select(L, out, expr.add || U::Keys().shift);
			if (expr.zoom) {
				std::vector<HudKit::Value> args;
				for (const int u: out) args.emplace_back(static_cast<float>(u));
				Call("WG.hudSelect.JumpTo", args);
			}
		}
		return PushUnits(out);
	}
	std::optional<U::Spot> PointerGround() const {
		// Ground takes native top-left coordinates. Input::Mouse is bottom-left.
		const auto pointer = U::Mouse();
		auto ground = U::Ground(static_cast<int>(pointer.x), static_cast<int>(pointer.y));
		if (!ground) {
			const auto view = HudKit::ViewSize();
			ground = U::Ground(static_cast<int>(view.width / 2), static_cast<int>(view.height / 2));
		}
		return ground;
	}
	int NextExtractorKey() {
		const auto ground = PointerGround();
		if (!ground) return 0;
		std::vector<std::pair<I::Member, I::PickFacts>> units;
		for (const int u: U::OfTeam(M::MyTeam())) {
			const auto* d = U::Of(L, u);
			if (d == nullptr || !d->Extractor() || !U::Selectable(u)) continue;
			const auto facts = FactsOf(u, *d);
			const auto at = HudSites::Place(L, u).value_or(U::Spot{});
			units.push_back({{u, at.x, at.z, facts.kind}, facts});
		}
		const auto next = I::NextExtractor(units, ground->x, ground->z);
		if (!next) return 0;
		U::Select(L, {*next});
		return Number(*next);
	}

	// REQ CMD-001 v5 R3: the command unit is chosen by this command also while it is hidden
	void Choose() {
		for (const int u: U::OfTeam(M::MyTeam())) {
			const auto* d = U::Of(L, u);
			if (d == nullptr || !d->CommandUnit()) continue;
			chosen = u;
			U::Select(L, {u});             // has no effect while the unit carries the no-select flag
			return;
		}
	}
	int Chosen() const { return chosen >= 0 && U::Valid(chosen) ? chosen : -1; }
	static bool Hidden(int unit) { return unit >= 0 && U::Rule(unit, "cmd_arriving") == 1.0f; }
	bool Order() {                         // arguments: the order, its params, its coded options last
		const int unit = Chosen();
		if (unit < 0 || ArgNil(0)) return false;
		const int count = lua_gettop(L) - FIRST;                       // the params and the options
		const auto params = Input::Params(L, FIRST + 1, std::max(0, count - 1));
		const int id = static_cast<int>(ArgNumber(0)), options = static_cast<int>(ArgNumber(count));
		if (!Hidden(unit)) {
			Input::Give(L, {unit}, id, params, static_cast<unsigned char>(options));
			return true;
		}
		std::string list;
		for (const float p: params) list += (list.empty() ? "" : ",") + HudKit::Number(p, "%.3f");
		RulesMsg("cmdorder:" + std::to_string(unit) + ":" + std::to_string(id) + ":" + list + ":" + std::to_string(options));
		return true;
	}

	I::Splitter splitter;
	int chosen = -1;                       // the command unit picked by the command
};

} // namespace

KT1_REGISTER_SYSTEM(InputSelect, 8300, InputSelect)

} // namespace KT1
