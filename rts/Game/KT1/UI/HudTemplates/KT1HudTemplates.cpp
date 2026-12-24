/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U04: structure and factory templates (hud_templates.lua; UIA-048, UI-239, BLD-TPL). They live in the HUD profile in the widget's
// form; the game side (hud_native_data.lua, templates) hands them over and writes them back.

#include "Game/KT1/Core/HudKit/Format.h"
#include "Game/KT1/Core/HudTemplates/ContextTemplates.h"
#include "Saved.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Host/DrawOrderReads.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "System/Log/ILog.h"

#include "lib/lua/include/LuaInclude.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace KT1 {
namespace {

namespace T = Core::HudTemplates;
namespace M = HudMatch;
namespace U = HudUnits;

constexpr char NAME[] = "HudTemplates";
constexpr float NOTICE_TIME = 6.0f;       // DESIGN (2026-11-08): seconds the "Template from" notice stays
constexpr const char* DIALOG = "tplmgr";
constexpr int ARM = 0, MANAGE = 1;        // DESIGN: RmlUi's left and right button
constexpr int UPGRADE_ORDER = 39300;      // eco_upgrade.lua CMD_UPGRADE: DESIGN (order id)
constexpr const char* PLAYERS = "tm-players";   // the dialog's list of players a template can be sent to

std::string Value(const char* id) {
	const auto* e = HudKit::El(id);
	return e == nullptr ? std::string() : e->GetAttribute<Rml::String>("value", "");
}
void SetValue(const char* id, const std::string& value) {
	if (auto* e = HudKit::El(id)) e->SetAttribute("value", value);
}
void Label(const char* id, const std::string& text) { HudKit::Text(id, Core::HudKit::Esc(text)); }
std::string TitleOf(const U::Def& d) { return d.title.empty() ? d.name : d.title; }
bool Structure(const U::Def* d) { return d != nullptr && !d->canMove && !d->canFly; }
std::string CodeOf(const std::string& name) {
	const auto* d = U::Named(name);
	return d == nullptr ? std::string() : d->Param("eco_code");
}

class HudTemplates final: public HudKit::Panel {
public:
	HudTemplates(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_templates.lua")) {}
	T::List Structures() const {
		T::List list;
		for (const auto& t: all) if (!t.prod && !t.parts.empty()) list.push_back(t);
		return list;
	}

protected:
	HudKit::Entry Doors() const override {
		return {-42, {   // DESIGN: the widget's layer
			{"lua", "templates", ""},
			{"take", "templatelists"},
			{"callin", "RecvLuaMsg", "message"},
			{"callin", "KeyPress", "key", {"hudBuild.Tier"}},
			{"api", "hudTemplates.Rows", "rows"},
			{"api", "hudTemplates.Use", "use"},
			{"api", "hudTemplates.CanSave", "cansave"},
			{"api", "hudTemplates.Save", "save"},
			{"action", "savetemplate", "save"},     // port leaf 17-028
			{"api", "hudTemplates.SaveQueue", "savequeue"},
			{"action", "savetemplatequeue", "savequeue"},   // PARITY: the factory template's save key
			{"api", "hudTemplates.ContextCycle", "ctxcycle"},   // port leaves 17-051/052: the context template key
			{"action", "context_template", "ctxcycle"},
			{"action", "template_prev", "cycleback"},   // REQ audit-hotkeys 2026-12-19: Shift+Tab, the template cycle back
			{"api", "hudTemplates.Cycle", "cycle"},   // port leaf 17-082: the template group key
		}};
	}
	void Attach() override {
		OnClick("tm-close", [this] { Close(); });
		OnClick("tm-delete", [this] {
			if (managing == 0) return;
			if (managing == stamped) ClearStamp();
			std::erase_if(all, [this](const T::Template& t) { return t.handle == managing; });
			Keep();
			managing = 0;
			Closed();
		});
		OnClick("tm-send", [this] {
			const auto to = Recipients();
			if (to.size() == 1) Send(to.front().id);
			else Label("tm-note", to.empty() ? "No other player to send to" : "Choose a player below");
		});
		OnClick("tm-nexticon", [this] {
			auto* t = Find(managing);
			if (t == nullptr) return;
			T::Rename(*t, Value("tm-name"));
			T::NextIcon(*t);
			Keep();
			Show(*t);
		});
		On("tm-key", "change", [this](const Rml::Dictionary&) { Key(); });
	}
	void Update(float dt) override {
		if (notice <= 0.0f) return;
		notice -= dt;
		if (notice <= 0.0f) HudKit::Text("tpl-notice", "");
	}
	int Event(const std::string& name) override {
		if (name == "clear") {
			ClearStamp();
			all.clear();
			managing = 0;
		} else if (name == "add") {                // prod, name, faction, icon, key, from, the parts
			enum Place { PROD, TITLE, FACTION, ICON, KEY, FROM, PARTS };   // DESIGN: argument places
			T::Template t{++handles, ArgBool(PROD), ArgString(TITLE), ArgString(FACTION), ArgString(ICON), ArgString(KEY), ArgString(FROM), {}};
			if (auto parts = T::ReadParts(ArgString(PARTS), t.prod, std::string::npos)) t.parts = std::move(*parts);
			all.push_back(std::move(t));
		} else if (name == "close") Close();
		else if (name == "rows") return Rows();
		else if (name == "use") {                  // a cell's template, the button
			if (static_cast<int>(ArgNumber(1)) == ARM) Arm(static_cast<int>(ArgNumber(0)));
			else if (static_cast<int>(ArgNumber(1)) == MANAGE) Manage(static_cast<int>(ArgNumber(0)));
		} else if (name == "cansave") {
			lua_pushboolean(L, CanSave(Units()));
			return 1;
		} else if (name == "save") Save();
		else if (name == "savequeue") SaveQueue();
		else if (name == "cycle") Cycle(ArgBool(0));
		else if (name == "cycleback") Cycle(true);
		else if (name == "ctxcycle") ContextCycle();
		else if (name == "message") {              // the call-in: text, player
			const auto msg = ArgString(0);
			if (!msg.starts_with(T::PREFIX + "|")) return 0;
			const int player = static_cast<int>(ArgNumber(1));
			if (player != M::MyPlayer()) Receive(msg, player);   // Decode drops a message for another player
			lua_pushboolean(L, true);
			return 1;
		} else if (name == "key") {                // the build panel's tab, the key: a template's key arms it on the Templates tab
			lua_pushboolean(L, KeyPress(ArgString(0), static_cast<int>(ArgNumber(1))));
			return 1;
		}
		return 0;
	}

private:
	struct Offer { int handle = 0; std::vector<T::Part> parts; };

	T::Template* Find(int handle) {
		const auto it = std::find_if(all.begin(), all.end(), [&](const T::Template& t) { return handle != 0 && t.handle == handle; });
		return it == all.end() ? nullptr : &*it;
	}
	std::vector<int> Units() const {               // the caller's units, else the selection
		std::vector<int> out;
		for (int i = 0; !ArgNil(i); ++i) out.push_back(static_cast<int>(ArgNumber(i)));
		return out.empty() ? M::Selection() : out;
	}
	void Keep() {
		for (const bool prod: {false, true}) Call("WG.hudTemplateData.Keep", {prod, T::Store(all, prod)});
	}
	void Dirty() { Call("WG.hudBuild.Dirty"); }

	// ---- offers ----
	bool ProdOn() const {
		const auto value = Profile("prodtemplates");
		const auto* on = std::get_if<bool>(&value);
		return T::FactoryTemplatesOn(on == nullptr ? std::nullopt : std::optional<bool>(*on));
	}
	std::vector<int> Factories(const std::vector<int>& sel) {            // empty: not only factories
		for (const int u: sel) {
			const auto* d = U::Of(L, u);
			if (d == nullptr || !d->ProductionFactory() || U::ProductionLocked(u)) return {};
		}
		return sel;
	}
	std::set<std::string> Buildable(const std::vector<int>& sel, bool& builder) {
		std::set<std::string> can;
		const auto add = [&](int id) { if (const auto* d = U::Find(id)) can.insert(d->name); };
		for (const int u: sel) {
			const auto* d = U::Of(L, u);
			if (d == nullptr || !d->builder || d->factory || d->MobileFactory() || !(d->canMove || d->canFly)) continue;
			builder = true;
			for (const auto& b: U::Buttons(u)) if (b.id < 0 && !b.disabled) add(-b.id);   // live options, including those added by Dev Mode
		}
		return can;
	}
	// what the selection can build in full, by name: mobile builders' structure templates, else factories' production templates
	std::vector<Offer> Available() {
		const auto sel = M::Selection();
		std::vector<Offer> out;
		bool builder = false;
		const auto can = Buildable(sel, builder);
		if (builder) {
			const bool convert = !ProfileIs("tplfaction", false);
			for (const auto& t: all) {
				if (t.prod || t.parts.empty()) continue;
				if (auto parts = T::Convert(t.parts, can, CodeOf, convert)) out.push_back({t.handle, std::move(*parts)});
			}
		} else Queues(sel, out);
		std::stable_sort(out.begin(), out.end(), [this](const Offer& a, const Offer& b) { return Find(a.handle)->name < Find(b.handle)->name; });
		return out;
	}
	void Queues(const std::vector<int>& sel, std::vector<Offer>& out) {
		if (!ProdOn()) return;
		const auto factories = Factories(sel);
		if (factories.empty()) return;
		std::optional<std::set<int>> can;
		for (const int u: factories) {
			std::set<int> mine;
			for (const auto& b: U::Buttons(u)) if (b.id < 0 && !b.disabled && (!can || can->contains(-b.id))) mine.insert(-b.id);
			can = std::move(mine);
		}
		const auto upgradeTo = UpgradeOf(factories);
		const T::PartTest makes = [&](const T::Part& p) {
			const auto* d = U::Named(p.name);
			return d != nullptr && (can->contains(d->id) || (!upgradeTo.empty() && p.name == upgradeTo));
		};
		const T::PartTest upgrade = [this](const T::Part& p) { return IsUpgrade(p.name); };
		for (const auto& t: all) if (t.prod && T::QueueFits(t.parts, makes, upgrade)) out.push_back({t.handle, t.parts});
	}
	// what every one of these factories upgrades to; empty: not the same for all, or none
	std::string UpgradeOf(const std::vector<int>& factories) {
		std::string to;
		for (const int u: factories) {
			const auto* d = U::Of(L, u);
			const auto next = d ? d->Param("eco_upgrade_to") : std::string();
			if (next.empty() || (!to.empty() && next != to)) return {};
			to = next;
		}
		return to;
	}
	// a factory template's entry that stands for an upgrade order: a def some def upgrades to
	bool IsUpgrade(const std::string& name) {
		if (upgradeTargets.empty()) {
			upgradeTargets.insert("");   // DESIGN: marks the set as built
			for (int id = 1; id <= U::Count(); ++id)
				if (const auto* d = U::Find(id)) if (const auto to = d->Param("eco_upgrade_to"); !to.empty()) upgradeTargets.insert(to);
		}
		return !name.empty() && upgradeTargets.contains(name);
	}
	int Rows() {                                   // a queue can be saved; then handle, label, count, icon of each
		lua_pushboolean(L, CanSaveQueue());
		lua_newtable(L);
		int i = 0;
		for (const auto& o: Available()) {
			const auto& t = *Find(o.handle);
			auto label = t.name;
			if (!t.key.empty()) label += " [" + std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(t.key[0])))) + "]";
			const auto* icon = U::Named(T::OfferIcon(t, o.parts));
			const std::initializer_list<HudKit::Value> row = {static_cast<float>(t.handle), label, static_cast<float>(t.parts.size()), static_cast<float>(icon != nullptr ? icon->id : 0)};
			for (const auto& v: row) {
				HudKit::PushValue(L, v);
				lua_rawseti(L, -2, ++i);           // DESIGN: the table under the value
			}
		}
		return 2;                                  // DESIGN: results
	}
	void ClearStamp() {
		if (stamped != 0) Call("WG.hudNative.Send", {std::string("HudPlacement"), std::string("armstamp")});
		stamped = 0;
	}
	void Arm(int handle) {
		const auto* t = Find(handle);
		if (t == nullptr) return;
		const auto offers = Available();
		const auto offer = std::find_if(offers.begin(), offers.end(), [handle](const Offer& o) { return o.handle == handle; });
		if (offer == offers.end()) return;   // the selection or an enabled option changed since Rows()
		if (t->prod) return Queue(*t);
		std::vector<HudKit::Value> args = {std::string("HudPlacement"), std::string("armstamp")};
		for (const auto& p: offer->parts) {
			const auto* d = U::Named(p.name);
			if (d == nullptr) return;
			for (const int v: {d->id, p.dx, p.dz, p.facing}) args.emplace_back(static_cast<float>(v));
		}
		stamped = handle;
		Call("WG.hudNative.Send", args);
	}
	// its runs appended to every selected factory's queue; PARITY: an upgrade entry is given as the upgrade order, in its place
	void Queue(const T::Template& t) {
		const auto factories = Factories(M::Selection());
		if (factories.empty()) return;
		for (const auto& p: t.parts) if (!U::Named(p.name)) return;
		std::vector<int> products;
		for (const auto& p: t.parts) {
			if (IsUpgrade(p.name)) {
				U::QueueProducts(L, factories, products);
				products.clear();
				U::Give(L, factories, UPGRADE_ORDER, {}, U::SHIFT);   // appended behind what is queued
				continue;
			}
			for (int i = 0; i < p.n; ++i) products.push_back(U::Named(p.name)->id);
		}
		U::QueueProducts(L, factories, products);
	}

	// ---- saving ----
	bool CanSave(const std::vector<int>& sel) {
		const auto* first = sel.empty() ? nullptr : U::Of(L, sel.front());
		if (!Structure(first)) return false;
		const auto faction = Faction(*first);
		return std::all_of(sel.begin(), sel.end(), [&](int u) {
			const auto* d = U::Of(L, u);
			return Structure(d) && Faction(*d) == faction;
		});
	}
	static std::string Faction(const U::Def& d) {
		const auto code = d.Param("eco_code");
		const auto n = code.size();
		return T::Base(code).empty() && !(n == 2 && code[0] == '-') ? std::string() : code.substr(n - 1);   // DESIGN: "-A", the faction's letter
	}
	void Save() {
		auto sel = M::Selection();
		if (!CanSave(sel)) return;
		// BP1d: in the order they were made, and the first is what the others are placed from (faf-re moho/sim/CWldSession.cpp:8081, 8100-8109).
		// Unit ids are reused, so they do not tell it; they only settle a tie
		std::sort(sel.begin(), sel.end(), [](int a, int b) { return std::pair(U::MadeAt(a), a) < std::pair(U::MadeAt(b), b); });
		T::Template t;
		t.handle = ++handles;
		const auto* first = U::Of(L, sel.front());
		t.name = TitleOf(*first);
		t.faction = Faction(*first);
		const auto origin = M::Unit(L, sel.front());
		for (const int u: sel) {
			const auto* d = U::Of(L, u);
			const auto at = M::Unit(L, u);
			t.parts.push_back({d->name, T::Offset(at.x - origin.x), T::Offset(at.z - origin.z), U::Facing(L, u)});
		}
		LOG("[HUD] template saved: %s (%d structures)", t.name.c_str(), static_cast<int>(t.parts.size()));
		all.push_back(std::move(t));
		Keep();
		Dirty();
	}
	std::vector<U::Order> ProductionOrders(int u) {
		const auto* d = U::Of(L, u);
		return d && d->MobileFactory() && !d->factory ? U::Orders(L, u) : U::FactoryOrders(L, u);
	}
	bool CanSaveQueue() {
		if (!ProdOn()) return false;
		const auto f = Factories(M::Selection());
		if (f.empty()) return false;
		const auto orders = ProductionOrders(f.front());
		return std::any_of(orders.begin(), orders.end(), [](const U::Order& o) { return o.id < 0 || o.id == UPGRADE_ORDER; });
	}
	void SaveQueue() {
		if (!CanSaveQueue()) return;
		const int f = M::Selection().front();
		T::Template t;
		t.handle = ++handles;
		t.prod = true;
		const auto* tier = U::Of(L, f);                // PARITY: an upgrade order is kept as an entry of what it makes
		for (const auto& o: ProductionOrders(f)) {
			if (o.id == UPGRADE_ORDER) {
				const auto* next = tier ? U::Named(tier->Param("eco_upgrade_to")) : nullptr;
				if (next == nullptr) continue;
				t.parts.push_back({next->name});
				tier = next;
				continue;
			}
			const auto* d = o.id < 0 ? U::Find(-o.id) : nullptr;
			if (d == nullptr) continue;
			if (!t.parts.empty() && t.parts.back().name == d->name) ++t.parts.back().n;
			else t.parts.push_back({d->name});
		}
		const auto count = std::count_if(all.begin(), all.end(), [](const T::Template& o) { return o.prod; });
		t.name = TitleOf(*U::Of(L, f)) + " queue " + std::to_string(count + 1);
		LOG("[HUD] production template saved: %s (%d runs)", t.name.c_str(), static_cast<int>(t.parts.size()));
		all.push_back(std::move(t));
		Keep();
		Dirty();
	}

	// ---- sending ----
	// PARITY: the other human players; DESIGN: allied ones only, the message goes over the allies' channel
	std::vector<HudPlayer> Recipients() const {
		std::vector<HudPlayer> out;
		for (const auto& p: M::Players())
			if (p.id != M::MyPlayer() && !p.spectator && M::Allied(M::MyTeam(), p.team)) out.push_back(p);
		return out;
	}
	void Send(int to) {
		auto* t = Find(managing);
		const auto player = M::Player(to);
		if (t == nullptr || !player) return;
		if (T::Rename(*t, Value("tm-name"))) Keep();
		std::string why;
		const auto msg = T::Encode(*t, to, why);
		if (msg) {
			Call("Spring.SendLuaUIMsg", {*msg, std::string("allies")});
			LOG("[HUD] template sent to %s: %s", player->name.c_str(), t->name.c_str());
		}
		Label("tm-note", msg ? "Sent to " + player->name : "Not sent: " + why);
	}
	// the dialog's player list; made here when the markup has none
	void ShowRecipients() {
		auto* list = HudKit::El(PLAYERS);
		if (list == nullptr) {
			auto* send = HudKit::El("tm-send");
			auto* buttons = send ? send->GetParentNode() : nullptr;
			auto* dialog = buttons ? buttons->GetParentNode() : nullptr;
			if (dialog == nullptr) return;
			auto made = dialog->GetOwnerDocument()->CreateElement("div");
			made->SetId(PLAYERS);
			made->SetClass("dlg-list", true);
			list = dialog->InsertBefore(std::move(made), buttons);
		}
		const auto to = Recipients();
		std::string rml = to.empty() ? std::string("<span class=\"ksmall\">Send to: no other player</span>") : std::string("<span class=\"ksmall\">Send to</span>");
		for (size_t i = 0; i < to.size(); ++i)
			rml += "<div class=\"dbtn\" id=\"tm-to-" + std::to_string(i + 1) + "\">" + Core::HudKit::Esc(to[i].name) + "</div>";
		list->SetInnerRML(rml);
		for (size_t i = 0; i < to.size(); ++i) OnClick("tm-to-" + std::to_string(i + 1), [this, id = to[i].id] { Send(id); });
		HudKit::Text("tm-send", "Send");
	}
	void Receive(const std::string& msg, int player) {
		auto t = T::Decode(msg, M::MyPlayer());
		if (!t || ProfileIs("tplaccept", false)) return;   // OPT-TPLACCEPT
		const auto sender = M::Player(player);
		if (!sender || sender->spectator || !M::Allied(M::MyTeam(), sender->team)) return;
		const auto& from = sender->name;
		T::Receive(all, *t, from);
		t->handle = ++handles;
		LOG("[HUD] template received from %s: %s (%d)", from.c_str(), t->name.c_str(), static_cast<int>(t->parts.size()));
		Label("tpl-notice", "Template from " + from + ": " + t->name);
		notice = NOTICE_TIME;
		all.push_back(std::move(*t));
		Keep();
		Dirty();
	}

	// ---- the dialog ----
	void Manage(int handle) {
		const auto* t = Find(handle);
		if (t == nullptr) return;
		managing = handle;
		Show(*t);
		ShowRecipients();
		Call("WG.hudNative.OpenModal", {std::string(NAME), std::string(DIALOG), std::string("close")});
	}
	static void Show(const T::Template& t) {
		SetValue("tm-name", t.name);
		SetValue("tm-key", t.key);
		const auto icon = T::IconOf(t);
		const auto* d = U::Named(icon);
		Label("tm-icon", icon.empty() ? "none" : d != nullptr ? TitleOf(*d) : icon);
		HudKit::Text("tm-note", "");
	}
	void Key() {
		const auto* t = Find(managing);
		if (t == nullptr) return;
		const auto set = T::SetKey(all, managing, Value("tm-key"));
		if (!set.ok) {   // PARITY: the original's three refusals
			const auto typed = Value("tm-key");
			Label("tm-note", set.why == T::KeyRefusal::B ? std::string("Key must not be B!") :
				set.why == T::KeyRefusal::Used ? T::CleanKey(typed).value_or(typed) + " is already used by " + set.by + "!" : std::string("Key must be a-z!"));
			SetValue("tm-key", t->key);
			return;
		}
		Keep();
		SetValue("tm-key", t->key);
		HudKit::Text("tm-note", "");
	}
	void Close() {
		auto* t = Find(managing);
		if (t == nullptr) return;
		if (T::Rename(*t, Value("tm-name"))) Keep();
		managing = 0;
		Closed();
	}
	void Closed() {
		Call("WG.hudModal.Closed", {std::string(DIALOG)});
		Dirty();
	}
	// leaf 17-082: the template group key arms the next (or, back, the previous) template this selection can use
	void Cycle(bool back) {
		const auto list = Available();
		if (list.empty()) {
			Call("WG.sound.UI", {std::string("denied")});
			return;
		}
		const int n = static_cast<int>(list.size());
		int at = -1;
		for (int i = 0; i < n; ++i) if (list[i].handle == cycled) at = i;
		at = at < 0 ? (back ? n - 1 : 0) : (at + (back ? n - 1 : 1)) % n;
		cycled = list[at].handle;
		Arm(cycled);
	}
	// leaves 17-051/052: each press arms the next template that fits what the player points at (or has armed); PARITY: the list is
	// made on the first press and kept while the player keeps cycling, the step wraps
	void ContextCycle() {
		bool builder = false;
		const auto can = Buildable(M::Selection(), builder);
		if (!builder) {
			Call("WG.sound.UI", {std::string("denied")});
			return;
		}
		T::CtxContext c;
		const auto armed = DrawOrderReads::ActiveCommandId();
		const U::Def* unit = armed < 0 ? U::Find(-armed) : nullptr;
		c.fromCommand = unit != nullptr;
		const auto pointer = Input::Mouse();
		const auto under = Input::TraceAt(pointer.x, pointer.y);
		if (unit == nullptr && under.kind == Input::Hit::Unit) unit = U::Of(L, under.id);
		if (unit != nullptr) {
			c.unitBase = T::Base(unit->Param("eco_code"));
			c.family = T::FamilyOf(unit->Param("eco_code"));
		}
		if (const auto ground = Input::GroundAt(pointer.x, pointer.y)) {
			constexpr float MASS_REACH = 2.0f, HYDRO_REACH = 6.0f, ZOOM_FROM = 200.0f, ZOOM_SCALE = 0.005f;   // PARITY: reaches, in elmos, grow with the camera height above 200; PLACEHOLDER: the hydro spot's own radius (4)
			const float zoom = std::max(1.0f, Input::CameraPosition().y * ZOOM_SCALE), floorY = ZOOM_FROM * ZOOM_SCALE;
			const float scale = Input::CameraPosition().y > ZOOM_FROM ? zoom / floorY : 1.0f;
			const auto near = [&](const std::vector<Core::Placement::Deposit>& spots, float reach) {
				int n = 0;
				for (const auto& d: spots) if (std::hypot(d.x - ground->x, d.z - ground->z) <= reach * scale) ++n;
				return n;
			};
			c.mass = near(MatchFacts::MapPoints(), MASS_REACH);
			c.hydro = near(MatchFacts::MapHydroPoints(), HYDRO_REACH);
			c.onLand = U::Height(ground->x, ground->z) + 0.1f >= ground->y;   // PARITY: the ground's height at the point, not below the pointed height
		}
		if (c != ctxKey || can != ctxBuildable || ctxList.empty()) {
			ctxBuildable = can;
			ctxKey = c;
			ctxStep = 0;
			ctxList.clear();
			const auto& all = T::CtxBuiltIn();
			if (!c.fromCommand && !c.unitBase.empty()) {          // PARITY: the pointed unit alone first
				const auto single = T::CtxSingleton(c.unitBase);
				if (auto parts = T::CtxResolve(single.parts, can, CodeOf)) ctxList.push_back({"Single", std::move(*parts)});
			}
			const auto half = [](const U::Def* d) {
				if (!d) return Core::Input::Half{};
				const auto s = HudSites::PlaceSize(d->id, 0);
				return Core::Input::Half{s.w * 0.5f, s.h * 0.5f};
			};
			for (const size_t i: T::CtxCandidates(c, all)) {
				const auto parts = T::CtxResolve(all[i].parts, can, CodeOf);
				if (!parts) continue;
				auto sites = T::CtxExpand(all[i], *parts, half(unit), [&](const std::string& name) { return half(U::Named(name)); });
				if (!sites.empty()) ctxList.push_back({all[i].name, std::move(sites)});
			}
		}
		if (ctxList.empty()) {
			Call("WG.sound.UI", {std::string("denied")});
			return;
		}
		const int n = static_cast<int>(ctxList.size()), at = T::CtxStep(ctxStep++, n);
		std::vector<HudKit::Value> args = {std::string("HudPlacement"), std::string("armstamp")};
		for (const auto& p: ctxList[at].parts) {
			const auto* d = U::Named(p.name);
			if (d == nullptr) return;
			for (const int v: {d->id, p.dx, p.dz, p.facing}) args.emplace_back(static_cast<float>(v));
		}
		stamped = 0;
		Call("WG.hudNative.Send", args);
		HudKit::Text("tpl-notice", Core::HudKit::Esc("(" + std::to_string(at + 1) + "/" + std::to_string(n) + ") " + ctxList[at].name));   // PARITY: "(i/n) name"
		notice = NOTICE_TIME;
	}
	bool KeyPress(const std::string& tab, int key) {
		const auto mods = U::Keys();
		if (managing != 0 || mods.ctrl || mods.alt || tab != "T") return false;
		if (!((key >= 'a' && key <= 'z') || (key >= 'A' && key <= 'Z'))) return false;
		for (const auto& o: Available()) {
			if (!T::KeyIs(Find(o.handle)->key, static_cast<char>(key))) continue;
			Arm(o.handle);
			return true;
		}
		return false;
	}

	T::List all;                                   // both kinds, each in its list's order
	int handles = 0, managing = 0;                 // managing: the dialog's template
	float notice = 0.0f;
	struct CtxOffer { std::string name; std::vector<T::Part> parts; };
	std::vector<CtxOffer> ctxList;                 // leaves 17-051/052: this cycle's candidates
	T::CtxContext ctxKey;
	std::set<std::string> ctxBuildable;
	int stamped = 0;
	int ctxStep = 0;
	int cycled = 0;                                // leaf 17-082: the handle the group key armed last
	std::set<std::string> upgradeTargets;          // the defs an upgrade makes, read once
};

} // namespace

Core::HudTemplates::List SavedStructureTemplates() {
	const auto* panel = dynamic_cast<const HudTemplates*>(Registry::Get().Find(NAME));
	return panel && panel->Enabled() && panel->SwitchMode() == Rule::Mode::On ? panel->Structures() : Core::HudTemplates::List{};
}

KT1_REGISTER_SYSTEM(HudTemplates, 8016, HudTemplates)

} // namespace KT1
