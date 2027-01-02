/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U05: the unit card, its bands, the order bar's placing and the hover label (code/LuaUI/Widgets/hud_unitpanel.lua). Step
// argument: the bands' segments. The widget answers "key" (an
// action's first key).

#include <cstdio>
#include "Game/KT1/Core/HudKit/Beat.h"
#include "Game/KT1/Core/HudKit/UnitInfo.h"
#include "Game/KT1/Core/HudTooltips/Place.h"
#include "Game/KT1/Host/HudBeat.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudIcons.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitPanelReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/Core/HudUnitPanel/OrderStamp.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "lib/lua/include/LuaInclude.h"

#include <iterator>

namespace KT1 {
namespace {

namespace P = Core::HudUnitPanel;
namespace T = Core::HudTooltips;
namespace K = Core::HudKit;
namespace M = HudMatch;
namespace U = HudUnits;
using Core::HudKit::Esc;
using HudKit::Class;
using HudKit::Text;

constexpr char NAME[] = "HudUnitPanel";
constexpr char OWNER[] = "data-kt1-hud-unit-panel";
constexpr char DOT[] = " \xC2\xB7 ";
constexpr std::array<const char*, 3> BAND_NAMES{"hp", "sh", "job"};
constexpr float REFRESH = 0.25f;          // DESIGN: seconds, as the Lua
constexpr size_t PREFIX = 4;              // DESIGN: the length of "key:"

std::string Short(float value) {
	if (value >= 10000.0f) return HudKit::Number(value / 1000.0f, "%.1f") + "K";   // DESIGN: five digits shorten
	return K::Whole(value);
}

class HudUnitPanel final: public HudKit::Panel {
public:
	HudUnitPanel(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_unitpanel.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-40, {   // DESIGN: the widget's layer
			{"lua", "unitpanel", ""},
			{"take", "unitpanelbands", ""},
			{"on", "selection", "selection"},
			{"on", "layout", "layout"},
			{"on", "hidden", "hidden"},
			{"on", "keys", "keys"},
			{"callin", "UnitCreated", "started"},
			{"callin", "UnitFinished", "finished"},
			{"callin", "UnitFromFactory", "sent"},
			{"callin", "UnitDestroyed", "forget"},
			{"callin", "UnitTaken", "forget"},
			{"api", "hudUnitPanel.Hint", "hint"},
			{"api", "hudUnitPanel.Lead", "lead"},
			{"api", "hudUnitPanel.RefreshEpoch", "epoch"},
			{"api", "hudUnitPanel.Band", "band"},
		}};
	}
	void Attach() override {
		// events bubble from the tile's icon to the grid; RmlUi fires mouseout before the next mouseover
		On("orders-grid", "mouseover", [this](const Rml::Dictionary&) { hintSince = HudKit::Now(); });
		On("orders-grid", "mouseout", [this](const Rml::Dictionary&) { SetHint(std::nullopt); });
	}
	void Taken() override {
		output = {};
		bandsRead.Clear();
		totalsClock = {};
		cardDirty = false;
		fullView = M::FullView();
		lastFrame = -1;
		lastTeam = M::MyTeam();
		shownSig.reset();
		lastVeteran.reset();
		hint.reset();
		hintSince.reset();
		alt.reset();
		keys.clear();
		since = REFRESH;
		segments = 0;                     // the bands are built again
		if (auto* card = HudKit::El("ucard")) card->SetAttribute(OWNER, true);
	}
	void Released() override {
		if (auto* card = HudKit::El("ucard")) card->RemoveAttribute(OWNER);
	}

	void Update(float dt) override {
		if (hintSince) {
			if (!T::Allowed(hidden, !ProfileIs("tooltips", false))) SetHint(std::nullopt);
			else if (T::Ready(HudKit::Now() - *hintSince, ProfileNumber("tipdelay", 0.0f))) {
				if (!hint) Hint();
			} else if (hint) SetHint(std::nullopt, true);
		}
		const int now = ArgNil(0) ? wanted : static_cast<int>(ArgNumber(0));
		if (now != segments) {
			segments = now;
			BuildBands();
		}
		const bool held = U::Keys().alt;
		if (held != alt) {
			alt = held;
			Class("hud", "alt-keys", held);
		}
		bool portrait = false;
		if (Bulkhead()) {
			const int frame = M::Frame();
			const int team = M::MyTeam();
			const bool full = M::FullView();
			if (frame < lastFrame || team != lastTeam) output = {};
			if (frame < lastFrame || team != lastTeam || full != fullView) {
				shownSig.reset();
				cardDirty = true;
			}
			lastFrame = frame;
			lastTeam = team;
			fullView = full;
			if (const auto beat = HudKit::Beat()) {   // the figures wait for the beat, another selection does not
				unread += dt;
				if (!cardBeat.Due(*beat) && !cardDirty) return;
				dt = std::exchange(unread, 0.0f);
			}
			const auto pass = totalsClock.Tick(dt, std::exchange(cardDirty, false));
			if (pass == P::SummaryClock::Pass::Skip) return;
			portrait = pass == P::SummaryClock::Pass::Portrait;
		} else {
			since += dt;
			if (!P::RefreshDue(since, REFRESH, seenOrders, P::OrderStamp())) return;
			seenOrders = P::OrderStamp();
			since = 0.0f;
		}
		const auto selection = M::Selection();
		const auto sig = Signature(selection);
		if (sig != shownSig) {
			shownSig = sig;
			Card(selection);
			if (portrait) Class("bands", "hidden", true);
		}
		// something else may have shown the card since
		if (const auto* card = HudKit::El("ucard"); card != nullptr && sig.empty() && !card->IsClassSet("hidden")) Show("ucard", false);
		if (portrait) return;
		Condition(selection);
		++epoch;
	}

	int Event(const std::string& name) override {
		if (name == "started" || name == "finished" || name == "sent" || name == "forget") {
			if (!Bulkhead()) return 0;
			enum Place { UNIT, KIND, TEAM, FACTORY };   // DESIGN: UnitCreated's builder or UnitFromFactory's source
			const int id = static_cast<int>(ArgNumber(UNIT));
			if (name == "started" || name == "forget") output.Forget(id);
			if (name == "forget" || static_cast<int>(ArgNumber(TEAM)) != M::MyTeam()) return 0;
			if (name == "started") {
				const auto* product = U::Find(static_cast<int>(ArgNumber(KIND)));
				if (product && product->ProductionFactory()) output.CreatedFactory(id);
				if (ArgNil(FACTORY)) return 0;
				const int builder = static_cast<int>(ArgNumber(FACTORY));
				const auto* maker = U::Of(L, builder);
				if (!maker || !maker->ProductionFactory() || U::TeamOf(builder) != M::MyTeam()) return 0;
				if (maker->factory) output.Started(id, builder);
				// SPC-015: CBuilder::KT1StartProduct creates an unfinished mobile
				// unit. A recall or resurrection isn't a product from its bay.
				else if (product && !product->immobile && U::Seen(id).beingBuilt) output.Started(id, builder, true);
			} else if (name == "finished") {
				output.Finished(id);
			} else output.Sent(id, static_cast<int>(ArgNumber(FACTORY)));
			return 0;
		}
		if (name == "selection" || name == "layout") {
			if (Bulkhead()) {
				cardDirty = true;
				if (name == "layout") shownSig.reset();
			} else {
				shownSig.reset();
				since = REFRESH;
			}
			SetHint(std::nullopt);
		} else if (name == "hidden") SetHint(std::nullopt);
		else if (name == "keys" && hint) Hint();
		else if (name == "segments") wanted = static_cast<int>(ArgNumber(0));
		else if (name == "answer") Answer();
		else if (name == "lead") {
			if (lead) lua_pushnumber(L, *lead); else lua_pushnil(L);
			return 1;
		} else if (name == "hint") {
			if (hint) lua_pushlstring(L, hint->data(), hint->size()); else lua_pushnil(L);
			return 1;
		} else if (name == "epoch") {
			lua_pushnumber(L, epoch);
			return 1;
		} else if (name == "band") {
			const auto id = ArgString(0);
			for (size_t i = 0; i < BAND_NAMES.size(); ++i) {
				if (id != BAND_NAMES[i]) continue;
				const auto on = bandsRead.Get(i);
				if (!on) return 0;
				lua_pushnumber(L, *on);
				return 1;
			}
		}
		return 0;
	}

private:
	// the card's markup depends on the lead and on one, one kind or mixed
	std::string Signature(const std::vector<int>& selection) const {
		if (selection.empty()) return {};
		if (selection.size() == 1) return std::to_string(selection.front()) + ":one:" + U::GivenName(selection.front());   // the card shows its name
		if (Bulkhead()) return std::to_string(selection.front()) + (selection.size() > 1 ? ":many" : ":one");
		const auto* first = U::Of(L, selection.front());
		const bool mixed = std::any_of(selection.begin() + 1, selection.end(), [&](int u) { return U::Of(L, u) != first; });
		return std::to_string(selection.front()) + (mixed ? ":mix" : selection.size() > 1 ? ":many" : ":one");
	}

	void Card(const std::vector<int>& selection) {
		if (Bulkhead()) bandsRead.Clear();
		const auto* def = selection.empty() ? nullptr : U::Of(L, selection.front());
		Show("ucard", def != nullptr);
		Class("bands", "hidden", def == nullptr);
		lead.reset();
		lastVeteran.reset();
		if (def == nullptr) {
			if (Bulkhead() && !selection.empty()) shownSig.reset(); // retry a temporarily unreadable lead
			if (auto* card = HudKit::El("ucard")) card->SetInnerRML("");
			return;
		}
		lead = selection.front();
		const auto picture = "unitpics/" + def->name + ".png";
		if (U::FileExists(picture)) Draw("<img class=\"face pic\" src=\"../../" + picture + "\"/>", selection);
		else {
			constexpr int ICON = 72;      // DESIGN: dp, the card's icon
			const auto lex = HudIcons::OfUnit(*lead, ICON);
			Draw(lex.empty() ? HudIcons::Image(def->id, "class=\"face\"") : lex, selection);
		}
	}
	void Answer() {
		const auto key = ArgString(0);
		const auto kind = key.substr(0, PREFIX), what = key.substr(std::min(PREFIX, key.size()));
		if (kind == "key:") {
			const auto bound = ArgString(1);
			keys[what] = bound;
			if (hintAction == what) SetHint(bound.empty() ? hintName : hintName + "  " + bound);
		}
	}
	void Draw(const std::string& face, const std::vector<int>& selection) {
		auto* card = HudKit::El("ucard");
		const auto* def = lead ? U::Of(L, *lead) : nullptr;
		if (card == nullptr || def == nullptr) return;
		auto name = HudData::UnitName(def->name, def->title);
		const bool one = selection.size() == 1;
		const auto sign = one ? HudData::CallSignLine(def->name) : std::string();
		card->SetClass("one", one);                // the skin makes room for the call sign
		if (const auto given = U::GivenName(*lead); !given.empty() && selection.size() == 1) name = given;
		const size_t shortName = Bulkhead() ? 16 : 18;     // DESIGN: characters; a name this long fits one line at the full size, a longer one is smaller and may take two
		card->SetClass("long", one && name.size() > shortName);
		if (Bulkhead()) {
			card->SetInnerRML("<div class=\"uc-port\">" + face + "</div><div class=\"uc-lines\"><div class=\"uc-name\" id=\"uc-name\">"
				+ (selection.size() == 1 ? Esc(name) : std::string()) + "</div>" + sign + "<div id=\"uc-state\"></div><div id=\"uc-nums\"></div></div>"
				"<div id=\"uc-vet\"></div><div id=\"uc-stats\"></div>");
			if (selection.size() == 1) if (auto* el = HudKit::El("uc-name")) HudKit::Attribute(*el, "tip", name);
			return;   // Update computes this selection once after Card
		}
		auto kind = HudData::UnitText(def->name, "class");
		std::vector<const U::Def*> kinds;
		for (const int u: selection) if (const auto* d = U::Of(L, u); d != nullptr && std::find(kinds.begin(), kinds.end(), d) == kinds.end()) kinds.push_back(d);
		if (kinds.size() > 1) kind = "Lead: " + std::exchange(name, "Mixed selection");
		card->SetInnerRML("<div class=\"uc-port\">" + face + "</div><div class=\"uc-cut\"></div>"
			+ (selection.size() > 1 ? "<div class=\"uc-cnt\" id=\"uc-cnt\"></div>" : "") + "<div class=\"uc-name\">" + Esc(name)
			+ "</div>" + sign + "<div class=\"uc-st\"><span class=\"uc-cls\" id=\"uc-cls\">" + (kind.empty() ? std::string() : Esc(kind) + DOT)
			+ "</span><span id=\"uc-state\"></span><span class=\"an\" id=\"uc-nums\"></span></div><div class=\"uc-rate\" id=\"uc-rate\"></div>"
			"<div class=\"uc-ord\" id=\"uc-ord\"></div>" + (selection.size() == 1 ? "<div id=\"uc-vet\"></div>" : ""));
		lastVeteran.reset();
		Condition(selection);
	}

	void BuildBands() {
		bandsRead.Clear();
		auto* bands = HudKit::El("bands");
		if (bands == nullptr || segments <= 0) return;
		std::string rml;
		for (const char* name: BAND_NAMES) {
			rml += std::string("<div class=\"band hidden\" id=\"band-") + name + "\">";
			for (int k = 1; k <= segments; ++k) rml += "<div class=\"bs" + std::to_string(k) + "\"></div>";
			rml += "</div>";
		}
		bands->SetInnerRML(rml);
	}
	void Band(size_t i, int on) {
		auto* band = HudKit::El(std::string("band-") + BAND_NAMES[i]);
		const bool ready = band != nullptr && segments > 0 && band->GetNumChildren() == segments;
		bandsRead.Set(i, on, ready);
		if (!ready) return;
		band->SetClass("hidden", on < 0);
		for (int k = 0; on >= 0 && k < segments; ++k) band->GetChild(k)->SetClass("f", k < on);
	}

	static void Fit(const char* id, const std::string& line) {
		const auto fit = Core::HudUnitPanel::FitClass(line);
		for (const char* name: {"fit1", "fit2"}) HudKit::Class(id, name, fit == name);
	}
	void Deck(const HudUnitPanelFacts& facts, const std::string& state) {
		const auto& s = facts.summary;
		const bool single = facts.selection.count == 1;
		const auto label = [](const char* key, int n) { return HudData::T(key, {{"n", std::to_string(n)}}); };
		const auto field = [](const char* id, const std::string& value, const std::string& detail = {}) {
			Text(id, Esc(value));
			if (auto* el = HudKit::El(id)) HudKit::Attribute(*el, "tip", value + detail);
		};
		if (!single) field("uc-name", label("hud.unit.units", facts.selection.count));
		const auto line = Core::HudUnitPanel::Capital(single && state != "Active" && state != "Idle" ? state : s.ActivityLine(single));
		// what is built stands with its name in the build panel beside this card; here it has no room
		const auto brief = single && facts.activity.building ? line.substr(0, line.find(DOT)) : line;
		field("uc-state", brief);
		if (auto* el = HudKit::El("uc-state"); el != nullptr && brief != line) HudKit::Attribute(*el, "tip", line);
		Class("uc-state", "idle", line == "Idle");
		Fit("uc-state", brief);
		if (!facts.knownStats) {
			Text("uc-vet", "");
			field("uc-stats", "");
			return;
		}
		Text("uc-vet", single ? s.Chevrons() : Esc(label("hud.unit.veterans", s.veterans)));
		const auto* def = single ? U::Of(L, *lead) : nullptr;
		if (def && def->ProductionFactory()) {
			const auto total = output.Read(*lead);
			if (U::TeamOf(*lead) != M::MyTeam()) field("uc-stats", "");
			else field("uc-stats", label(total.complete ? "hud.unit.built" : "hud.unit.seenbuilt", total.count),
				total.complete ? "" : " (since this view started)");
		} else field("uc-stats", label("hud.unit.kills", s.kills));
	}
	void Condition(const std::vector<int>& selection) {
		if (!lead || selection.empty() || HudKit::El("uc-nums") == nullptr) {
			if (Bulkhead()) bandsRead.Clear();
			return;
		}
		const bool deck = Bulkhead();
		const auto facts = ReadHudUnitPanel(L, *lead, deck);
		if (!facts) {
			if (deck) {
				Card({});                 // never retain the previous view's counters when access is lost
				shownSig.reset();
			}
			return;
		}
		if (deck) Class("bands", "hidden", false);
		const auto c = P::Read(facts->selection, facts->activity, segments);
		std::string numbers = std::string(deck ? "" : DOT) + "HP " + Short(facts->selection.hp) + "/" + Short(facts->selection.maxHp);
		if (c.lit[1] >= 0) numbers += std::string(DOT) + "SH " + Short(facts->selection.shield);
		if (const auto* d = U::Of(L, *lead); d != nullptr && selection.size() == 1) {   // leaf 18-158: the tank
			if (const float tank = d->Number("spc_fuel_capacity").value_or(0.0f); tank > 0.0f) {   // seconds (SPC-012)
				// the original's unitview: FuelUseTime x fuel ratio as mm:ss, floored (FormatTime)
				const int left = static_cast<int>(std::clamp(U::Rule(*lead, "spc_fuel").value_or(tank), 0.0f, tank));
				char clock[16];
				std::snprintf(clock, sizeof(clock), "%02d:%02d", left / 60, left % 60);
				numbers += std::string(DOT) + "FUEL " + clock;
			}
		}
		if (c.jobPercent) numbers += std::string(DOT) + "JOB " + std::to_string(*c.jobPercent) + "%";
		Text("uc-nums", numbers);
		if (deck) Fit("uc-nums", numbers);
		if (deck) if (auto* el = HudKit::El("uc-nums")) HudKit::Attribute(*el, "tip", numbers);
		if (!deck) {
			Text("uc-state", Esc(c.state));
			if (selection.size() > 1) Text("uc-cnt", "x" + std::to_string(selection.size()));
		}
		for (size_t i = 0; i < BAND_NAMES.size(); ++i) Band(i, c.lit[i]);
		Class("band-hp", "bad", c.critical);
		if (deck) Class("band-sh", "dim", c.dimShield);
		else if (auto* shield = HudKit::El("band-sh"); shield != nullptr && c.lit[1] >= 0)
			HudKit::Style(*shield, "opacity", c.dimShield ? "0.4" : "1");   // DESIGN (2026-10-30 shields review)
		if (deck) return Deck(*facts, c.state);
		const auto* def = U::Of(L, *lead);
		if (selection.size() != 1 || def == nullptr) {
			Text("uc-rate", "");
			Text("uc-ord", "");
			return;
		}
		Text("uc-rate", K::RateLine(*def));
		if (facts->activity.job) Text("uc-ord", "");
		else OrderLine();
		auto section = ReadHudVeterancy(*lead);
		auto* e = HudKit::El("uc-vet");
		if (e == nullptr || section == lastVeteran) return;
		e->SetInnerRML(section);
		lastVeteran = std::move(section);
	}
	void OrderLine() const {                  // the current order with its icon
		const auto orders = U::ShownOrders(L, *lead, 1);
		if (orders.empty()) {
			Text("uc-ord", "");   // uc-state already owns the idle indicator
			return;
		}
		const auto& o = orders.front();
		bool assist = false;
		if (o.id == U::CMD_GUARD_ID && !o.params.empty()) {
			const auto* target = U::Of(L, static_cast<int>(o.params.front()));
			assist = target != nullptr && target->buildSpeed > 0.0f;
		}
		if (const auto* named = K::NamedOrder(o.id, assist)) Text("uc-ord", K::OrderIcon(*named) + named->label);
		else if (o.id < 0) {
			const auto* built = U::Find(-o.id);
			Text("uc-ord", "Build " + Esc(built == nullptr ? "#" + std::to_string(-o.id) : HudData::UnitName(built->name, built->title)));
		} else {
			const auto name = U::CommandName(o.id);
			Text("uc-ord", Esc(name.empty() ? "Order " + std::to_string(o.id) : name));
		}
	}

	// the hovered tile's name and its first key
	void Hint() {
		if (!T::Allowed(hidden, !ProfileIs("tooltips", false))) return SetHint(std::nullopt);
		for (auto* e = HudKit::Hover(); e != nullptr && e->GetId() != "orders-grid"; e = e->GetParentNode()) {
			if (e->GetParentNode() == nullptr || e->GetParentNode()->GetId() != "orders-grid") continue;
			const auto name = e->GetAttribute<Rml::String>("data-name", "");
			if (name.empty()) continue;
			if (e->IsClassSet("r2t") && !e->IsClassSet("pl")) break;   // a tile that did not fit
			const auto action = e->GetAttribute<Rml::String>("data-action", "");
			hintName = name;
			const auto known = keys.find(action);
			SetHint(known != keys.end() && !known->second.empty() ? name + "  " + known->second : name);
			hintAction = action;
			if (!action.empty()) Call("WG.hudNative.Ask", {std::string(NAME), "key:" + action, std::string("key"), std::string(action)});
			return;
		}
		SetHint(std::nullopt);
	}
	void SetHint(const std::optional<std::string>& text, bool keepDelay = false) {
		if (!text) {
			hintAction.clear();
			if (!keepDelay) hintSince.reset();
		}
		if (text == hint) return;
		hint = text;
		auto* e = HudKit::El("arc-hint");
		if (e == nullptr) return;
		e->SetInnerRML(text ? Esc(*text) : std::string());
		e->SetClass("hidden", !text);
	}

	P::BandCache bandsRead;
	std::map<std::string, std::string> keys;
	std::optional<std::string> shownSig, lastVeteran, hint;
	std::optional<float> hintSince;
	std::string hintName, hintAction;
	std::optional<int> lead;
	std::optional<bool> alt;
	int segments = 0, wanted = 0, epoch = 0;
	float since = REFRESH;
	uint32_t seenOrders = 0;   // item 7: the order stamp at the last refresh
	P::FactoryOutput output;
	P::SummaryClock totalsClock;
	K::OnBeat cardBeat;
	float unread = 0.0f;   // seconds totalsClock has still to be told
	bool cardDirty = false, fullView = false;
	int lastFrame = -1, lastTeam = -1;
};

} // namespace

KT1_REGISTER_SYSTEM(HudUnitPanel, 8010, HudUnitPanel)

} // namespace KT1
