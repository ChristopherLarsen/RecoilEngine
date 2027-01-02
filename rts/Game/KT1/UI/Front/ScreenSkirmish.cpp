/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "ScreenSkirmish.h"

#include <algorithm>
#include "System/Log/ILog.h"

#include "Game/KT1/Core/MatchOptions/UnitPresets.h"
#include "ModelKeep.h"

namespace KT1::Front {

namespace F = Core::Front;

Skirmish::Skirmish(Host& h): host(h), th(h), list(h, "sk-maplist"), setup(h.data.Catalog(), F::SkirmishOptions(Facts::Development())) {}

void Skirmish::Enter() {
	LoadFilter();
	const auto& catalog = host.data.Catalog();
	if (!made) {
		auto last = setup.Restore(host.Recall("setup"));
		setup.cfg = last ? std::move(*last) : setup.Fresh(catalog.maps.front().name);
		made = true;
	}
	setup.cfg.map = catalog.MapName(setup.cfg.map);
	setup.Defaults(setup.cfg);
	setup.ResizeSlots();
	th.rerender = [this] { Render(); };
	th.Reset();
	selected = std::min(selected, setup.cfg.Count() - 1);
	Render();
}

bool Skirmish::Key(int key, bool shift) {
	if (th.Key(key, shift)) return true;
	if (key == Key::ENTER) {
		if (Invalid().empty()) Start();
		return true;
	}
	if (!th.focus.empty() && th.focus != "sk-maplist") return false;
	if (!Key::Up(key) && !Key::Down(key)) return false;
	StepMap(Key::Up(key) ? -1 : 1);
	return true;
}

void Skirmish::LoadFilter() {
	const auto& saved = host.Recall("mapFilter");
	if (!saved.IsTable()) return;
	filter.players = saved.At("players").Str(filter.players);
	filter.size = saved.At("size").Str(filter.size);
	filter.ai = saved.At("ai").Str(filter.ai);
	filter.kind = saved.At("kind").Str(filter.kind);
}
void Skirmish::SetFilter(const std::string& key, const std::string& value) {
	(key == "players" ? filter.players : key == "size" ? filter.size : key == "kind" ? filter.kind : filter.ai) = value;
	Value saved = Value::Table();
	saved.Set("players", filter.players);
	saved.Set("size", filter.size);
	saved.Set("ai", filter.ai);
	saved.Set("kind", filter.kind);
	host.Remember("mapFilter", saved);
	LOG("[SKIRM] kind=%s maps=%d", filter.kind.c_str(), static_cast<int>(Rows().size()));
	Render();
}

void Skirmish::SelectMap(const std::string& name) {
	if (setup.cfg.map == name) return;
	setup.SelectMap(name);
	palette = -1;
	selected = std::min(selected, setup.cfg.Count() - 1);
	Changed();
}
void Skirmish::StepMap(int by) {
	const auto rows = Rows();
	const int n = static_cast<int>(rows.size());
	host.Echo("map step " + std::to_string(by) + " from " + setup.cfg.map + " over " + std::to_string(n) + " maps");
	if (n == 0) return;
	int at = -1;
	for (int i = n - 1; i >= 0; --i) if (rows[i]->name == setup.cfg.map) at = i;
	const int to = at < 0 ? 0 : (at + by + n) % n;
	if (to != at) th.show = "sk-map" + std::to_string(to + 1);   // RenderMaps numbers the rows from 1
	SelectMap(std::string(rows[to]->name));
}
bool Skirmish::RandomMap() {
	const auto rows = F::RandomMaps(setup.cfg, host.data.Catalog(), filter, Facts::Installed);
	if (rows.empty()) {
		message = T("skirmish.no_random_map");
		Render();
		return false;
	}
	message.clear();
	SelectMap(rows[Facts::Pick(static_cast<int>(rows.size()))]->name);
	return true;
}
void Skirmish::Place(int position) {
	if (selected < 0 || selected >= setup.cfg.Count()) return;
	setup.Place(selected, position);
	Changed();
}

void Skirmish::Watch() {
	if (!setup.Watch(!setup.cfg.watch)) {
		message = T("skirmish.no_open_slot");
		return Render();
	}
	palette = -1;
	host.Echo(setup.cfg.watch ? "seat: watch only" : "seat: an army");
	Changed();
}

// KT1 launch speed: load the picked map's models while the player sets up; Launch waits for 100%
void Skirmish::Update(float) {
	th.Update();
	if (!F::RandomAtStart(setup.cfg) && Facts::Installed(setup.cfg.map)) ModelKeep::Prepare(setup.cfg.map);
	if (!ModelKeep::Tick()) return;
	// only the foot changes: a new page would take the cursor out of a field the player is typing in
	const auto why = Invalid();
	if (auto* m = host.El("sk-msg")) {
		m->SetClass("th-warn", !why.empty());
		m->SetClass("th-dim", why.empty());
		m->SetInnerRML(Esc(why.empty() ? Standing() : why));
	}
	if (auto* b = host.El("sk-start")) {
		b->SetClass("primary", why.empty());
		b->SetClass("disabled", !why.empty());
	}
}

std::string Skirmish::Invalid() const {
	const auto v = F::Check(setup.cfg, host.data.Catalog(), true);
	if (!v.ok) return T(v.key, One(v.arg));
	if (MapInfo() == nullptr) return T("skirmish.unknown_map");
	if (!F::RandomAtStart(setup.cfg) && !Facts::Installed(setup.cfg.map)) return T("skirmish.map_not_installed", One(F::ShortName(setup.cfg.map)));
	if (!F::RandomAtStart(setup.cfg) && !ModelKeep::Ready(setup.cfg.map)) return "Loading " + std::to_string(ModelKeep::Percent()) + "% ...";
	return {};
}

void Skirmish::Start() {
	message = Invalid();
	if (!message.empty()) {
		Render();
		return;
	}
	if (F::RandomAtStart(setup.cfg) && !RandomMap()) return;
	Remember();
	host.Echo("starting skirmish: " + setup.cfg.map + ", " + std::to_string(setup.cfg.Armies()) + " armies" + (setup.cfg.watch ? ", watching" : ""));
	host.Toast(T("skirmish.starting"), Look::STARTING);
	const auto& catalog = host.data.Catalog();
	const auto out = F::ForStart(setup.cfg, catalog);
	if (const auto v = F::Check(out, catalog, true); !v.ok) {
		message = T(v.key, One(v.arg));
		Render();
		return;
	}
	const auto match = F::Resolve(out, catalog, [](int n) { return Facts::Pick(n); });
	// Restart must keep the factions drawn for this session. The editable
	// setup above retains Random for the next new match.
	host.Remember("lastMatch", match.ToValue());
	host.RememberFolders();
	ModelKeep::Arm(match.map);
	host.Restart("start", "app.starting_match", F::MatchScript::Text(match, Facts::Script()));
}

// the restriction picker: a preset, and kinds banned one by one; `preset` or `kind` was pressed
void Skirmish::PickRestriction(const std::string& preset, const std::string& kind) {
	auto& o = setup.cfg.options;
	if (!preset.empty()) o["restrictions"] = Value(preset);
	if (!kind.empty()) {
		auto chosen = F::Split(setup.cfg.Option("restrict_kinds"), ',');
		if (std::erase(chosen, kind) == 0) chosen.push_back(kind);
		std::vector<std::string> kinds;
		for (const char* k: {"air", "naval", "land vehicles", "structures: defence", "structures: economy"})
			if (std::find(chosen.begin(), chosen.end(), k) != chosen.end()) kinds.emplace_back(k);
		o["restrict_kinds"] = Value(F::Join(kinds));
	}
	host.Close();
	Remember();
	OpenRestrictions();
}
void Skirmish::ToggleRestriction(const std::string& id, const std::string& key, const std::string& word) {
	auto chosen = F::Split(setup.cfg.Option(key), ',');
	const bool selected = std::erase(chosen, word) == 0;
	if (selected) chosen.push_back(word);
	setup.cfg.options[key] = Value(F::Join(chosen));
	// Keep the scrolled list in place while several choices are toggled.
	host.Class(id, "current", selected);
	Remember();
}
void Skirmish::OpenRestrictions() {
	const auto chosen = F::Split(setup.cfg.Option("restrict_kinds"), ',');
	const auto now = setup.cfg.Option("restrictions");
	Dialog d;
	d.wide = true;
	d.title = T("skirmish.restr.title");
	d.html = "<div class=\"fe-note\" style=\"padding: 4dp 0dp;\">" + TE("skirmish.restr.preset") + "</div><div class=\"tabs\">";
	int n = 0;
	for (const std::string p: {"none", "no experimentals", "tier 1 only", "tiers 1-2"}) {
		const auto id = "rs-p" + std::to_string(++n);
		d.html += TabButton(id, RestrictionLabel(p), p == now);
		host.box.On(id, [this, p] { PickRestriction(p, ""); });
	}
	d.html += "</div><div class=\"fe-note\" style=\"padding: 8dp 0dp 4dp 0dp;\">" + TE("skirmish.restr.kinds_note") + "</div><div id=\"rs-kinds\">";
	n = 0;
	static constexpr std::pair<const char*, const char*> KINDS[] = {{"air", "air"}, {"naval", "naval"}, {"land vehicles", "land_vehicles"},
		{"structures: defence", "structures_defence"}, {"structures: economy", "structures_economy"}};
	for (const auto& [kind, word]: KINDS) {
		const auto id = "rs-k" + std::to_string(++n);
		const bool banned = std::find(chosen.begin(), chosen.end(), kind) != chosen.end();
		d.html += "<div class=\"fe-row\" id=\"" + id + "\"><div class=\"fe-label\" style=\"width: 230dp;\">" + TE(std::string("skirmish.kind.") + word)
			+ "</div><div class=\"fe-value\" style=\"width: 80dp;\">" + TE(banned ? "skirmish.restr.banned" : "skirmish.restr.allowed") + "</div></div>";
		host.box.On(id, [this, kind = std::string(kind)] { PickRestriction("", kind); });
	}
	const auto presets = F::Split(setup.cfg.Option("restrict_presets"), ',');
	d.html += "</div><div class=\"fe-note\" style=\"padding: 8dp 0dp 4dp 0dp;\">" + TE("skirmish.restr.presets_note") + "</div><div id=\"rs-groups\">";
	n = 0;
	for (const auto& p: KT1::Core::MatchOptions::UNIT_PRESETS) {
		const auto id = "rs-n" + std::to_string(++n);
		const std::string key = p.key;
		d.html += TabButton(id, T("skirmish.restr.p." + key), std::find(presets.begin(), presets.end(), key) != presets.end());
		host.box.On(id, [this, id, key] { ToggleRestriction(id, "restrict_presets", key); });
	}
	const auto units = F::Split(setup.cfg.Option("restrict_codes"), ',');
	d.html += "</div><div class=\"fe-note\" style=\"padding: 8dp 0dp 4dp 0dp;\">" + TE("skirmish.restr.per_unit_note") + "</div><div id=\"rs-units\">";
	n = 0;
	for (const char* f: KT1::Core::MatchOptions::UNIT_FAMILIES) {
		const auto id = "rs-u" + std::to_string(++n);
		const std::string code = f;
		d.html += TabButton(id, code, std::find(units.begin(), units.end(), code) != units.end());
		host.box.On(id, [this, id, code] { ToggleRestriction(id, "restrict_codes", code); });
	}
	d.html += "</div>";
	d.buttons.push_back({.label = T("skirmish.restr.done"), .primary = true, .cancel = true, .fn = [this] { Render(); }});
	host.Open(std::move(d));
}

void Skirmish::Set(const Value& cfg) {
	setup.cfg = F::Config::FromValue(cfg);
	setup.Defaults(setup.cfg);
	made = true;
	Render();
}

// what the other screens and the test drivers use
std::vector<Value> Skirmish::Call(const std::string& name, const std::vector<Value>& args) {
	const Value first = args.empty() ? Value() : args[0];
	if (name == "Cfg") return {made ? setup.cfg.ToValue() : Value()};
	if (name == "Fresh") return {setup.Fresh(first.Str()).ToValue()};
	if (name == "MapCount") return {Value(static_cast<int>(Rows().size()))};
	if (name == "Focused") return {th.focus.empty() ? Value() : Value(th.focus), th.menu.empty() ? Value() : Value(th.menu)};
	if (name == "Order") {
		Value order = Value::Table();
		int n = 0;
		for (const auto& id: th.Order()) order.Set(Value(++n), Value(id));
		return {order};
	}
	if (name == "Filters") {
		Value f = Value::Table();
		f.Set("players", filter.players);
		f.Set("size", filter.size);
		f.Set("ai", filter.ai);
		f.Set("kind", filter.kind);
		return {f};
	}
	if (!made) return {};
	if (name == "Invalid") {
		const auto why = Invalid();
		return {why.empty() ? Value() : Value(why)};
	}
	if (name == "Set") Set(first);
	else if (name == "Filter" && args.size() > 1) SetFilter(first.Str(), args[1].Str());
	else if (name == "SetTab") {
		if (first.Str() != "Players") tab = first.Str() == "Options" ? "Game" : first.Str();
		Render();
	} else if (name == "Focus") {
		th.focus = first.Str();
		Render();
	} else if (name == "SetOcc" && args.size() > 1 && first.Int(0) >= 1 && first.Int(0) <= setup.cfg.Count()) {
		setup.SetOccupant(first.Int(1) - 1, args[1].Str());
		Render();
	} else if (name == "StepMap") StepMap(first.Int(1));
	else if (name == "RandomMap") RandomMap();
	else if (name == "Watch") {
		if (setup.cfg.watch != first.Truthy()) Watch();
	} else if (name == "FillAi") {
		setup.FillWithAi();
		Changed();
	}
	else if (name == "Start") Start();
	else if (name == "Hover") {
		if (const auto h = hooks.find(first.Str()); h != hooks.end()) h->second();
	} else if (name == "AutoTeams") {
		setup.cfg.options["auto_teams"] = first;
		setup.AutoTeams(first.Str());
		Render();
	} else if (name == "PickColour") {
		palette = first.Int(0) - 1;
		Render();
	} else if (name == "SelSlot") {
		selected = first.Int(1) - 1;
		Render();
	}
	return {};
}

std::unique_ptr<Screen> MakeSkirmish(Host& host) { return std::make_unique<Skirmish>(host); }

} // namespace KT1::Front
