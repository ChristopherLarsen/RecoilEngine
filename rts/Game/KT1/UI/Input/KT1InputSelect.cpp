/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Split commands, category selection and the command unit's select and order path (code/LuaUI/Widgets/hud_split.lua,
// ui_select_command_unit.lua).

#include "Game/KT1/Core/Input/Split.h"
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
		return {-49, {   // DESIGN: the widget's layer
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
			{"api", "hudSplit.Category", "all"},
		}};
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		if (name == "selection") splitter.Selected(M::Selection());
		else if (name == "split") return Split(ArgString(0));
		else if (name == "parts") return Parts();
		else if (name == "all") return All(ArgString(0), ArgNil(1) ? U::Keys().shift : ArgBool(1));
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
		for (const int u: U::OfTeam(M::MyTeam())) if (const auto k = KindOf(u); k && I::Matches(*category, kind ? &*kind : nullptr, *k)) out.push_back(u);
		U::Select(L, out, append);
		return PushUnits(out);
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
