/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Mixed selection: one compact portrait and count per type, including idle/busy and low fuel groups.
// Left click keeps the type, right click removes all or part of it.
// Below them the units the selection carries: a click marks one for the unload that the next ground click gives.
// Replaces:   code/LuaUI/Widgets/hud_strip.lua
// Switch:     mod option kt1_hudstrip. Unsynced
// Reads:      the selection, the units' health and shield rules parameters, unit definitions, the icon lexicon's markup
// Lua:        WG.hudStrip { Click, Left, Narrow, MaxTiles }

#include "Game/KT1/Core/Front/OptionChoices.h"
#include "Game/KT1/Core/HudBuild/Menu.h"
#include "Game/KT1/Core/HudSelect/CarriedMarks.h"
#include "Game/KT1/Core/HudSelect/SelectionGrid.h"
#include "Game/KT1/Core/HudStrip/Types.h"
#include "Game/KT1/Host/DrawView.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "Game/KT1/Host/HudIcons.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudStores.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/KT1Register.h"
#include "Sim/Units/CommandAI/Command.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>

namespace KT1 {
namespace {

namespace M = HudMatch;
namespace U = HudUnits;
namespace D = Core::HudStrip;
using Core::HudKit::Esc;
using Core::HudKit::Fmt;
using Core::HudKit::Thousands;
using HudKit::Class;

constexpr float LEFT_MIN = 320.0f, WIDTH = 640.0f;   // DESIGN: dp, the strip's least left edge and its width (tools/ui/hudstyle/gen_hud_skin.py)
constexpr int TILES = 12;                 // DESIGN: first row
constexpr int FACE_PX = 27;               // DESIGN: strategic fallback for defs without a portrait
constexpr int PICTURE = 39;               // DESIGN: dp of a tile's picture (skin/hud_glass.rcss)
constexpr float EVERY = 0.25f;            // DESIGN: seconds
constexpr float HEALTHY = 0.75f, CRITICAL = 0.25f;     // PARITY ui/game/unitview.lua:529-531 (green above 0.75, red at 0.25 or below), as the info card
constexpr const char* SHIELD_DIM = "0.4"; // DESIGN (2026-10-30, shields-review): a shield bar whose shields are all down
int Whole(float v) { return static_cast<int>(std::floor(v + 0.5f)); }   // DESIGN: rounding
std::string Id(const char* name, size_t i) { return name + std::to_string(i + 1); }

using Total = D::Health;

class HudStrip final: public HudKit::Panel {
public:
	HudStrip(): Panel(PanelInfo("HudStrip", "LuaUI/Widgets/hud_strip.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-39, {   // DESIGN: the widget's layer
			{"on", "selection", "refresh"},
			{"on", "layout", "layout"},
			{"callin", "ViewResize", "layout"},
			{"callin", "KeyPress", "key"},
			{"callin", "CommandNotify", "order", {"~3"}},
			{"api", "hudStrip.Click", "click"},
			{"api", "hudStrip.Left", "left"},
			{"api", "hudStrip.Narrow", "narrow"},
			{"api", "hudStrip.MaxTiles", "most"},
		}};
	}
	void Attach() override {
		if (!HudKit::El("ss-modal")) return;
		OnClick("ss-cancel", [this] { Close(); });
		OnClick("ss-select", [this] { Apply(); });
		OnClick("ss-save", [this] {
			if (!open || !canSave || !Current()) return;
			Close();
			Call("WG.hudTemplates.Save");
		});
	}
	void Taken() override {
		open = false;
		picks = {};
		previous.clear();
		drawn.clear();
		choices.clear();
		narrow.reset();
		key.reset();
		since = EVERY;
		Place();
	}
	void Update(float dt) override {
		if (!marks.Empty()) Watch();
		since += dt;
		if (since < EVERY) return;
		since = 0.0f;
		Place();
		const auto units = Selection();
		if (Bulkhead()) return UpdateDeck(units);
		const auto now = Key(units);
		if (key != now) {
			key = now;
			tiles.clear();
			carried = Carried();
			const bool marked = !marks.Empty();
			marks.Keep(carried);
			if (marked && marks.Empty()) Input::Disarm();   // else the click would set everything down
			canSave = false;
			Show("selstrip", !units.empty());
			if (!units.empty()) {
				Tiles(units);
				Render();
				Call("WG.hudNative.Ask", {std::string(Info().name), std::string("save"), std::string("panel"), std::string("HudTemplates"), std::string("cansave")});
			}
		} else if (!tiles.empty()) Counts(units);
		if (!tiles.empty()) Bars();
	}
	int Event(const std::string& name) override {
		if (name == "close") { Close(); return 0; }
		if (name == "key") {
			constexpr int ESCAPE = 27;    // DESIGN: key code
			if (!open || static_cast<int>(ArgNumber(0)) != ESCAPE) return 0;
			Close();
			lua_pushboolean(L, true);
			return 1;
		}
		if (name == "refresh") {
			key.reset();
			since = EVERY;
		} else if (name == "layout") {
			narrow.reset();
			since = EVERY;
		} else if (name == "answer") {               // a template can be made of the selection
			if (ArgBool(1) == canSave) return 0;
			canSave = ArgBool(1);
			if (Bulkhead()) { PaintDeck(); return 0; }
			Render();
			Bars();
		} else if (name == "click") Click(static_cast<size_t>(ArgNumber(0)) - 1, static_cast<int>(ArgNumber(1)));
		else if (name == "order") {
			lua_pushboolean(L, Order());
			return 1;
		} else if (name == "left") lua_pushnumber(L, Left());
		else if (name == "most") lua_pushinteger(L, TILES);
		else if (name == "narrow") lua_pushboolean(L, narrow.value_or(false));
		else return 0;
		return name == "left" || name == "most" || name == "narrow" ? 1 : 0;
	}

private:
	struct Tile {
		std::vector<int> units;
		int def = 0;
		bool split = false, busy = false, low = false;   // Glass keeps low fuel on a separate tile
		Total totals{};
		D::Type Type() const { return D::Key(def, split, busy); }
	};

	static std::vector<int> Selection() {
		auto out = M::Selection();
		for (const int u: hudInspected)
			if (U::Valid(u) && U::Seen(u).hasBuild && std::find(out.begin(), out.end(), u) == out.end()) out.push_back(u);
		return out;
	}
	static bool Editing() {
		const auto* hud = HudKit::El("hud");
		return hud && hud->IsClassSet("edit");
	}
	bool Current() const { return D::SameSelection(previous, Selection(), U::Valid); }

	// Bulkhead samples each selected unit once. Do not rescan the roster to
	// open the chooser or rebuild either document on a health or count change.
	void UpdateDeck(const std::vector<int>& units) {
		if (open && (Editing() || !D::SameSelection(previous, units, U::Valid))) Close();
		const bool changed = !key || units != previous;
		previous = units;
		key = "deck";
		const bool split = ProfileIs("idlebusysplit", true);
		std::map<D::Type, size_t> index;
		const DrawView view;
		tiles.clear();
		carried.clear();
		for (const int u: units) {
			UnitStatus seen;
			if (!view.Status(u, seen) || !seen.defId) continue;
			const auto* d = U::Find(seen.defId);
			if (!d) continue;
			const bool separate = split && d->builder && d->canMove && !d->factory && seen.hasOrders;
			const bool busy = separate && seen.commandCount > 0;
			const auto [at, fresh] = index.emplace(D::Key(seen.defId, separate, busy), tiles.size());
			if (fresh) tiles.push_back({{}, seen.defId, separate, busy});
			auto& t = tiles[at->second];
			t.units.push_back(u);
			t.totals.Add(seen.health, seen.maxHealth, seen.hasOrders && seen.idle && d->canMove && !d->factory,
				d->params.contains("spc_fuel_capacity") && Low(u));
			if (d->params.contains("shd_max_health"))
				if (const auto hp = U::Rule(u, "shield_health"))
					t.totals.Shield(*hp, d->Number("shd_max_health").value_or(0.0f), U::Rule(u, "shield_up") == 1.0f);
			if ((d->transportCapacity > 0 || d->params.contains("spc_carry_storage_slots")) && U::Selected(u)) {
				for (const int rider: U::Aboard(L, u))
					if (const auto* passenger = U::Of(L, rider); passenger && passenger->canMove) carried.push_back({u, rider});
			}
		}
		// Keep a stable type order while members die. A count-only change must
		// not move another tile under the pointer during a press.
		const auto rank = [](const Tile& t) { return Core::HudSelect::Grid::Order(BucketOf(t.def), Tech(t.def), 0, t.def, t.busy); };
		std::sort(tiles.begin(), tiles.end(), [&](const Tile& a, const Tile& b) { return rank(a) < rank(b); });
		const bool armed = !marks.Empty();
		marks.Keep(carried);
		if (armed && marks.Empty()) Input::Disarm();
		if (tiles.empty()) {
			Close();
			if (!drawn.empty()) Show("selstrip", false);
			drawn.clear();
			canSave = false;
			return;
		}
		if (drawn.empty()) Show("selstrip", true);
		if (changed) Call("WG.hudNative.Ask", {std::string(Info().name), std::string("save"), std::string("panel"), std::string("HudTemplates"), std::string("cansave")});
		PaintDeck();
	}
	void PaintDeck() {
		if (tiles.empty()) return;
		std::string signature = ProfileChoice("buildstrategic");
		for (const auto& tile: tiles) signature += ":" + std::to_string(tile.def) + "/" + std::to_string(tile.Type().second);
		const auto list = signature;
		if (canSave && !D::Overflow(tiles.size())) signature += "+";
		for (const auto& rider: carried) signature += "c" + std::to_string(rider.carrier) + "/" + std::to_string(rider.unit);
		if (signature != drawn) {
			drawn = std::move(signature);
			Render();
		}
		for (size_t i = 0; i < D::Shown(tiles.size()); ++i) {
			const auto& row = tiles[i];
			HudKit::Text(Id("ss-n", i), std::to_string(row.units.size()));
			Fills(row.totals, Id("ss-hp", i), Id("ss-shw", i), Id("ss-sh", i));
			Class(Id("ss-b", i), "hidden", !row.totals.idle);
			Class(Id("ss-f", i), "hidden", !row.totals.fuel);
		}
		if (!open) return;
		if (choices != list) {
			std::set<D::Type> present;
			std::string rml;
			for (size_t i = 0; i < tiles.size(); ++i) {
				const auto& tile = tiles[i];
				present.insert(tile.Type());
				const auto* def = U::Find(tile.def);
				auto title = Esc(HudData::UnitName(def->name, def->title));
				if (tile.split) title += tile.busy ? " (busy)" : " (idle)";
				rml += "<div class=\"ss-choice\" id=\"" + Id("ss-choice", i) + "\" tip=\"" + title + "\">" + Face(tile.def)
					+ "<span class=\"ss-name\">" + title + "</span><span class=\"ss-n\" id=\"" + Id("ss-qn", i)
					+ "\"></span><div class=\"ss-bar\"><div class=\"ss-fill\" id=\"" + Id("ss-qhp", i) + "\"></div></div></div>";
			}
			picks.Keep(present);
			HudKit::Text("ss-list", rml);
			choices = list;
			for (size_t i = 0; i < tiles.size(); ++i) OnClick(Id("ss-choice", i), [this, k = tiles[i].Type(), i] {
				if (!open || i >= tiles.size() || tiles[i].Type() != k) return;
				picks.Toggle(k);
				Class(Id("ss-choice", i), "chosen", picks.Has(k));
				Class("ss-select", "disabled", picks.kinds.empty());
			});
		}
		for (size_t i = 0; i < tiles.size(); ++i) {
			const auto& t = tiles[i];
			Class(Id("ss-choice", i), "chosen", picks.Has(t.Type()));
			HudKit::Text(Id("ss-qn", i), std::to_string(t.units.size()));
			Fill(Id("ss-qhp", i), Part(t.totals.health, t.totals.most), false);
		}
		Class("ss-select", "disabled", picks.kinds.empty());
		Class("ss-save", "hidden", !canSave);
	}
	void Open() {
		if (open || Editing() || !D::NeedsPicker(tiles.size(), canSave) || !Current() || !HudKit::El("ss-modal")) return;
		Call("WG.hudNative.OpenModal", {std::string(Info().name), std::string("ss-modal"), std::string("close")});
		Class("backdrop", "chooser", true);
		open = true;
		if (auto* list = HudKit::El("ss-list")) list->SetScrollTop(0.0f);
		PaintDeck();
	}
	void Close() {
		if (!open) return;
		open = false;
		picks = {};
		Class("backdrop", "chooser", false);
		Call("WG.hudModal.Closed", {std::string("ss-modal")});
	}
	void Apply() {
		if (!open || picks.kinds.empty()) return;
		UpdateDeck(Selection());   // drop dead units and stale choices before selecting
		if (!open) return;
		std::vector<int> keep;
		for (const auto& t: tiles)
			if (picks.Has(t.Type())) for (int u: t.units)
				if (U::Selected(u) && U::Selectable(u) && U::CanSelectTeam(U::TeamOf(u))) keep.push_back(u);
		Close();
		if (!keep.empty()) U::Select(L, keep);
	}
	// Changing quantities only updates the text. A new kind or status changes the grid.
	std::string Key(const std::vector<int>& units) const {
		std::string out;

		std::set<std::pair<int, int>> kinds;
		for (const int u: units) if (const int def = U::Seen(u).def) kinds.emplace(def, Sub(u));
		out = ProfileIs("idlebusysplit", true) ? "split:" : "g:";
		for (const auto& [def, sub]: kinds) out += std::to_string(def) + ":" + std::to_string(sub) + ",";
		out += ProfileChoice("buildstrategic") + ",";
		for (const auto& a: Carried()) out += "c" + std::to_string(a.unit);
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
		std::map<std::pair<int, int>, size_t> place;
		for (const int u: units) {
			const int def = U::Seen(u).def;
			if (def == 0) continue;
			const int sub = Sub(u);
			const auto [at, fresh] = place.emplace(std::make_pair(def, sub), tiles.size());
			if (fresh) tiles.push_back({{}, def, sub != 2 && Split(u), sub == 1, sub == 2});
			tiles[at->second].units.push_back(u);
		}
		// PARITY (audit-selection-panel): class buckets first, then lowest tech (17-189), then the most
		const auto key = [](const Tile& t) {
			return Core::HudSelect::Grid::Order(t.low ? Core::HudSelect::Grid::LOW_FUEL : BucketOf(t.def), Tech(t.def), t.units.size(), t.def, t.busy);
		};
		std::sort(tiles.begin(), tiles.end(), [&](const Tile& a, const Tile& b) { return key(a) < key(b); });
	}
	static Core::HudSelect::Grid::Bucket BucketOf(int def) {
		const auto* d = U::Find(def);
		if (d == nullptr) return Core::HudSelect::Grid::OTHER;
		Core::HudSelect::Grid::Kind k;
		k.air = d->canFly;
		k.naval = !d->canFly && d->floats && d->canMove;   // DESIGN: our defs carry no naval category; floating movers stand in
		k.land = d->canMove && !k.air && !k.naval;
		k.structure = d->Structure();
		k.construction = d->builder;
		return Core::HudSelect::Grid::BucketOf(k);
	}
	static void CountText(size_t i, size_t count) {
		HudKit::Text(Id("ss-n", i), Core::HudSelect::Grid::ShowCount(count) ? std::to_string(count) : std::string());
		if (auto* e = HudKit::El(Id("ss-n", i))) HudKit::Style(*e, "visibility", Core::HudSelect::Grid::ShowCount(count) ? "visible" : "hidden");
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
			CountText(i, tiles[i].units.size());
		}
	}
	std::string Face(int kind) const {
		if (const auto* def = U::Find(kind)) {
			const auto file = "unitpics/" + def->name + ".png";
			if (U::FileExists(file)) return "<img class=\"face\" src=\"../../" + Esc(file) + "\"/>"
				+ HudIcons::Corner(kind, PICTURE, Core::Front::StrategicLevel(ProfileChoice("buildstrategic")), Bulkhead());   // PARITY:UI20
		}
		std::string rml = HudIcons::Lexicon(kind, FACE_PX);
		if (rml.empty() && kind != 0) rml = HudIcons::Image(kind, "class=\"face\"");
		return rml;
	}

	// PARITY:UI20 construction.lua:2437-2444: the mobile units aboard the whole selection, carrier by carrier
	std::vector<Core::HudSelect::Aboard> Carried() const {
		std::vector<Core::HudSelect::Aboard> out;
		for (const int carrier: M::Selection())
			for (const int unit: U::Aboard(L, carrier))
				if (const auto* d = U::Of(L, unit); d != nullptr && d->canMove) out.push_back({carrier, unit});
		return out;
	}
	void PaintMarks() const {
		for (size_t i = 0; i < carried.size(); ++i) Class(Id("ss-c", i), "marked", marks.Has(carried[i].unit));
	}
	// the marks last as long as the order they armed and the selection they were made in
	void Watch() {
		const bool armed = U::ActiveId() == CMD_UNLOAD_UNITS, same = M::Selection() == markedIn;
		if (armed && same) return;
		marks.Clear();
		if (armed) Input::Disarm();
		PaintMarks();
	}
	void ClickCarried(size_t i, int button, const Core::HudSelect::Aboard& pressed) {
		if (i >= carried.size() || button != 0 || M::Spectating()) return;
		if (Bulkhead() && (Editing() || open || !Current() || !U::Selected(pressed.carrier)
			|| !D::SameRider(pressed, carried[i], U::Aboard(L, pressed.carrier)))) return;
		marks.Toggle(carried[i].unit);
		markedIn = M::Selection();
		if (marks.Empty()) Input::Disarm();
		else if (U::ActiveId() != CMD_UNLOAD_UNITS) {
			const auto buttons = U::ActiveButtons();
			const auto unload = std::find_if(buttons.begin(), buttons.end(), [](const U::Button& b) { return b.id == CMD_UNLOAD_UNITS && !b.disabled; });
			if (unload == buttons.end()) marks.Clear();
			else U::Arm(unload->index);
		}
		PaintMarks();
	}
	// the armed unload's click; arguments: the order, its place and radius, its coded options last. True: the marked units' orders took it
	bool Order() {
		constexpr int PLACE = 3;             // DESIGN: x, y, z after the order's id
		if (marks.Empty() || static_cast<int>(ArgNumber(0)) != CMD_UNLOAD_UNITS || ArgNil(PLACE + 1)) return false;
		const int last = lua_gettop(L) - FIRST;
		const bool queue = (static_cast<int>(ArgNumber(last)) & Input::SHIFT) != 0;
		marks.Keep(Carried());
		const auto orders = marks.Orders(Carried(), queue);
		for (const auto& o: orders)
			U::Give(L, {o.carrier}, CMD_UNLOAD_UNIT, {ArgNumber(1), ArgNumber(2), ArgNumber(PLACE), static_cast<float>(o.unit)}, o.queued ? U::SHIFT : U::NONE);   // DESIGN: argument places
		marks.Clear();
		Input::Disarm();                     // with Shift the engine would keep the plain unload armed
		PaintMarks();
		return true;
	}
	void Render() {
		auto* strip = HudKit::El("selstrip");
		if (strip == nullptr) return;
		const bool deck = Bulkhead();
		const size_t visible = deck ? D::Shown(tiles.size()) : tiles.size();
		const bool more = deck && D::Overflow(tiles.size());
		const bool picker = deck && D::NeedsPicker(tiles.size(), canSave);
		std::string rml = deck ? "<div class=\"ss-tiles\">" : "<div class=\"ss-side\" id=\"ss-side\"><div class=\"ss-sum\" id=\"ss-sum\"></div>"
			"<div class=\"ss-bar\"><div class=\"ss-fill\" id=\"ss-hp\"></div></div>"
			"<div class=\"ss-bar\" id=\"ss-shwrap\"><div class=\"ss-fill shield\" id=\"ss-sh\"></div></div></div>"
			"<div class=\"ss-tiles\">";
		for (size_t i = 0; i < visible; ++i) {
			const auto& t = tiles[i];
			const auto* def = U::Find(t.def);
			auto title = def == nullptr ? std::string() : Esc(HudData::UnitName(def->name, def->title));
			if (t.low) title += " (low fuel)";
			else if (t.split) title += t.busy ? " (busy)" : " (idle)";
			const int n = static_cast<int>(i) + 1;
			rml += Fmt("<div class=\"ss-tile\" id=\"ss-t%d\" tip=\"%s\">", n, title.c_str()) + Face(t.def)
				+ Fmt("<span class=\"ss-n\" id=\"ss-n%d\">%d</span>", n, static_cast<int>(t.units.size()))
				+ (deck ? Fmt("<span class=\"ss-bdg idle\" id=\"ss-b%d\"></span><span class=\"ss-bdg fuel\" id=\"ss-f%d\"></span>", n, n)
					: Fmt("<span class=\"ss-bdg\" id=\"ss-b%d\"></span>", n))
				+ Fmt("<div class=\"ss-bar\"><div class=\"ss-fill\" id=\"ss-hp%d\"></div></div><div class=\"ss-bar sh\" id=\"ss-shw%d\">"
					"<div class=\"ss-fill shield\" id=\"ss-sh%d\"></div></div></div>", n, n, n);
		}
		if (more) rml += "<div id=\"ss-more\" class=\"ss-tile\" tip=\"Selected units\">...</div>";
		if (deck) rml += "</div>";
		if (!carried.empty()) rml += "<div class=\"ss-cargo\">";
		for (size_t i = 0; i < carried.size(); ++i) {
			const int kind = U::Seen(carried[i].unit).def;
			const auto* def = U::Find(kind);
			rml += "<div class=\"ss-tile\" id=\"" + Id("ss-c", i) + "\" tip=\"" + (def == nullptr ? std::string() : Esc(HudData::UnitName(def->name, def->title)))
				+ "\" tipdesc=\"Aboard. Click, then click the ground to set it down there.\">" + Face(kind) + "</div>";
		}
		if (!carried.empty()) rml += "</div>";
		if (!deck) rml += "</div>";
		if (picker && !more) rml += "<div id=\"ss-choose\" tip=\"Selected units and Save template\">...</div>";
		if (canSave && !picker) rml += "<div class=\"ss-tplrow\"><span class=\"cbtn ss-tpl\" id=\"ss-tpl\" tip=\"Save these structures as a build template\">Save template</span></div>";
		strip->SetInnerRML(rml);
		if (picker) OnClick(more ? "ss-more" : "ss-choose", [this] { Open(); });
		if (!deck) for (size_t i = 0; i < visible; ++i) CountText(i, tiles[i].units.size());
		if (canSave && !picker) OnClick("ss-tpl", [this] { if (!Bulkhead() || (!Editing() && Current())) Call("WG.hudTemplates.Save"); });
		for (size_t i = 0; i < visible; ++i)
			On(Id("ss-t", i), "mousedown", [this, i, type = tiles[i].Type()](const Rml::Dictionary& event) {
				if (Bulkhead() && (i >= tiles.size() || type != tiles[i].Type())) return;
				const auto found = event.find("button");
				Click(i, found == event.end() ? 0 : found->second.Get<int>(0));
			});
		for (size_t i = 0; i < carried.size(); ++i)
			On(Id("ss-c", i), "mousedown", [this, i, pressed = carried[i]](const Rml::Dictionary& event) {
				ClickCarried(i, Rml::Get<int>(event, "button", 0), pressed);
			});
		PaintMarks();
	}
	void Click(size_t i, int button) {
		if (i >= tiles.size()) return;
		if (Bulkhead()) {
			if (open || Editing() || !Current() || i >= D::Shown(tiles.size())) return;
			const auto type = tiles[i].Type();
			UpdateDeck(Selection());    // do not clear selection on an extinct type or act on its successor
			const auto found = std::find_if(tiles.begin(), tiles.end(), [&](const Tile& t) { return t.Type() == type; });
			if (found == tiles.end()) return;
			i = static_cast<size_t>(found - tiles.begin());
		}
		const auto& gone = tiles[i].units;
		if (button == 0) return U::Select(L, gone);
		if (button != 1 && button != 2) return;
		const auto mods = U::Keys();
		const auto option = Profile("improvedesel");
		const auto* improved = std::get_if<bool>(&option);
		const bool fine = Core::HudBuild::FineDrop(improved ? std::optional(*improved) : std::nullopt, button);
		auto remaining = Core::HudBuild::StackDrop(gone.size(), fine, mods.shift, mods.ctrl);
		auto keep = Selection();
		std::erase_if(keep, [&](int u) {
			if (!remaining || std::find(gone.begin(), gone.end(), u) == gone.end()) return false;
			--remaining;
			return true;
		});
		U::Select(L, keep);
	}

	// Our shields (cmb_shields.lua): shield_health and shield_up against the definition's shd_max_health; a collapsed or
	// switched-off shield counts as empty
	static Total Sum(const std::vector<int>& units) {
		Total out;
		for (const int u: units) {
			const auto seen = U::Seen(u);
			out.health += std::clamp(seen.health, 0.0f, std::max(0.0f, seen.maxHealth));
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
		HudKit::Style(*e, "width", HudKit::Number(part * PERCENT, "%.1f") + "%");
		if (shield) return;
		e->SetClass("damaged", part <= HEALTHY && part > CRITICAL);
		e->SetClass("critical", part <= CRITICAL);
	}
	static void Fills(const Total& t, const std::string& health, const std::string& wrap, const std::string& shield) {
		Fill(health, Part(t.health, t.most), false);
		Class(wrap, "hidden", t.shieldMost <= 0.0f);
		if (t.shieldMost <= 0.0f) return;
		Fill(shield, Part(t.shield, t.shieldMost), true);
		if (Bulkhead()) Class(wrap, "dim", !t.up);
		else if (auto* e = HudKit::El(wrap)) HudKit::Style(*e, "opacity", t.up ? "1" : SHIELD_DIM);
	}
	void Bars() {
		std::vector<int> all;
		std::set<int> kinds;
		for (const auto& t: tiles) {
			all.insert(all.end(), t.units.begin(), t.units.end());
			if (t.def != 0) kinds.insert(t.def);
		}
		const auto whole = Sum(all);
		HudKit::Text("ss-sum", Fmt("<span>%d</span> %s", static_cast<int>(all.size()), all.size() == 1 ? "unit" : "units"));
		if (auto* side = HudKit::El("ss-side")) {
			auto tip = Fmt("%d types   Health ", static_cast<int>(kinds.size())) + Thousands(Whole(whole.health)) + " / " + Thousands(Whole(whole.most));
			if (whole.shieldMost > 0.0f) tip += "   Shield " + Thousands(Whole(whole.shield)) + " / " + Thousands(Whole(whole.shieldMost));
			HudKit::Attribute(*side, "tip", tip);
		}
		Fills(whole, "ss-hp", "ss-shwrap", "ss-sh");
		pulse = !pulse;
		for (size_t i = 0; i < tiles.size(); ++i) {
			Fills(Sum(tiles[i].units), Id("ss-hp", i), Id("ss-shw", i), Id("ss-sh", i));
			const auto badge = Badge(tiles[i]);
			HudKit::Class(Id("ss-b", i), "idle", badge == "idle");
			HudKit::Class(Id("ss-b", i), "fuel", badge == "low fuel");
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
	std::vector<int> previous;
	std::string drawn, choices;
	D::Picks picks;
	bool open = false;
	std::vector<Core::HudSelect::Aboard> carried;   // as shown
	Core::HudSelect::CarriedMarks marks;
	std::vector<int> markedIn;            // the selection they were made in
	std::optional<std::string> key;
	std::optional<bool> narrow;
	float since = EVERY;
	bool canSave = false, pulse = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudStrip, 8089, HudStrip)

} // namespace KT1
