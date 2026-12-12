/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The cheats panel of the game menu: make any unit for any army, filtered by faction and tech level; no damage; destroy an army.
// A unit appears at the ground in the middle of the view.

#include "GameCheats.h"

#include "FrontScreens.h"

#include "Game/KT1/Core/HudBuild/DevMode.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"

#include <algorithm>

namespace KT1::Front {
namespace {

namespace M = HudMatch;
namespace U = HudUnits;
namespace D = Core::DevMode;

constexpr char FACTIONS[] = {'a', 'x', 'y', 'z'};
constexpr int TIERS = 4;   // DESIGN (2026-12-11): the tech filter's steps

struct Picks {             // kept while the match runs
	int team = -1;
	char faction = 0;      // 0: all
	int tier = 0;          // 0: all
} picks;

int TierOf(const Core::HudKit::Def& def) {
	for (const char* key: {"eco_tier", "tier", "techlevel"}) {
		if (const auto n = def.Number(key)) return static_cast<int>(*n);
	}
	return 0;
}
std::string Chip(const std::string& id, const std::string& label, bool on) {
	return std::string("<span class=\"fe-item") + (on ? " current" : "") + "\" style=\"display: inline-block; width: auto;\" id=\"" + id + "\">" + Esc(label) + "</span>";
}
void Again(Host& host) {
	host.Close();
	OpenCheats(host);
}
void Make(Host& host, const std::string& name) {
	const auto view = HudKit::ViewSize();
	const auto spot = U::Ground(static_cast<int>(view.width / 2.0f), static_cast<int>(view.height / 2.0f));   // DESIGN: the middle
	if (!spot) return;
	host.Ask("command", {Value("give 1 " + name + " " + std::to_string(picks.team) + " @" + std::to_string(static_cast<int>(spot->x)) + ","
		+ std::to_string(static_cast<int>(spot->y)) + "," + std::to_string(static_cast<int>(spot->z)))});
}

} // namespace

void OpenCheats(Host& host) {
	if (picks.team < 0) picks.team = M::MyTeam();
	Dialog d;
	d.title = T("cheats.title");
	d.wide = true;
	std::string t = "<div class=\"fe-note\">" + TE("cheats.help") + "</div><div>";
	for (const auto& army: M::Armies()) {
		if (army.gaia) continue;
		const auto id = "ch-team-" + std::to_string(army.team);
		t += Chip(id, army.name, army.team == picks.team);
		host.box.On(id, [&host, team = army.team] { picks.team = team; Again(host); });
	}
	t += "</div><div>" + Chip("ch-faction-0", T("cheats.all"), picks.faction == 0);
	host.box.On("ch-faction-0", [&host] { picks.faction = 0; Again(host); });
	for (const char f: FACTIONS) {
		const auto id = std::string("ch-faction-") + f;
		t += Chip(id, std::string(D::TagOf(f).text), picks.faction == f);
		host.box.On(id, [&host, f] { picks.faction = f; Again(host); });
	}
	t += "</div><div>";
	for (int tier = 0; tier <= TIERS; ++tier) {
		const auto id = "ch-tier-" + std::to_string(tier);
		t += Chip(id, tier == 0 ? T("cheats.all") : "T" + std::to_string(tier), picks.tier == tier);
		host.box.On(id, [&host, tier] { picks.tier = tier; Again(host); });
	}
	std::vector<const Core::HudKit::Def*> defs;
	for (int i = 1; i <= U::Count(); ++i) {
		const auto* def = U::Find(i);
		if (def == nullptr) continue;
		if (picks.faction != 0 && D::FactionOf(*def) != picks.faction) continue;
		if (picks.tier != 0 && TierOf(*def) != picks.tier) continue;
		defs.push_back(def);
	}
	std::sort(defs.begin(), defs.end(), [](const auto* a, const auto* b) { return a->title < b->title; });
	t += "</div><div class=\"fe-list\" style=\"height: 260dp;\">";
	for (const auto* def: defs) {
		const auto id = "ch-unit-" + std::to_string(def->id);
		t += "<div class=\"fe-item\" id=\"" + id + "\">" + Esc(def->title.empty() ? def->name : def->title + " (" + def->name + ")") + "</div>";
		host.box.On(id, [&host, name = def->name] { Make(host, name); });
	}
	d.html = t + "</div>";
	d.buttons.push_back({.label = T("cheats.no_damage"), .fn = [&host] { host.Ask("command", {Value("nodamage")}); }});
	// 27-013: the engine's destroy (death sequence) and remove (none) act on my selection; the engine refuses both unless cheats are on
	d.buttons.push_back({.label = T("cheats.kill_selected"), .fn = [&host] { host.Ask("command", {Value("destroy")}); }});
	d.buttons.push_back({.label = T("cheats.remove_selected"), .fn = [&host] { host.Ask("command", {Value("remove")}); }});
	d.buttons.push_back({.label = T("cheats.kill_army"), .fn = [&host] {
		host.Confirm(T("cheats.kill_army"), T("cheats.kill_army_text"), T("cheats.kill_army"), [&host] {
			host.Ask("command", {Value("killall " + std::to_string(picks.team))});
		});
	}});
	d.buttons.push_back({.label = T("game.close"), .primary = true, .cancel = true});
	host.Open(std::move(d));
}

} // namespace KT1::Front
