/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U06: alerts and the notification manager (code/LuaUI/Widgets/hud_alerts.lua).

#include <set>

#include "Game/KT1/Core/HudAlerts/Alerts.h"
#include "Game/KT1/Core/HudBanner/Messages.h"
#include "Game/KT1/Core/HudOrders/Grid.h"
#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Core/Damage/CombatEvents.h"
#include "Game/KT1/Core/Orders/OrderEvents.h"
#include "Game/KT1/Draw/Common/DisplayListen.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/Host/HudStores.h"
#include "Game/KT1/KT1Register.h"
#include "System/Log/ILog.h"

#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace A = Core::HudAlerts;
namespace B = Core::HudBanner;
namespace M = HudMatch;
constexpr char NAME[] = "HudAlerts";
constexpr char MANAGER[] = "notifymgr";
constexpr float FAR_U = 0.7f;             // DESIGN: past this zoom the jump also comes in (docs/ui/camera.md)
constexpr float GLIDE = 0.25f;            // DESIGN: seconds, none with reduced motion
constexpr float QUICK_ZOOM = 1200.0f;     // DESIGN: hud_mminput.lua QUICK_ZOOM's fallback

class HudAlerts final: public HudKit::Panel {
public:
	HudAlerts(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_alerts.lua")) {}

	void Start() override {
		// a hit a shield takes whole reaches UnitDamaged as 0, so it is heard here
		DisplaySink::Listen<Core::Fx::ShieldHit>([this](const Core::Fx::ShieldHit& m) { shieldHits.insert(m.unit); });
		// PARITY: lua/sim/units/ACUUnit.lua CreateShield: spilled damage speaks as a direct hit does
		DisplaySink::Listen<Core::Damage::CommanderSpill>([this](const Core::Damage::CommanderSpill& m) { shieldHits.insert(m.unit); });
		DisplaySink::Listen<Core::Orders::DockAnswer>([this](const Core::Orders::DockAnswer& m) {
			dockAnswers[{m.team, m.busy != 0}] = {m.x, m.y, m.z};
		});
		DisplaySink::Listen<Core::Orders::TransferRefused>([this](const Core::Orders::TransferRefused& m) { transfersRefused.insert(m.team); });
		DisplaySink::Listen<Core::Relations::ArmyHanded>([this](const Core::Relations::ArmyHanded& m) { handed.push_back(m); });
		DisplaySink::Listen<Core::Relations::Diplomacy>([this](const Core::Relations::Diplomacy& m) { diplomacy.push_back(m); });
	}

protected:
	HudKit::Entry Doors() const override {
		return {-25, {   // DESIGN: the widget's layer
			{"api", "hudAlerts.Raise", "raise"},
			{"api", "hudAlerts.Announce", "announce"},
			{"api", "hudAlerts.Jump", "jump"},
			{"api", "hudAlerts.Live", "live"},
			{"api", "hudAlerts.Shown", "shown"},
			{"action", "alertjump", "jump"},
			{"action", "notify", "notify", {"hudModal.Top"}},
			{"on", "hidden", "hidden"},
			{"callin", "UnitDamaged", "unitdamaged"},
			{"callin", "UnitFinished", "finished"},
			{"callin", "UnitDestroyed", "destroyed"},
			{"callin", "UnitGiven", "given"},   // 17-201: unit transferred
			{"callin", "PlayerChanged", "focus"},
		}};
	}
	void Attach() override {
		OnClick("nm-close", [this] { CloseManager(); });
	}
	void Taken() override { dirty = true; }

	void Update(float dt) override {
		CheckFocus();
		changes.Dispatch([](int unit) { return HudUnits::Rule(unit, "upgraded_from"); },
			[this](const auto& item, bool upgraded) {
				if (upgraded) Raise("upgraded", "built", Say("upgraded") + ": " + item.title, "", item.pos, "upgraded");
				else Raise("built", "built", "Construction complete: " + item.title, "", item.pos);
			}, [this](int, const auto& pos) { Raise("unit_lost", "attack", "Unit lost", "caution", pos); });
		Heard();
		Told();
		since += dt;
		if (since >= 1.0f && focus.Watches(focus.team)) {
			since = 0.0f;
			if (hudStores) {
				const auto& [material, power] = *hudStores;
				Stores(power, material);
			}
			const int team = M::MyTeam();
			const auto count = M::TeamParam(L, team, "mch_count"), cap = M::TeamParam(L, team, "mch_cap");
			const auto number = [](const HudKit::Value& v) {
				const auto* f = std::get_if<float>(&v);
				return f == nullptr ? std::optional<float>() : std::optional<float>(*f);
			};
			Enhancements(team);
			Refused(team);
			if (alerts.Cap(number(count), number(cap), HudKit::Now()) && !prime) UnitCap();
			prime = false;
		}
		if (alerts.Expire(HudKit::Now())) dirty = true;
		DrawBanner();
		if (!dirty) return;
		dirty = false;
		if (auto* e = HudKit::El("alerts")) e->SetInnerRML(alerts.Rml());
		// R2: a positioned alert is a link; a click dismisses a critical one
		for (size_t i = 0; i < alerts.Rows().size(); ++i) {
			const auto& row = alerts.Rows()[i];
			if (row.pos || row.level == "critical") OnClick("al-" + std::to_string(i + 1), [this, id = row.id] { Dismiss(id); });
		}
	}

	int Event(const std::string& name) override {
		CheckFocus();   // a unit callback or the jump action can precede the first Update after a view change
		const int unit = static_cast<int>(ArgNumber(0, -1)), def = static_cast<int>(ArgNumber(1, -1)), team = static_cast<int>(ArgNumber(2, -1));   // DESIGN: argument place or text format
		if (name == "damaged") Damaged(unit, def, team, ArgNumber(3), ArgNil(4) ? -1 : static_cast<int>(ArgNumber(4)));   // DESIGN: argument place or text format
		else if (name == "unitdamaged") Damaged(unit, def, team, ArgNumber(3), ArgNil(9) ? -1 : static_cast<int>(ArgNumber(9)));   // DESIGN: the call-in's argument places
		else if (name == "finished") Finished(unit, def, team);
		else if (name == "destroyed") Destroyed(unit, def, team);
		else if (name == "given") Given(unit, def, team);
		else if (name == "economy") Economy();
		else if (name == "raise") {
			std::optional<A::Pos> pos;
			if (!ArgNil(4)) pos = A::Pos{ArgNumber(4), ArgNumber(5), ArgNumber(6)};   // DESIGN: argument place or text format
			Raise(ArgString(0), ArgString(1), ArgString(2), ArgString(3), pos);   // DESIGN: argument place or text format
		} else if (name == "announce") {   // kind, title, text, goal, result
			Announce(ArgString(0), "match", {ArgString(1), ArgString(2), ArgString(3), ArgBool(4)});   // DESIGN: argument place or text format
		} else if (name == "jump") Jump();
		else if (name == "live") return PushLive();
		else if (name == "shown") return PushShown();
		else if (name == "count") {
			lua_pushinteger(L, static_cast<int>(alerts.Rows().size()));
			return 1;
		} else if (name == "hidden") HudKit::Class("alerts", "hidden", hidden);
		else if (name == "manager") Manager();
		else if (name == "notify") {
			managerOpen = ArgString(0) == MANAGER;
			Manager();
		}
		else if (name == "closemanager") CloseManager();
		else if (name == "top") managerOpen = ArgBool(0);
		return 0;
	}

private:
	void CheckFocus() {
		focus = {M::MyTeam(), M::Spectating() || M::Replay(), M::FullView()};
		if (!alerts.Refocus(focus)) return;
		changes = {};
		announced.clear();
		refusedSeen.clear();
		shieldHits.clear();
		dockAnswers.clear();
		transfersRefused.clear();
		hudAlertFeed.clear();
		since = 0.0f;
		prime = true;   // existing completions, refusals and a full army are not new events
		dirty = true;
	}
	bool CanShare() const {
		const auto player = M::Player(M::MyPlayer());
		return !prime && player && player->active && !player->spectator && focus.CanShare(player->team);
	}
	bool Enabled(const char* category) const {
		const auto off = ProfileField("alertsOff", category);
		const auto* b = std::get_if<bool>(&off);
		return b == nullptr ? std::holds_alternative<std::monostate>(off) : !*b;
	}
	void SetOff(const char* category, bool off) { SetProfileField("alertsOff", category, off ? HudKit::Value(true) : HudKit::Value()); }
	// 18-072: the player's wording of a message, kept in the profile; empty: the default
	std::string Custom(const char* key) const {
		const auto v = ProfileField("alertText", key);
		const auto* s = std::get_if<std::string>(&v);
		return s == nullptr ? std::string() : *s;
	}
	std::string Say(const char* key) const {
		const std::string custom = Custom(key);
		return custom.empty() ? A::DefaultText(key) : custom;
	}
	bool ToAllies(const char* key) const {
		const auto v = ProfileField("alertAllies", key);
		const auto* b = std::get_if<bool>(&v);
		return b != nullptr && *b;
	}

	void Raise(const std::string& kind, const std::string& category, const std::string& text, const std::string& level,
		std::optional<A::Pos> pos = std::nullopt, const char* message = nullptr) {
		if (!Enabled(category.c_str())) return;
		if (category == "resource" && ProfileIs("ecowarn", false)) return;   // OPT-ECOWARN
		const float now = HudKit::Now();
		if (pos) {
			alerts.Remember(kind, *pos, now);
			if (A::Indicated(kind, category)) Call("WG.hudOverlays.AddPing", {pos->x, pos->y, pos->z, text});   // R5
		}
		if (!alerts.Raise(kind, text, level, pos, now, A::SimPaced(kind) ? std::optional(static_cast<float>(M::Frame()) / M::FramesPerSecond()) : std::nullopt)) return;
		LOG("[Alert] %s", text.c_str());
		if (message != nullptr && ToAllies(message) && CanShare()) Command("say a:" + text);   // 18-072: allies hear it as chat
		constexpr size_t MOST = 64;   // DESIGN: kept while no sound manager takes them
		if (hudAlertFeed.size() < MOST) hudAlertFeed.push_back({message ? A::DefaultText(message) : text, level, pos.has_value(), pos ? pos->x : 0.0f, pos ? pos->z : 0.0f});
		dirty = true;
	}
	std::optional<A::Pos> Place(int unit) const {
		const auto facts = M::Unit(L, unit);
		if (!facts.valid) return std::nullopt;
		return A::Pos{facts.x, facts.y, facts.z};
	}

	void Damaged(int unit, int def, int team, float damage, int attackerTeam) {
		if (!focus.Watches(team) || damage <= 0.0f) return;
		const auto facts = M::Def(def);
		if (facts.presentation || !A::WarnsOfHit(facts.commandUnit, damage, attackerTeam >= 0 && M::Allied(attackerTeam, team))) return;
		const auto pos = Place(unit);
		if (!facts.commandUnit) {
			const char* key = facts.valid && facts.fixed ? "base_attack" : "units_attack";
			Raise("attack", "attack", Say(key), "caution", pos, key);
			return;
		}
		CommanderHit(pos);
		const auto u = M::Unit(L, unit);
		if (!u.valid || u.maxHealth <= 0.0f) return;
		if (const auto percent = alerts.CommanderStep(unit, u.health / u.maxHealth))
			Raise("commander_health", "commander", Core::HudKit::Fmt("Commander health below %d%%", *percent), "critical", pos);
	}
	void CommanderHit(const std::optional<A::Pos>& pos) {
		Raise("commander_attack", "commander", Say("commander_attack"), "caution", pos, "commander_attack");
	}
	// the sim's display events since the last frame: shields hit, dock orders that find no free pad
	void Heard() {
		for (const int unit: shieldHits) {
			const auto u = HudUnits::Seen(unit);
			if (!u.valid || !focus.Watches(u.team)) continue;
			if (const auto facts = M::Def(u.def); facts.commandUnit && !facts.presentation) CommanderHit(Place(unit));
		}
		shieldHits.clear();
		for (const auto& [key, pos]: dockAnswers) {
			const auto& [team, busy] = key;
			if (focus.Watches(team)) Raise(busy ? "staging_busy" : "staging_none", "limits", busy ? "Air pads busy" : "No air pad", "caution", pos);
		}
		dockAnswers.clear();
		// UI9: the original has a voice for this and none for reaching the cap (lua/aibrain.lua:186-191)
		for (const int team: transfersRefused) if (focus.Watches(team)) Raise("transfer_failed", "limits", "Transfer refused: unit cap", "caution");
		transfersRefused.clear();
	}
	// the sim's handovers and diplomacy since the last frame, as banners (UI-SCAN PNG-036, 038)
	void Told() {
		const auto name = [](int team) {
			const auto army = M::Army(team);
			return army ? army->name : std::string("Another army");
		};
		for (const auto& e: handed)
			if (focus.Watches(e.to)) Announce("handover", "match", B::Handed(e, name(e.from)));
		handed.clear();
		for (const auto& e: diplomacy)
			if (const auto request = B::Diplomacy(e, focus.observer ? -1 : focus.team, name(e.from), name(e.to)))
				Announce("diplomacy", "match", *request);
		diplomacy.clear();
	}
	// The banner; a game package without its element gets the old alert row instead.
	void Announce(const std::string& kind, const std::string& category, const B::Request& request) {
		if (HudKit::El("banner") == nullptr) {
			Raise(kind, category, request.text.empty() ? request.title : request.title + ": " + request.text, "caution");
			return;
		}
		const auto* card = HudKit::El("gameover");
		if (banner.Show(request, card != nullptr && !card->IsClassSet("hidden"), HudKit::Now()))
			LOG("[Banner] %s", request.title.c_str());
	}
	// MCH-003 / PNG-034: a banner at the unit counter, no row and no voice; allies still hear the player's wording
	void UnitCap() {
		if (HudKit::El("banner") == nullptr) {
			Raise("unit_cap", "limits", Say("unit_cap"), "caution", std::nullopt, "unit_cap");
			return;
		}
		if (!Enabled("limits")) return;
		if (ToAllies("unit_cap") && CanShare()) Command("say a:" + Say("unit_cap"));
		Announce("unit_cap", "limits", {Say("unit_cap"), "", "sb-units", false});
	}
	void DrawBanner() {
		auto* e = HudKit::El("banner");
		if (e == nullptr) return;
		const auto frame = banner.At(HudKit::Now());
		e->SetClass("hidden", hidden || !frame);   // hidden with the UI; its time runs on
		if (!frame) return;
		const auto* request = banner.Current();
		if (bannerShown != banner.Shown() || e->GetNumChildren() == 0) {
			bannerShown = banner.Shown();
			e->SetInnerRML(B::Markup(*request));
		}
		const float dp = HudKit::DpRatio();
		const auto view = HudKit::ViewSize();
		const float width = 560.0f * dp, height = (request->text.empty() ? 52.0f : 104.0f) * dp;   // DESIGN: the banner's size
		const B::Box place{(view.width - width) * 0.5f, std::max(0.0f, view.height * 0.5f - B::ABOVE_CENTRE * dp - height * 0.5f), width, height};
		B::Box from{view.width * 0.49f, 0.0f, view.width * 0.02f, 0.0f};   // PARITY: announcement.lua:35-45, no control: the top centre
		if (auto* goal = request->goal.empty() ? nullptr : HudKit::El(request->goal);
			goal != nullptr && goal->GetOffsetWidth() > 0.0f && goal->IsVisible(true))
			from = {goal->GetAbsoluteLeft(), goal->GetAbsoluteTop(), goal->GetOffsetWidth(), goal->GetOffsetHeight()};
		const auto box = B::Between(from, place, frame->back);
		const auto px = [](float v) { return HudKit::Number(v, "%.1f") + "px"; };
		HudKit::Style(*e, "left", px(box.x));
		HudKit::Style(*e, "top", px(box.y));
		HudKit::Style(*e, "width", px(box.width));
		HudKit::Style(*e, "height", px(box.height));
		HudKit::Style(*e, "opacity", HudKit::Number(frame->back, "%.3f"));
		if (auto* words = HudKit::El("bn-words")) HudKit::Style(*words, "opacity", HudKit::Number(frame->words, "%.3f"));
	}
	void Finished(int unit, int def, int team) {
		if (!focus.Watches(team)) return;
		const auto facts = M::Def(def);
		if (facts.valid && facts.fixed && !facts.presentation) changes.built.push_back({unit, facts.title, Place(unit)});
	}
	// 17-201 (UI-339): the original's unit notify messages
	void Given(int unit, int def, int team) {
		if (!focus.Watches(team)) return;
		const auto facts = M::Def(def);
		if (facts.presentation) return;
		Raise("transferred", "built", "Unit transferred: " + (facts.valid ? facts.title : std::string("unit")), "", Place(unit));
	}
	// an enhancement finishing sets cmd_upgrade_done (Abilities::Complete); announce each once
	void Enhancements(int team) {
		std::map<int, std::string> now;
		for (int unit : HudUnits::OfTeam(team)) {
			const auto done = HudUnits::Rule(unit, "cmd_upgrade_done");
			if (!done || *done < 1.0f) continue;
			const auto name = HudUnits::TextParam(unit, "cmd_upgrade_name");
			now[unit] = name;
			const auto old = announced.find(unit);
			if (prime || (old != announced.end() && old->second == name)) continue;
			const bool structure = M::Def(HudUnits::Seen(unit).def).fixed;
			const char* key = structure ? "upgraded" : "enhanced";
			Raise(key, "built", Say(key) + (name.empty() ? "" : ": " + Core::HudOrders::UpgradeName(name, HudData::Plain)), "", Place(unit), key);
		}
		announced.swap(now);
	}
	// A13 13-082: Carry::NoteRefused bumps cargo_refused_f on the transport; voice each new refusal of our own team
	void Refused(int team) {
		std::map<int, float> now;
		for (int unit : HudUnits::OfTeam(team)) {
			const auto f = HudUnits::Rule(unit, "cargo_refused_f");
			if (!f) continue;
			now[unit] = *f;
			if (!prime && A::NewRefusal(refusedSeen, unit, *f, static_cast<float>(M::Frame()), M::FramesPerSecond()))
				Raise("transport_full", "limits", "Transport full", "caution", Place(unit));
		}
		refusedSeen.swap(now);
	}
	void Destroyed(int unit, int def, int team) {
		alerts.Forget(unit);
		if (!focus.Watches(team)) return;
		const auto facts = M::Def(def);
		if (facts.presentation) return;
		if (facts.commandUnit) {
			Raise("commander_lost", "commander", Say("commander_lost"), "critical", Place(unit), "commander_lost");
			return;
		}
		const auto u = M::Unit(L, unit);   // never from a unit under construction
		if (u.valid && u.build < 1.0f) return;
		if (facts.fixed) changes.lost[unit] = Place(unit);
		else Raise("unit_lost", "attack", "Unit lost", "caution", Place(unit));
	}
	// the economy panel's state, once a second: Power cur, max, spend, net, then Material cur, max, net
	void Economy() {
		constexpr int MATERIAL = 4;                 // DESIGN: the Material values' first argument
		Stores({ArgNumber(0), ArgNumber(1), ArgNumber(2), ArgNumber(3)},   // DESIGN: argument places
			{ArgNumber(MATERIAL), ArgNumber(MATERIAL + 1), 0.0f, ArgNumber(MATERIAL + 2)});   // DESIGN: argument places
	}
	// Resource warnings have independent cooldowns. Low power must not hide depletion or a Material alert.
	void Stores(const HudStore& power, const HudStore& material) {
		constexpr float EMPTY = 0.5f, LOW = 0.1f;   // DESIGN: hud_alerts.lua CheckResources
		constexpr float MASS_EMPTY = 0.52f, MASS_LOW = 0.105f;   // DESIGN: the material rows' near values
		if (power.capacity > 0.0f) {
			if (power.current <= EMPTY && power.spend > 0.0f) Raise("resource:power_depleted", "resource", "Power depleted", "critical");
			else if (power.current < LOW * power.capacity && power.net < 0.0f) Raise("resource:power_low", "resource", "Power low", "caution");
		}
		if (material.capacity > 0.0f) {
			if (material.current <= MASS_EMPTY && material.spend > 0.0f) Raise("resource:material_depleted", "resource", "Material depleted", "critical");
			else if (material.current < MASS_LOW * material.capacity && material.net < 0.0f) Raise("resource:material_low", "resource", "Material low", "caution");
		}
		if (material.capacity > 0.0f && material.current >= material.capacity - EMPTY && material.net > 0.0f)
			Raise("resource:material_storage_full", "resource", "Material storage full", "");
	}

	// R2/R3: centre the view on an alert's place, keeping zoom and heading; from the far end of our camera's zoom it comes in
	void Centre(const A::Pos& p) {
		const auto camera = M::CameraState();
		const float glide = Reduced() ? 0.0f : GLIDE;
		const auto field = [&](const char* key, float def) {
			const auto found = camera.state.find(key);
			return found == camera.state.end() ? def : found->second;
		};
		if (camera.name == "kardashev" && field("u", 0.0f) > FAR_U) {
			auto state = std::make_shared<HudKit::Table>();
			state->fields = {{"px", p.x}, {"py", p.y}, {"pz", p.z}, {"dist", std::min(field("dist", QUICK_ZOOM), QUICK_ZOOM)}};
			Call("Spring.SetCameraState", {state, glide});
			return;
		}
		Call("Spring.SetCameraTarget", {p.x, p.y, p.z, glide});
	}
	bool Reduced() const {
		const auto v = Profile("reducemotion");
		const auto* b = std::get_if<bool>(&v);
		return b != nullptr ? *b : !std::holds_alternative<std::monostate>(v);
	}
	void Jump() {
		const auto jump = alerts.Jump(HudKit::Now());
		if (!jump.target) return;
		if (jump.first) Call("WG.hudCamera.Remember");   // R4: camera back returns before the sequence
		Centre(jump.target->pos);
	}
	void Dismiss(int id) {
		CheckFocus();
		const auto row = alerts.Find(id);
		if (!row) return;
		if (row->pos) {
			Call("WG.hudCamera.Remember");
			Centre(*row->pos);
		}
		if (row->level == "critical") {
			alerts.Remove(id);
			dirty = true;
		}
	}
	int PushLive() const {
		const auto list = alerts.Live(HudKit::Now());
		lua_createtable(L, static_cast<int>(list.size()), 0);
		int i = 0;
		for (const auto& p: list) {
			auto row = std::make_shared<HudKit::Table>();
			row->fields = {{"kind", p.kind}, {"x", p.pos.x}, {"y", p.pos.y}, {"z", p.pos.z}};
			HudKit::PushValue(L, row);
			lua_rawseti(L, -2, ++i);
		}
		return 1;
	}

	// the shown rows, for the sounds: text, level, id, pos { x, y, z }
	int PushShown() const {
		lua_createtable(L, static_cast<int>(alerts.Rows().size()), 0);
		int i = 0;
		for (const auto& r: alerts.Rows()) {
			auto row = std::make_shared<HudKit::Table>();
			row->fields = {{"text", r.text}, {"level", r.level}, {"id", static_cast<float>(r.id)}};
			HudKit::PushValue(L, row);
			if (r.pos) {
				lua_newtable(L);
				int at = 0;
				for (const float v: {r.pos->x, r.pos->y, r.pos->z}) {
					lua_pushnumber(L, v);
					lua_rawseti(L, -2, ++at);
				}
				lua_setfield(L, -2, "pos");
			}
			lua_rawseti(L, -2, ++i);
		}
		return 1;
	}

	void RenderManager() {
		if (auto* e = HudKit::El("nm-list")) e->SetInnerRML(A::ManagerRml([this](const char* id) { return Enabled(id); }));
		for (size_t i = 0; i < A::CATEGORIES.size(); ++i) {
			OnClick("nm-" + std::to_string(i + 1), [this, i] {
				SetOff(A::CATEGORIES[i].id, Enabled(A::CATEGORIES[i].id));
				RenderManager();
			});
		}
		// 18-072: reword a message, and choose whether allies hear it
		if (auto* e = HudKit::El("nm-texts")) e->SetInnerRML(A::MessagesRml([this](const char* k) { return Custom(k); }, [this](const char* k) { return ToAllies(k); }));
		for (size_t i = 0; i < A::MESSAGES.size(); ++i) {
			const std::string n = std::to_string(i + 1);
			On("nt-" + n, "change", [this, i](const Rml::Dictionary& d) {
				const Rml::String text = Rml::Get(d, "value", Rml::String());
				SetProfileField("alertText", A::MESSAGES[i].key, text.empty() ? HudKit::Value() : HudKit::Value(std::string(text)));
			});
			OnClick("na-" + n, [this, i] {
				SetProfileField("alertAllies", A::MESSAGES[i].key, ToAllies(A::MESSAGES[i].key) ? HudKit::Value() : HudKit::Value(true));
				RenderManager();
			});
		}
	}
	void Manager() {   // pressing again closes; the widget says first whether the dialog is on top ("top")
		if (managerOpen) {
			CloseManager();
			return;
		}
		RenderManager();
		Call("WG.hudNative.OpenModal", {std::string(NAME), std::string(MANAGER), std::string("closemanager")});
	}
	void CloseManager() {
		Call("WG.hud.SaveProfile");
		Call("WG.hudModal.Closed", {std::string(MANAGER)});
	}

	A::Alerts alerts;
	B::Banner banner;
	int bannerShown = 0;
	std::vector<Core::Relations::ArmyHanded> handed;
	std::vector<Core::Relations::Diplomacy> diplomacy;
	A::Focus focus;
	bool dirty = false, managerOpen = false, prime = false;
	float since = 0.0f;
	std::map<int, float> refusedSeen;   // A13 13-082: last cargo_refused_f per own transport
	std::set<int> shieldHits;                                 // units whose shield took a hit since the last frame
	std::set<int> transfersRefused;                           // teams at their cap that a unit was not handed to since the last frame
	std::map<std::pair<int, bool>, A::Pos> dockAnswers;       // by team and busy: the aircraft that asked
	A::StructureChanges changes;
	std::map<int, std::string> announced;   // last completed enhancement by unit
};

} // namespace

KT1_REGISTER_SYSTEM(HudAlerts, 8052, HudAlerts)

} // namespace KT1
