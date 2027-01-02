/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Queue editing (code/LuaUI/Widgets/hud_queueedit.lua): the waypoint drag (UI-151 v2), the area attack (INT-43, UIA-026), Stop, and
// copied and distributed orders (UI-152).

#include "InputPanel.h"

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Core/HudPlacement/SiteOrders.h"
#include "Game/KT1/Core/Input/DragSite.h"
#include "Game/KT1/Core/Input/Ringing.h"
#include "Game/KT1/Core/Input/Split.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudDraw.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/Host/InputWorld.h"
#include "Game/KT1/Core/HudUnitPanel/OrderStamp.h"
#include "Game/KT1/Core/OrderGeom/DragPreview.h"
#include "Game/KT1/Core/OrderGeom/FormationCentres.h"
#include "Game/KT1/Core/Orders/QueueHandling.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Core/Rally/RallyCore.h"
#include "Map/Ground.h"
#include "Rendering/GL/glExtra.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Sim/Units/CommandAI/Command.h"
#include "System/Log/ILog.h"
#include "System/Platform/Misc.h"
#include "Sim/Misc/GlobalSynced.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <map>
#include <tuple>

namespace KT1 {
namespace {

namespace I = Core::Input;
namespace M = HudMatch;
namespace U = HudUnits;
constexpr int CMD_UPGRADE = 39300;   // DESIGN: eco_upgrade.lua (ECO-011)
constexpr int DOCK = 39500;               // DESIGN: the game's order id

constexpr char NAME[] = "InputQueue";
constexpr float GRAB = 10.0f;             // PLACEHOLDER: pixels to grab a waypoint
constexpr SColor AREA(0.95f, 0.3f, 0.2f, 0.85f);                                // PLACEHOLDER: the attack family
constexpr HudSites::P::Colour HANDLE{0.95f, 0.9f, 0.6f, 0.9f};                  // PLACEHOLDER: the formation slots' sand
constexpr float HANDLE_R = 12.0f, LINE = 2.0f;                                   // DESIGN: elmos, pixels
constexpr int AREA_SIDES = 48, HANDLE_SIDES = 16;                               // DESIGN
constexpr char PATROL_TEXT[] = "Patrol Initiated to location!";                // PARITY: the original's cursor text (Engine0012)
constexpr float PATROL_S = 3.0f;                                                 // PARITY: the original's cursor text seconds
constexpr float PATROL_SIZE = 14.0f, PATROL_UP = 20.0f;                         // PLACEHOLDER: pixels
constexpr char COORDINATE_RIGHT[] = "Double right-click for coordinated attack";   // PARITY: the original's cursor text (port 17-074)
constexpr char COORDINATE_LEFT[] = "Double left-click for coordinated attack";     // PARITY: the same, with the attack order armed
constexpr char CONVERT_RIGHT[] = "Right-click to convert moves into patrol";       // PARITY: the original's cursor text (Engine0010, port 17-160)
constexpr char COORDINATED_TEXT[] = "Coordinated Attack!";                       // PARITY: the original's cursor text on the second click
constexpr float CLICK_PX = 6.0f, SAME_PLACE = 4.0f;                              // DESIGN: pixels, elmos

struct Waypoint {
	I::Point pos;
	int cmd = 0;
	std::optional<float> target;          // the order's unit or feature
	int unit = 0;                         // the unit whose marker was grabbed, and the order's place in its queue (Q1-H2)
	size_t index = 0;
	bool rally = false;                   // audit-waypoint-editing W2, W3: a factory rally node (index from 0 in its rally list)
	bool ferry = false;                   // MO11: a point of a ferry route; unit: its beacon, index: 0 the beacon, then the points in order
	I::Point mark{};                      // a move's marker as drawn: the formation's centre, or pos
	int after = 0;                        // the moves behind it in that queue with the same marker
	unsigned tag = 0;
	std::vector<I::HeldPoint> holders{};
	std::vector<I::HeldRally> rallies{};
	bool PointOrder() const { return !target && !rally && !ferry; }
};

class InputQueue final: public InputPanel {
public:
	InputQueue(): InputPanel(PanelInfo(NAME, "LuaUI/input/input_queue.lua (hud_queueedit)")) {}

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On) return {};
		return {-49, {                    // DESIGN: the widget's layer
			{"step", "", ""},
			{"action", "stop", "stopall"},
			{"action", "stopclear", "stopall"},
			{"action", "copyorders", "copy"},
			{"action", "copyorders_add", "copy", {"=add"}},
			{"action", "distributeorders", "distribute"},
			{"action", "distributeorders_add", "distribute", {"=add"}},
			{"action", "distributeorders_context", "distributectx"},
			{"action", "killselected", "kill"},
			{"action", "assisthighest", "assist"},
			{"action", "softstop", "softstop"},
			{"action", "abortnav", "abortnav"},
			{"action", "upgradehover", "upgradehover"},
			{"action", "upgradehover_pause", "upgradepause"},
			{"action", "dockdamaged", "dockdamaged"},
			{"action", "dock", "dock"},
			{"action", "loadtransports", "load"},
			{"action", "loadin", "loadin"},
			{"action", "loadin_clear", "loadin", {"=clear"}},
			{"action", "loadnearby", "loadnearby"},
			{"action", "ringstorage", "ringstorage"},
			{"action", "ringfab", "ringfab"},
			{"action", "ringpower", "ringpower"},
			{"callin", "MousePress", "press", {"hudOrderLines.QueueKey"}},
			{"callin", "MouseMove", "move"},
			{"callin", "MouseRelease", "release"},
			{"callin", "CommandNotify", "order", {"~3"}},
			{"callin", "DrawWorld", "draw"},
			{"callin", "DrawScreen", "label", {"hudOrderLines.QueueKey"}},
			{"api", "hudQueueEdit.Stop", "stop"},
			{"api", "hudQueueEdit.ToEngineers", "engineers"},
			{"api", "hudQueueEdit.StopClear", "stop"},
			{"api", "hudQueueEdit.CopyOrders", "copy"},
			{"api", "hudQueueEdit.DistributeOrders", "distribute"},
			{"api", "hudQueueEdit.AreaAttack", "area"},
			{"api", "hudQueueEdit.LoadTransports", "loadnearby"},
			{"api", "hudQueueEdit.LoadSelected", "loadselected"},
			{"api", "hudQueueEdit.DockDamaged", "dockdamaged"},
			{"api", "hudQueueEdit.WaypointAt", "at", {"hudOrderLines.QueueKey"}},
			{"api", "hudQueueEdit.RowPress", "rowpress", {"hudOrderLines.QueueKey"}},
			{"api", "hudQueueEdit.RowRelease", "rowrelease"},
			{"api", "hudQueueEdit.Grabs", "grabs", {"hudOrderLines.QueueKey"}},
			{"api", "hudQueueEdit.Hovering", "hovering", {"hudOrderLines.QueueKey"}},
			{"api", "hudQueueEdit.Dragging", "dragging"},
			{"api", "hudQueueEdit.DragHidden", "draghidden"},
			{"api", "hudQueueEdit.PatrolDrop", "patroldrop", {"hudOrderLines.QueueKey"}},
		}};
	}
	void Taken() override {
		drag.reset();
		removing.reset();
		Core::OrderGeom::TheDragPreview().Clear();
		area.reset();
		convert.reset();
		patrolText.reset();
		offered.reset();
		clicks = {};
		upgradePauses.clear();
		capTaps = {};
		ringPresses = {};
	}
	void Update(float dt) override {
		PortLeavesTest(dt);
		if (!upgradePauses.empty()) PauseStartedUpgrades();
	}
	// 17-045: a factory assisting another factory copies its repeat setting.
	// InputCursor owns assist-to-unpause so WAIT is only toggled once.
	void AssistHooks() const {
		constexpr int ID_AND_TARGET = 3;   // DESIGN: id, target, options
		if (Args() != ID_AND_TARGET || ArgNil(0) || ArgNil(1)) return;
		const int id = static_cast<int>(ArgNumber(0));
		if (id != U::CMD_GUARD_ID) return;
		const int target = static_cast<int>(ArgNumber(1));
		if (target >= Input::MaxUnits() || U::TeamOf(target) != M::MyTeam()) return;
		const auto* t = U::Of(L, target);
		if (t == nullptr || !t->factory) return;
		const bool repeat = U::Repeating(L, target);
		for (const int u: M::Selection())
			if (const auto* d = U::Of(L, u); d != nullptr && d->factory && u != target && U::Repeating(L, u) != repeat)
				Input::Give(L, {u}, U::CMD_REPEAT_ID, {repeat ? 1.0f : 0.0f});
	}
	// port 11-035: an unload order given to empty transports and land units together: they pick the units up, then fly them there
	bool Ferry() {
		const int n = Args();
		if (n < 5 || ArgNil(0) || static_cast<int>(ArgNumber(0)) != CMD_UNLOAD_UNITS) return false;   // DESIGN: id, x, y, z, options
		const auto selected = M::Selection();
		const auto lifts = HudUnits::Lifts(L, selected);
		if (lifts.empty()) return false;
		std::vector<float> at;
		for (int i = 1; i < n - 1; ++i) at.push_back(ArgNumber(i));
		const auto options = static_cast<unsigned char>(ArgNumber(n - 1));
		std::set<int> loading, riding;
		for (const auto& l: lifts) {
			const unsigned char how = loading.insert(l.transport).second ? options : static_cast<unsigned char>(options | Input::SHIFT);
			// Stop first. A stop after LOAD cancels the rider's new reservation.
			if ((options & Input::SHIFT) == 0) Input::Give(L, {l.rider}, Input::STOP, {});
			Input::Give(L, {l.transport}, CMD_LOAD_UNITS, {static_cast<float>(l.rider)}, how);
			riding.insert(l.rider);
		}
		for (const int u: selected) {
			if (riding.contains(u)) continue;
			const auto* d = U::Of(L, u);
			if (d == nullptr) continue;
			if (!loading.contains(u) && !d->CargoTransport()) {
				// 11-035 overflow land units walk to the destination.
				if (!d->canFly && d->canMove && d->minWaterDepth <= 0)
					Input::Give(L, {u}, Input::MOVE, {at[0], at[1], at[2]}, options);
				continue;
			}
			Input::Give(L, {u}, CMD_UNLOAD_UNITS, at, loading.contains(u) ? static_cast<unsigned char>(options | Input::SHIFT) : options);
		}
		return true;
	}
	int Event(const std::string& name) override {
		enum Place { KEY, X, Y, BUTTON };  // DESIGN: argument places of a press
		if (name == "press") return Answer(Press(ArgBool(KEY), ArgNumber(X), ArgNumber(Y), static_cast<int>(ArgNumber(BUTTON))));
		if (name == "dragging") return Answer(drag.has_value());
		if (name == "rowpress") {
			const auto m = Input::Mouse();
			return Answer(PressRemove(ArgBool(KEY), m.x, m.y));
		}
		if (name == "rowrelease") {
			if (removing) {
				const auto m = Input::Mouse();
				Release(m.x, m.y);
			}
			return 0;
		}
		if (name == "draghidden") return Answer(drag && drag->hidden);   // OR17: checks
		if (name == "patroldrop") {
			if (drag) return Answer(false);
			const auto m = Input::Mouse();
			return Answer(Convertible(ArgBool(KEY), m.x, m.y).has_value());
		}
		if (name == "hovering") {
			const auto m = Input::Mouse();
			return Answer(!m.left && U::ActiveId().value_or(0) == 0 && ArgBool(KEY) && Shown(m.x, m.y));
		}
		if (name == "order") {             // an engine stop goes through the same rule
			const bool stop = !ArgNil(0) && static_cast<int>(ArgNumber(0)) == Input::STOP;
			if (stop) Stop(M::Selection());
			if (!stop) AssistHooks();
			return Answer(stop || AutoRing() || Ferry());   // a successful ring replaces the guard that would clear it
		}
		if (name == "at") return PushAt();
		if (name == "grabs") return Answer(GrabbedAt(ArgBool(KEY), ArgNumber(X), ArgNumber(Y)).has_value());
		if (name == "area") return Area();
		if (name == "move") Move(ArgNumber(0), ArgNumber(1));
		else if (name == "release") Release(ArgNumber(0), ArgNumber(1));
		else if (name == "draw") Draw();
		else if (name == "label") { CoordinateHint(ArgBool(0)); ConvertHint(ArgBool(0)); PatrolText(); }
		else if (name == "stopall") Stop(M::Selection());
		else if (name == "stop") Stop(Listed(0));
		else if (name == "copy") Copy();
		else if (name == "distribute") Distribute(ArgBool(0));
		else if (name == "distributectx") Distribute(true, true);
		else if (name == "kill") Input::Give(L, M::Selection(), Input::SELFD, {Core::Orders::SELFD_NOW});   // ORD-010 v10 R4 kill-selected
		else if (name == "assist") AssistHighest();
		else if (name == "softstop") SoftStop();
		else if (name == "abortnav") AbortNav();
		else if (name == "upgradehover" || name == "upgradepause") UpgradeHovered(name == "upgradepause");
		else if (name == "dockdamaged") Dock(true);
		else if (name == "dock") Dock(false);
		else if (name == "load") ArmUnload();   // PARITY: lua.nx2:lua/keymap/keyactions.lua:1422 (OR15, KEY-043): U arms the transport order only
		else if (name == "loadin") LoadTransports(false, !ArgBool(0));   // PARITY: keyactions.lua:1609-1628 (ORD-063): selected units board selected transports
		else if (name == "loadnearby") LoadTransports(true);   // DESIGN: an extra, unbound (ui-scan UI25): nearby idle transports too
		else if (name == "loadselected") LoadTransports(false);   // the transport tile's right-click: never calls a transport from outside the selection
		else if (name == "engineers") ToEngineers();
		else if (name == "ringstorage") RingRound(I::RingKind::Storages);
		else if (name == "ringfab") RingRound(I::RingKind::Fabricators);
		else if (name == "ringpower") RingRound(I::RingKind::Power);
		return 0;
	}

private:
	// facing: a build order's; hidden: OR17, a building may not go where it is now
	struct Drag { Waypoint w; std::optional<I::Point> to; int facing = 0; bool hidden = false; };
	struct AreaDrag {                 // Attack held on the ground: its order is given, a circle adds the rest
		I::Point centre;
		std::optional<float> radius;
		std::vector<int> units;   // who took the press's order
		bool follows = false;     // the first of them attacks the ground
		bool shift = false;       // at the press
	};
	struct CursorText { float x = 0, y = 0, at = 0; bool attack = false; };
	struct Offered { Waypoint w; unsigned tag = 0; };
	struct Convert { Waypoint w; float x = 0, y = 0; };

	static I::Queue QueueOf(lua_State* L, int unit) {
		I::Queue out;
		for (auto& o: U::Orders(L, unit)) out.push_back({o.id, o.tag, std::move(o.params), o.options});
		return out;
	}
	static bool HasGuard(int u) {
		for (const auto& button: U::Buttons(u)) if (button.id == Input::GUARD && !button.disabled) return true;
		return false;
	}
	static bool CanHelp(int u, int def) { return Input::CanAssist(def) && HasGuard(u); }
	// port 10-015, UI-194: the selection guards the best engineer, and the best engineers of its faction stay selected
	void AssistHighest() {
		I::Members seen;
		for (const int u: M::Selection()) {
			if (U::TeamOf(u) != M::MyTeam()) continue;
			if (const auto* d = U::Of(L, u)) seen.push_back({u, 0.0f, 0.0f, I::KindOf(*d, {Input::CanAssist(d->id)})});
		}
		auto plan = I::FilterEngineers(std::move(seen));
		if (plan.keep.empty()) return;
		std::erase_if(plan.assist, [](int u) { return !HasGuard(u); });
		// PARITY: the original clears every unit's orders first, the lead's too, with or without Shift
		Input::Give(L, {plan.keep.front()}, Input::STOP, {}, 0);
		if (!plan.assist.empty()) Input::Give(L, plan.assist, Input::GUARD, {static_cast<float>(plan.keep.front())}, 0);
		U::Select(L, plan.keep);
	}
	// port 17-103: ask the abort-navigation rule to drop the selection's current path
	void AbortNav() const {
		std::string ids;
		for (const int u: M::Selection()) ids += (ids.empty() ? "" : ",") + std::to_string(u);
		if (!ids.empty()) RulesMsg("kt1_abortnav " + ids);
	}
	// port 17-118: the own structure under the pointer gets the upgrade order; none there: the selected structures that offer it
	void UpgradeHovered(bool pause) {
		const auto m = Input::Mouse();
		const auto t = Input::TraceAt(m.x, m.y);
		const auto targets = I::UpgradeTargets(t.kind == Input::Hit::Unit ? t.id : -1, M::Selection(), [](int u) {
			for (const auto& b: U::Buttons(u)) if (b.id == CMD_UPGRADE && !b.disabled) return true;
			return false;
		});
		if (targets.empty()) return Echo("[HUD] Upgrade: point at one of your structures that can be upgraded");
		for (const int u: targets) {
			upgradePauses.erase(u);
			if (pause && U::Rule(u, "eco_upgrade_state").value_or(0) == 0)
				upgradePauses[u] = {U::Seen(u).def, M::Frame(), U::Keys().shift, {}};
		}
		Input::Give(L, targets, CMD_UPGRADE, {}, U::Keys().shift ? Input::SHIFT : 0);
	}
	std::map<int, I::UpgradePause> upgradePauses;
	void PauseStartedUpgrades() {
		using Step = I::UpgradePause::Step;
		std::vector<int> pause;
		for (auto it = upgradePauses.begin(); it != upgradePauses.end();) {
			const int u = it->first;
			auto& request = it->second;
			const auto* d = U::TeamOf(u) == M::MyTeam() ? U::Of(L, u) : nullptr;
			if (!d) { it = upgradePauses.erase(it); continue; }
			const int most = request.shifted ? -1 : 1;
			const auto q = d->factory ? U::FactoryOrders(L, u, most) : U::Orders(L, u, most);
			std::optional<unsigned> tag;
			if (request.shifted) for (const auto& order: q) if (order.id == CMD_UPGRADE) { tag = order.tag; break; }
			const auto step = request.Observe(M::Frame(), M::FramesPerSecond(), d->id,
				U::Rule(u, "eco_upgrade_state").value_or(0) > 0, !q.empty() && q.front().id == U::CMD_WAIT_ID, tag);
			if (step == Step::Pause) pause.push_back(u);
			if (step == Step::Pending) ++it;
			else it = upgradePauses.erase(it);
		}
		if (!pause.empty()) U::Give(L, pause, U::CMD_WAIT_ID);
	}
	// 17-140: protect work in progress, including a mobile producer's
	// product. Its build commands share the normal queue with navigation.
	void SoftStop() const {
		std::vector<int> others;
		for (const int u: M::Selection()) {
			const auto* d = U::Of(L, u);
			if (!d) {
				others.push_back(u);
				continue;
			}
			const auto queued = U::Orders(L, u);
			const bool upgrading = d->Structure()
				&& std::any_of(queued.begin(), queued.end(), [](const auto& o) { return o.id == CMD_UPGRADE; });
			const auto kind = I::SoftStopOf(d->params.contains("spc_silo_kind"), d->factory || d->MobileFactory(), upgrading);
			if (kind == I::Soft::ClearOrders) {
				const auto clear = I::StopLauncher(queued, false);
				if (!clear.tags.empty()) Input::Give(L, {u}, Input::REMOVE, clear.tags);
				continue;
			}
			if (kind == I::Soft::Stop) {
				others.push_back(u);
				continue;
			}
			const auto job = U::Building(L, u);
			const auto orders = d->factory ? U::FactoryOrders(L, u) : U::Orders(L, u);
			const auto tags = I::SoftStopTags(orders, job && U::Seen(*job).build > 0.0f);
			if (!tags.empty()) U::Give(L, {u}, U::CMD_REMOVE_ID, tags, d->factory ? U::CTRL : U::NONE);
		}
		Stop(others, false);
	}
	// 17-107: only damaged aircraft with an available dock command.
	// PARITY: lua.nx2:lua/keymap/keyactions.lua:1590-1605 (ORD-013): dock, or dock the damaged only; Shift at the press queues
	void Dock(bool damagedOnly) {
		std::vector<int> hurt;
		for (const int u: M::Selection()) {
			const auto f = U::Seen(u);
			const auto* d = U::Find(f.def);
			if (!d || !d->canFly || (damagedOnly && !I::NeedsDock(f.health, f.maxHealth))) continue;
			for (const auto& b: U::Buttons(u)) if (b.id == DOCK && !b.disabled) {
				hurt.push_back(u);
				break;
			}
		}
		Input::Give(L, hurt, DOCK, {}, U::Keys().shift ? Input::SHIFT : 0);
		Echo("[HUD] Docking " + std::to_string(hurt.size()) + (damagedOnly ? " damaged aircraft" : " aircraft"));
	}
	// OR8a: with a transport selected the key arms the unload order: the next click sets the cargo down there, or flies
	// selected land units there (Ferry). PARITY:defaultKeyMap.lua:117, CWldSession.cpp:9892-9950
	bool ArmUnload() const {
		const auto selected = M::Selection();
		const bool lifts = std::any_of(selected.begin(), selected.end(), [&](int u) {
			const auto* d = U::Of(L, u);
			return d != nullptr && d->CargoTransport();
		});
		if (!lifts) return false;
		for (const auto& b: U::ActiveButtons()) if (b.id == CMD_UNLOAD_UNITS && !b.disabled) {
			U::Arm(b.index);
			return true;
		}
		return false;
	}
	// port 17-111, 11-118 smart load: the selected units board the selected (else nearby idle) empty transports, spread by room
	void LoadTransports(bool nearby, std::optional<bool> append = std::nullopt) const {
		const bool shift = append.value_or(U::Keys().shift);
		std::set<int> loading;
		for (const auto& l: HudUnits::SmartLifts(L, M::Selection(), nearby)) {
			const bool first = loading.insert(l.transport).second;
			// Pickup starts the rider's walk immediately. A subsequent STOP cancels that reservation.
			if (!shift) Input::Give(L, {l.rider}, Input::STOP, {});
			Input::Give(L, {l.transport}, CMD_LOAD_UNITS, {static_cast<float>(l.rider)}, shift || !first ? Input::SHIFT : 0);
		}
	}
	// port 17-113: keep only the engineers of the selection; says so instead of clearing it when there are none
	void ToEngineers() {
		std::vector<int> engineers;
		for (const int u: M::Selection())
			if (const auto* d = U::Of(L, u); d != nullptr && I::KindOf(*d, {Input::CanAssist(d->id)}).engineer) engineers.push_back(u);
		if (engineers.empty()) Echo("No engineers in the selection.");
		else U::Select(L, engineers);
	}
	static std::vector<int> OwnUnits() {   // UI-151 v2 R2, R4: any own unit, not only the selection
		auto out = U::OfTeam(M::MyTeam());
		for (const int u: M::Selection()) if (U::TeamOf(u) != M::MyTeam()) out.push_back(u);   // another side's, under its control
		return out;
	}
	static std::optional<I::Point> Ground(float x, float y) {
		const auto at = Input::GroundAt(x, y);
		return at ? std::optional<I::Point>(ToPoint(*at)) : std::nullopt;
	}
	// where a queued order points
	std::optional<I::Point> PointOf(const U::OrderView& c) const {
		constexpr size_t PLACE = 3;        // DESIGN: x, y, z
		if (c.count >= PLACE) return I::Point{c.params[0], c.params[1], c.params[2]};   // DESIGN: x, y, z
		if (c.count != 1) return std::nullopt;
		const int id = static_cast<int>(c.params[0]);
		if (id >= Input::MaxUnits()) {
			const int feature = id - Input::MaxUnits();
			const auto at = Input::IsProp(feature) ? std::nullopt : Input::FeaturePlace(L, feature);   // a prop's waypoint is not draggable
			return at ? std::optional<I::Point>(ToPoint(*at)) : std::nullopt;
		}
		const auto at = HudSites::Place(L, id);
		return at ? std::optional<I::Point>(ToPoint(*at)) : std::nullopt;
	}
	// UI-153 R7: a formation slot's marker is drawn at the formation's centre
	static auto MarkOf(int unit) {
		return [unit](I::Point p) {
			Core::OrderGeom::FormationCentres::Shared().Centre(unit, p.x, p.z, p.x, p.z);
			return p;
		};
	}
	// the queued order under a screen point; centres: a formation's shared marker counts too (an edit of one is not offered)
	std::optional<Waypoint> At(float x, float y, bool centres = false) const {
		const auto found = Search(x, y);
		return centres ? found.marked : found.plain;
	}
	// the same for the hints at the pointer, which ask several times a picture: one search for all of them
	std::optional<Waypoint> Shown(float x, float y, bool centres = false) const {
		const auto now = std::tuple(globalRendering->drawFrame, gs->frameNum, Core::HudUnitPanel::OrderStamp(), x, y);
		if (!shown || shown->first != now) shown.emplace(now, Search(x, y));
		return centres ? shown->second.marked : shown->second.plain;
	}
	struct Under { std::optional<Waypoint> plain, marked; };   // At without and with centres
	mutable std::optional<std::pair<std::tuple<decltype(CGlobalRendering::drawFrame), int, uint32_t, float, float>, Under>> shown;
	Under Search(float x, float y) const {
		Under best;
		I::NodePick plain{GRAB * Scale()}, marked = plain;
		for (const int u: OwnUnits()) {
			bool after = false;            // the moves behind the marker are still to be counted
			U::EachOrder(L, u, [&](size_t i, const U::OrderView& c) {
				// bug 26: an order the engine adds itself (a patrol's leading fight at its current goal) is not grabbed: the patrol
				// point under it is, and the draw moves the internal order with it (DragPreview::Apply)
				const bool own = (c.options & INTERNAL_ORDER) == 0;
				const auto p = own && I::Draggable(c.id) ? PointOf(c) : std::nullopt;
				if (!p) return;
				const auto at = HudSites::OnScreen(p->x, p->y, p->z);
				float d = std::max(std::abs(at.x - x), std::abs(at.y - y));
				Waypoint w{*p, c.id, c.count == 1 ? std::optional<float>(c.params[0]) : std::nullopt, u, i};
				w.tag = c.tag;
				if (plain.Takes(d)) best.plain = w;
				const bool move = c.id == Input::MOVE;
				const I::Point mark = move ? MarkOf(u)(*p) : *p;
				if (mark.x != p->x || mark.z != p->z) {
					const auto centre = HudSites::OnScreen(mark.x, CGround::GetHeightReal(mark.x, mark.z, false), mark.z);
					d = std::min(d, std::max(std::abs(centre.x - x), std::abs(centre.y - y)));
				}
				if (!marked.Takes(d)) return;
				if (move) w.mark = mark;
				after = move;
				best.marked = w;
			});
			if (after) best.marked->after = I::MoveMarksAfter(QueueOf(L, u), best.marked->index, best.marked->mark, MarkOf(u));
			const auto take = [&](float d, const Waypoint& w, bool ferry = false) {
				if (plain.Takes(d, ferry)) best.plain = w;
				if (marked.Takes(d, ferry)) best.marked = w;
			};
			// audit-waypoint-editing W2, W3: a factory's rally points (KT1Rally rules params), grabbed like waypoints
			const int n = static_cast<int>(U::Rule(u, "rally_n").value_or(0.0f));
			for (int i = 1; i <= n; ++i) {
				const std::string at = "rally_" + std::to_string(i) + "_";
				if (U::Rule(u, (at + "t").c_str()).value_or(0.0f) != 0.0f) continue;   // a guard rally on a unit stays put
				const I::Point p{U::Rule(u, (at + "x").c_str()).value_or(0.0f), U::Rule(u, (at + "y").c_str()).value_or(0.0f), U::Rule(u, (at + "z").c_str()).value_or(0.0f)};
				const auto s = HudSites::OnScreen(p.x, p.y, p.z);
				take(std::max(std::abs(s.x - x), std::abs(s.y - y)),
					Waypoint{p, static_cast<int>(U::Rule(u, (at + "cmd").c_str()).value_or(0.0f)), std::nullopt, u, static_cast<size_t>(i - 1), true});
			}
			const auto points = FerryPointsOf(u);
			for (size_t i = 0; i < points.size(); ++i) {
				const auto s = HudSites::OnScreen(points[i].x, points[i].y, points[i].z);
				Waypoint w{points[i], I::QueueDetail::FERRY, std::nullopt, u, i};
				w.ferry = true;
				take(std::max(std::abs(s.x - x), std::abs(s.y - y)), w, true);
			}
		}
		return best;
	}
	int PushAt() const {                   // checks: (key, x, y) the waypoint's place, order and target
		const auto w = ArgBool(0) ? At(ArgNumber(1), ArgNumber(2)) : std::nullopt;   // DESIGN: argument places
		if (!w) return 0;
		lua_createtable(L, 0, 3);          // DESIGN: fields
		PushPoint(w->pos);
		lua_setfield(L, -2, "pos");        // DESIGN: the table under the value
		lua_pushnumber(L, w->cmd);
		lua_setfield(L, -2, "cmd");        // DESIGN: the table under the value
		if (w->target) {
			lua_pushnumber(L, *w->target);
			lua_setfield(L, -2, "target"); // DESIGN: the table under the value
		}
		return 1;
	}

	// the right press that takes an order away; also the one a message row holds while Ctrl is down (it has no use for it)
	bool PressRemove(bool key, float x, float y) {
		removing.reset();
		if (!key || !U::Keys().shift || !U::Keys().ctrl || OnMap(x, y)) return false;
		removing = At(x, y);
		if (removing) HoldPoints(*removing, true);
		return removing.has_value();
	}

	bool Press(bool key, float x, float y, int button) {
		convert.reset();
		removing.reset();
		// PARITY:faf-re UiRuntimeTypes.cpp:21745-21763 (OR4b): Shift+Ctrl+right-click takes a queued order away, at the release
		if (button == Input::RIGHT_BUTTON && !HudKit::OverHud() && PressRemove(key, x, y)) return true;
		if (CoordinatePress(key, x, y, button)) return true;
		if (area && button != Input::LEFT_BUTTON) {   // no circle; the press's order stands, so Attack ends as at the release
			if (!area->shift || !U::Keys().shift) Input::Disarm();
			area.reset();
			return true;
		}
		if (button == Input::RIGHT_BUTTON && U::ActiveId().value_or(0) == 0) {
			if (const auto w = Convertible(key, x, y)) convert = Convert{*w, x, y};   // port 17-160: done at the release
			return convert.has_value();
		}
		if (button != Input::LEFT_BUTTON) return false;
		const auto id = U::ActiveId();
		if (id == Input::ATTACK && !HudKit::OverHud()) {
			if (OnMap(x, y)) return false; // the overview map's press is InputMinimap's
			const auto c = Ground(x, y);   // OR5b: the ground also under a unit; a unit is attacked by the right button
			if (!c) return false;
			// PARITY:faf-re ui/UiRuntimeTypes.cpp:21649-21705 (OR5b): the press gives the order on the point, the release only a circle's
			const bool shift = U::Keys().shift;
			auto units = M::Selection();
			const bool follows = AttackPoint(units, *c, shift);
			area = AreaDrag{*c, std::nullopt, std::move(units), follows, shift};
			return true;
		}
		if (id == Input::REPAIR && !HudKit::OverHud() && !OnMap(x, y) && Rebuild(x, y)) return true;
		// OR4b: with Move armed too, the click on a marker is the engine's own order
		if (id.value_or(0) != 0 || HudKit::OverHud()) return false;
		const auto w = GrabbedAt(key, x, y);
		if (w) drag = Drag{*w, std::nullopt};
		if (w && I::IsBuildDrag(w->cmd)) {
			const auto queue = QueueOf(L, w->unit);
			if (w->index < queue.size()) drag->facing = I::FacingOf(queue[w->index]);
		}
		if (w) {
			HoldPoints(drag->w);
			BeginPreview(drag->w);
		}
		return w.has_value();
	}
	// the marker a left press takes. R1: without the key none can be grabbed
	std::optional<Waypoint> GrabbedAt(bool key, float x, float y) const {
		auto w = key ? At(x, y) : std::nullopt;
		if (w && !I::Grabbable(w->target, Input::MaxUnits())) w.reset();
		return w;
	}
	// port 10-013, 10-014, OR2e: the selected engineers of one faction ring the own structure under the pointer, each with all the
	// orders; the other selected builders assist the first (Core/Input/Ringing.h TeamForRing)
	// UI-195: a quick second storage press on an extractor gives the eight fabricators. Without Shift it replaces the
	// storages, with Shift it follows them.
	I::RingPresses ringPresses;
	void RingRound(I::RingKind asked) {   // wording PLACEHOLDER
		const auto m = Input::Mouse();
		const auto t = Input::TraceAt(m.x, m.y);
		std::optional<int> target;
		if (t.kind == Input::Hit::Unit && Input::Allied(t.id) && Input::StructureBase(t.id)) target = t.id;
		auto kind = std::optional(asked);
		if (target) {
			const bool extractor = Input::GrowsAs(U::Seen(*target).def, false) == Input::Grows::Extractor;
			kind = ringPresses.Press(*target, asked, extractor, M::Frame(), M::FramesPerSecond());
		}
		if (kind == I::RingKind::Storages) RingUnit(target, Core::Ident::Role::MassStorage, I::Ring::Sides);
		else if (kind == I::RingKind::Fabricators) RingUnit(target, Core::Ident::Role::Fabricator, I::Ring::Second);
		else if (kind == I::RingKind::Power) {
			const int tier = target ? PowerTier(*target) : 0;
			RingUnit(target, Core::Ident::Role::Generator, tier > 0 ? I::Ring::Sides : I::Ring::Perimeter, {}, tier);   // DESIGN: our key also rings other structures
		}
	}
	static int PowerTier(int target) {
		const auto* d = U::Find(U::Seen(target).def);
		return d == nullptr ? 0 : I::PowerRingTier(d->ident, I::KindOf(*d, {}).tier);
	}
	// port 17-036, off as in the original: an assist order on my extractor, radar or artillery rings it (storages round an
	// extractor, power round the others)
	I::CapTaps capTaps;
	bool AutoRing() {
		constexpr int ALL = 3;             // DESIGN: the order, one target, the options
		if (Args() != ALL || static_cast<int>(ArgNumber(0)) != Input::GUARD || ProfileIs("autoring", false)) {   // unset is the default, on (hud_options autoring)
			capTaps = {};
			return false;
		}
		const int target = static_cast<int>(ArgNumber(1));
		if (target < 0 || target >= Input::MaxUnits() || !U::Valid(target) || U::TeamOf(target) != M::MyTeam()) return false;
		const int def = U::Seen(target).def;
		const auto grows = Input::GrowsAs(def, false);   // final tiers still take rings
		const auto* d = U::Find(def);
		if (!d || !d->Structure()) return false;
		const auto sel = M::Selection();
		if (std::none_of(sel.begin(), sel.end(), [this](int id) {
			const auto* b = U::Of(L, id);
			return b && b->builder && !b->factory;
		})) return false;
		const int tier = I::KindOf(*d, {}).tier;
		const int power = PowerTier(target);
		const auto options = static_cast<unsigned char>(ArgNumber(2));
		const bool shift = (options & Input::SHIFT) != 0;
		const bool upgrading = U::Rule(target, "eco_upgrade_state").value_or(0.0f) > 0;
		if (upgrading && !shift) capTaps = {};
		else capTaps.Press(target);
		if (grows == Input::Grows::Extractor) {
			const auto fabricators = ProfileString("cap_fabs");
			if (capTaps.Fabricators(tier, upgrading, shift, fabricators)) {
				capTaps = {};
				return RingUnit(target, Core::Ident::Role::Fabricator, fabricators == "all" ? I::Ring::Second : I::Ring::Corners, options);
			}
			if (!capTaps.BasicRing(tier, upgrading, shift) || ProfileString("cap_extractor") == "off") return false;
			if (tier == 1 || (tier == 2 && !upgrading)) capTaps = {};
			return RingUnit(target, Core::Ident::Role::MassStorage, I::Ring::Sides, options);
		}
		if (grows == Input::Grows::Radar || d->ident.Is(Core::Ident::Role::Omni)) {
			if (!capTaps.BasicRing(tier, upgrading, shift) || ProfileString("cap_radar") == "off") return false;
			capTaps = {};
			return RingUnit(target, Core::Ident::Role::Generator, I::Ring::Sides, options, 1);
		}
		if (power > 0 && ProfileString(tier >= 3 ? "cap_artend" : "cap_art") != "off")
			return RingUnit(target, Core::Ident::Role::Generator, I::Ring::Sides, options, power);
		return false;
	}
	bool RingUnit(std::optional<int> target, Core::Ident::Role kind, I::Ring shape, std::optional<unsigned char> guard = {}, int pieceTier = 0) {
		const auto failed = [&](const char* why) { if (!guard) Echo(why); return false; };
		const auto base = target ? Input::StructureBase(*target) : std::nullopt;
		if (!base) return failed("[HUD] Ring: point at one of your structures");
		const bool shift = guard ? (*guard & Input::SHIFT) != 0 : U::Keys().shift;
		const auto selected = M::Selection();
		std::vector<I::RingEngineer> engineers;
		std::vector<int> others;
		std::optional<Input::Piece> best;
		for (const int u: selected) {
			const auto* d = U::Of(L, u);
			if (d == nullptr || !d->builder || d->factory) {
				if (guard) others.push_back(u);
				continue;
			}
			const auto as = I::KindOf(*d, {});
			const auto piece = Input::PieceOf(u, kind, pieceTier);
			const auto at = HudSites::Place(L, u);
			engineers.push_back({u, as.tier, as.faction, piece ? piece->def : 0, at ? at->x - base->at.x : 0.0f, at ? at->z - base->at.z : 0.0f});
		}
		const auto team = I::TeamForRing(engineers);
		if (team.piece != 0) best = Input::PieceOf(team.build.front(), kind, pieceTier);
		if (!best) return failed("[HUD] Ring: no selected unit can build that");
		auto spots = I::RingSpots(shape, {base->halfX, base->halfZ}, {best->halfX, best->halfZ});
		if (team.nearest) I::NearestFirst(spots, team.nearest->first, team.nearest->second);
		std::vector<HudSites::Site> sites;
		HudSites::Selected known;
		for (const auto& [dx, dz]: spots) {
			auto& site = sites.emplace_back(HudSites::Snap(best->def, base->at.x + dx, base->at.z + dz, 0));
			site.verdict = HudSites::Check(L, site, known);
		}
		if (!HudSites::P::IssueSites(sites, team.build, shift, HudSites::CanBuild, [&](const std::vector<int>& units, const HudSites::Site& s, bool append) {
			Input::Give(L, units, -s.def, {s.x, s.y, s.z, 0.0f}, append ? Input::SHIFT : 0);
		})) return failed("[HUD] Ring: no free sites");
		std::vector<int> helpers;
		for (const int u: team.guard) {
			const auto* d = U::Of(L, u);
			if (d != nullptr && CanHelp(u, d->id)) helpers.push_back(u);
			else if (guard) others.push_back(u);
		}
		Input::Give(L, helpers, Input::GUARD, {static_cast<float>(team.build.front())}, shift ? Input::SHIFT : 0);
		if (guard) Input::Give(L, others, Input::GUARD, {static_cast<float>(*target)}, *guard);
		return true;
	}
	// port 10-081: a repair order on a structure's wreck is the order to build that structure there again
	bool Rebuild(float x, float y) const {
		const auto t = Input::TraceAt(x, y);
		if (t.kind != Input::Hit::Feature) return false;
		const bool shift = U::Keys().shift;
		std::vector<std::pair<int, Input::Rebuild>> builders;
		std::vector<int> helpers;
		for (const int u: M::Selection()) {
			if (const auto r = Input::RebuildOf(L, t.id, u)) {
				builders.emplace_back(u, *r);
				continue;
			}
			const auto* d = U::Of(L, u);
			if (d != nullptr && d->builder && !d->factory && CanHelp(u, d->id)) helpers.push_back(u);
		}
		if (builders.empty()) return false;
		// Without Shift the original's Rebuild callback clears the queues by script (lua.nx2 SimCallbacks.lua:195-205), past the
		// gate that keeps an upgrading commander's (OR4c): Stop passes that gate, and the new orders then join the empty queue
		if (!shift) {
			std::vector<int> all = helpers;
			for (const auto& [u, r]: builders) all.push_back(u);
			Input::Give(L, all, Input::STOP, {});
		}
		for (const auto& [u, r]: builders)
			Input::Give(L, {u}, -r.def, {r.at.x, r.at.y, r.at.z, static_cast<float>(r.facing)}, Input::SHIFT);
		// Wreckage.Rebuild gives the remaining engineers the assist job.
		// Guard the builder since the frame does not exist at issue time.
		if (!helpers.empty()) Input::Give(L, helpers, Input::GUARD, {static_cast<float>(builders.front().first)}, Input::SHIFT);
		if (!shift) Input::Disarm();
		return true;
	}
	std::optional<float> Radius(const AreaDrag& a, float x, float y) const {
		return I::AreaRadius(a.centre, Ground(x, y));
	}
	void Move(float x, float y) {
		if (drag) {
			const auto p = Ground(x, y);
			if (p) drag->to = p;                                          // off the map the last point on it stands
			if (I::IsBuildDrag(drag->w.cmd)) drag->hidden = I::NodeHidden(drag->hidden, p, [&](const I::Point& g) { return DragSiteAt(*drag, g); });
			if (drag->to) {                                               // bug 26: the lines follow the point the release would give
				const I::Point at = I::IsBuildDrag(drag->w.cmd) ? DragSiteAt(*drag, *drag->to).at : I::Inside(*drag->to, Playable());
				Core::OrderGeom::TheDragPreview().To(at.x, at.y, at.z);
			}
		}
		if (area) area->radius = Radius(*area, x, y);
	}
	void Release(float x, float y) {
		if (const auto pressed = std::exchange(removing, std::nullopt)) {
			const auto w = At(x, y);
			if (!w || !U::Keys().shift || !U::Keys().ctrl) return;
			if (pressed->PointOrder()) {
				if (w->PointOrder() && w->unit == pressed->unit && w->cmd == pressed->cmd && w->tag == pressed->tag)
					RemoveWaypoint(*pressed);
			} else if (pressed->rally) {
				if (w->rally && w->unit == pressed->unit && w->index == pressed->index && StillHeld(*pressed))
					RemoveRally(*pressed);
			} else if (pressed->ferry) {
				if (w->ferry && w->index == pressed->index && w->pos.x == pressed->pos.x && w->pos.z == pressed->pos.z) RemoveFerryPoint(*w);
			} else if (w->target && w->target == pressed->target && w->cmd == pressed->cmd) {   // another unit's marker on the same target will do
				RemoveWaypoint(*w);
			}
			return;
		}
		if (const auto c = std::exchange(convert, std::nullopt)) {
			if (!CanRestartAsPatrol(c->w)) return;             // reached or changed since the press
			RestartAsPatrol(c->w);
			patrolText = CursorText{c->x, c->y, HudKit::Now()};
			return;
		}
		if (const auto a = std::exchange(area, std::nullopt)) {
			std::vector<int> units;
			for (const int u: a->units) if (!Input::Dead(u)) units.push_back(u);
			if (const auto radius = Radius(*a, x, y); radius && a->follows) SpreadAttack(units, a->centre, *radius);
			if (!a->shift || !U::Keys().shift) Input::Disarm();   // stays armed only while Shift is still held
			return;
		}
		const auto d = std::exchange(drag, std::nullopt);
		if (!d) return;
		// bug 26: a moved point stays drawn where it was dropped until its order reads back changed
		Core::OrderGeom::TheDragPreview().Release(DropDragged(*d, x, y));
	}
	// the dragged point's one order change at the release; false: nothing was given
	bool DropDragged(const Drag& dragged, float x, float y) {
		const std::optional<Drag> d = dragged;
		if ((d->w.PointOrder() || d->w.rally) && !StillHeld(d->w)) return false;
		// OR17: a building's order goes to the site the placement test allows, snapped, or stays
		if (I::IsBuildDrag(d->w.cmd)) {
			const auto to = I::BuildDrop(Ground(x, y), [&](const I::Point& g) { return DragSiteAt(*d, g); });
			if (to) MoveWaypoint(d->w, to, std::nullopt, to);
			return to.has_value();
		}
		auto hit = HitAt(x, y);
		const bool ground = (hit && hit->kind == I::Drop::Kind::Ground) || d->to;
		if (d->w.ferry) { DropFerryPoint(d->w, hit, d->to); return ground; }
		if (d->w.rally) { DropRally(d->w, hit, d->to); return ground; }
		std::optional<I::Point> dest;
		if (hit && hit->kind == I::Drop::Kind::Ground) dest = hit->at;
		else if (!d->w.target) dest = d->to;
		// off the map the waypoint stays
		if (I::WaypointDragEnd(hit || d->to) == I::DragEnd::Kept) return false;
		if (!hit && d->to) hit = I::Drop{I::Drop::Kind::Ground, 0, *d->to, false};
		MoveWaypoint(d->w, dest, hit, d->to);
		return d->to.has_value();
	}
	// bug 26: preview the same visits that are eligible for the edit at release.
	void BeginPreview(const Waypoint& w) const {
		namespace OG = Core::OrderGeom;
		const OG::DragPreview::Grab grab{w.cmd, w.pos.x, w.pos.z, w.target ? *w.target : -1.0f};
		std::vector<OG::DragPreview::Holder> holders;
		std::vector<OG::DragPreview::FerryPlace> ferries;
		if (w.ferry) {
			for (const int u: OwnUnits()) {
				const auto points = FerryPointsOf(u);
				if (u == w.unit || (w.index < points.size() && points[w.index].x == w.pos.x && points[w.index].z == w.pos.z))
					ferries.push_back({u, static_cast<int>(w.index)});
			}
		} else {
			for (const auto& h: w.holders)
				holders.push_back({h.unit, static_cast<int>(h.index), h.slot.x, h.slot.z, false, h.later});
			for (const auto& h: w.rallies) {
				const auto& p = h.orders[h.index].params;
				holders.push_back({h.unit, static_cast<int>(h.index), p[0], p[2], true});
			}
			if (w.target) for (const int u: OwnUnits()) {
				if (I::SharesWaypoint(QueueOf(L, u), w.cmd, w.pos, w.target)) holders.push_back({u, -1});
				if (I::SharesWaypoint(RallyOf(u), w.cmd, w.pos, w.target)) holders.push_back({u, -1, 0, 0, true});
			}
		}
		OG::TheDragPreview().Begin(grab, std::move(holders), std::move(ferries));
	}
	// port 17-160 (CWldSession CanRestartMoveCommandAsPatrol): a clicked move waypoint restarts as a patrol when every live
	// selected unit (none a POD) has it queued, not last, in a queue of moves only
	bool CanRestartAsPatrol(const Waypoint& w) const {
		if (w.target || w.rally || w.ferry || w.cmd != Input::MOVE) return false;
		const auto selected = M::Selection();
		bool live = false;
		for (const int u: selected) {
			if (Input::Dead(u)) continue;
			live = true;
			if (Input::InCategory(u, "POD")) return false;
			if (!I::RestartsAsPatrol(QueueOf(L, u), w.mark, w.after, MarkOf(u))) return false;
		}
		return live;
	}
	// port 17-160 (RestartMoveCommandAsPatrol): every move from the dragged one on is given again in place as a patrol
	void RestartAsPatrol(const Waypoint& w) const {
		for (const int u: M::Selection()) {
			if (Input::Dead(u)) continue;
			const auto queue = QueueOf(L, u);
			const auto i = I::MoveAtMark(queue, w.mark, w.after, MarkOf(u));
			if (!i) continue;
			for (size_t j = *i; j < queue.size(); ++j) {
				if (queue[j].id != Input::MOVE) continue;
				I::Order patrol = queue[j];
				patrol.id = Input::PATROL;
				Replace(u, patrol, queue[j].params);
			}
		}
	}
	// port 17-160: the queued move under the pointer that a click restarts as a patrol, with no drag needed
	std::optional<Waypoint> Convertible(bool key, float x, float y, bool hint = false) const {
		if (!key || HudKit::OverHud() || OnMap(x, y)) return std::nullopt;
		const int armed = U::ActiveId().value_or(0), byDefault = Input::DefaultCommand().value_or(0);
		if (!I::PatrolOffered(armed, byDefault, true)) return std::nullopt;   // before the search over every queue
		const auto w = hint ? Shown(x, y, true) : At(x, y, true);
		return w && CanRestartAsPatrol(*w) ? w : std::nullopt;
	}
	void ConvertHint(bool key) const {
		if (patrolText || drag || offered) return;
		const auto m = Input::Mouse();
		if (!Convertible(key, m.x, m.y, true)) return;
		const float s = Scale();
		HudDraw::Text(CONVERT_RIGHT, m.x, m.y + PATROL_UP * s, PATROL_SIZE * s, {1.0f, 1.0f, 1.0f, 1.0f}, HudDraw::Align::Centre);
		HudDraw::End();
	}
	// port 17-060: the original's green cursor text where the waypoint was dropped, for a few seconds
	void PatrolText() {
		if (!patrolText) return;
		if (HudKit::Now() - patrolText->at >= PATROL_S) return patrolText.reset();
		const float s = Scale();
		const HudDraw::Rgba colour = patrolText->attack ? HudDraw::Rgba{1.0f, 0.0f, 0.0f, 1.0f} : HudDraw::Rgba{0.0f, 1.0f, 0.0f, 1.0f};
		HudDraw::Text(patrolText->attack ? COORDINATED_TEXT : PATROL_TEXT, patrolText->x, patrolText->y + PATROL_UP * s, PATROL_SIZE * s, colour, HudDraw::Align::Centre);
		HudDraw::End();
	}
	// port 17-074 (CWldSession CoordinatedAttack): with the queued orders shown, a double click on a queued attack that no
	// selected unit has gives the selection that attack (the first click) and links the two (the second): whoever reaches
	// its order first waits for the others (Rules/Orders/OrdersCoordinate.cpp)
	static bool AttackArmed() { return U::ActiveId().value_or(0) == Input::ATTACK; }
	std::optional<Offered> Offer(bool key, float x, float y, bool hint = false) const {
		if (!key || HudKit::OverHud() || OnMap(x, y)) return std::nullopt;
		const bool attacks = AttackArmed() || (U::ActiveId().value_or(0) == 0 && Input::DefaultCommand().value_or(0) == Input::ATTACK);
		if (!attacks) return std::nullopt;              // before the search over every queue
		const auto w = hint ? Shown(x, y) : At(x, y);
		if (!w) return std::nullopt;
		bool selected = false, shared = false;
		for (const int u: M::Selection()) {
			if (Input::Dead(u)) continue;
			selected = true;
			shared = shared || I::SharesWaypoint(QueueOf(L, u), w->cmd, w->pos, w->target);
		}
		if (!I::CoordinateOffered(w->cmd == Input::ATTACK && !w->rally, selected, shared, attacks)) return std::nullopt;
		const auto queue = QueueOf(L, w->unit);
		if (w->index >= queue.size()) return std::nullopt;
		return Offered{*w, queue[w->index].tag};
	}
	bool CoordinatePress(bool key, float x, float y, int button) {
		const float gap = Platform::DoubleClickSeconds();
		if (!clicks.Second(button, HudKit::Now(), x, y, gap, CLICK_PX * Scale())) {
			const auto offer = button == (AttackArmed() ? Input::LEFT_BUTTON : Input::RIGHT_BUTTON) ? Offer(key, x, y) : std::nullopt;
			if (offer && offer->w.target) {      // PARITY:faf-re CWldSession: a click on the ground itself links nothing
				clicked = *offer;
				clicks.First(button, HudKit::Now(), x, y);
			}
			return false;
		}
		std::string units;
		for (const int u: M::Selection()) {
			if (Input::Dead(u)) continue;
			if (!units.empty()) units += ',';
			units += std::to_string(u);
		}
		if (units.empty()) return false;
		RulesMsg("coordattack:" + std::to_string(clicked.w.unit) + ":" + std::to_string(clicked.tag) + ":" + units);
		area.reset();
		offered.reset();
		patrolText = CursorText{x, y, HudKit::Now(), true};
		return true;
	}
	// the original's hint at the pointer, from the offer until the pointer leaves that waypoint
	void CoordinateHint(bool key) {
		const auto m = Input::Mouse();
		if (offered) {
			const auto w = key ? Shown(m.x, m.y) : std::nullopt;
			const bool same = w && w->cmd == offered->w.cmd && w->target == offered->w.target &&
				(w->target || (std::abs(w->pos.x - offered->w.pos.x) <= SAME_PLACE && std::abs(w->pos.z - offered->w.pos.z) <= SAME_PLACE));
			if (!same) offered.reset();
		}
		if (!offered) offered = Offer(key, m.x, m.y, true);
		if (!offered || patrolText) return;
		const float s = Scale();
		HudDraw::Text(AttackArmed() ? COORDINATE_LEFT : COORDINATE_RIGHT, m.x, m.y + PATROL_UP * s, PATROL_SIZE * s, {1.0f, 1.0f, 1.0f, 1.0f}, HudDraw::Align::Centre);
		HudDraw::End();
	}
	static std::optional<I::Drop> HitAt(float x, float y) {
		const auto t = Input::TraceAt(x, y);
		if (t.kind == Input::Hit::Unit) {
			const auto* d = U::Find(U::Seen(t.id).def);
			return I::Drop{I::Drop::Kind::Unit, t.id, {}, Input::Allied(t.id), d == nullptr || d->Param("eco_reclaimable") != "0"};
		}
		if (t.kind == Input::Hit::Feature) return I::Drop{I::Drop::Kind::Feature, t.id, {}, false};
		const auto p = Ground(x, y);
		return p ? std::optional<I::Drop>(I::Drop{I::Drop::Kind::Ground, 0, *p, false}) : std::nullopt;
	}
	// an order of a queue, given again with other params: put before the old one by its tag (no ALT), as its place can change on the way there
	void Replace(int unit, const I::Order& c, const std::vector<float>& params) const {
		Input::Give(L, {unit}, Input::INSERT, I::InsertAt(c.tag, c, params), 0);
		Input::Give(L, {unit}, Input::REMOVE, {static_cast<float>(c.tag)}, c.id == Input::PATROL ? Input::META : 0);   // META: its drive goes on to the new place
	}
	// the playable area, or the whole map
	static I::Area Playable() {
		const auto& r = Core::TerrainTypes::PathBounds();
		const auto map = Input::MapSize();
		return r.bounded ? I::Area{r.x0, r.z0, r.x1, r.z1} : I::Area{0.0f, 0.0f, map.x, map.z};
	}
	// audit-waypoint-editing W2: a rally node moves to the ground dropped on, or stays where it was
	// PARITY:DS-000208 with the same order of every other factory and of the units that already took it
	void DropRally(const Waypoint& w, const std::optional<I::Drop>& hit, std::optional<I::Point> to) const {
		std::optional<I::Point> dest = hit && hit->kind == I::Drop::Kind::Ground ? std::optional<I::Point>(hit->at) : to;
		if (!dest) return;
		dest = I::Inside(*dest, Playable());
		EditRallies(w, *dest);
		OnHeldPoints(w, [&](int unit, size_t, const I::Order& c) { Replace(unit, c, I::MovedParams(c, *dest)); });
	}
	// PARITY:faf-re UiRuntimeTypes.cpp:21745-21763 (OR4b): the order leaves every own factory's rally and every unit that has it
	void RemoveRally(const Waypoint& w) const {
		OnHeldRallies(w, [this](const std::string& at) { RulesMsg("rally_del:" + at); });
		OnHeldPoints(w, [this](int unit, size_t, const I::Order& c) { Input::Give(L, {unit}, Input::REMOVE, {static_cast<float>(c.tag)}); });
	}
	// MO11: a beacon's route as KT1OrdersFerry.cpp publishes it: the beacon, the points, the end; empty: no beacon
	std::vector<I::Point> FerryPointsOf(int u) const {
		const auto ex = U::Rule(u, "ferry_ex");
		if (!ex) return {};                // nearly every unit
		const auto ez = U::Rule(u, "ferry_ez"), n = U::Rule(u, "ferry_n");
		if (!ez || !n) return {};
		const auto on = [](float x, float z) { return I::Point{x, CGround::GetHeightReal(x, z, false), z}; };
		const auto at = HudSites::Place(L, u);
		if (!at) return {};
		// PARITY:faf-re CWldSession.cpp:6002-6070: the node is the beacon's order, which moves at the release; the beacon follows later
		const auto bx = U::Rule(u, "ferry_bx"), bz = U::Rule(u, "ferry_bz");
		std::vector<I::Point> out{bx && bz ? on(*bx, *bz) : ToPoint(*at)};
		if (U::Rule(u, "ferry_single").value_or(0.0f) > 0.0f) return out;   // the beacon alone
		for (int i = 1; i <= static_cast<int>(*n); ++i) {
			const std::string key = "ferry_" + std::to_string(i);
			out.push_back(on(U::Rule(u, (key + "_x").c_str()).value_or(0.0f), U::Rule(u, (key + "_z").c_str()).value_or(0.0f)));
		}
		out.push_back(on(*ex, *ez));
		return out;
	}
	// PARITY:faf-re UiRuntimeTypes.cpp:21189-21200, CWldSession.cpp:6002-6162: a dragged point moves at the release, for every transport
	// given the same order. Ours have a beacon each: the own ones whose route has this point in the same place
	template <typename Do> void OnFerries(const Waypoint& w, Do act) const {
		for (const int u: OwnUnits()) {
			const auto points = FerryPointsOf(u);
			if (u == w.unit || (w.index < points.size() && points[w.index].x == w.pos.x && points[w.index].z == w.pos.z)) act(std::to_string(u) + ":" + std::to_string(w.index));
		}
	}
	void DropFerryPoint(const Waypoint& w, const std::optional<I::Drop>& hit, std::optional<I::Point> to) const {
		std::optional<I::Point> dest = hit && hit->kind == I::Drop::Kind::Ground ? std::optional<I::Point>(hit->at) : to;
		if (!dest) return;
		dest = I::Inside(*dest, Playable());
		OnFerries(w, [&](const std::string& at) { RulesMsg("ferry_move:" + at + ":" + std::to_string(dest->x) + ":" + std::to_string(dest->z)); });
	}
	void RemoveFerryPoint(const Waypoint& w) const { OnFerries(w, [](const std::string& at) { RulesMsg("ferry_del:" + at); }); }
	template<class Do> void OnHeldRallies(const Waypoint& w, Do act) const {
		for (const auto& h: w.rallies) {
			if (U::TeamOf(h.unit) != M::MyTeam() && !U::Selected(h.unit)) continue;
			if (h.Unchanged(RallyOf(h.unit))) act(std::to_string(h.unit) + ":" + std::to_string(h.index + 1));
		}
	}
	void EditRallies(const Waypoint& w, const I::Point& dest) const {
		OnHeldRallies(w, [&](const std::string& fac) {
			RulesMsg("rally_move:" + fac + ":" + std::to_string(dest.x) + ":" + std::to_string(dest.y) + ":" + std::to_string(dest.z));
		});
	}
	// a factory's rally as a queue, each order in its place (a guard rally has its unit alone)
	static I::Queue RallyOf(int fac) {
		I::Queue out;
		const int n = static_cast<int>(U::Rule(fac, "rally_n").value_or(0.0f));
		for (int i = 1; i <= n; ++i) {
			const std::string at = "rally_" + std::to_string(i) + "_";
			const auto rule = [&](const char* key) { return U::Rule(fac, (at + key).c_str()).value_or(0.0f); };
			const float target = rule("t");
			out.push_back({static_cast<int>(rule("cmd")), 0, target != 0.0f ? std::vector<float>{target} : std::vector<float>{rule("x"), rule("y"), rule("z")}});
		}
		return out;
	}
	// OR17: the placement test of the dragged order's building at a ground point (as a new site is snapped and tested), except that
	// the queued sites in the way are every own unit's but the dragged order's own
	I::DragSite DragSiteAt(const Drag& d, const I::Point& ground) const {
		const int def = -d.w.cmd;
		auto site = HudSites::Snap(def, ground.x, ground.z, d.facing);
		std::vector<I::Queue> queues;
		for (const int u: OwnUnits()) queues.push_back(QueueOf(L, u));
		HudSites::Selected known;
		known.builds[def] = true;        // the order is given already: the selection need not list the building
		auto& queued = known.queued.emplace();
		I::OtherBuildSites(queues, d.w.cmd, d.w.pos, [&](const I::Order& c) { HudSites::AddSite(queued, -c.id, I::FacingOf(c), c.params[0], c.params[2]); });
		const auto verdict = HudSites::Check(L, site, known);
		return {{site.x, site.y, site.z}, verdict.reason.empty()};
	}
	// Snapshot point holders once at press. The preview and the eventual edit must refer to the same orders.
	void HoldPoints(Waypoint& w, bool deleting = false) const {
		if (!w.rally && !w.PointOrder()) return;
		auto grabbed = w.rally ? RallyOf(w.unit) : QueueOf(L, w.unit);
		if (w.index >= grabbed.size()) return;
		const auto& c = grabbed[w.index];
		if (c.tag != w.tag || c.id != w.cmd) return;
		const auto& centres = Core::OrderGeom::FormationCentres::Shared();
		const auto key = w.rally ? I::PointKey(grabbed, w.index, w.unit, I::RallyPositions{}, 0)
		                         : I::PointKey(grabbed, w.index, w.unit, centres, INTERNAL_ORDER);
		if (!key.command || !I::SamePlace(c.params, w.pos)) return;
		if (w.rally) w.rallies.push_back({w.unit, w.index, std::move(grabbed)});
		else w.holders.push_back(I::HeldPoint::Capture(grabbed, w.unit, w.index, INTERNAL_ORDER));
		for (const int u: OwnUnits()) {
			if (w.rally || u != w.unit)
				if (const auto h = I::SharedWaypoint(QueueOf(L, u), u, key, centres, INTERNAL_ORDER)) w.holders.push_back(*h);
			if (I::EditsRallies(w.rally, deleting) && (!w.rally || u != w.unit))
				if (auto h = I::SharedRally(RallyOf(u), u, key)) w.rallies.push_back(std::move(*h));
		}
	}
	bool StillHeld(const Waypoint& w) const {
		if (U::TeamOf(w.unit) != M::MyTeam() && !U::Selected(w.unit)) return false;
		if (w.rally) return !w.rallies.empty() && w.rallies.front().Unchanged(RallyOf(w.unit));
		return !w.holders.empty() && w.holders.front().Find(QueueOf(L, w.unit), w.cmd).has_value();
	}
	template<class Do> void OnHeldPoints(const Waypoint& w, Do act) const {
		for (const auto& h: w.holders) {
			if (U::TeamOf(h.unit) != M::MyTeam() && !U::Selected(h.unit)) continue;
			const auto queue = QueueOf(L, h.unit);
			if (const auto i = h.Find(queue, w.cmd)) act(h.unit, *i, queue[*i]);
		}
	}
	// the shared order moves on every own unit: a point order to dest, a target order to what was hit
	void MoveWaypoint(const Waypoint& w, std::optional<I::Point> dest, const std::optional<I::Drop>& hit, const std::optional<I::Point>& at) const {
		if (dest && !I::IsBuildDrag(w.cmd)) dest = I::Inside(*dest, Playable());   // a snapped site is not moved off its cell
		if (!w.target) {
			if (!dest) return;
			OnHeldPoints(w, [&](int u, size_t, const I::Order& c) { Replace(u, c, I::MovedParams(c, *dest)); });
			EditRallies(w, *dest);
			return;
		}
		// a target that is a unit: the drop's place decides, whatever lies under it
		std::vector<U::Known> army;
		const bool unitTarget = w.target && *w.target >= 0.0f && *w.target < static_cast<float>(Input::MaxUnits());
		if (unitTarget) army = U::KnownOfTeam(L, U::TeamOf(static_cast<int>(*w.target)));
		for (const int u: OwnUnits()) {
			const auto queue = QueueOf(L, u);
			for (size_t i = 0; i < queue.size(); ++i) {
				const auto& c = queue[i];
				if (c.id != w.cmd || c.params.size() != 1 || c.params[0] != *w.target) continue;
				if (unitTarget) {
					if (const auto to = at ? I::NearestOf(army, *at, u) : std::nullopt; to && static_cast<float>(*to) != *w.target)
						Replace(u, c, {static_cast<float>(*to)});
				} else if (hit) if (const auto params = I::Retarget(c.id, *hit, Input::MaxUnits())) Replace(u, c, *params);
				break;
			}
		}
	}

	// the order leaves the queue of every own unit that has it
	void RemoveWaypoint(const Waypoint& w) const {
		if (!w.target) {
			if (StillHeld(w)) OnHeldPoints(w, [&](int u, size_t, const I::Order& c) { Input::Give(L, {u}, Input::REMOVE, {static_cast<float>(c.tag)}); });
			return;
		}
		for (const int u: OwnUnits()) {
			const auto queue = QueueOf(L, u);
			std::optional<size_t> i;
			for (size_t k = 0; k < queue.size() && !i; ++k)
				if (queue[k].id == w.cmd && queue[k].params.size() == 1 && queue[k].params[0] == *w.target) i = k;
			if (i) Input::Give(L, {u}, Input::REMOVE, {static_cast<float>(queue[*i].tag)});
		}
	}

	// PARITY:area-attack-order.lua, area-attack-ground-order.lua (OR5b): the click's own order on the point; with a circle, when
	// the first unit took a ground attack, then one more per unit spread over the circle, each given to every unit. Always the
	// ground: no enemy is picked as a target.
	int Attack(const std::vector<int>& units, const I::Point& c, std::optional<float> radius, bool append) {
		return AttackPoint(units, c, append) && radius ? SpreadAttack(units, c, *radius) : 0;
	}
	// the order on the point itself; true: a circle may follow
	bool AttackPoint(const std::vector<int>& units, const I::Point& c, bool append) {
		if (units.empty()) return false;
		const unsigned char shift = append ? Input::SHIFT : 0;
		std::vector<I::Mover> movers;
		for (const int u: units) {
			const auto* d = U::Of(L, u);
			movers.push_back({u, d != nullptr && d->canMove, M::String(U::Param(L, u, "fire_state")) == "free"});
		}
		const auto [fight, ground] = I::GroundAttackSplit(movers);
		// C-ATTACK: as the original's one aggressive move with the formation's lanes, a group's fight goes through the formation
		if (fight.size() > 1) {
			std::vector<HudKit::Value> args{c.x, c.y, c.z, static_cast<float>(shift)};
			for (const int u: fight) args.emplace_back(static_cast<float>(u));
			Call("WG.hudFormation.FightAt", args);
		} else if (!fight.empty()) Input::Give(L, fight, Input::FIGHT, {c.x, c.y, c.z}, shift);
		if (!ground.empty()) Input::Give(L, ground, Input::ATTACK, {c.x, c.y, c.z}, shift);
		return I::AreaFollows(units, ground);
	}
	int SpreadAttack(const std::vector<int>& units, const I::Point& c, float radius) {
		const auto spread = I::AreaSpread(c, radius, std::min(static_cast<int>(units.size()), I::AREA_POINTS));
		std::vector<std::vector<float>> points;
		for (const auto& p: spread) points.push_back({p.x, CGround::GetHeightReal(p.x, p.z, false), p.z});
		Input::GiveAt(L, units, Input::ATTACK, points, Input::SHIFT);
		return static_cast<int>(spread.size());
	}
	int Area() {                     // checks: (units..., then x, y, z, radius or nil, append) as the driver spreads them
		constexpr int TAIL = 5;            // DESIGN: the arguments after the units
		const int units = Args() - TAIL;
		if (units < 0) return 0;
		std::vector<int> list;
		for (int i = 0; i < units; ++i) list.push_back(static_cast<int>(ArgNumber(i)));
		const I::Point c{ArgNumber(units), ArgNumber(units + 1), ArgNumber(units + 2)};          // DESIGN: argument places
		const auto radius = ArgNil(units + 3) ? std::nullopt : std::optional<float>(ArgNumber(units + 3));   // DESIGN: argument place
		lua_pushnumber(L, Attack(list, c, radius, ArgBool(units + 4)));                          // DESIGN: argument place
		return 1;
	}
	// owner 2026-12-19: Stop reaches factories too; FactoryCAI clears their build queue. OR3a: a launcher is paused instead
	void Stop(const std::vector<int>& units, bool pause = true) const {
		std::vector<int> others;
		for (const int u: units) {
			const auto* d = U::Of(L, u);
			if (d == nullptr || d->options > 0 || !d->params.contains("spc_silo_kind")) {   // one that builds units too gets the real Stop
				others.push_back(u);
				continue;
			}
			constexpr int SILO_BUILD = 39512;                   // DESIGN: the silo's build switch
			const float store = U::Rule(u, "spc_silo_store").value_or(d->Number("spc_silo_storage_start").value_or(0.0f));
			const bool on = U::ButtonState(L, u, SILO_BUILD).value_or(0.0f) != 0.0f || U::Rule(u, "spc_silo_queued").value_or(0.0f) > 0.0f;
			const bool building = on && store < d->Number("spc_silo_storage_max").value_or(1.0f);
			const auto stop = I::StopLauncher(U::Orders(L, u), building && pause);
			if (!stop.tags.empty()) Input::Give(L, {u}, Input::REMOVE, stop.tags);
			if (stop.pause) Input::Give(L, {u}, U::CMD_WAIT_ID, {});
		}
		Input::Give(L, others, Input::STOP, {});
	}

	void GiveAll(const std::vector<I::Given>& plan) const {
		for (const auto& all: I::Together(plan)) for (const auto& o: all.orders) Input::Give(L, all.units, o.order.id, o.order.params, o.Options());
	}
	// audit-waypoint-editing W5: from a factory with a rally, its rally points go to the target factories (rally_set) and,
	// as orders, to the other units, as the original's copy-queue reissues the factory's queue
	bool CopyRally(int source, const std::vector<int>& targets, bool append) {
		const auto* d = U::Of(L, source);
		if (!d || !d->factory) return false;
		struct Kept { int cmd; float x, y, z; bool point; };
		std::vector<Kept> rally;
		const int n = static_cast<int>(U::Rule(source, "rally_n").value_or(0.0f));
		for (int i = 1; i <= n; ++i) {
			const std::string at = "rally_" + std::to_string(i) + "_";
			rally.push_back({static_cast<int>(U::Rule(source, (at + "cmd").c_str()).value_or(0.0f)), U::Rule(source, (at + "x").c_str()).value_or(0.0f),
				U::Rule(source, (at + "y").c_str()).value_or(0.0f), U::Rule(source, (at + "z").c_str()).value_or(0.0f),
				U::Rule(source, (at + "t").c_str()).value_or(0.0f) == 0.0f});
		}
		if (std::none_of(rally.begin(), rally.end(), [](const Kept& k) { return k.point; })) return false;
		std::vector<int> factories, units;
		for (const int u: targets) {
			const auto* e = U::Of(L, u);
			if (e && e->factory) factories.push_back(u);
			else if (e && !e->MobileFactory()) units.push_back(u);
		}
		for (const auto& c: KT1::Core::Rally::CopyRallyPlan(rally, factories, append)) {
			const auto& k = rally[c.order];
			RulesMsg("rally_set:" + std::to_string(c.factory) + ":" + std::to_string(k.cmd) + ":" + std::to_string(k.x) + ":" + std::to_string(k.y) + ":" + std::to_string(k.z) + ":" + (c.add ? "1" : "0"));
		}
		for (const int u: units) {
			bool first = true;
			for (const auto& k: rally) {
				if (!k.point) continue;
				Input::Give(L, {u}, k.cmd, {k.x, k.y, k.z}, static_cast<unsigned char>((append || !first) ? Input::SHIFT : 0));
				first = false;
			}
		}
		Echo("[HUD] Copied the rally to " + std::to_string(factories.size() + units.size()) + " units");
		return true;
	}
	void QueueUnavailable() {
		auto reason = HudData::Plain("hud.refused.queue_view");
		if (reason.empty()) reason = "this view cannot read orders for that unit";   // PLACEHOLDER for earlier language tables
		Echo("[HUD] " + HudData::T("hud.refused", {{"reason", reason}}));
	}
	// PARITY: lua.nx2:lua/ui/game/hotkeys/copy-queue.lua:24-33, keyactions.lua:1680-1688 (OR15, ORD-062): both copy actions append
	void Copy() {                          // UI-152; wording PLACEHOLDER
		constexpr bool append = true;
		const auto m = Input::Mouse();
		const auto t = Input::TraceAt(m.x, m.y);
		if (t.kind != Input::Hit::Unit) return Echo("[HUD] Copy orders: point at the unit whose orders to copy");
		// PARITY: lua.nx2:lua/SimCallbacks.lua CopyOrders: only from a unit of one's own; it may be in the selection itself
		if (!U::Commands(U::TeamOf(t.id))) return Echo("[HUD] Copy orders: point at a unit of your own");
		const auto targets = M::Selection();
		if (targets.empty()) return Echo("[HUD] Copy orders: select the units that should get the orders");
		if (CopyRally(t.id, targets, append)) return;
		if (!U::CanReadOrders(L, t.id)) return QueueUnavailable();
		const auto queue = I::Reissued(Copyable(L, t.id));
		if (queue.empty()) return Echo("[HUD] Copy orders: that unit has no orders");
		GiveAll(I::CopyPlan(queue, targets, false, append));
		Echo("[HUD] Copied " + std::to_string(queue.size()) + " orders to " + std::to_string(targets.size()) + " units");
	}
	// DS-000200: the units that fit board the transports, by room; the ones aboard, in the order given
	std::vector<int> Board(const std::vector<int>& units, const std::vector<int>& transports, bool append) const {
		std::vector<int> all;
		for (const int u: units) if (const auto* d = U::Of(L, u); d && !d->canFly) all.push_back(u);
		const auto riders = all;
		all.insert(all.end(), transports.begin(), transports.end());
		std::map<int, int> aboard;
		for (const auto& l: HudUnits::Lifts(L, all)) aboard[l.rider] = l.transport;
		std::vector<int> out;
		std::map<int, std::vector<int>> loads;   // MO10: the riders of one transport are one command
		for (const int u: riders) {
			const auto at = aboard.find(u);
			if (at == aboard.end()) continue;
			loads[at->second].push_back(u);
			out.push_back(u);
		}
		for (const auto& [transport, group]: loads) Input::Give(L, group, CMD_LOAD_ONTO, {static_cast<float>(transport)}, append ? Input::SHIFT : 0);
		return out;
	}
	// context: the unit under the pointer, selected or not, gives the orders, appended (PARITY: lua.nx2:lua/ui/game/hotkeys/
	// distribute-queue.lua:68-84, OR15, ORD-061)
	void Distribute(bool append, bool context = false) {
		const auto m = Input::Mouse();
		const auto at = Ground(m.x, m.y);
		const auto under = Input::TraceAt(m.x, m.y);   // port 17-145: a unit under the pointer is the source of the orders
		if (context && under.kind != Input::Hit::Unit) return Echo("[HUD] Distribute orders: point at the unit whose orders to spread");
		if (context && !U::Commands(U::TeamOf(under.id))) return Echo("[HUD] Distribute orders: point at a unit of your own");   // PARITY: SimCallbacks.lua DistributeOrders
		if (!at && under.kind != Input::Hit::Unit) return Echo("[HUD] Distribute orders: point at the ground");
		std::vector<int> units;
		std::optional<std::pair<float, int>> source;
		for (const int u: M::Selection()) {
			const auto* d = U::Of(L, u);
			if (!d || d->factory || d->MobileFactory()) continue;
			units.push_back(u);
			const auto p = HudSites::Place(L, u);
			const float distance = p && at ? SquareTo(p->x, p->z, at->x, at->z) : 0.0f;
			if (p && (!source || distance < source->first)) source = {distance, u};
		}
		if (!source) return Echo("[HUD] Distribute orders: select units (factories are left out)");
		if (context && !U::CanReadOrders(L, under.id)) return QueueUnavailable();
		const bool pointed = under.kind == Input::Hit::Unit && (context || std::find(units.begin(), units.end(), under.id) != units.end());
		auto queue = Copyable(L, pointed ? under.id : source->second);
		auto load = I::LoadFirst(queue);
		queue = I::Reissued(load ? std::move(load->rest) : std::move(queue));
		if (queue.empty() && !load) return Echo("[HUD] Distribute orders: the unit nearest the pointer has no orders");
		// Nearby units take the first batch. Preserve selection order for ties.
		for (const auto& o : queue) {
			if (o.params.size() < 3 || o.params[0] <= 0 || o.params[2] <= 0) continue;
			std::vector<std::pair<float, int>> byDistance;
			for (const int u : units) {
				const auto p = HudSites::Place(L, u);
				byDistance.emplace_back(p ? SquareTo(p->x, p->z, o.params[0], o.params[2]) : 0.0f, u);
			}
			std::stable_sort(byDistance.begin(), byDistance.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
			for (size_t i = 0; i < units.size(); ++i) units[i] = byDistance[i].second;
			break;
		}
		if (load && !load->transports.empty()) units = Board(units, load->transports, append);
		else load.reset();
		GiveAll(I::CopyPlan(queue, units, true, append || load));
		Echo("[HUD] Distributed " + std::to_string(queue.size()) + " orders over " + std::to_string(units.size()) + " units");
	}

	void Draw() const {
		if (area && area->radius) {
			glLineWidth(LINE);
			glSurfaceCircleLua(float3(area->centre.x, area->centre.y, area->centre.z), *area->radius, AREA, AREA_SIDES);
			glLineWidth(1.0f);
		}
		if (!drag || !drag->to || drag->hidden) return;
		const auto& to = *drag->to;
		glLineWidth(LINE);
		glSurfaceCircleLua(float3(to.x, to.y, to.z), HANDLE_R, SColor(HANDLE.r, HANDLE.g, HANDLE.b, HANDLE.a), HANDLE_SIDES);
		// bug 26: no line from the old point: the order lines themselves follow the point (Core/OrderGeom/DragPreview.h)
		glLineWidth(1.0f);
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	}

	std::optional<Drag> drag;
	std::optional<AreaDrag> area;
	std::optional<Waypoint> removing;       // OR4b: marker pressed with Shift and Ctrl held
	std::optional<Convert> convert;         // port 17-160: the marker the right button went down on
	std::optional<CursorText> patrolText;   // port 17-060
	std::optional<Offered> offered;         // port 17-074: the attack under the pointer the hint is about
	Offered clicked;                        // and the one the first click was on
	I::CoordinateClicks clicks;

	// test only (mod option kt1_portleavestest): the first unit of the player's team gets three moves; the middle waypoint
	// "dropped" in place must restart the rest as patrols (17-160) and the cursor text must last 3 s (17-060)
	void PortLeavesTest(float dt) {
		if (testStep < 0) return;
		if (testStep == 0) { const auto v = HudMatch::ModOption("kt1_portleavestest"); if (!(v == "1" || v == "17-160" || v == "17-060")) { testStep = -1; return; } }
		if (gs->frameNum <= 0) return;   // units exist once the game runs
		testAge += dt;
		constexpr float GIVE_AT = 5.0f, DROP_AT = 8.0f, CHECK_AT = 9.0f, EXPIRE_AT = 11.5f;   // DESIGN: test seconds
		if (testStep == 0 && testAge >= GIVE_AT) {
			testStep = 1;
			const auto team = U::OfTeam(M::MyTeam());
			if (team.empty()) { LOG("[PL17] 17-160 patrol restart FAIL (no unit)"); testStep = -1; return; }
			testUnit = team.front();
			// orders to a commander still arriving are refused (L20910, frame 142): the clock stands until it has landed
			if (U::Rule(testUnit, "cmd_arriving").value_or(0.0f) != 0.0f) { testStep = 0; testAge = GIVE_AT; return; }
			HudUnits::Select(L, {testUnit});
			constexpr float X0 = 600.0f, STEP = 150.0f, Z = 600.0f;                      // DESIGN: elmos on a test map
			Input::Give(L, {testUnit}, Input::STOP, {});
			for (int i = 0; i < 3; ++i) {
				const float x = X0 + STEP * static_cast<float>(i);
				Input::Give(L, {testUnit}, Input::MOVE, {x, CGround::GetHeightReal(x, Z), Z}, Input::SHIFT);
			}
		} else if (testStep == 1 && testAge >= DROP_AT) {
			testStep = 2;
			const auto queue = QueueOf(L, testUnit);
			bool ok = queue.size() == 3 && queue[1].params.size() >= 3;
			if (ok) {
				const auto grabbed = [&](size_t i) {   // as At() gives a move's marker to a real click
					Waypoint at{{queue[i].params[0], queue[i].params[1], queue[i].params[2]}, Input::MOVE, std::nullopt, testUnit, i};
					at.mark = MarkOf(testUnit)(at.pos);
					at.after = I::MoveMarksAfter(queue, i, at.mark, MarkOf(testUnit));
					return at;
				};
				const Waypoint w = grabbed(1), last = grabbed(2);
				ok = CanRestartAsPatrol(w) && !CanRestartAsPatrol(last);
				if (ok) {
					RestartAsPatrol(w);
					patrolText = CursorText{0.0f, 0.0f, HudKit::Now()};
				}
			}
			if (!ok) { LOG("[PL17] 17-160 patrol restart FAIL (queue %d)", static_cast<int>(queue.size())); testStep = -1; }
		} else if (testStep == 2 && testAge >= CHECK_AT) {
			testStep = 3;
			const auto queue = QueueOf(L, testUnit);
			const bool ok = queue.size() == 3 && queue[0].id == Input::MOVE && queue[1].id == Input::PATROL && queue[2].id == Input::PATROL;
			LOG("[PL17] 17-160 patrol restart %s", ok ? "ok" : "FAIL");
			testShown = patrolText && HudKit::Now() - patrolText->at < PATROL_S;
		} else if (testStep == 3 && testAge >= EXPIRE_AT) {
			testStep = -1;
			const bool gone = patrolText && HudKit::Now() - patrolText->at >= PATROL_S;
			if (gone) patrolText.reset();
			LOG("[PL17] 17-060 patrol text %s", testShown && gone && std::string_view(PATROL_TEXT) == "Patrol Initiated to location!" ? "ok" : "FAIL");
		}
	}
	int testStep = 0, testUnit = -1;
	float testAge = 0.0f;
	bool testShown = false;
};

} // namespace

KT1_REGISTER_SYSTEM(InputQueue, 8305, InputQueue)

} // namespace KT1
