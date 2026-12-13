/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudStrip, the selection strip (layout C): two thin bars for the whole selection (health, shield), then a tile
// per unit with its own bars; above the tiles' room, one tile per kind with a count. Left click: select only that unit or kind; right
// click or Shift+left: remove it (UI-SPEC 5.9.9). It also sets the body class c-narrow (the bottom-centre group's place).
//
// Replaces:   code/LuaUI/Widgets/hud_strip.lua
// Switch:     mod option kt1_hudstrip. Unsynced
// Reads:      the selection, the units' health and shield rules parameters, unit definitions, the icon lexicon's markup
// Lua:        WG.hudStrip { Click, Left, Narrow, MaxTiles }

#include "Game/KT1/Core/HudBuild/Menu.h"
#include "Game/KT1/Host/HudIcons.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudStores.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <set>

namespace KT1 {
namespace {

namespace M = HudMatch;
namespace U = HudUnits;
using Core::HudKit::Esc;
using Core::HudKit::Fmt;
using HudKit::Class;

constexpr float LEFT_MIN = 320.0f, WIDTH = 640.0f;   // DESIGN: dp, the strip's least left edge and its width (tools/ui/hudstyle/gen_hud_skin.py)
constexpr float EDGES = 20.0f, TILE = 93.0f;         // DESIGN: dp, the strip's padding and a tile with its margin (hud_glass.rcss .ss-tile)
constexpr int TILES = static_cast<int>((WIDTH - EDGES) / TILE);
constexpr int FACE_PX = 42;               // DESIGN: v3 icons reach about 25 % past their box: 42 px draws about 63 dp
constexpr float EVERY = 0.25f;            // DESIGN: seconds
constexpr float HEALTHY = 0.6f, CRITICAL = 0.3f;     // PLACEHOLDER (UI-SPEC 5.7 names no values), as the info card
constexpr const char* SHIELD_DIM = "0.4"; // DESIGN (2026-10-30, shields-review): a shield bar whose shields are all down
int Whole(float v) { return static_cast<int>(std::floor(v + 0.5f)); }   // DESIGN: rounding
std::string Id(const char* name, size_t i) { return name + std::to_string(i + 1); }

struct Total { float health = 0, most = 0, shield = 0, shieldMost = 0; bool up = false; };

class HudStrip final: public HudKit::Panel {
public:
	HudStrip(): Panel(PanelInfo("HudStrip", "LuaUI/Widgets/hud_strip.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-39, {   // DESIGN: the widget's layer
			{"on", "selection", "refresh"},
			{"on", "layout", "layout"},
			{"callin", "ViewResize", "layout"},
			{"api", "hudStrip.Click", "click"},
			{"api", "hudStrip.Left", "left"},
			{"api", "hudStrip.Narrow", "narrow"},
			{"api", "hudStrip.MaxTiles", "most"},
		}};
	}
	void Taken() override {
		all = false;
		narrow.reset();
		key.reset();
		since = EVERY;
		Place();
	}
	void Update(float dt) override {
		since += dt;
		if (since < EVERY) return;
		since = 0.0f;
		Place();
		const auto units = Selection();
		const auto now = Key(units);
		if (key != now) {
			key = now;
			tiles.clear();
			canSave = false;
			Show("selstrip", units.size() > 1);      // one unit: the unit card shows it (Q39 coverage)
			if (units.size() > 1) {
				Tiles(units);
				Render();
				Call("WG.hudNative.Ask", {std::string(Info().name), std::string("save"), std::string("panel"), std::string("HudTemplates"), std::string("cansave")});
			}
		} else if (grouped) Counts(units);
		if (!tiles.empty()) Bars();
	}
	int Event(const std::string& name) override {
		if (name == "refresh") {
			key.reset();
			since = EVERY;
		} else if (name == "layout") {
			narrow.reset();
			since = EVERY;
		} else if (name == "answer") {               // a template can be made of the selection
			if (ArgBool(1) == canSave) return 0;
			canSave = ArgBool(1);
			Render();
			Bars();
		} else if (name == "click") Click(static_cast<size_t>(ArgNumber(0)) - 1, static_cast<int>(ArgNumber(1)));
		else if (name == "left") lua_pushnumber(L, Left());
		else if (name == "most") lua_pushinteger(L, TILES);
		else if (name == "narrow") lua_pushboolean(L, narrow.value_or(false));
		else return 0;
		return name == "left" || name == "most" || name == "narrow" ? 1 : 0;
	}

private:
	struct Tile { std::vector<int> units; int def = 0; bool split = false, busy = false, low = false; };   // 17-226: low: air units low on fuel, their own tile   // 17-090: split: an engineer kind told apart by idle or busy
	bool all = false;                     // UI-T9: every kind shown, not the first TILES

	static std::vector<int> Selection() {
		auto out = M::Selection();
		for (const int u: hudInspected) if (U::Valid(u)) out.push_back(u);
		return out;
	}
	// Q101: tiles are rebuilt only when their set changes: the units when one tile each, the kinds when grouped
	std::string Key(const std::vector<int>& units) const {
		std::string out;
		if (static_cast<int>(units.size()) <= TILES) {
			for (const int u: units) out += std::to_string(u) + ",";
			return out;
		}
		std::set<std::pair<int, int>> kinds;
		for (const int u: units) if (const int def = U::Seen(u).def) kinds.emplace(def, Sub(u));
		out = "g:";
		for (const auto& [def, sub]: kinds) out += std::to_string(def) + ":" + std::to_string(sub) + ",";
		return out;
	}
	// port 17-090: option idlebusysplit: engineers (builders that move, not factories) are grouped by idle or busy
	bool Split(int unit) const {
		if (!ProfileIs("idlebusysplit", true)) return false;
		const auto* d = U::Of(L, unit);
		return d != nullptr && d->builder && d->canMove && !d->factory;
	}
	bool Busy(int unit) const { return !U::Orders(L, unit, 1).empty(); }
	// 17-226 (UI-271): a unit with a fuel tank below its low fraction
	bool Low(int unit) const {
		constexpr float LOW = 0.19f;         // DESIGN (2026-11-10): the measured low-fuel fraction, as the unit bar uses
		const auto* d = U::Of(L, unit);
		if (d == nullptr) return false;
		const float tank = d->Number("spc_fuel_capacity").value_or(0.0f);
		return tank > 0.0f && std::clamp(U::Rule(unit, "spc_fuel").value_or(tank) / tank, 0.0f, 1.0f) < d->Number("spc_fuel_low_fraction").value_or(LOW);
	}
	int Sub(int unit) const { return Low(unit) ? 2 : Split(unit) && Busy(unit) ? 1 : 0; }   // a kind's tile: 0 idle or plain, 1 busy, 2 low fuel
	void Tiles(const std::vector<int>& units) {
		grouped = static_cast<int>(units.size()) > TILES;
		if (!grouped) {                 // one tile a unit: in selection order within each tech (17-189)
			for (const int u: units) tiles.push_back({{u}, U::Seen(u).def});
			std::stable_sort(tiles.begin(), tiles.end(), [](const Tile& a, const Tile& b) { return Tech(a.def) < Tech(b.def); });
			return;
		}
		std::map<std::pair<int, int>, size_t> place;
		for (const int u: units) {
			const int def = U::Seen(u).def;
			if (def == 0) continue;
			const int sub = Sub(u);
			const auto [at, fresh] = place.emplace(std::make_pair(def, sub), tiles.size());
			if (fresh) tiles.push_back({{}, def, sub != 2 && Split(u), sub == 1, sub == 2});
			tiles[at->second].units.push_back(u);
		}
		std::sort(tiles.begin(), tiles.end(), [](const Tile& a, const Tile& b) {   // lowest tech first (17-189), then the most
			const int ta = Tech(a.def), tb = Tech(b.def);
			if (ta != tb) return ta < tb;
			if (a.units.size() != b.units.size()) return a.units.size() > b.units.size();
			return a.def != b.def ? a.def < b.def : a.busy + 2 * a.low < b.busy + 2 * b.low;
		});
	}
	static int Tech(int def) {
		const auto* d = U::Find(def);
		return d == nullptr ? 5 : Core::HudBuild::TechRank(*d);
	}
	void Counts(const std::vector<int>& units) {     // deaths in a big group change counts, which are text
		std::map<std::pair<int, int>, std::vector<int>> of;
		for (const int u: units) of[{U::Seen(u).def, Sub(u)}].push_back(u);
		for (size_t i = 0; i < tiles.size(); ++i) {
			tiles[i].units = of[{tiles[i].def, tiles[i].low ? 2 : tiles[i].busy ? 1 : 0}];
			if (i < Shown()) HudKit::Text(Id("ss-n", i), std::to_string(tiles[i].units.size()));
		}
	}
	size_t Shown() const { return all ? tiles.size() : std::min(tiles.size(), static_cast<size_t>(TILES)); }   // UI-T9: all: the "+N" opened the rest
	static std::string Face(const Tile& t) {
		std::string rml = t.units.size() == 1 ? HudIcons::OfUnit(t.units[0], FACE_PX) : HudIcons::Lexicon(t.def, FACE_PX);
		if (rml.empty() && t.def != 0) rml = HudIcons::Image(t.def, "class=\"face\"");
		return rml;
	}
	void Render() {
		std::string rml = "<div class=\"ss-bars\"><div class=\"ss-bar\"><div class=\"ss-fill\" id=\"ss-hp\"></div></div>"
			"<div class=\"ss-bar\" id=\"ss-shwrap\"><div class=\"ss-fill shield\" id=\"ss-sh\"></div></div></div><div class=\"ss-tiles\">";
		for (size_t i = 0; i < Shown(); ++i) {
			const auto& t = tiles[i];
			const auto* def = U::Find(t.def);
			auto title = def == nullptr ? std::string() : Esc(def->title.empty() ? def->name : def->title);
			if (t.low) title += " (low fuel)";   // PLACEHOLDER wording
			else if (t.split) title += t.busy ? " (busy)" : " (idle)";   // PLACEHOLDER wording
			const int n = static_cast<int>(i) + 1;   // the count first: a zero-width float over the face
			const auto count = grouped || t.units.size() > 1 ? Fmt("<span class=\"ss-n\" id=\"ss-n%d\">%d</span>", n, static_cast<int>(t.units.size())) : std::string();
			rml += Fmt("<div class=\"ss-tile\" id=\"ss-t%d\" tip=\"%s\">", n, title.c_str()) + count + Face(t)
				+ Fmt("<div class=\"ss-bar\"><div class=\"ss-fill\" id=\"ss-hp%d\"></div></div><div class=\"ss-bar sh\" id=\"ss-shw%d\">"
					"<div class=\"ss-fill shield\" id=\"ss-sh%d\"></div></div><div class=\"ss-nm\">%s</div><span class=\"ss-bdg\" id=\"ss-b%d\"></span></div>", n, n, n, title.c_str(), n);
		}
		if (tiles.size() > static_cast<size_t>(TILES)) rml += all ? std::string("<div class=\"ss-more\" id=\"ss-more\">less</div>")
			: Fmt("<div class=\"ss-more\" id=\"ss-more\">+%d</div>", static_cast<int>(tiles.size() - Shown()));
		rml += "</div><div class=\"ss-sum\" id=\"ss-sum\"></div>";
		// Save template (owner 2026-10-30, docs/ui/build-bar/PLAN.md 0): at the strip's right end while the selection makes a template
		if (canSave) rml += "<div class=\"ss-tplrow\"><span class=\"cbtn ss-tpl\" id=\"ss-tpl\" tip=\"Save these structures as a build template\">Save template</span></div>";
		auto* strip = HudKit::El("selstrip");
		if (strip == nullptr) return;
		strip->SetInnerRML(rml);
		if (tiles.size() > static_cast<size_t>(TILES)) OnClick("ss-more", [this] { all = !all; Render(); });   // UI-T9
		if (canSave) OnClick("ss-tpl", [this] { Call("WG.hudTemplates.Save"); });   // it checks the selection itself
		for (size_t i = 0; i < Shown(); ++i)
			On(Id("ss-t", i), "mousedown", [this, i](const Rml::Dictionary& event) {
				const auto found = event.find("button");
				Click(i, found == event.end() ? 0 : found->second.Get<int>(0));
			});
	}
	void Click(size_t i, int button) {
		if (i >= tiles.size()) return;
		const auto& gone = tiles[i].units;
		if (button != 1 && button != 2 && !U::Keys().shift) return U::Select(L, gone);   // DESIGN: RmlUi's right and middle buttons
		auto keep = Selection();
		std::erase_if(keep, [&](int u) { return std::find(gone.begin(), gone.end(), u) != gone.end(); });
		U::Select(L, keep);
	}

	// Our shields (cmb_shields.lua): shield_health and shield_up against the definition's shd_max_health; a collapsed or
	// switched-off shield counts as empty
	static Total Sum(const std::vector<int>& units) {
		Total out;
		for (const int u: units) {
			const auto seen = U::Seen(u);
			out.health += seen.health;
			out.most += seen.maxHealth;
			const auto* def = U::Find(seen.def);
			const float most = def == nullptr ? 0.0f : def->Number("shd_max_health").value_or(0.0f);
			const auto health = most > 0.0f ? U::Rule(u, "shield_health") : std::nullopt;
			if (!health) continue;
			const bool up = U::Rule(u, "shield_up").value_or(0.0f) == 1.0f;
			out.shield += up ? std::clamp(*health, 0.0f, most) : 0.0f;
			out.shieldMost += most;
			out.up = out.up || up;
		}
		return out;
	}
	static float Part(float value, float most) { return most > 0.0f ? std::clamp(value / most, 0.0f, 1.0f) : 0.0f; }
	static void Fill(const std::string& id, float part, bool shield) {
		constexpr float PERCENT = 100.0f;            // DESIGN: a whole in percent
		auto* e = HudKit::El(id);
		if (e == nullptr) return;
		e->SetProperty("width", HudKit::Number(part * PERCENT, "%.1f") + "%");
		if (shield) return;
		e->SetClass("damaged", part < HEALTHY && part >= CRITICAL);
		e->SetClass("critical", part < CRITICAL);
	}
	static void Fills(const Total& t, const std::string& health, const std::string& wrap, const std::string& shield) {
		Fill(health, Part(t.health, t.most), false);
		Class(wrap, "hidden", t.shieldMost <= 0.0f);
		if (t.shieldMost <= 0.0f) return;
		Fill(shield, Part(t.shield, t.shieldMost), true);
		if (auto* e = HudKit::El(wrap)) e->SetProperty("opacity", t.up ? "1" : SHIELD_DIM);
	}
	void Bars() {
		std::vector<int> all;
		std::set<int> kinds;
		for (const auto& t: tiles) {
			all.insert(all.end(), t.units.begin(), t.units.end());
			if (t.def != 0) kinds.insert(t.def);
		}
		const auto whole = Sum(all);
		HudKit::Text("ss-sum", Fmt("units<span>%d</span>types<span>%d</span>health<span>%d</span>", static_cast<int>(all.size()), static_cast<int>(kinds.size()),
			Whole(whole.health)) + (whole.shieldMost > 0.0f ? Fmt("shield<span>%d</span>", Whole(whole.shield)) : std::string()));
		Fills(whole, "ss-hp", "ss-shwrap", "ss-sh");
		pulse = !pulse;
		for (size_t i = 0; i < Shown(); ++i) {
			Fills(Sum(tiles[i].units), Id("ss-hp", i), Id("ss-shw", i), Id("ss-sh", i));
			const auto badge = Badge(tiles[i]);
			HudKit::Text(Id("ss-b", i), badge);
			HudKit::Class(Id("ss-b", i), "dim", badge == "low fuel" && pulse);   // 17-226: the low-fuel warning pulses, one beat a refresh
		}
	}
	// UI-T9: a tile's badge: low fuel first, else idle (a mobile unit with nothing queued); empty when neither
	std::string Badge(const Tile& t) const {
		constexpr float LOW = 0.19f;         // DESIGN (2026-11-10): the measured low-fuel fraction, as the unit bar uses
		bool idle = !t.units.empty(), low = false;
		for (const int u: t.units) {
			const auto* d = U::Of(L, u);
			if (d == nullptr) { idle = false; continue; }
			if (const float tank = d->Number("spc_fuel_capacity").value_or(0.0f); tank > 0.0f)
				low = low || std::clamp(U::Rule(u, "spc_fuel").value_or(tank) / tank, 0.0f, 1.0f) < d->Number("spc_fuel_low_fraction").value_or(LOW);
			idle = idle && d->canMove && !d->factory && U::Orders(L, u, 1).empty();
		}
		return low ? "low fuel" : idle ? "idle" : std::string();
	}

	static float Left() {                            // dp: centred, but never over the rings
		const float middle = HudKit::ViewSize().width / HudKit::DpRatio() / 2.0f;   // DESIGN: the middle
		return std::floor(std::max(LEFT_MIN, middle - WIDTH / 2.0f));   // DESIGN: the middle
	}
	void Place() {
		const bool now = Left() <= LEFT_MIN;
		if (narrow == now) return;
		narrow = now;
		Class("hud", "c-narrow", now);
	}

	std::vector<Tile> tiles;
	std::optional<std::string> key;
	std::optional<bool> narrow;
	float since = EVERY;
	bool grouped = false, canSave = false, pulse = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudStrip, 8089, HudStrip)

} // namespace KT1
