/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U07: the grouped build keys and their cycle preview (hud_buildkeys.lua; UI-GAP-013 v2, UI-SPEC INT-61). The group tables and the
// key actions are the game side's (hud_native_data.lua, buildkeys).

#include "Game/KT1/Core/HudBuildKeys/Groups.h"
#include "Game/KT1/Core/HudKit/Format.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"

#include "lib/lua/include/LuaInclude.h"

#include <set>

namespace KT1 {
namespace {

namespace B = Core::HudBuildKeys;
namespace M = HudMatch;
namespace U = HudUnits;

constexpr int BATCH = 5;                  // DESIGN: the factory batch with Shift
constexpr const char* PREVIEW = "cyclepv";
constexpr const char* TEMPLATE_GROUP = "template";   // leaf 17-082: the group id in build_groups.toml

class HudBuildKeys final: public HudKit::Panel {
public:
	HudBuildKeys(): Panel(PanelInfo("HudBuildKeys", "LuaUI/Widgets/hud_buildkeys.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-43, {   // DESIGN: the widget's layer
			{"lua", "buildkeys", ""},
			{"take", "buildkeytables"},
			{"api", "hudBuildKeys.Press", "press"},
			{"api", "hudBuildKeys.PreviewShown", "shown"},
		}};
	}
	void Update(float) override {
		if (!cycle.running || !cycle.Expired(HudKit::Now(), Reset())) return;   // R4: the preview goes with the cycle
		cycle.running = false;
		Commit();                                          // UI-T12: the factory order is queued once the cycle settles
		HudKit::Class(PREVIEW, "hidden", true);
	}
	int Event(const std::string& name) override {
		if (name == "groups") table = {};
		else if (name == "group") table.groups.push_back({ArgString(0), ArgString(1), Words(ArgString(2)), Words(ArgString(3))});   // DESIGN: argument places
		else if (name == "wired") table.wired[ArgString(0)] = {ArgString(1), ArgString(2), static_cast<int>(ArgNumber(3, B::UNLISTED))};   // DESIGN: argument places
		else if (name == "press") {
			const int def = Press(ArgString(0), ArgBool(1), ArgBool(2));   // DESIGN: argument places
			if (def != 0) lua_pushinteger(L, def); else lua_pushnil(L);
			return 1;
		} else if (name == "shown") {
			const auto* e = HudKit::El(PREVIEW);
			lua_pushboolean(L, cycle.running && e != nullptr && !e->IsClassSet("hidden"));
			return 1;
		} else if (name == "groupof") {
			const auto* d = U::Find(static_cast<int>(ArgNumber(0)));
			const auto id = d != nullptr ? table.GroupOf(KindOf(*d)) : std::string();
			if (!id.empty()) lua_pushstring(L, id.c_str()); else lua_pushnil(L);
			return 1;
		} else if (name == "candidates") {                 // group, units: the path, the items
			std::vector<int> sel;
			for (int i = 1; !ArgNil(i); ++i) sel.push_back(static_cast<int>(ArgNumber(i)));
			const auto* g = table.Find(ArgString(0));
			if (g == nullptr) return 0;
			const auto c = Candidates(*g, sel);
			if (c.producers.empty()) lua_pushnil(L); else lua_pushstring(L, c.builder ? "builder" : "factory");
			lua_newtable(L);
			for (size_t i = 0; i < c.items.size(); ++i) {
				lua_pushinteger(L, c.items[i].id);
				lua_rawseti(L, -2, static_cast<int>(i) + 1);   // DESIGN: the table under the item
			}
			return 2;                                      // DESIGN: results
		}
		return 0;
	}

private:
	float Reset() const { return B::ResetSeconds(ProfileNumber("hotbuildreset", B::RESET_MS)); }

	struct Found { bool builder = false; std::vector<int> producers; std::vector<B::Item> items; };

	static std::vector<std::string> Words(const std::string& text) {
		std::vector<std::string> out;
		std::string word;
		for (const char c: text + " ") {
			if (c != ' ') { word += c; continue; }
			if (!word.empty()) out.push_back(word);
			word.clear();
		}
		return out;
	}
	static B::Kind KindOf(const U::Def& d) {
		return {d.name, HudData::UnitName(d.name, d.title), d.Param("eco_code"), (!d.canMove && !d.canFly) || d.Placed()};
	}
	// R1 and R5: the path and the candidates
	Found Candidates(const B::Group& g, const std::vector<int>& sel) {
		std::vector<int> builders, factories;
		for (const int u: sel) {
			const auto* d = U::Of(L, u);
			if (d == nullptr || U::ProductionLocked(u)) continue;
			if (d->ProductionFactory()) factories.push_back(u);
			else if (d->builder && !d->factory && (d->canMove || d->canFly)) builders.push_back(u);
		}
		Found out;
		out.builder = !builders.empty();
		out.producers = out.builder ? builders : factories;
		std::set<int> can;
		for (const int u: out.producers) {
			// Use the actual commands, including runtime additions and restrictions.
			for (const auto& b: U::Buttons(u)) if (b.id < 0 && !b.disabled) can.insert(-b.id);
		}
		for (const int id: can) {
			const auto* d = U::Find(id);
			if (d == nullptr) continue;
			if (auto item = table.Place(g, out.builder, id, KindOf(*d))) out.items.push_back(std::move(*item));
		}
		B::Table::Sort(out.items);
		return out;
	}
	int Press(const std::string& group, bool back, bool shift) {
		if (group == TEMPLATE_GROUP) {                     // leaf 17-082: the template group cycles saved templates
			Commit();
			cycle.running = false;
			HudKit::Class(PREVIEW, "hidden", true);
			Call("WG.hudTemplates.Cycle", {back});
			return 0;
		}
		const auto* g = table.Find(group);
		if (g == nullptr) return 0;
		const auto sel = M::Selection();
		const auto c = Candidates(*g, sel);
		if (c.items.empty()) {                             // R8
			Call("WG.sound.UI", {std::string("denied")});
			return 0;
		}
		const auto [at, continued] = cycle.Press(group, sel, c.items, back, HudKit::Now(), Reset());
		if (!continued || c.builder) Commit();
		const int id = c.items[at].id;
		if (c.builder) {
			for (const auto& b: U::ActiveButtons()) if (b.id == -id && !b.disabled) { U::Arm(b.index); break; }
		} else {
			pending = Pending{c.producers, id, shift ? BATCH : 1};
			if (B::QueuesAtOnce(c.items.size())) Commit();
		}
		std::string rml = "<span class=\"cpv-key\">" + Core::HudKit::Esc(g->label) + "</span>";
		for (size_t i = 0; i < c.items.size(); ++i) {
			rml += std::string("<span class=\"cpv") + (static_cast<int>(i) == at ? " cur" : "") + "\">" + Core::HudKit::Esc(c.items[i].title) + "</span>";
		}
		HudKit::Text(PREVIEW, rml);
		HudKit::Class(PREVIEW, "hidden", hidden || ProfileIs("hotbuildpreview", false));
		return id;
	}

	struct Pending { std::vector<int> producers; int id = 0; int n = 0; };
	void Commit() {
		if (pending.n <= 0) return;
		// Recheck ownership and availability after the delay, per factory.
		std::erase_if(pending.producers, [&](int u) {
			for (const auto& b: U::Buttons(u)) if (b.id == -pending.id && !b.disabled) return false;
			return true;
		});
		if (!pending.producers.empty())
			U::QueueProducts(L, pending.producers, std::vector<int>(pending.n, pending.id));
		pending = Pending{};
	}
	Pending pending;
	B::Table table;
	B::Cycle cycle;
};

} // namespace

KT1_REGISTER_SYSTEM(HudBuildKeys, 8015, HudBuildKeys)

} // namespace KT1
