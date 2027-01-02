/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U04: the quick strip, its clicks and the idle keys (code/LuaUI/Widgets/hud_quick.lua).

#include "Game/KT1/Core/HudPanels/Fold.h"
#include "Game/KT1/Core/HudQuick/Actions.h"
#include "Game/KT1/Core/HudQuick/Strip.h"
#include "Game/KT1/Host/HudIcons.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/Host/UiLooks.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "System/Log/ILog.h"

#include "lib/lua/include/LuaInclude.h"

#include <limits>
#include <memory>
#include <set>

namespace KT1 {
namespace {

namespace Q = Core::HudQuick;
namespace M = HudMatch;
namespace U = HudUnits;

constexpr char NAME[] = "HudQuick";
constexpr float REFRESH = 0.25f, GLIDE = 0.3f;   // DESIGN: seconds, as the Lua
constexpr float FRAME_FIT = 2.2f;               // PLACEHOLDER: camera distance an elmo of the framed box's half diagonal, as HudSelect's FIT
constexpr float CLOSEST = 300.0f;               // PLACEHOLDER: elmos, a camera without its own framing
constexpr float DOUBLE = 0.35f;           // REQ UI-SPEC 11.2: the double click window, seconds
constexpr float BLINK = 1.5f;             // PLACEHOLDER (UI-SPEC 5.5 "briefly"): the idle badge's blink, seconds
constexpr float BLINK_RATE = 4.0f;        // DESIGN: half-cycles a second
constexpr int ICON = 32, SMALL_ICON = 20; // DESIGN: dp inside the 44 dp button, and in the Bulkhead look's 46 x 30
constexpr int LEFT = 0, RIGHT = 1, MIDDLE = 2;   // DESIGN: RmlUi's buttons

struct Press { int button = LEFT; bool known = false, shift = false, ctrl = false; };

class HudQuick final: public HudKit::Panel {
public:
	HudQuick(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_quick.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-42, {   // DESIGN: the widget's layer
			{"callin", "ViewResize", "resize"},
			{"callin", "UnitCreated", "created"},
			{"callin", "UnitDestroyed", "destroyed"},
			{"action", "idleb", "key", {"=builders", "=yes"}},
			{"on", "selection", "selection"},
			{"action", "goidleb", "goidle"},
			{"action", "selidlet1", "tier1"},
			{"action", "idlefac", "key", {"=factories"}},
			{"action", "idlefac_cam", "key", {"=factories", "=yes"}},
			{"action", "fac_land", "domain", {"=land"}},
			{"action", "fac_air", "domain", {"=air"}},
			{"action", "fac_naval", "domain", {"=naval"}},
			{"action", "nearestidleb", "nearest"},
			{"action", "nearestfac", "nearestfac"},
			{"action", "nearestfac_land", "nearestfac", {"nil", "=land"}},
			{"action", "nearestfac_air", "nearestfac", {"nil", "=air"}},
			{"action", "nearestfac_naval", "nearestfac", {"nil", "=naval"}},
			{"action", "addnearestfac", "nearestfac", {"=yes"}},
			{"action", "addnearestidleb", "nearest", {"=yes"}},
			{"api", "hudQuick.Flyout", "flyout"},
			{"api", "hudQuick.FlyClick", "flyclick"},
			{"api", "hudQuick.Click", "click"},
			{"api", "hudQuick.Render", "render"},
			{"api", "hudQuick.Pin", "pin"},
			{"api", "hudQuick.SetBandBottom", "band"},
			{"api", "hudQuick.KeyCycle", "key"},
			{"api", "hudQuick.Nearest", "nearest"},
			{"api", "hudQuick.DomainCycle", "domain"},
		}};
	}
	void Taken() override {
		lastMarkup.reset();
		lastTop.reset();
		lastRight.reset();
		limit.reset();
		since = REFRESH;
		for (const int u: U::OfTeam(M::MyTeam())) if (U::Valid(u)) order.Observe(u);
		if (auto* strip = HudKit::El("quick")) strip->SetAttribute("data-kt1-hud-quick-owner", "native");
	}
	void Update(float dt) override {
		if (!Bulkhead()) SlideStrip(dt);
		since += dt;
		const int frame = M::Frame();
		if (frame == lastFrame && since < REFRESH) return;   // UI-173: refresh each simulation step, keep blinking when paused
		lastFrame = frame;
		since = 0.0f;
		Scan();
		if (Bulkhead()) return Render();   // idle state is steady here, no blink timer
		const auto& cmd = lists["cmd"];
		if (cmd.empty() || !Idle(cmd.front())) idleSince.reset();
		else if (!idleSince) idleSince = HudKit::Now();
		Render();
	}
	int Event(const std::string& name) override {
		if (name == "resize") lastTop.reset();
		else if (name == "created") {
			if (U::Commands(static_cast<int>(ArgNumber(2)))) order.Observe(static_cast<int>(ArgNumber(0)));   // DESIGN: unit, definition, team
		} else if (name == "destroyed") order.Forget(static_cast<int>(ArgNumber(0)));
		else if (name == "render") Render();
		else if (name == "click") {
			Press p{static_cast<int>(ArgNumber(1)), !ArgNil(2), ArgBool(2), ArgBool(3)};   // DESIGN: argument place
			Click(ArgString(0), p);
		} else if (name == "flyout") {
			flyout = ArgString(0);
			lastMarkup.reset();
			Render();
		} else if (name == "flyclick") FlyClick(ArgString(0), static_cast<int>(ArgNumber(1)), U::Keys().shift);
		else if (name == "band") {
			band.reset();
			if (!ArgNil(0)) band = ArgNumber(0);
			Place();
		} else if (name == "pin") {
			if (lastTop) lua_pushnumber(L, *lastTop); else lua_pushnil(L);
			if (limit) lua_pushnumber(L, *limit); else lua_pushnil(L);
			return 2;                     // DESIGN: top and fit
		} else if (name == "key") return Push(KeyCycle(ArgString(0), ArgBool(1)));
		else if (name == "domain") return Push(NearestFactory(false, ArgString(0)));   // PARITY:keyactions.lua:261-269 (OR6c)
		else if (name == "nearest") return Push(Nearest(ArgBool(0)));
		else if (name == "nearestfac") return Push(NearestFactory(ArgBool(0), ArgString(1)));
		else if (name == "selection") focus.Selected(M::Selection());
		else if (name == "goidle") {           // PARITY: lua.nx2:lua/keymap/keyactions.lua:208-211 (OR13): the idle engineer or commander nearest the pointer
			if (const auto u = Nearest(false, true)) {
				const auto look = focus.Press(*u);
				if (look == Q::IdleFocus::Look::Move) Jump(*u, true);
				else if (look == Q::IdleFocus::Look::Frame) Frame(*u, 0.0f);
			}
		} else if (name == "tier1") {
			Scan();
			// PARITY:keyactions.lua:217 (OR6c): the one nearest the pointer
			const auto at = Pointed();
			Q::RankedChoice best;
			for (const int u: lists["builders"]) {
				const auto* d = U::Of(L, u);
				const auto p = M::Unit(L, u);
				if (at && d != nullptr && p.valid && Q::Tier(*d) == 1.0f) best.Consider(u, -((p.x - at->x) * (p.x - at->x) + (p.z - at->z) * (p.z - at->z)));
			}
			if (best.best) U::Select(L, {*best.best});
		}
		return 0;
	}

private:
	int Push(std::optional<int> unit) {
		if (unit) lua_pushnumber(L, *unit); else lua_pushnil(L);
		return 1;
	}

	std::vector<int> ByCreation(std::vector<int> list) {
		std::sort(list.begin(), list.end(), [this](int a, int b) { return order.Rank(a) < order.Rank(b); });
		return list;
	}

	bool Idle(int unit) const {
		if (U::Transporter(unit)) return false;   // PARITY:faf-re Unit.cpp:12896 (OR6c): one that is carried is busy
		const auto* d = U::Of(L, unit);
		return d != nullptr && (d->factory ? U::FactoryOrders(L, unit, 1) : U::Orders(L, unit, 1)).empty();
	}
	std::string_view Domain(const Q::Def& d) const { return Q::Domain(d, d.firstOption == 0 ? nullptr : U::Find(d.firstOption)); }

	using Lists = std::map<std::string, std::vector<int>>;
	void Scan() {
		const int team = M::MyTeam();
		const auto looks = UiLooks::Now();
		const auto few = looks == UiLooks::PLAIN ? std::nullopt : U::OfTeamForStrip(L, team);
		// a unit new to the creation order takes its place in the team's own order, so that look is the full one
		if (!few || std::any_of(few->begin(), few->end(), [this](int u) { return U::Valid(u) && !order.Knows(u); })) return Fill(lists, U::OfTeam(team));
		Fill(lists, *few);
		if (looks != UiLooks::CHECK) return;
		Lists all = lists;
		Fill(all, U::OfTeam(team));
		UiLooks::Compared("quick strip", std::all_of(all.begin(), all.end(), [this](const auto& kind) { return lists[kind.first] == kind.second; }));
	}
	void Fill(Lists& lists, const std::vector<int>& units) {
		for (auto& [id, list]: lists) list.clear();
		for (const int u: units) {
			if (!U::Valid(u)) continue;
			const auto* d = U::Of(L, u);
			if (d == nullptr || !Q::Relevant(*d) || M::Unit(L, u).build < 1.0f) continue;
			order.Observe(u);   // units received from another team may have no creation event
			if (d->CommandUnit()) lists["cmd"].push_back(u);
			else if (d->ProductionFactory()) {
				if (!Idle(u) || Q::Excluded(*d)) continue;
				lists["factories"].push_back(u);
				lists["fac_" + std::string(Domain(*d))].push_back(u);
			} else if (Q::Builder(*d) && Idle(u)) lists["builders"].push_back(u);
		}
		for (auto& [id, list]: lists) std::sort(list.begin(), list.end());
	}
	std::vector<Q::Kind> Kinds() const {
		if (ProfileIs("idlefacsplit", true)) return {Q::KINDS_SPLIT.begin(), Q::KINDS_SPLIT.end()};
		return {Q::KINDS_ONE.begin(), Q::KINDS_ONE.end()};
	}
	bool Ours() const { return ProfileString("idleclicks") == "ours" || ProfileIs("idledropdown", true); }   // UI-T16: the dropdown option implies the flyout model

	void Jump(int unit, bool snap = false) {
		const auto at = M::Unit(L, unit);
		if (at.valid) Call("Spring.SetCameraTarget", {at.x, at.y, at.z, snap || Reduced() ? 0.0f : GLIDE});
	}
	// PARITY: faf-re sim/CCommandLuaFunctionRegistrations.cpp:3470-3478, render/camera/CameraImpl.cpp:2560-2627 (OR13): an idle key snaps
	// the camera to the unit and zooms to frame its box widened by cam_EntityBoxExpand each side
	void Frame(int unit, float expand = Q::FRAME_EXPAND) {
		const auto at = M::Unit(L, unit);
		if (!at.valid) return;
		const auto camera = M::CameraState();
		auto state = std::make_shared<HudKit::Table>();
		state->fields = {{"px", at.x}, {"py", at.y}, {"pz", at.z}, {"ry", 0.0f}, {"track", 0.0f}};
		const auto box = Q::FrameOf(at.x, at.z, 0.0f, expand);
		if (camera.name == "kardashev") {
			// C-9: this camera adds the 20 map units itself
			state->fields["frameX0"] = state->fields["frameX1"] = at.x;
			state->fields["frameZ0"] = state->fields["frameZ1"] = at.z;
			if (expand <= 0.0f) state->fields["frameTight"] = 1.0f;
		} else {
			const float fit = std::max(CLOSEST, (box.x1 - at.x) * 1.41421356f * FRAME_FIT);   // DESIGN: the half diagonal of the square
			for (const char* key: {"dist", "height"}) if (camera.state.contains(key)) state->fields[key] = fit;
		}
		Call("Spring.SetCameraState", {state, 0.0f});   // a snap, not a glide
	}
	bool Reduced() const {
		const auto v = Profile("reducemotion");
		const auto* b = std::get_if<bool>(&v);
		return b == nullptr ? !std::holds_alternative<std::monostate>(v) : *b;
	}

	void Click(const std::string& kind, const Press& press) {
		Scan();
		ClickList(kind, lists[kind], press);
	}
	void ClickList(const std::string& kind, const std::vector<int>& list, const Press& press) {
		const auto keys = U::Keys();
		const bool shift = press.known ? press.shift : keys.shift, ctrl = press.known ? press.ctrl : keys.ctrl;
		const bool ours = Ours();
		const bool original = !ours && kind != "cmd";
		const auto button = press.button == LEFT ? Q::Button::Left : press.button == RIGHT ? Q::Button::Right : Q::Button::Middle;
		const auto plan = clicks[kind].Take(list, button, original, shift, ProfileIs("midclickidle", true), HudKit::Now(), DOUBLE);
		if (!plan) return;
		auto pick = plan->all ? list : std::vector<int>{plan->focus};
		if (plan->screen) std::erase_if(pick, [this](int u) { return !U::OnScreen(L, u); });
		U::Select(L, pick, ours ? ctrl : shift);
		if (plan->zoom) Jump(plan->focus);
	}

	std::optional<int> Next(const std::vector<int>& list, const std::string& key) {
		Q::Cursor cursor;
		for (const int u: list) cursor.Consider(u, order.Rank(u), keyed[key]);
		if (!cursor.First()) return std::nullopt;
		keyed[key] = order.Rank(cursor.Next());
		return cursor.Next();
	}
	std::optional<int> FactoryCycle(bool camera) {
		auto list = ByCreation(lists["factories"]);
		const auto turn = [this](int u) {
			const auto* d = U::Of(L, u);
			return d == nullptr ? std::numeric_limits<int>::max() : Q::FactoryTurn(Q::Tier(*d), Domain(*d));
		};
		std::stable_sort(list.begin(), list.end(), [&](int a, int b) { return turn(a) < turn(b); });   // DESIGN: the oldest first within a turn
		if (list.empty()) {
			LOG("[HUD] no idle factory");
			return std::nullopt;
		}
		factoryAt = Q::NextFactory(list, M::Selection(), factoryAt);
		const int unit = list[factoryAt];
		U::Select(L, {unit});
		if (camera) Jump(unit);
		LOG("[HUD] idle factories: %d more after this one", static_cast<int>(list.size() - 1 - factoryAt));
		return unit;
	}
	std::optional<int> KeyCycle(const std::string& kind, bool camera) {
		Scan();
		if (kind == "factories") return FactoryCycle(camera);
		const auto list = ByCreation(lists[kind]);
		const auto unit = Next(list, kind);
		if (!unit) {
			LOG("%s", kind == "builders" ? "[HUD] no idle builder" : "[HUD] no idle factory");
			return std::nullopt;
		}
		int left = 0;
		for (const int u: list) left += order.Rank(u) > keyed[kind];
		U::Select(L, {*unit});
		if (camera) Frame(*unit);   // OR13: Period snaps and frames
		LOG("[HUD] idle %s: %d more after this one", kind.c_str(), left);
		return unit;
	}
	// the cursor's ground point, else the view centre's
	static std::optional<U::Spot> Pointed() {
		const auto mouse = U::Mouse();
		if (const auto at = U::Ground(static_cast<int>(mouse.x), static_cast<int>(mouse.y))) return at;
		const auto view = HudKit::ViewSize();
		return U::Ground(static_cast<int>(view.width / 2.0f), static_cast<int>(view.height) - 1 - static_cast<int>(view.height / 2.0f));   // DESIGN: the middle
	}
	// port 17-152: the own factory (idle or not) nearest the cursor's ground point, else the view centre's; add: it joins the selection
	std::optional<int> NearestFactory(bool add, const std::string& domain) {
		const auto at = Pointed();
		if (!at) return std::nullopt;
		Q::RankedChoice best;
		for (const int u: U::OfTeam(M::MyTeam())) {
			const auto* d = U::Of(L, u);
			if (!U::Valid(u) || d == nullptr || !d->ProductionFactory() || d->CommandUnit()) continue;
			if (!domain.empty() && Domain(*d) != domain) continue;
			const auto p = M::Unit(L, u);
			if (p.valid && p.build >= 1.0f) best.Consider(u, -((p.x - at->x) * (p.x - at->x) + (p.z - at->z) * (p.z - at->z)));
		}
		if (!best.best) return std::nullopt;
		U::Select(L, {*best.best}, add);
		return best.best;
	}
	// R7, R8: the nearest idle builder to the cursor's ground point, else to the view centre's
	std::optional<int> Nearest(bool add, bool commander = false) {
		Scan();
		const auto at = Pointed();
		if (!at) return std::nullopt;
		const auto selection = M::Selection();
		const std::set<int> selected(selection.begin(), selection.end());
		Q::RankedChoice best;
		const auto& builders = lists["builders"];
		for (const int u: builders) {
			if (add && selected.contains(u)) continue;
			const auto p = M::Unit(L, u);
			if (p.valid) best.Consider(u, -((p.x - at->x) * (p.x - at->x) + (p.z - at->z) * (p.z - at->z)));
		}
		// PARITY: the category ENGINEER holds the commanders (units.nx2 UEL0001); only the not-commander key leaves them out
		if (commander) for (const int u: lists["cmd"]) {
			const auto p = M::Unit(L, u);
			if (p.valid && Idle(u)) best.Consider(u, -((p.x - at->x) * (p.x - at->x) + (p.z - at->z) * (p.z - at->z)));
		}
		if (!best.best) return std::nullopt;
		// restart with just this builder when the selection holds anything that is not an idle builder
		const bool pure = std::all_of(selection.begin(), selection.end(), [&](int u) { return std::binary_search(builders.begin(), builders.end(), u); });
		U::Select(L, {*best.best}, add && pure && !selection.empty());
		return best.best;
	}

	std::vector<Q::Entry> Entries(const std::string& kind) {
		constexpr int EXPERIMENTAL = 4;   // DESIGN: the roster's fourth tier
		int tiers = Q::FLY_TIERS;
		bool field = false, support = false;
		for (const int u: lists[kind]) {
			const auto* d = U::Of(L, u);
			if (d == nullptr) continue;
			if (Q::Tier(*d) == EXPERIMENTAL) tiers = EXPERIMENTAL;
			if (kind != "builders") continue;
			const auto special = Q::SpecialBuilder(*d);
			field |= special == "field";
			support |= special == "support";
		}
		auto out = Q::FlyEntries(kind, tiers, field, support);
		for (const int u: lists[kind]) {
			const auto* d = U::Of(L, u);
			if (d == nullptr) continue;
			const auto special = kind == "builders" ? Q::SpecialBuilder(*d) : std::string_view{};
			const auto key = special.empty() ? (kind == "builders" ? std::string("t") : std::string(Domain(*d))) + Q::TierText(Q::Tier(*d)) : std::string(special);
			for (auto& e: out) if (e.key == key) e.units.push_back(u);
		}
		return out;
	}
	void FlyClick(const std::string& key, int button, bool shift) {
		Scan();
		for (const auto& e: Entries(flyout)) {
			if (e.key != key || e.units.empty()) continue;
			if (button != MIDDLE) {
				if (Ours()) U::Select(L, e.units, shift);
				else ClickList(flyout + "/" + key, e.units, {button, true, shift, false});
				return;
			}
			std::vector<int> keep;        // middle: keep that tier of the on-screen selection
			for (const int u: M::Selection()) {
				const auto* d = U::Of(L, u);
				if (d == nullptr || !U::OnScreen(L, u)) continue;
				if (key == "support" || key == "field") {
					if (Q::SpecialBuilder(*d) == key) keep.push_back(u);
					continue;
				}
				const auto tier = Q::TierText(Q::Tier(*d));
				if ("t" + tier == key || (tier.size() == 1 && key.back() == tier.front())) keep.push_back(u);
			}
			U::Select(L, keep);
		}
	}

	std::string Face(int unit) {
		const auto* d = U::Of(L, unit);
		if (d == nullptr) return {};
		const int size = Bulkhead() ? SMALL_ICON : ICON;
		const auto lex = HudIcons::Lexicon(d->id, size);
		return lex.empty() ? HudIcons::Image(d->id, Core::HudKit::Fmt("style=\"width: %ddp; height: %ddp;\"", size, size)) : lex;
	}
	int Shown(const std::string& kind) {  // the unit whose icon the button shows
		const auto& list = lists[kind];
		if (kind == "cmd") return list.front();
		Q::RankedChoice best;
		for (const int u: list) {
			const auto* d = U::Of(L, u);
			if (d == nullptr) continue;
			if (kind == "builders") {
				best.Consider(u, Q::BuilderPriority(*d));
				continue;
			}
			const float tier = Q::Tier(*d);
			const bool big = tier >= 4.0f || d->Param("tier") == "S";   // DESIGN: the experimental tiers
			best.Consider(u, Q::FacePriority(tier, Domain(*d), big, true));
		}
		return best.best.value_or(list.front());
	}

	std::string Markup(std::vector<std::string>& shown) {
		std::string out;
		const bool deck = Bulkhead();
		for (const auto& kind: Kinds()) {
			const std::string id = kind.id;
			const auto& list = lists[id];
			const bool cmd = id == "cmd";
			if (list.empty() || (!cmd && limit && static_cast<float>(shown.size()) >= *limit)) continue;
			shown.push_back(id);
			if (deck && cmd) {
				out += Q::CommanderButton(list.size(), Idle(clicks[id].NextFocus(list)));
				continue;
			}
			auto tip = Q::KindTip(kind, list.size(), Ours());
			std::string inner;
			bool idle = false;
			if (cmd) {
				const auto at = M::Unit(L, list.front());
				idle = Idle(list.front());
				const float age = idleSince ? HudKit::Now() - *idleSince : 0.0f;
				const bool lit = idle && idleSince && (Reduced() || age > BLINK || static_cast<int>(std::floor(age * BLINK_RATE)) % 2 == 0);   // DESIGN: the half-cycles
				inner = Q::HealthBar(at.maxHealth > 0.0f ? std::max(0.0f, at.health / at.maxHealth) : 0.0f, lit);
				const int commander = list.front();
				if (const auto* d = U::Of(L, commander))
					inner += Q::ShieldBar(*d, Toggles::Allowed(commander, Core::Toggles::Cap::Shield), U::Rule(commander, "shield_health"), U::Rule(commander, "shield_up") == 1.0f);
				if (!idle) tip.title += " (busy)";
			} else {
				inner = "<div class=\"qcount\">" + Q::Count(list.size()) + "</div>";
				inner += "<div class=\"qexpand\" id=\"qe-" + id + "\" tip=\"Show idle groups\">" + (flyout == id ? "&gt;" : "&lt;") + "</div>";
				if (flyout == id) inner += Q::Flyout(Entries(id));
			}
			out += Q::Button(kind, tip, cmd && !idle, deck ? std::string() : Face(Shown(id)), inner, false, deck && flyout == id);
		}
		if (deck || out.empty()) return out;
		if (fold.Gone()) shown.clear();      // UI24: folded, the arrow alone
		return "<div class=\"qfold\" id=\"qb-fold\" tip=\"Hide or show the idle strip\">" + std::string(fold.Arrow(true)) + "</div>" + (fold.Gone() ? std::string() : out);
	}
	Core::HudPanels::Fold fold;            // UI24
	bool Animate() const { return !ProfileIs("uianim", false); }
	void SlideStrip(float dt) {            // UI24: the strip slides to the right edge and back
		if (auto* strip = HudKit::El("quick")) fold.Measure(strip->GetOffsetWidth());
		if (!fold.Step(dt, Animate())) return;
		HudKit::Slide("quick", "qb-fold", fold.Px(true));
		if (fold.Moving()) return;
		lastMarkup.reset();
		Render();
	}

	bool expandPressed = false;
	static bool Editing() {
		const auto* hud = HudKit::El("hud");
		return Bulkhead() && hud && hud->IsClassSet("edit");
	}
	void Wire(const std::string& kind) {
		// The small edge button opens the list without changing the selection.
		if (kind != "cmd") On("qe-" + kind, "mousedown", [this](const Rml::Dictionary&) { expandPressed = true; });
		On("qb-" + kind, "mousedown", [this, kind](const Rml::Dictionary& ev) {
			if (Editing()) { expandPressed = inFlyout = false; return; }
			if (std::exchange(inFlyout, false)) return;   // a press in the flyout is the flyout's
			Press p{Rml::Get(ev, "button", 0), ev.find("shift_key") != ev.end() || ev.find("ctrl_key") != ev.end(), Rml::Get(ev, "shift_key", 0) != 0, Rml::Get(ev, "ctrl_key", 0) != 0};
			if (std::exchange(expandPressed, false) || (p.button == RIGHT && kind != "cmd" && Ours())) {
				flyout = flyout == kind ? std::string() : kind;
				lastMarkup.reset();
				Render();
				return;
			}
			if (p.button == RIGHT && Ours()) p.button = LEFT;   // the original's right is its own gesture
			Click(kind, p);
		});
		On("qb-" + kind, "mouseout", [this, kind, drawn = drawings](const Rml::Dictionary&) {
			if (drawn != drawings) return;   // the button was drawn again under the pointer, which did not leave it
			if (Bulkhead() && kind == "cmd") clicks[kind].Leave();
			else clicks.erase(kind);
		});
	}

	void Render() {
		if (!flyout.empty() && lists[flyout].empty()) flyout.clear();
		if (Bulkhead()) {
			const bool split = ProfileIs("idlefacsplit", true);
			HudKit::Class("quick", "split", split);
			if (split ? flyout == "factories" : flyout.starts_with("fac_")) flyout.clear();
		}
		std::vector<std::string> shown;
		auto text = Markup(shown);
		Show("quick", !text.empty() && !M::Spectating());
		auto* strip = HudKit::El("quick");
		if (strip == nullptr) return;
		if (lastMarkup != text) {
			++drawings;
			strip->SetInnerRML(text);
			lastMarkup = std::move(text);
			if (!Bulkhead()) HudKit::Slide("quick", "qb-fold", fold.Px(true));   // UI24: new items stand where the slide is
			for (const auto& kind: shown) Wire(kind);
			if (!Bulkhead()) On("qb-fold", "mousedown", [this](const Rml::Dictionary&) {
				Call("WG.sound.UI", {std::string(fold.Toggle())});
				fold.Step(0.0f, Animate());
				flyout.clear();
				lastMarkup.reset();
				Render();
			});
			if (!flyout.empty()) {
				On("qfly", "mousedown", [this](const Rml::Dictionary&) { inFlyout = true; });
				int i = 0;
				for (const auto& e: Entries(flyout)) {
					++i;
					if (e.units.empty()) continue;
					const auto cell = "qf-" + std::to_string(i);
					On(cell, "mouseout", [this, id = flyout + "/" + e.key, drawn = drawings](const Rml::Dictionary&) { if (drawn == drawings) clicks.erase(id); });
					On(cell, "mousedown", [this, key = e.key](const Rml::Dictionary& ev) {
						if (Editing()) return;
						FlyClick(key, Rml::Get(ev, "button", 0), Rml::Get(ev, "shift_key", 0) != 0);
					});
				}
			}
		}
		Place();
	}

	Q::Placement Band(float x0, float x1) const {
		Q::Obstacles occupied;
		const auto avoid = [&](Rml::Element* e) {
			if (e != nullptr && e->GetOffsetWidth() > 0.0f && e->GetOffsetHeight() > 0.0f && !e->IsClassSet("hidden")
				&& e->GetAbsoluteLeft() < x1 && e->GetAbsoluteLeft() + e->GetOffsetWidth() > x0)
				occupied.emplace_back(e->GetAbsoluteTop(), e->GetAbsoluteTop() + e->GetOffsetHeight());
		};
		if (auto* column = HudKit::El("rcol")) for (int i = 0; i < column->GetNumChildren(); ++i) avoid(column->GetChild(i));
		for (const char* id: {"minimap", "chatfeed", "chatline", "ucard", "info", "relpanel"}) avoid(HudKit::El(id));
		const float height = HudKit::ViewSize().height;
		// With a scoreboard, pin the first shortcut to the top of the free gap.
		// Keep the normal centre preference when the board has been closed.
		auto* score = HudKit::El("score");
		const bool dock = score && !score->IsClassSet("hidden") && score->GetOffsetHeight() > 0.0f;
		return Q::FreeBand(dock ? 0.0f : height, HudKit::DpRatio(), band.value_or(height), static_cast<int>(Kinds().size()), std::move(occupied));
	}
	// the pin (owner 2026-10-30): the strip's top stays put while kinds come and go
	void Place() {
		auto* strip = HudKit::El("quick");
		if (strip == nullptr || strip->IsClassSet("hidden") || strip->GetOffsetWidth() <= 0.0f) return;
		if (Bulkhead()) return;           // it stands in the groups' panel, with every kind
		// Always try the skin's original edge first, including after a panel moves away.
		const float width = HudKit::ViewSize().width, dp = HudKit::DpRatio(), edge = width - 4.0f * dp;
		// The expand arrows project about 22dp to the left of the buttons.
		const float span = strip->GetOffsetWidth() + 22.0f * dp;
		auto at = Band(edge - span, edge);
		float right = 0;
		if (at.fit == 0) {
			if (auto* column = HudKit::El("rcol")) {
				const float side = column->GetAbsoluteLeft() - 8.0f * dp;
				if (side > span) {
					at = Band(side - span, side);
					if (at.fit > 0) right = width - side;
				}
			}
			// Even if both lanes are entirely blocked, keep the commander reachable.
			if (at.fit == 0) at = {8.0f * dp, 1.0f};
		}
		if (right != lastRight) {
			lastRight = right;
			if (right > 0) strip->SetProperty("right", std::to_string(static_cast<int>(right)) + "px");
			else strip->RemoveProperty("right");
		}
		if (at.top != lastTop) {
			lastTop = at.top;
			strip->SetProperty("top", std::to_string(static_cast<int>(at.top)) + "px");
		}
		if (at.fit == limit) return;
		limit = at.fit;
		lastMarkup.reset();
		Render();
	}

	Lists lists;
	std::map<std::string, int> keyed;
	size_t factoryAt = 0;                  // the idle factory key's place in its list
	std::map<std::string, Q::ClickState> clicks;
	unsigned drawings = 0;               // how often the strip was drawn: a document event comes a step later
	Q::CreationOrder order;
	Q::IdleFocus focus;
	int lastFrame = -1;
	std::optional<std::string> lastMarkup;
	std::optional<float> lastTop, lastRight, limit, band, idleSince;
	std::string flyout;
	bool inFlyout = false;
	float since = REFRESH;
};

} // namespace

KT1_REGISTER_SYSTEM(HudQuick, 8022, HudQuick)
} // namespace KT1
