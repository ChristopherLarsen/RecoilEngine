/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudSpawn, the cheat spawn menu (ports 27-011 and 27-017). A popup lists the cheat switch and the unit
// definitions a page at a time; picking a unit enters spawn mode, where each left click on the ground gives that unit there
// (the engine's /give with a position, a cheat command) and a right click ends it. The cheat switch only turns cheats on when
// the match allows them (the same test MatchGuard clears them by). Drawn flat, no document element.
//
// Replaces:   the original's cheat menu and click-to-place spawn (no widget)
// Switch:     mod option kt1_hudspawn. Unsynced
// Reads:      HudMatch::Cheating, HudUnits::Find/Count, HudScene::Ground, the match's cheats option
// Lua:        none; the DrawScreen and MousePress call-ins only
// Doors:      action kt1_spawnmenu toggles the menu; api hudSpawn.Open / hudSpawn.Close for the game menu

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/MatchGuard/Guard.h"
#include "Game/KT1/Core/HudBuild/DevMode.h"
#include "Game/KT1/Host/DrawView.h"
#include "Game/KT1/Host/HudDraw.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudScene.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/UI/HudTemplates/Saved.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <string>
#include <vector>

namespace KT1 {
namespace {

namespace M = HudMatch;
namespace G = Core::MatchGuard;
namespace U = HudUnits;
using Core::DevMode::SpawnFilter;

constexpr char NAME[] = "HudSpawn";
constexpr float ROW = 22.0f, WIDTH = 260.0f, LEFT = 40.0f, TOP_GAP = 90.0f, TEXT = 14.0f, PAD = 8.0f;   // DESIGN: popup layout, pixels
constexpr size_t PAGE = 12;                                                                              // DESIGN: unit rows a page
constexpr float TEST_START_S = 2.0f, TEST_GIVE_WAIT_S = 10.0f / 3.0f;                                                      // DESIGN: self-test seconds: open, then the most to wait for the unit
constexpr int LEFT_BUTTON = 1, RIGHT_BUTTON = 3;                                                         // DESIGN: the call-in's button numbers

class HudSpawn final: public HudKit::Panel {
public:
	HudSpawn(): Panel(PanelInfo(NAME, "lua/ui/game/cheats.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-27, {   // DESIGN: above the start marks
			{"callin", "DrawScreen", "screen"}, {"callin", "MousePress", "press"},
			{"action", "kt1_spawnmenu", "toggle"}, {"api", "hudSpawn.Open", "open"}, {"api", "hudSpawn.Close", "close"},
		}};
	}
	void Update(float) override {
		if (!M::Cheating()) unit.clear();
		if (M::ModOption("kt1_hudspawn_test") == "1") Test();
	}
	int Event(const std::string& name) override {
		if (name == "screen") Screen();
		else if (name == "toggle") Show(!menu && unit.empty());
		else if (name == "open") Show(true);
		else if (name == "close") Show(false);
		else if (name == "press") {
			lua_pushboolean(L, Press(ArgNumber(0), ArgNumber(1), static_cast<int>(ArgNumber(2))));
			return 1;
		}
		return 0;
	}

private:
	enum Row { SWITCH, ARMY, TYPE, FACTION, TIER, PREVIOUS, NEXT, FIRST_UNIT };   // the rows above the unit names

	static bool Allowed() {   // the test MatchGuard clears cheats by
		const float value = M::Float(M::GameParam("mch_cheats"), -1.0f);   // DESIGN: -1, no value
		const std::string param = value < 0 ? "" : (value == 1.0f ? "1" : "0");
		return G::CheatsAllowed(param, MatchFacts::Given("cheats").value_or(""));
	}
	void Show(bool on) {
		if (M::Replay()) on = false;
		menu = on;
		unit.clear();
		if (on) {
			if (team < 0) team = M::MyTeam();
			Load();
		}
		if (on) LOG("[HUDSPAWN] menu open rows=%zu", M::Cheating() ? Rows() : size_t(1));
		else LOG("[HUDSPAWN] menu close");
	}
	void Load() {
		names.clear();
		layouts.clear();
		if (filter.type == SpawnFilter::Templates) {
			layouts = SavedStructureTemplates();
			std::erase_if(layouts, [](const auto& t) {
				return !Core::DevMode::Spawnable(t, [](const std::string& name) { return U::Named(name); });
			});
			for (const auto& t: layouts) {
				const auto label = Core::HudTemplates::CleanName(t.name).value_or("Template");
				names.push_back(label + " (" + std::to_string(t.parts.size()) + ")");
			}
			page = std::min(page, Pages() - 1);
			return;
		}
		if (filter.type == SpawnFilter::Props) {
			const DrawView view;
			for (int id = 1; id <= view.FeatureDefCount(); ++id) {
				FeatureDefView def;
				if (view.FeatureDefInfo(id, def) && SpawnFilter::Placeable(def.name) && U::Named(std::string(def.name)) == nullptr)
					names.emplace_back(def.name);
			}
		} else for (int id = 1; id <= U::Count(); ++id)
			if (const auto* def = U::Find(id); def != nullptr && SpawnFilter::Placeable(def->name) && filter.Matches(*def)) names.push_back(def->name);
		std::sort(names.begin(), names.end());
		names.erase(std::unique(names.begin(), names.end()), names.end());
		page = std::min(page, Pages() - 1);
	}
	size_t Pages() const { return std::max<size_t>(1, (names.size() + PAGE - 1) / PAGE); }
	size_t Rows() const { return FIRST_UNIT + (M::Cheating() ? std::min(PAGE, names.size() - std::min(names.size(), page * PAGE)) : 0); }
	HudDraw::Box RowBox(size_t i) const {   // GL pixels, row 0 under the title
		const auto view = HudKit::ViewSize();
		const float top = view.height - TOP_GAP - ROW * static_cast<float>(i + 1);
		return {LEFT, top - ROW, LEFT + WIDTH, top};
	}
	std::string RowText(size_t i) const {
		if (i == SWITCH) return !Allowed() ? "Cheats: not allowed in this match" : (M::Cheating() ? "Cheats: on (click: off)" : "Cheats: off (click: on)");
		if (i == ARMY) {
			const auto army = M::Army(team);
			return "Army " + std::to_string(team) + (army ? "  " + army->name : "");
		}
		if (i == TYPE) return std::string("Type  ") + SpawnFilter::KINDS[filter.type];
		if (i == FACTION || i == TIER) {
			if (!filter.UsesFilters()) return i == TIER ? "Tech  -" : "Faction  -";
			if (i == TIER) return filter.tier ? "Tech  T" + std::to_string(filter.tier) : "Tech  All";
			return filter.faction ? "Faction  " + std::string(Core::DevMode::TagOf(SpawnFilter::FACTIONS[filter.faction]).text) : "Faction  All";
		}
		if (i == PREVIOUS) return names.empty() ? "No matches" : "< Previous page";
		if (i == NEXT) return "Next page > (" + std::to_string(page + 1) + "/" + std::to_string(Pages()) + ")";
		return names[page * PAGE + (i - FIRST_UNIT)];
	}
	void Screen() {
		if (hidden) return;
		const auto view = HudKit::ViewSize();
		if (!unit.empty()) {
			HudDraw::Text("Spawning " + unit + " for army " + std::to_string(team) + ": left click places it, right click ends", LEFT, view.height - TOP_GAP + ROW, TEXT, {1.0f, 0.9f, 0.4f, 1.0f});
			HudDraw::End();
		}
		if (!menu) return;
		const size_t rows = M::Cheating() ? Rows() : 1;
		HudDraw::Rect({0.0f, 0.0f, 0.0f, 0.75f}, {LEFT - PAD, RowBox(rows - 1).y0 - PAD, LEFT + WIDTH + PAD, view.height - TOP_GAP + PAD});
		for (size_t i = 0; i < rows; ++i) {
			const auto box = RowBox(i);
			HudDraw::Text(RowText(i), box.x0 + PAD, box.y0 + (ROW - TEXT) * 0.5f, TEXT, {1.0f, 1.0f, 1.0f, 1.0f});
		}
		HudDraw::End();
	}
	bool Press(float x, float y, int button) {
		const auto view = HudKit::ViewSize();
		if ((!unit.empty() || menu) && button == RIGHT_BUTTON) {
			Show(false);
			LOG("[HUDSPAWN] spawn ended");
			return true;
		}
		if (menu && button == LEFT_BUTTON) {
			const size_t rows = M::Cheating() ? Rows() : 1;
			for (size_t i = 0; i < rows; ++i) {
				const auto box = RowBox(i);
				if (x < box.x0 || x > box.x1 || y < box.y0 || y > box.y1) continue;
				Pick(i);
				return true;
			}
		}
		if (!unit.empty() && button == LEFT_BUTTON && M::Cheating()) {
			const auto at = HudScene::Ground(x, view.height - 1.0f - y);   // the point as from the view's top left
			if (!at) return true;
			Place(*at);
			return true;
		}
		return false;
	}
	void Place(const HudScene::Spot& at) {
		if (!M::Cheating() || M::Replay() || !Allowed() || team < 0) return;
		if (filter.type == SpawnFilter::Templates) {
			if (pick >= layouts.size()) return;
			const auto& layout = layouts[pick];
			const auto& first = layout.parts.front();
			const auto* d = U::Named(first.name);
			if (!d) return;
			const auto origin = HudSites::Snap(d->id, at.x, at.z, first.facing);
			const auto map = Input::MapSize();
			const auto commands = Core::DevMode::SpawnLayout(layout, team, static_cast<int>(origin.x), static_cast<int>(origin.z),
				static_cast<int>(map.x), static_cast<int>(map.z));
			if (commands.empty()) return Call("Spring.Echo", {std::string("[HUD] Template crosses the map edge")});
			for (const auto& cmd: commands) RunCommand(cmd);
			return;
		}
		const std::string where = std::to_string(static_cast<int>(at.x)) + "," + std::to_string(static_cast<int>(at.y)) + "," + std::to_string(static_cast<int>(at.z));
		LOG("[HUDSPAWN] place %s @%s", unit.c_str(), where.c_str());
		RunCommand("give " + unit + " " + std::to_string(team) + " @" + where);
	}
	int Count(int def) const {   // my units of this kind
		int n = 0;
		for (const int id: U::OfTeam(M::MyTeam())) if (U::Seen(id).def == def) ++n;
		return n;
	}
	void Fail(const char* why) { LOG("[HUDSPAWN] test failed: %s", why); step = 99; }
	void Test() {   // self-test, mod option kt1_hudspawn_test=1: open, pick, place, find the unit, end
		const int frame = M::Frame();
		if (step == 0 && frame >= Core::Rate::Steps(TEST_START_S)) {
			Show(true);
			if (!M::Cheating() || names.empty()) return Fail("cheats off or no units");
			Pick(FIRST_UNIT);
			const auto* def = U::Named(unit);
			if (def == nullptr) return Fail("unit unknown");
			before = Count(def->id);
			const auto at = HudScene::Ground(static_cast<int>(HudKit::ViewSize().width * 0.5f), static_cast<int>(HudKit::ViewSize().height * 0.5f));
			if (!at) return Fail("no ground point");
			Place(*at);
			placed = frame;
			step = 1;
		} else if (step == 1) {
			const auto* def = U::Named(unit);
			if (def != nullptr && Count(def->id) > before) {
				LOG("[HUDSPAWN] unit exists");
				unit.clear();
				LOG("[HUDSPAWN] spawn ended");
				LOG("[HUDSPAWN] test ok");
				step = 2;
			} else if (frame - placed > Core::Rate::Steps(TEST_GIVE_WAIT_S)) Fail("unit did not appear");
		}
	}
	void Pick(size_t i) {
		if (i == SWITCH) {
			if (Allowed()) RunCommand(M::Cheating() ? "cheat 0" : "cheat 1");
			if (M::Cheating()) unit.clear();
		} else if (i == ARMY) {
			std::vector<int> armies;
			for (const auto& army: M::Armies()) if (!army.gaia) armies.push_back(army.team);
			team = SpawnFilter::NextArmy(armies, team);
		} else if (i == TYPE || i == FACTION || i == TIER) {
			if (i == TYPE) filter.type = (filter.type + 1) % SpawnFilter::KINDS.size();
			else if (!filter.UsesFilters()) return;
			else if (i == FACTION) filter.faction = (filter.faction + 1) % SpawnFilter::FACTIONS.size();
			else filter.tier = (filter.tier + 1) % 5;   // all, then T1 through T4
			page = 0;
			Load();
		} else if (i == PREVIOUS) page = (page + Pages() - 1) % Pages();
		else if (i == NEXT) page = (page + 1) % Pages();
		else {
			LOG("[HUDSPAWN] pick %s", names[page * PAGE + (i - FIRST_UNIT)].c_str());
			pick = page * PAGE + (i - FIRST_UNIT);
			unit = names[pick];
			menu = false;   // spawn mode: the menu steps aside
		}
	}

	SpawnFilter filter;
	int team = -1;
	std::vector<std::string> names;
	Core::HudTemplates::List layouts;
	size_t pick = 0;
	std::string unit;       // empty: not spawning
	size_t page = 0;
	bool menu = false;
	int step = 0, before = 0, placed = 0;   // the self-test
};

} // namespace

KT1_REGISTER_SYSTEM(HudSpawn, 8113, HudSpawn)

} // namespace KT1
