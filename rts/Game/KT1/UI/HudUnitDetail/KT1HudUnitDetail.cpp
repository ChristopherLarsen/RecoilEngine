/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The unit detail view (code/LuaUI/Widgets/hud_unitdetail.lua). Step and "open", "toggle", "refresh" argument: the hovered
// unit, else the first selected one (nil: none). Events: those, "close", "soon", "redraw"; "visible" and "body" read it.

#include "Game/KT1/Core/Registry/Switch.h"
#include "Game/KT1/Core/HudOrders/Grid.h"
#include "Game/KT1/Core/HudUnitDetail/Detail.h"
#include "Game/KT1/Data/Number.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitPanelReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace D = Core::HudUnitDetail;
namespace K = Core::HudKit;
namespace U = HudUnits;
using Core::HudKit::Esc;
using Core::HudKit::Whole;

constexpr float REFRESH = 0.25f;          // DESIGN: seconds
constexpr float LOW_HEALTH = 0.3f;        // PLACEHOLDER
constexpr int ORDERS = 6, QUEUE = 40;     // DESIGN: orders shown, orders read for the queue
constexpr int CMD_TELEPORT = 39260;       // DESIGN: unit_cmd_upgrades' order
constexpr char NOTHING[] = "<div class=\"ud-empty\">Select or hover a unit to read its detail.</div>";

class HudUnitDetail final: public HudKit::Panel {
public:
	HudUnitDetail(): Panel(PanelInfo("HudUnitDetail", "LuaUI/Widgets/hud_unitdetail.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-36, {   // DESIGN: the widget's layer
			{"lua", "unitdetail", ""},
			{"step", "", "", {"hudUnitDetail.Target"}},
			{"action", "unitdetail", "keytoggle", {"hudUnitDetail.Target"}},
			{"on", "selection", "soon"},
			{"on", "options", "redraw"},
			{"callin", "SelectionChanged", "soon"},
			{"api", "hudUnitDetail.Open", "open", {"hudUnitDetail.Target"}},
			{"api", "hudUnitDetail.Close", "close"},
			{"api", "hudUnitDetail.Toggle", "toggle", {"hudUnitDetail.Target"}},
			{"api", "hudUnitDetail.Visible", "visible"},
			{"api", "hudUnitDetail.Body", "body"},
			{"api", "hudUnitDetail.Refresh", "refresh", {"hudUnitDetail.Target"}},
			{"api", "hudUnitDetail.OnOptions", "redraw"},
		}};
	}
	void Attach() override {
		OnClick("ud-close", [this] { Open(false); });
	}
	void Taken() override {
		body.reset();
		since = REFRESH;
	}
	void Update(float dt) override {
		ReadTarget();
		if (!shown) return;
		since += dt;
		if (since < REFRESH) return;
		since = 0.0f;
		Render();
	}
	int Event(const std::string& name) override {
		if (name == "open" || name == "toggle" || (name == "keytoggle" && !hidden)) {
			ReadTarget();
			Open(name == "open" || !shown);
		} else if (name == "close") Open(false);
		else if (name == "soon") since = REFRESH;
		else if (name == "redraw") {
			body.reset();
			since = REFRESH;
		} else if (name == "refresh") {
			ReadTarget();
			Render();
		} else if (name == "visible") {
			lua_pushboolean(L, shown);
			return 1;
		} else if (name == "body" && body) {
			lua_pushlstring(L, body->data(), body->size());
			return 1;
		}
		return 0;
	}

private:
	void ReadTarget() {
		const auto previous = target;
		target.reset();
		if (!ArgNil(0)) target = static_cast<int>(ArgNumber(0));
		if (previous != target) since = REFRESH;
	}
	void Open(bool on) {
		shown = on;
		Show("unitdetail", on);
		if (!on) return;
		body.reset();
		since = REFRESH;
		Render();
	}
	void Write(const std::string& title, std::string rml) {
		HudKit::Text("ud-title", title);
		if (rml == body) return;
		HudKit::Text("ud-body", rml);
		body = std::move(rml);
	}
	void Render() {
		if (!shown) return;
		if (!target || !U::Valid(*target)) {
			Write("Unit detail", NOTHING);
			return;
		}
		const auto* def = U::Of(L, *target);
		const auto facts = U::Seen(*target);
		if (def == nullptr || !facts.valid || !facts.hasBuild) {
			Write("Unit detail", NOTHING);
			return;
		}
		const bool brief = ProfileString("udformat") == "brief";
		std::string rml = Identify(*def) + Condition(*def, facts);
		if (const auto rates = K::RateLine(*def); !brief && !rates.empty()) rml += D::Section("Rates", "<div class=\"ud-v\">" + Esc(rates) + "</div>");
		const auto army = HudMatch::Army(facts.team);
		const bool readable = army && (HudMatch::FullView() || army->allyTeam == HudMatch::MyAllyTeam());
		if (readable) rml += WorkGroup(*def, *army) + Orders();
		rml += AbilitiesOf(*def) + D::WeaponsRml(*def);
		if (!brief) rml += Armour(*def) + D::EconomyRml(*def);
		const auto given = U::GivenName(*target);   // 02-089
		if (readable) rml += Queue(*def);
		Write(Esc(given.empty() ? def->title : given), std::move(rml));
	}

	static std::string Identify(const U::Def& def) {
		std::string out = "<div class=\"ud-sec\"><div class=\"ud-name\">" + Esc(def.title) + "</div>";
		if (const auto line = K::ClassLine(def); !line.empty()) out += "<div class=\"ud-class\">" + Esc(line) + "</div>";
		const auto tier = K::ClassOf(def).tier;
		const auto desc = HudData::UnitText(def.name, "desc");
		if (!desc.empty() || !def.tooltip.empty()) out += "<div class=\"ud-desc\">" + Esc((tier ? "T" + std::to_string(*tier) + " " : std::string()) + (desc.empty() ? def.tooltip : desc)) + "</div>";
		return out + "</div>";
	}
	std::string Condition(const U::Def& def, const U::Facts& f) const {
		const int u = *target;
		std::string rows;
		if (f.maxHealth > 0.0f) {
			const float hp = std::clamp(f.health, 0.0f, f.maxHealth);
			rows += D::RowRml({"Health", Whole(hp) + " / " + Whole(f.maxHealth)});
			const float part = hp / f.maxHealth;
			rows += D::BarRml(part < LOW_HEALTH ? "hp low" : "hp", part);
		}
		if (const auto kills = U::Rule(u, "kills"); kills && *kills > 0) rows += D::RowRml({"Kills", Whole(*kills)});
		if (const auto fitted = U::TextParam(u, "cmd_installed"); !fitted.empty()) rows += D::RowRml({"Upgrades", Core::HudOrders::UpgradeNames(fitted, HudData::Plain)});
		if (const float most = def.Number("shd_max_health").value_or(0.0f); most > 0.0f) {
			const float shield = U::Rule(u, "shield_health").value_or(0.0f);
			rows += D::RowRml({"Shield", Whole(shield) + " / " + Whole(most) + (U::Rule(u, "shield_up") == 1.0f ? "" : " (down)")}) + D::BarRml("sh", shield / most);
		}
		if (f.hasBuild && f.build < 1.0f) rows += D::RowRml({"Construction", Whole(100.0f * f.build) + "%"});   // DESIGN: per cent
		if (const auto building = U::Building(L, u)) {
			const auto* d = U::Of(L, *building);
			const auto targetFacts = U::Seen(*building);
			if (targetFacts.hasBuild) {
				const auto job = Core::HudUnitPanel::TargetJob(targetFacts.build, targetFacts.health, targetFacts.maxHealth);
				rows += D::RowRml({job.repairing ? "Repairing" : "Building", (d == nullptr ? std::string("unit") : d->title) + " " + Whole(100.0f * job.part) + "%"});
			}
		} else if (const auto upgrading = ReadHudUpgrade(u)) {
			rows += D::RowRml({"Upgrading", Whole(100.0f * *upgrading) + "%"});
		}
		// leaf 18-179: what an engineer has reclaimed, on one's own units and to spectators
		if (const auto reclaimed = ReadHudReclaim(u); !reclaimed.empty()) rows += D::RowRml({"Reclaimed", reclaimed});
		// leaf 18-181: what is boosting or slowing the unit, by name
		std::string effects;
		const auto effect = [&effects](const std::string& name) { effects += (effects.empty() ? "" : ", ") + name; };
		if (const float level = U::Rule(u, "vet_level").value_or(0.0f); level > 0.0f) effect("Veterancy " + Whole(level));
		if (const auto adjacent = U::TextParam(u, "kt1_adjacency"); !adjacent.empty()) effect("Adjacency: " + adjacent);
		if (U::Stunned(u)) effect("Stunned");
		if (!effects.empty()) rows += D::RowRml({"Effects", effects});
		const auto enhanced = Profile("udenhanced");
		const auto* on = std::get_if<bool>(&enhanced);
		if (on != nullptr && *on) for (const auto& row: D::Regen(def)) rows += D::RowRml(row);
		return D::Section("Condition", rows);
	}
	// 18-148: read only the inspected army's allied builders and its actual cargo.
	std::string WorkGroup(const U::Def& def, const HudArmy& owner) const {
		std::string rows;
		const int unit = *target;
		std::vector<std::string> cargo;
		for (const int id : U::CarriedIds(L, unit)) {
			if (const auto* carried = U::Of(L, id)) {
				const auto given = U::GivenName(id);
				cargo.push_back(given.empty() ? carried->title : given);
			}
		}
		if (!cargo.empty()) rows += D::RowRml({"Cargo", K::NameList(cargo)});
		if (def.builder || def.factory || U::Seen(unit).beingBuilt) {
			std::vector<std::string> helpers;
			const auto job = U::Building(L, unit);
			for (const auto& army : HudMatch::Armies()) {
				if (army.gaia || army.allyTeam != owner.allyTeam) continue;
				for (const int id : U::OfTeam(army.team)) {
					if (id == unit) continue;
					const auto* d = U::Of(L, id);
					if (d == nullptr || (!d->builder && !d->factory)) continue;
					const auto working = U::Building(L, id);
					bool assists = working == unit || (job && working == job);
					if (!assists) for (const auto& o : U::Orders(L, id, ORDERS)) {
						if (o.params.size() == 1) {
							const int other = static_cast<int>(o.params.front());
							assists = (o.id == U::CMD_GUARD_ID && other == unit)
								|| (o.id == U::CMD_REPAIR_ID && (other == unit || job == other));
						}
						if (assists || !o.internal) break;
					}
					if (assists) helpers.push_back(d->title);
				}
			}
			if (!helpers.empty()) rows += D::RowRml({"Assisting", K::NameList(helpers)});
		}
		return rows.empty() ? rows : D::Section("Units", rows);
	}
	std::string Orders() const {
		const auto orders = U::ShownOrders(L, *target, ORDERS);
		if (orders.empty() && (U::Building(L, *target) || ReadHudUpgrade(*target) || U::Seen(*target).beingBuilt)) return {};
		if (orders.empty()) return D::Section("Order", "<div class=\"ud-empty\">Idle</div>");
		std::string rows = "<div class=\"ud-orders\">";
		for (const auto& o: orders) {
			const auto* guarded = o.id == U::CMD_GUARD_ID && !o.params.empty() ? U::Of(L, static_cast<int>(o.params.front())) : nullptr;
			rows += "<span class=\"ud-ord\">";
			if (const auto* named = K::NamedOrder(o.id, guarded != nullptr && guarded->buildSpeed > 0.0f)) rows += K::OrderIcon(*named) + named->label;
			else if (o.id < 0) {
				const auto* built = U::Find(-o.id);
				rows += "Build " + Esc(built == nullptr ? "#" + std::to_string(-o.id) : built->title);
			} else {
				const auto name = U::CommandName(o.id);
				rows += Esc(name.empty() ? "Order " + std::to_string(o.id) : name);
			}
			rows += "</span>";
		}
		return D::Section("Order", rows + "</div>");
	}
	std::string AbilitiesOf(const U::Def& def) const {
		K::AbilityFacts f;
		f.shield = def.Number("shd_max_health").value_or(0.0f);
		f.teleport = def.params.contains("teleport") || def.params.contains("cmd_teleport") || U::HasButton(L, *target, CMD_TELEPORT);
		if (def.params.contains("spc_silo_kind"))
			f.silo = Whole(U::Rule(*target, "spc_silo_store").value_or(def.Number("spc_silo_storage_start").value_or(0.0f))) + " / "
				+ Whole(def.Number("spc_silo_storage_max").value_or(1.0f));
		f.upgrade = def.Param("eco_upgrade_to");
		f.enhance = def.Param("eco_enhance_work");
		f.command = def.CommandUnit();
		std::string cells;
		for (const auto& a: K::Abilities(def, f)) cells += "<span class=\"ud-abil\"><span class=\"ud-abic\">*</span>" + Esc(a.label) + " " + Esc(a.text) + "</span>";
		const auto own = K::RosterAbilities(def, [](const std::string& key, const std::string& fallback) {
			const auto text = HudData::T(key, {});
			return text.empty() || text == key || text.rfind("[!", 0) == 0 ? fallback : text;
		});
		std::string body = cells.empty() ? cells : "<div class=\"ud-abils\">" + cells + "</div>";
		if (!own.empty()) body += "<div class=\"ud-wline\">" + Esc(own) + "</div>";
		return body.empty() ? body : D::Section("Abilities", body);
	}
	static std::string Armour(const U::Def& def) {
		const auto kind = D::ArmourClass(def);
		std::vector<std::pair<std::string, float>> rows;
		if (const auto* armour = HudData::Combat().Find("armour")) {
			const auto* row = armour->Find(kind);
			if (row == nullptr) row = armour->Find("unassigned");
			for (size_t i = 0; row != nullptr && i < row->keys.size(); ++i) {
				float m = 1.0f;
				if (Data::ReadNumber(row->items[i].text, m) == Data::NumberError::Ok) rows.emplace_back(row->keys[i], m);
			}
		}
		std::string out = "<div class=\"ud-armour\">" + Esc(kind) + "</div>";
		if (const auto line = D::ArmourLine(rows); !line.empty()) out += "<div class=\"ud-armul\">" + Esc(line) + "</div>";
		return D::Section("Armour", out);
	}
	std::string Queue(const U::Def& def) const {
		std::vector<int> ids;
		for (const auto& o: def.factory ? U::FactoryOrders(L, *target, QUEUE) : U::ShownOrders(L, *target, QUEUE)) ids.push_back(o.id);
		std::string cells;
		for (const auto& r: D::Runs(ids)) {
			const auto* d = U::Find(r.def);
			cells += "<span class=\"ud-q\">" + Esc(d == nullptr ? "#" + std::to_string(r.def) : d->title) + " <span class=\"n\">x" + std::to_string(r.count) + "</span></span>";
		}
		return cells.empty() ? cells : D::Section("Queue", "<div class=\"ud-queue\">" + cells + "</div>");
	}

	std::optional<std::string> body;
	std::optional<int> target;
	float since = REFRESH;
	bool shown = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudUnitDetail, 8031, HudUnitDetail)

} // namespace KT1
