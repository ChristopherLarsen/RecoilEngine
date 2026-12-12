/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Split commands, category selection and the command unit's select and order path (code/LuaUI/Widgets/hud_split.lua,
// ui_select_command_unit.lua).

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
			{"action", "split_next", "split", {"=next"}},
			{"action", "split_long", "split", {"=long"}},
			{"action", "split_short", "split", {"=short"}},
			{"action", "split_tier", "split", {"=tier"}},
			{"action", "split_layer", "split", {"=layer"}},
			{"action", "split_two", "split", {"=two"}},
			{"action", "split_four", "split", {"=four"}},
			{"action", "selall_role", "all", {"=role"}},
			{"action", "selall_tier", "all", {"=tier"}},
			{"action", "selall_engineers", "all", {"=engineers"}},
			{"action", "selall_type", "all", {"=type"}},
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
		return doors;
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		if (name == "selection") splitter.Selected(M::Selection());
		else if (name == "split") return Split(ArgString(0));
		else if (name == "parts") return Parts();
		else if (name == "all") return All(ArgString(0), ArgNil(1) ? U::Keys().shift : ArgBool(1));
		else if (name == "pick") return PickKey(ArgString(0), ArgString(1) == "view");
		else if (name == "nextextractor") return NextExtractorKey();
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

	int Split(const std::string& name) {
		const auto mode = ModeOf(name);
		const auto selection = Seen(M::Selection());
		if (!mode || selection.empty()) return 0;
		const auto part = splitter.Press(*mode, selection);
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
	int All(const std::string& name, bool append) {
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
		return PushUnits(out);
	}

	I::PickFacts FactsOf(int unit, const Core::HudKit::Def& d) const {
		I::PickFacts f;
		f.kind = I::KindOf(d, {Input::CanAssist(d.id)});
		f.factory = d.factory;
		f.command = d.CommandUnit();
		f.transport = d.transportCapacity > 0;
		f.sonar = d.sonar > 0;
		f.radar = d.radar > 0;
		f.extractor = d.extracts > 0.0f;
		f.code = d.Param("eco_code");
		f.idle = U::Orders(L, unit, 1).empty();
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
	int NextExtractorKey() {
		const auto pointer = Input::Mouse();
		const auto ground = U::Ground(pointer.x, pointer.y);
		std::vector<std::pair<I::Member, I::PickFacts>> units;
		for (const int u: U::OfTeam(M::MyTeam())) {
			const auto* d = U::Of(L, u);
			if (d == nullptr || d->extracts <= 0.0f) continue;
			const auto facts = FactsOf(u, *d);
			const auto at = HudSites::Place(L, u).value_or(U::Spot{});
			units.push_back({{u, at.x, at.z, facts.kind}, facts});
		}
		const auto next = I::NextExtractor(units, ground ? ground->x : 0.0f, ground ? ground->z : 0.0f);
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
