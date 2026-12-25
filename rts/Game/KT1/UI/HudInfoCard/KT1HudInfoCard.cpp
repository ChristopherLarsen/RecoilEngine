/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U05: the hover card (code/LuaUI/Widgets/hud_infocard.lua). Step arguments: what it describes (id or nil), its kind ("unit",
// "contact", "feature"), the build detail card shows, not the test hook, the hovered unit, the one selected unit. Event "left", unit, unit def: a unit left my sight. The widget answers
// "lex" (a unit kind's icon markup) and forwards DrawScreen (the plates).

#include "KT1HudPlates.h"

#include "Game/KT1/Core/HudKit/UnitInfo.h"
#include "Game/KT1/Core/HudOrders/Grid.h"
#include "Game/KT1/Host/HudBuilderQueue.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudIcons.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitPanelReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "Sim/Units/CommandAI/Command.h"
#include "lib/lua/include/LuaInclude.h"

#include <set>
#include <tuple>

namespace KT1 {
namespace {

namespace K = Core::HudKit;
namespace M = HudMatch;
namespace U = HudUnits;
using Core::HudKit::Esc;
using Core::HudKit::Fmt;

constexpr char NAME[] = "HudInfoCard";
constexpr float HEALTHY = 0.75f, CRITICAL = 0.25f; // audit-unit-rollover: the original's health bar colour steps (unitview.lua)
constexpr const char* SHIELD_COLOUR = "#cdd0d9";   // DESIGN: the HUD bars' shield colour
constexpr const char* PROGRESS_COLOUR = "#6fbf73"; // DESIGN
constexpr int ORDERS_READ = 8;            // PLACEHOLDER: orders read for the focus and guards rows
constexpr int ICON = 48;                  // DESIGN: dp, the card's icon
constexpr size_t NAME_LENGTH = 16;        // DESIGN: the player name's shown length
constexpr float LOW_FUEL = 0.19f;         // DESIGN (2026-11-10): the measured low-fuel fraction where the unit sets none
enum class Field { Own, Ally, Enemy };

int PercentDown(float part) { return static_cast<int>(std::floor(100.0f * part)); }   // DESIGN: per cent
std::string Action(const char* id, const std::string& text) { return std::string("<div class=\"ic-action\" id=\"") + id + "\">" + text + "</div>"; }

class HudInfoCard final: public HudKit::Panel {
public:
	HudInfoCard(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_infocard.lua (hover card)")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-60, {   // DESIGN: the widget's layer
			{"lua", "infocard", ""},
			{"step", "", "", {"hudInfoData.Id", "hudInfoData.Kind", "hudInfoData.Detail", "hudInfoData.Hovering", "hudInfoData.Over", "hudInfoData.Single"}},
			{"callin", "UnitLeftLos", "leftlos"},
			{"callin", "UnitDestroyed", "died"},
			{"callin", "DrawScreen", "screen"},
			{"callin", "MousePress", "press"},
			{"api", "hudInfo.Shown", "shown"},
		}};
	}
	void Taken() override {
		lastMarkup.reset();
		shownOn.reset();
	}
	void Update(float dt) override {
		if (seenBy != M::MyAllyTeam()) {
			seenBy = M::MyAllyTeam();
			seen.clear();
		}
		id.reset();
		if (!ArgNil(0)) id = static_cast<int>(ArgNumber(0));
		kind = ArgString(1);
		detail = ArgBool(2);              // DESIGN: argument place
		hover = ArgBool(3);               // DESIGN: argument place
		detailed = Truthy("udmore");
		single.reset();
		if (!ArgNil(5)) single = static_cast<int>(ArgNumber(5));           // DESIGN: argument place
		std::optional<int> over;
		if (!ArgNil(4) && !hidden && !detail) over = static_cast<int>(ArgNumber(4));   // DESIGN: argument place
		auto mode = ProfileString("hoverqueue");
		queue.Update(L, dt, over, mode.empty() ? "spectator" : mode, single);
		notes.Update(L, dt);
		Render();
	}
	int Event(const std::string& name) override {
		if (name == "screen") Screen();
		else if (name == "press") {
			lua_pushboolean(L, Press(ArgNumber(0), ArgNumber(1), static_cast<int>(ArgNumber(2))));   // DESIGN: x, y, button
			return 1;
		}
		else if (name == "leftlos") {              // the call-in: the unit, its team, the ally team that lost it, the kind it saw
			enum Place { UNIT, TEAM, ALLY, KIND }; // DESIGN: argument places
			if (static_cast<int>(ArgNumber(ALLY)) == M::MyAllyTeam()) seen[static_cast<int>(ArgNumber(UNIT))] = {M::Frame(), static_cast<int>(ArgNumber(KIND))};
		} else if (name == "left") seen[static_cast<int>(ArgNumber(0))] = {M::Frame(), static_cast<int>(ArgNumber(1))};
		else if (name == "died") seen.erase(static_cast<int>(ArgNumber(0)));
		else if (name == "shown") {
			if (shown.empty()) lua_pushnil(L);
			else if (shown == "unit") lua_pushnumber(L, *id);
			else lua_pushlstring(L, shown.data(), shown.size());
			return 1;
		}
		return 0;
	}

private:
	void Screen() {                       // the plates
		const float s = Scale();
		cargo.clear();
		if (!hidden) {
			const auto* def = single && HudPlates::Ours(*single) ? U::Of(L, *single) : nullptr;
			if (def != nullptr && HudPlates::Slots(*def)) HudPlates::Cargo(L, *single, *def, !shown.empty(), s, cargo);
			if (def != nullptr && def->params.contains("spc_silo_kind")) HudPlates::Silo(L, *single, *def, !shown.empty(), s);
			notes.Draw(L, s);
			queue.Draw(s);
		}
		HudDraw::End();
	}
	// a left click on a carried unit's picture: the transport puts that one down where it is (Shift: after its orders)
	bool Press(float x, float y, int button) {
		if (button != 1 || hidden || M::Spectating()) return false;
		for (const auto& c: cargo) {
			if (x < c.box.x0 || x > c.box.x1 || y < c.box.y0 || y > c.box.y1) continue;
			if (!U::Selected(c.transport) || U::Transporter(c.unit) != c.transport) return false;
			const auto at = HudSites::Place(L, c.transport);
			if (!at) return false;
			U::Give(L, {c.transport}, CMD_UNLOAD_UNIT, {at->x, at->y, at->z, static_cast<float>(c.unit)}, U::Keys().shift ? U::SHIFT : U::NONE);
			return true;
		}
		return false;
	}
	// What the card says changes with the simulation, so between two steps the last text stands. Orders also reach the units
	// of a paused match, and names come with messages: hence the time as well.
	bool Stale() {
		constexpr float LONGEST = 0.1f;   // DESIGN: seconds a text may stand while the simulation does not move
		const auto now = std::make_tuple(M::Frame(), id, kind);
		const float at = HudKit::Now();
		if (lastMarkup && composedFor == now && at - composedAt < LONGEST) return false;
		composedFor = now;
		composedAt = at;
		return true;
	}
	void Render() {
		std::string rml;
		const bool stale = Stale();
		if (stale) rml = Compose();
		const bool on = !shown.empty() && !detail;
		auto* e = HudKit::El("info");
		if (stale && !shown.empty() && e != nullptr && rml != lastMarkup) {
			e->SetInnerRML(rml);
			lastMarkup = std::move(rml);
		}
		if (on != shownOn || (e != nullptr && e->IsClassSet("hidden") == (on && !hidden))) Show("info", on);
		shownOn = on;
		HudKit::Class("hud", "hover-card", hover && on && !hidden);   // hover takes the unit panel's place
	}
	std::string Compose() {               // the card's markup; sets what it shows
		std::string rml;
		shown.clear();
		if (id && kind == "feature") {
			rml = FeatureCard();
			if (!rml.empty()) shown = "feature:" + std::to_string(*id);
		} else if (id) {
			const auto* def = kind == "contact" ? nullptr : U::Of(L, *id);
			const auto facts = U::Seen(*id);
			if (def != nullptr && facts.valid && facts.hasBuild) {
				shown = "unit";
				rml = UnitCard(*def, facts);
			} else {
				rml = kind == "contact" ? ContactCard() : std::string();
				shown = rml.empty() ? "unknown" : "contact";
				if (rml.empty()) rml = "<div class=\"ic-port\" id=\"ic-port\"><div class=\"face\">?</div></div><div class=\"ic-name\">Unknown unit</div>";   // leaf 18-167: the generic mark
			}
		}
		return rml;
	}

	std::string FeatureCard() {
		const auto f = U::FeatureOf(L, *id);
		if (!f) return {};
		std::string out = "<div class=\"ic-name\">" + Esc(f->name) + "</div>";
		if (f->reclaimable) out += "<div class=\"ic-row\" id=\"ic-reclaim\"><span class=\"ic-cell ic-r1\">Reclaim: Material " + K::CardFigure(f->metal)
			+ "</span><span class=\"ic-cell ic-r2\">Power " + K::CardFigure(f->energy) + "</span></div>";
		return out;
	}
	std::string ContactCard() {           // what is known of a radar contact; empty: nothing
		const auto last = seen.find(*id);
		const auto* def = U::Of(L, *id);
		if (def == nullptr && last != seen.end()) def = U::Find(last->second.def);
		if (def == nullptr) return {};
		std::string out = "<div class=\"ic-name\">" + Esc(def->title) + "</div><div class=\"ic-desc\" id=\"ic-contact\">Radar contact</div>";
		if (last != seen.end()) out += Action("ic-seen", "Last seen " + K::Age(static_cast<float>(M::Frame() - last->second.frame) / M::FramesPerSecond()));
		return out;
	}

	std::string UnitCard(const U::Def& def, const U::Facts& facts) {
		const int u = *id;
		const auto field = facts.team == M::MyTeam() ? Field::Own : M::Allied(facts.team, M::MyTeam()) ? Field::Ally : Field::Enemy;
		const float most = std::max(0.0f, facts.maxHealth), hp = std::clamp(facts.health, 0.0f, most);
		const auto tier = def.params.contains("tier") ? def.Param("tier") : def.Param("techlevel");
		std::string out;
		const auto picture = "unitpics/" + def.name + ".png";
		const auto face = U::FileExists(picture) ? "<img class=\"face pic\" src=\"../../" + picture + "\"/>" : HudIcons::Lexicon(def.id, ICON);
		if (!face.empty()) out += "<div class=\"ic-port\" id=\"ic-port\">" + face + "</div>";
		if (field != Field::Own) out += OwnerLine(facts.team);
		const auto given = U::GivenName(u);
		out += "<div class=\"ic-name\">" + Esc(given.empty() ? def.title : given) + (tier.empty() ? std::string() : "  T" + Esc(tier)) + "</div>";
		auto line = K::ClassLine(def);
		if (line.empty() && !def.tooltip.empty() && !def.tooltip.ends_with("(development roster)")) line = (tier.empty() ? std::string() : "T" + tier + " ") + def.tooltip;
		if (!line.empty()) out += "<div class=\"ic-desc\">" + Esc(line) + "</div>";
		if (const auto text = HudData::UnitText(def.name, "desc"); !text.empty()) out += "<div class=\"ic-desc\" id=\"ic-text\">" + Esc(text) + "</div>";   // leaf 18-146
		out += Core::HudOrders::InstalledRow(U::TextParam(u, "cmd_installed"), HudData::Plain);
		if (most > 0.0f) {
			const float part = hp / most;
			out += Fmt("<div class=\"ic-bar\"><div class=\"ic-bar-fill %s\" style=\"width: %d%%;\"></div></div>",
				part > HEALTHY ? "healthy" : part > CRITICAL ? "damaged" : "critical", PercentDown(part));
			out += "<div class=\"ic-hp\">" + K::HealthLine(hp, most, def.autoHeal + U::Rule(u, "vet_regen").value_or(0.0f)
				+ U::Rule(u, "kt1_upgrade_regen").value_or(0.0f), detailed) + "</div>";
		}
		const float shieldMost = def.Number("shd_max_health").value_or(0.0f);
		if (const auto fill = K::ShieldFill(U::Rule(u, "shield_health"), shieldMost, U::Rule(u, "shield_up") == 1.0f)) {
			out += K::Bar("ic-shield", *fill, SHIELD_COLOUR, 4);   // DESIGN: the bar's dp
			if (const auto line = K::ShieldLine(*fill, shieldMost, def.Number("shd_regen_rate").value_or(0.0f), detailed); !line.empty())
				out += "<div class=\"ic-hp\" id=\"ic-shield-n\">" + line + "</div>";
		}
		// PARITY:lua ui/game/unitview.lua:271-279 (option gui_detailed_unitview): a build rate; an own unit's is among its abilities
		if (detailed && field != Field::Own && def.buildSpeed > 0.0f)
			out += "<div class=\"ic-row\" id=\"ic-build\"><span class=\"ic-cell\">Build rate " + K::InfoNumber(def.buildSpeed) + "/s</span></div>";
		out += FuelBar(def) + ProgressRow(facts);
		out += EconomyRow();   // audit-unit-rollover: every seen unit, as the original
		if (field == Field::Own) out += OwnRows(def);
		if (const float kills = U::Rule(u, "kills").value_or(0.0f); kills > 0.0f) out += Fmt("<div class=\"ic-row\" id=\"ic-kills\"><span class=\"ic-cell\">Kills %d</span></div>", static_cast<int>(kills));   // leaf hud-unit-minor: any unit, as the original
		out += ReadHudVeterancy(u);
		if (field != Field::Ally) out += Aims(field == Field::Own);
		if (field == Field::Own && !facts.beingBuilt) out += CurrentAction(def);
		return out;
	}
	// leaf 18-168: another army's unit says whose it is: faction, shortened player name, in the army's colour
	static std::string OwnerLine(int team) {
		const auto army = M::Army(team);
		const auto name = (army && !army->side.empty() ? army->side + "  " : std::string())
			+ Core::HudUnitPanel::ShortName(army ? army->name : "?", NAME_LENGTH);
		return "<div class=\"ic-desc\" id=\"ic-player\"" + (army ? " style=\"color: " + Core::HudKit::Hex(army->rgb) + ";\"" : std::string()) + ">" + Esc(name) + "</div>";
	}
	std::string FuelBar(const U::Def& def) const {
		const float tank = def.Number("spc_fuel_capacity").value_or(0.0f);
		if (tank <= 0.0f) return {};
		const auto remaining = U::Rule(*id, "spc_fuel");
		if (!remaining) return {};
		const float fuel = std::clamp(*remaining / tank, 0.0f, 1.0f);
		const bool low = fuel < def.Number("spc_fuel_low_fraction").value_or(LOW_FUEL);
		return Fmt("<div class=\"ic-bar fuel\" id=\"ic-fuel\"><div class=\"ic-bar-fill fuel%s\" style=\"width: %d%%;\"></div></div>", low ? " low" : "", PercentDown(fuel));
	}
	std::string ProgressRow(const U::Facts& facts) const {
		const auto row = [](const char* word, float part) {
			return Action("ic-prog", Fmt("%s  %d%%", word, K::Percent(part))) + K::Bar("ic-prog-bar", part, PROGRESS_COLOUR, 3);   // DESIGN: the bar's dp
		};
		if (facts.beingBuilt) return row("Under construction", facts.build);
		if (const auto progress = ReadHudUpgrade(*id)) return row("Upgrading", *progress);
		return {};
	}
	std::string EconomyRow() const {
		const auto f = U::ResourcesSeen(L, *id);
		return f ? K::EconomyRow({f->metalMade, f->metalUsed}, {f->energyMade, f->energyUsed}) : std::string();
	}
	std::string OwnRows(const U::Def& def) const {
		const int u = *id;
		std::string out;
		// Abilities already includes build and reclaim rates with their units.
		K::AbilityFacts extra;
		extra.teleport = def.params.contains("teleport");
		std::string cells;
		for (const auto& a: K::Abilities(def, extra)) cells += "<span class=\"ic-cell ic-abil-" + a.key + "\">" + Esc(a.label) + " " + Esc(a.text) + "</span>";
		if (!cells.empty()) out += "<div class=\"ic-row ic-abil\" id=\"ic-abil\">" + cells + "</div>";
		if (!def.params.contains("spc_silo_kind")) return out;
		const auto text = HudPlates::SiloStatus(L, u, def);
		return out + Action("ic-silo", Esc(text.line) + "  (" + Esc(text.word) + ")");
	}
	std::string NameOf(int unit) const {
		const auto* d = U::Of(L, unit);
		return d == nullptr ? std::string() : d->title;
	}
	// what its weapons aim at, the unit its attack order names and the units its guard orders follow
	std::string Aims(bool own) const {
		std::string out, focus;
		if (const auto target = U::Target(L, *id); target && U::Valid(*target)) if (const auto name = NameOf(*target); !name.empty()) out += Action("ic-target", "Target: " + Esc(name));
		if (!own) return out;
		std::vector<std::string> guards;
		for (const auto& o: U::ShownOrders(L, *id, ORDERS_READ)) {
			if (o.params.empty()) continue;
			const int target = static_cast<int>(o.params.front());
			if (o.id == U::CMD_ATTACK_ID && o.params.size() == 1 && focus.empty() && U::Valid(target)) focus = NameOf(target);
			else if (o.id == U::CMD_GUARD_ID && U::Valid(target)) guards.push_back(NameOf(target).empty() ? "?" : NameOf(target));
		}
		if (!focus.empty()) out += Action("ic-focus", "Focus: " + Esc(focus));
		if (!guards.empty()) out += Action("ic-guards", "Guards: " + Esc(K::NameList(guards)));
		return out;
	}
	std::string CurrentAction(const U::Def& def) {
		std::string icon = "<span class=\"ic-ord ic-ord-other\" id=\"ic-ord\"></span> ", text;
		if (const auto building = U::Building(L, *id)) {
			const auto name = NameOf(*building);
			const auto target = U::Seen(*building);
			const auto job = Core::HudUnitPanel::TargetJob(target.build, target.health, target.maxHealth);
			if (target.hasBuild) text = Fmt("%s %s  %d%%", job.repairing ? "Repairing" : "Building", name.empty() ? "?" : name.c_str(), PercentDown(job.part));
			// first-minute 1: the job above counts once; the rest of the build queue waits behind it
			if (const auto queue = HudBuilderQueue::Read(L, *id); !text.empty() && queue.waiting > 0) text += Fmt("  (%d waiting)", queue.waiting);
		} else if (!def.factory && !ReadHudUpgrade(*id)) {
			const auto orders = U::ShownOrders(L, *id, 1);
			const auto queue = orders.empty() || orders.front().id >= 0 ? Core::HudBuild::BuilderQueue{} : HudBuilderQueue::Read(L, *id);
			const auto* next = queue.Primary() == nullptr ? nullptr : U::Find(queue.Primary()->def);
			if (orders.empty()) text = "Idle";
			else if (next != nullptr) text = Fmt("Next: %s  (%d remaining)", next->title.c_str(), queue.Total());   // first-minute 1: not yet under construction
			else {
				const auto& o = orders.front();
				const auto* target = o.id == U::CMD_GUARD_ID && !o.params.empty() ? U::Of(L, static_cast<int>(o.params.front())) : nullptr;
				if (const auto* named = K::NamedOrder(o.id, target != nullptr && target->buildSpeed > 0.0f)) {
					text = named->label;
					icon = K::OrderIcon(*named, " id=\"ic-ord\"");
				} else {
					text = U::CommandName(o.id);
					if (!text.empty()) text = text.substr(0, 1) + K::Lower(text.substr(1));
					// L20230: a build order keeps its unit's title as written ("T1 power generator", not "t1 ...")
					else if (o.id < 0) if (const auto* built = U::Find(-o.id)) text = "Build " + built->title;
					if (text.empty()) text = "Order " + std::to_string(o.id);
				}
			}
		}
		std::string out = text.empty() ? std::string() : "<div class=\"ic-action\">" + icon + Esc(text) + "</div>";
		const auto held = K::HeldLine(U::Rule(*id, "hold_reason"), U::Rule(*id, "reclaim_full"), U::Rule(*id, "work_pct"));
		if (!held.empty()) out += "<div class=\"ic-action ic-held\">" + Esc(held) + "</div>";
		return out;
	}

	struct Sighting { int frame = 0, def = 0; };
	std::map<int, Sighting> seen;         // units that left my sight
	int seenBy = -1;
	std::optional<std::string> lastMarkup;
	std::optional<std::tuple<int, std::optional<int>, std::string>> composedFor;   // the simulation's frame, id, kind
	float composedAt = 0.0f;
	std::optional<bool> shownOn;
	std::optional<int> id, single;        // single: the one selected unit
	std::vector<HudPlates::CargoCell> cargo;
	HudPlates::Notes notes;
	HudPlates::Queue queue;
	std::string kind, shown;              // shown: "unit", "contact", "unknown", "feature:<id>", empty
	bool detail = false, hover = false;
	bool detailed = false;                // PARITY:UI21 options.lua gui_detailed_unitview: the repair rate and the shield's figures
};

} // namespace

KT1_REGISTER_SYSTEM(HudInfoCard, 8030, HudInfoCard)

} // namespace KT1
