/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The right button on the ground (code/LuaUI/Widgets/hud_formation.lua; UI-SPEC 6.4, UIA-024, UIA-027, UI-149): the plain order on
// a click, the formation order on a drag or with Ctrl, with its preview; map drawing with nothing selected. The orders are
// Core/Input/Formation.h's, the slots Core/Formations'.

#include "InputPanel.h"

#include "Game/KT1/Core/Input/Formation.h"
#include "Game/KT1/Core/Input/GuardDrag.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Input/MapDrawing.h"
#include "Game/KT1/Host/MapDrawing.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/DrawShape.h"
#include "Game/KT1/Host/HudScene.h"
#include "Game/KT1/Host/PickTarget.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/Formations/FormationsRule.h"
#include "Rendering/GL/myGL.h"
#include "System/float4.h"

namespace KT1 {
namespace {

namespace I = Core::Input;
namespace F = Core::Formations;
namespace M = HudMatch;
namespace U = HudUnits;

constexpr char NAME[] = "InputFormation";
constexpr float DRAG = 12.0f;             // DESIGN: pixels, an armed order's drag only (UI-149 R3); a move goes by time (OR10)
constexpr float EVERY = 0.1f;             // DESIGN (2026-10-27): seconds between two layouts of the preview
constexpr int STROKE_MOST = 200;          // PLACEHOLDER: segments a stroke
constexpr int KEY_ESCAPE = 27;            // the escape key's code (SDLK_ESCAPE)
constexpr float STROKE_LEAST = 16.0f, STROKE_SHARE = 1.0f / 60.0f, STROKE_FAR = 1000.0f;   // DESIGN: elmos, of the camera's distance
constexpr float STEP_DEG = 15.0f, HALF_TURN = 180.0f;                           // DESIGN: degrees

float Num(const Data::Node* n, float def = 0.0f) { return n == nullptr || n->kind != Data::Node::Kind::Number ? def : std::strtof(n->text.c_str(), nullptr); }
float Cell(const Data::Node& row, size_t i) { return i < row.items.size() ? Num(&row.items[i]) : 0.0f; }
template<class Out, class Make>
void Rows(const Data::Node* list, std::vector<Out>& out, Make make) {
	if (list != nullptr) for (const auto& row: list->items) out.push_back(make(row));
}
const Data::Node* Child(const Data::Node* n, const char* key) {
	const auto* found = n == nullptr ? nullptr : n->Find(key);
	return found != nullptr && found->kind == Data::Node::Kind::Object ? found : nullptr;
}

// gamedata/frm_values.lua's frm
I::FormationValues Values() {
	I::FormationValues out;
	const auto* f = HudData::Combat().Find("frm");          // the design layer's
	if (f == nullptr) f = HudData::Table("gamedata/frm_roster");
	if (f == nullptr) return out;
	constexpr size_t THIRD = 2, FOURTH = 3;                 // DESIGN: columns
	auto& v = out.layout;
	const auto step = [](const Data::Node& r) { return F::StepPoint{Cell(r, 0), Cell(r, 1)}; };
	const auto land = [](const Data::Node& r) { return F::LandBlockRow{Cell(r, 0), static_cast<int32_t>(Cell(r, 1))}; };
	const auto naval = [](const Data::Node& r) { return F::NavalBlockRow{Cell(r, 0), Cell(r, 1), static_cast<int32_t>(Cell(r, THIRD)), static_cast<int32_t>(Cell(r, FOURTH))}; };
	v.spacingExtra = Num(f->Find("spacing_extra"));
	v.airChevronStep = Num(f->Find("air_chevron_step"), v.airChevronStep);                 // FRM-001 v10 section 2
	v.airChevronColumnOffset = Num(f->Find("air_chevron_column"), v.airChevronColumnOffset);
	v.airChevronRowFactor = Num(f->Find("air_chevron_row"), v.airChevronRowFactor);
	v.airChevronLengthFactor = Num(f->Find("air_chevron_length"), v.airChevronLengthFactor);
	if (const auto* th = f->Find("air_attack_thresholds"); th != nullptr && !th->items.empty()) {
		v.airAttackThresholds.clear();
		Rows(th, v.airAttackThresholds, [](const Data::Node& r) { return Num(&r); });
	}
	if (const auto* th = f->Find("air_growth_thresholds"); th != nullptr && !th->items.empty()) {
		v.airGrowthThresholds.clear();
		Rows(th, v.airGrowthThresholds, [](const Data::Node& r) { return Num(&r); });
	}
	v.guardShieldHalfShare = Num(f->Find("guard_shield_half"), v.guardShieldHalfShare);
	v.guardShieldThirdShare = Num(f->Find("guard_shield_third"), v.guardShieldThirdShare);
	v.guardShieldPoolOffset = Num(f->Find("guard_shield_pool"), v.guardShieldPoolOffset);
	v.guardShieldStepEpsilon = Num(f->Find("guard_shield_epsilon"), v.guardShieldStepEpsilon);
	const auto* gap = f->Find("rank_gap");
	v.hasRankGap = gap != nullptr && gap->kind == Data::Node::Kind::Number;
	v.rankGap = Num(gap);
	v.blockWidth = static_cast<int32_t>(Num(f->Find("block_width"), 1.0f));
	v.singleKindRankMax = static_cast<int32_t>(Num(f->Find("single_kind_rank_max")));
	Rows(f->Find("rank_width"), out.ranks, [](const Data::Node& r) { return F::RankPoint{Cell(r, 0), Cell(r, 1)}; });
	if (const auto* row = Child(f, "row")) {
		v.hasRow = true;
		v.rowCount = static_cast<int32_t>(Num(row->Find("count")));
		Rows(row->Find("slot_x"), v.rowSlotX, [](const Data::Node& r) { return Num(&r); });
		Rows(row->Find("steps"), v.rowSteps, step);
	}
	if (const auto* air = Child(f, "air")) {
		v.air.hasAir = true;
		v.air.halfStep = Num(air->Find("half_step"), v.air.halfStep);
		v.air.rowStep = Num(air->Find("row_step"), v.air.rowStep);
		v.air.depthStep = Num(air->Find("depth_step"), v.air.depthStep);
		v.air.blockStep = Num(air->Find("block_step"), v.air.blockStep);
		v.air.stratFactor = Num(air->Find("strat_factor"), v.air.stratFactor);
		v.air.gridFraction = Num(air->Find("grid_fraction"), v.air.gridFraction);
		v.air.gridAbsolute = Num(air->Find("grid_absolute"), v.air.gridAbsolute);
		v.air.chevronSize = static_cast<int32_t>(Num(air->Find("chevron_size"), static_cast<float>(v.air.chevronSize)));
		v.air.stratWideOver = static_cast<int32_t>(Num(air->Find("strat_wide_over"), static_cast<float>(v.air.stratWideOver)));
		Rows(air->Find("attack_widths"), v.air.attackWidths, [](const Data::Node& r) { return static_cast<int32_t>(Num(&r)); });
		Rows(air->Find("growth_widths"), v.air.growthWidths, [](const Data::Node& r) { return static_cast<int32_t>(Num(&r)); });
	}
	const auto* blocks = Child(f, "blocks");
	if (blocks == nullptr) return out;
	v.hasBlocks = true;
	v.separation = Num(blocks->Find("separation"), v.separation);  // FRM-001 v10: 2.28 by default (section 2)
	if (const auto* b = Child(blocks, "land")) {
		v.hasLand = true;
		Rows(b->Find("steps"), v.landSteps, step);
		Rows(b->Find("A"), v.landA, land);
		Rows(b->Find("B"), v.landB, land);
	}
	if (const auto* b = Child(blocks, "naval")) {
		v.hasNaval = true;
		v.navalSeparation = Num(b->Find("separation"), v.navalSeparation);
		v.navalStepFraction = Num(b->Find("step_fraction"), v.navalStepFraction);   // FRM-001 v10 section 2 defaults
		v.navalStepAbsolute = Num(b->Find("step_absolute"), v.navalStepAbsolute);
		v.navalLineBreak = Num(b->Find("line_break"), v.navalLineBreak);
		Rows(b->Find("A"), v.navalA, naval);
		Rows(b->Find("B"), v.navalB, naval);
	}
	return out;
}
bool GroundOrder(int id) { return id == Input::MOVE || id == Input::FIGHT || id == Input::PATROL; }

class InputFormation final: public InputPanel {
public:
	InputFormation(): InputPanel(PanelInfo(NAME, "LuaUI/input/input_formation.lua (hud_formation)")) {}

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On) return {};
		return {-45, {                    // DESIGN: the widget's layer
			{"step", "", ""},
			{"lua", "formation", ""},
			{"callin", "MousePress", "press"},
			{"callin", "MouseMove", "move"},
			{"callin", "MouseRelease", "release"},
			{"callin", "DrawWorld", "draw"},
			{"callin", "CommandNotify", "order", {"~3"}},
			{"action", "formation_shape", "shape"},
			{"action", "move_hard", "hard"},
			{"api", "hudFormation.AltFight", "altfight"},
			{"api", "hudFormation.AtPoint", "atpoint"},
			{"api", "hudFormation.FightAt", "fightat"},
			{"api", "hudFormation.GuardAt", "guardat"},
			{"api", "hudFormation.CycleShape", "shape"},
			{"api", "hudFormation.Shape", "pick"},
			{"api", "hudFormation.Dragging", "dragging"},
			{"api", "hudFormation.LastRefusal", "refusal"},
			{"api", "hudFormation.Ghosts", "ghosts"},   // the unit copies the last frame drew
			{"api", "hudFormation.Strokes", "strokes"},
			{"api", "hudFormation.PingAt", "ping"},
			{"callin", "KeyPress", "key"},      // UI-187: Escape cancels the stroke being drawn
		}};
	}
	void Taken() override {
		values = Values();
		defs.clear();
		drag.reset();
		stroke.reset();
		unplaced.reset();
	}
	void Released() override {
		MapDrawing::Lifetime(0.0f);
		MapDrawing::ResetBrush();
		ClearPreview();
	}
	void Update(float) override {
		Told();
		Fade();
		if (!drag) return;
		if (drag->target >= 0 && !U::Orderable(drag->target)) drag->lost = true;
		const auto m = Input::Mouse();
		if (!m.right) return Release(m.x, m.y);                       // the left click below took the mouse: its release ended our hold on it
		// PARITY:faf-re UiRuntimeTypes.cpp:21445-21446, 21344-21353, 21763-21770: over the HUD the formation is dropped until the next
		// press; letting go still gives the plain order
		if (!drag->armed && !drag->left && (OnMap(m.x, m.y) || HudKit::HudAtPointer())) {
			drag->left = true;
			ClearPreview();
		}
		if (HudKit::Now() - drag->at < EVERY) return;                 // the preview follows the shape toggle while the mouse rests
		Refresh(m.x, m.y);
	}
	int Event(const std::string& name) override {
		if (name == "key") return Answer(static_cast<int>(ArgNumber(0)) == KEY_ESCAPE && CancelStroke());
		const float x = ArgNumber(0), y = ArgNumber(1);
		if (name == "press") {
			const int button = static_cast<int>(ArgNumber(2));   // DESIGN: argument place
			// PARITY:faf-re UiRuntimeTypes.cpp:21649-21653, CFormation.cpp:339-346: a left click while the right button is held takes
			// the next formation and ends the wait
			if (button == Input::LEFT_BUTTON && drag && !drag->armed && !drag->left) {
				CycleShape();
				drag->orient.timeLeft = 0.0f;
				Refresh(x, y);
				return Answer(true);
			}
			return Answer(button == Input::RIGHT_BUTTON ? Press(x, y) : button == Input::LEFT_BUTTON && PressArmed(x, y));
		}
		if (name == "order") return Answer(Order());
		if (name == "altfight") return Answer(AltMove(x, y) || (Forced() && Ground(x, y).has_value()));
		if (name == "dragging") return Answer(drag.has_value());
		if (name == "strokes" || name == "ghosts" || name == "labelalpha" || name == "pick") {
			if (name == "strokes" || name == "ghosts") lua_pushnumber(L, name == "strokes" ? strokes : ghosts);
			else if (pick >= 0) lua_pushnumber(L, pick);
			else lua_pushnil(L);
			return 1;
		}
		if (name == "refusal") {
			lua_pushstring(L, refusal.c_str());
			return 1;
		}
		if (name == "setpick") pick = ArgNil(0) ? -1 : static_cast<int>(ArgNumber(0));
		else if (name == "move") Move(x, y);
		else if (name == "release") { if (static_cast<int>(ArgNumber(2)) != Input::LEFT_BUTTON) Release(x, y); }   // DESIGN: argument place
		else if (name == "draw") Draw();
		else if (name == "shape") CycleShape();
		else if (name == "hard") ToggleHard();
		else if (name == "atpoint") AtPoint();
		else if (name == "fightat") FightAt();
		else if (name == "guardat") GuardAt();
		else if (name == "ping") Ping(ArgString(0));
		return 0;
	}

private:
	struct Drag {
		float x = 0, y = 0;
		I::Point press;
		std::optional<I::Point> to;
		int cmd = Input::MOVE;
		std::vector<int> units;
		bool armed = false;
		bool guard = false;        // C-GUARD: an armed guard's drag, a formation move only once it is a drag
		int target = -1;           // cmd-form-attack-unit: the enemy a group's attack drag closes on
		bool lost = false;         // it died or left our sight since the press
		float at = -EVERY;
		I::PreviewFacing orient;   // 03-037: the preview re-orient gate; last starts at the press (Press)
		float lastTick = 0.0f;     // HudKit::Now() at the last Refresh tick, for the gate's dt
		bool left = false;         // the pointer left the view while held: a plain order from then on
		bool shift = false;        // DS-000006: the queue key at the press decides append or replace (FAF)
	};
	struct Stroke { I::Point last; bool erase = false, mute = false; int n = 0; std::vector<I::Point> drawn; };

	static std::optional<I::Point> Ground(float x, float y) {       // the overview map counts as ground too
		const auto at = Input::GroundAt(x, y, true);
		const auto map = Input::MapSize();
		return at ? std::optional<I::Point>(I::OnMap(ToPoint(*at), map.x, map.z)) : std::nullopt;
	}
	// UIA-027: on the map, ground it can stand on; places out of sight are kept (the formations rule tests them)
	bool CanStand(int unit, float x, float z) const {
		const auto map = Input::MapSize();
		if (x < 0.0f || z < 0.0f || x > map.x || z > map.z) return false;
		const auto* d = U::Of(L, unit);
		const float y = U::Height(x, z);
		if (I::Refusal(d, y) != nullptr) return false;
		if (d == nullptr || d->speed == 0.0f || d->canFly || !Input::PosInLos(L, x, y, z)) return true;
		return Input::CanStand(L, d->id, {x, y, z}, true);
	}
	const char* Why(int unit, const I::Point& p) const {
		const float y = U::Height(p.x, p.z);
		const auto* why = I::Refusal(U::Of(L, unit), y);
		return why != nullptr ? why : y < 0.0f ? "cannot go on water" : "cannot go on land there";
	}
	void Tell(const std::string& text) { Call("WG.hudAlerts.Raise", {std::string("refused"), std::string("attack"), text, std::string("caution")}); }
	void Sound(const char* cue) { Call("WG.sound.UI", {std::string(cue)}); }

	const I::FormationUnit& Info(const U::Def& d) {
		const auto found = defs.find(d.id);
		if (found != defs.end()) return found->second;
		I::FormationUnit u;
		auto& m = u.member;
		if (const auto* rule = Formations::Find(); rule != nullptr && rule->PreviewMember(d.id, m)) {
			u.mobile = m.speed > 0.0f;
			return defs.emplace(d.id, u).first->second;
		}
		const auto role = d.params.contains("frm_role") ? d.Param("frm_role") : d.weapons.empty() ? "support" : "front";
		m.def = d.id;
		m.role = role == "front" ? F::Role::Front : role == "artillery" ? F::Role::Artillery : role == "support" ? F::Role::Support : F::Role::Other;
		m.missile = d.Param("frm_missile") == "1";
		// FRM-001 v10: the preview mirrors the synced Formations footprint (KT1Formations.cpp)
		const float fallback = d.Number("frm_footprint").value_or(static_cast<float>(Input::XSize(d.id)));
		float footprint = fallback;
		if (d.canFly) {
			const std::string code = d.Param("eco_code");
			const bool bomber = d.Param("bomber") == "1" || code.find("-BOMB-") != std::string::npos || code.find("-HBOMB-") != std::string::npos;
			const bool gunship = !bomber && (d.Param("gunship") == "1" || code.find("-AIR-GUN-") != std::string::npos);
			const bool transport = d.Param("air_transport") == "1" || d.transportCapacity > 0;
			int32_t tier = 0;
			bool hasTier = false;
			for (const char* key : {"tier", "eco_tier", "techlevel"})
				if (const auto n = d.Number(key)) { tier = static_cast<int32_t>(*n); hasTier = true; break; }
			if (!hasTier && code.size() > 1 && code[0] == 'T' && code[1] >= '0' && code[1] <= '9') { tier = code[1] - '0'; hasTier = true; }
			const bool excluded = (hasTier && tier >= 4) || d.Param("icon_tier") == "X" || d.Structure() || (transport && !gunship);
			const int32_t tech = hasTier ? std::clamp(tier, 1, 3) : 0;
			footprint = F::AirFootprint(bomber, gunship, tech, excluded, fallback);
		}
		m.footprint = footprint;
		m.shield = d.params.contains("frm_shield") ? d.Param("frm_shield") == "1" : d.Param("shd_kind") == "bubble";   // as the rule (KT1Formations.cpp)
		m.antiAir = d.Param("frm_antiair") == "1";
		m.intel = F::IntelByParams(d.Param("frm_intel"), d.Param("frm_backup"), d.canFly);
		m.speed = d.speed;
		m.fly = d.canFly;
		m.stratBomber = d.Param("frm_strat_bomber") == "1";
		const auto airPriority = d.Number("frm_air_priority");
		m.airPriority = airPriority ? std::max(0, std::min(8, static_cast<int32_t>(*airPriority))) : 8;
		m.water = d.minWaterDepth >= 1.0f;
		m.sub = d.params.contains("supcom_submarine") && d.Param("supcom_submarine") != "0";
		const std::string ship(d.Param("frm_ship"));
		m.ship = ship.empty() ? '\0' : ship[0];
		u.mobile = d.speed > 0.0f;
		return defs.emplace(d.id, u).first->second;
	}
	// PARITY:faf-re UiRuntimeTypes.cpp:21734-21738, CWldSession.cpp:9603-9606: with Shift the heading of a held or a quick right
	// click starts at the units' last queued places
	std::optional<std::array<float, 2>> LastQueued(int unit) const {
		const auto queue = Copyable(L, unit);
		for (auto o = queue.rbegin(); o != queue.rend(); ++o) {
			constexpr size_t PLACE = 3;                         // DESIGN: x, y, z
			if (o->params.size() >= PLACE) return std::array<float, 2>{o->params[0], o->params[2]};   // DESIGN: x, z
			const auto at = o->params.size() == 1 ? HudSites::Place(L, static_cast<int>(o->params[0])) : std::nullopt;
			if (at) return std::array<float, 2>{at->x, at->z};
		}
		return std::nullopt;
	}
	I::Decision Decide(const std::vector<int>& units, const I::Point& press, std::optional<I::Point> to, int cmd, bool ctrl, bool settled, bool queued = false) {
		std::vector<I::FormationUnit> list;
		for (const int id: units) {
			const auto* d = U::Of(L, id);
			if (d == nullptr) continue;
			auto u = Info(*d);
			const auto at = HudSites::Place(L, id);
			u.member.id = id;
			u.member.x = at ? at->x : 0.0f;
			u.member.z = at ? at->z : 0.0f;
			u.transported = U::Transporter(id).has_value();
			if (queued) u.queued = LastQueued(id);
			list.push_back(u);
		}
		return I::Decide({press, to, ctrl, pick, cmd, settled}, std::move(list), [this](int id, float x, float z) { return CanStand(id, x, z); }, values);
	}
	// a factory's rally goes to the rally rule as a message, so queued builds are never touched (coordinator 2026-11-07)
	void Rally(int unit, int cmd, const std::vector<float>& p, bool shift) {
		const auto number = [](float v) { return HudKit::Number(v, "%.1f"); };
		RulesMsg("rally_set:" + std::to_string(unit) + ":" + std::to_string(cmd) + ":" + number(p[0]) + ":" + number(p[1]) + ":" + number(p[2]) + (shift ? ":1" : ":0"));   // DESIGN: x, y, z
	}
	void Give(const I::Decision& d, const I::Point& press, bool shift) {
		for (const auto& o: d.orders) {
			std::vector<int> rest;
			for (const int u: o.units) {
				const auto* def = U::Of(L, u);
				if (def != nullptr && def->factory) {
					if (I::RallyOrder(o.cmd)) Rally(u, o.cmd, o.params, shift);
				}
				else rest.push_back(u);
			}
			if (!rest.empty()) Input::Give(L, rest, o.cmd, o.params, shift ? Input::SHIFT : 0);
		}
		if (d.plan && !d.orders.empty())                    // UI-149 v6 R9: the one mark left after release
		{
			// UI-149 J: the units ride along, so their slot orders (which reach UnitCommand after this) leave no mark of their own
			std::vector<HudKit::Value> args = {static_cast<float>(Input::MOVE), press.x, press.y, press.z, static_cast<float>(M::MyTeam())};
			for (const auto& o: d.orders) for (const int u: o.units) args.push_back(static_cast<float>(u));
			Call("WG.hudOrderLines.Ack", args);
		}
		if (d.plan) Sound("formation_confirm");
		const size_t dropped = d.dropped.size();
		if (d.orders.empty() && dropped > 0) {
			refusal = Why(d.dropped[0], press);
			Tell("Order refused: " + refusal);
		} else if (dropped > 0) {                           // PLACEHOLDER wording
			refusal = NoPlace(dropped);
			Tell(refusal + ": left out");
		}
	}
	static std::string NoPlace(size_t n) { return std::to_string(n) + (n == 1 ? " unit cannot stand in its place" : " units cannot stand in their place"); }
	// units the formations rule had to send to the destination
	void Told() {
		const float n = Input::TeamParam(L, "frm_unplaced").value_or(0.0f);
		if (unplaced && n > *unplaced) {
			refusal = NoPlace(static_cast<size_t>(n - *unplaced));
			Tell(refusal + ": no free place near");         // PLACEHOLDER wording
		}
		unplaced = n;
	}
	void AtPoint() {                       // the overview map's right button: (press x, y, z, options, facing x, y, z, settled, units...)
		constexpr int OPTIONS = 3, RELEASE = 4, SETTLED = 7, UNITS = 8;  // DESIGN: argument places
		const I::Point p{ArgNumber(0), ArgNumber(1), ArgNumber(2)};             // DESIGN: argument places
		const I::Point to{ArgNumber(RELEASE), ArgNumber(RELEASE + 1), ArgNumber(RELEASE + 2)};
		const int options = static_cast<int>(ArgNumber(OPTIONS));
		const bool shift = (options & Input::SHIFT) != 0;
		const int cmd = I::GroundMoveCommand((options & Input::ALT) != 0, Input::MOVE, Input::FIGHT);   // DS-000052
		// 03-033/03-040, OR10: the overview map's button is the main view's: a plain move, or held a formation move
		const bool settled = ArgBool(SETTLED);
		const auto facing = I::Turns(p, to) ? std::optional<I::Point>(to) : std::nullopt;
		const auto units = Listed(UNITS);
		Give(hard && !settled && cmd == Input::MOVE ? Plain(units, p) : Decide(units, p, facing, cmd, true, settled, shift), p, shift);
	}

	// Guard at a spot on the ground: every unit that can move, a group each to its place. PARITY:faf-re CWldSession.cpp:9705-9736
	void GuardSpot(std::vector<int> units, const I::Point& p, bool shift) {
		std::erase_if(units, [this](int id) { const auto* d = U::Of(L, id); return d == nullptr || (d->speed <= 0.0f && !d->canFly); });
		if (!units.empty()) Give(Decide(units, p, std::nullopt, Core::Orders::CUSTOM_GUARD_GROUND, false, false), p, shift);
	}
	void GuardAt() {                       // the overview map's: (x, y, z, options, units...)
		constexpr int OPTIONS = 3, UNITS = 4;               // DESIGN: argument places
		GuardSpot(Listed(UNITS), {ArgNumber(0), ArgNumber(1), ArgNumber(2)}, (static_cast<int>(ArgNumber(OPTIONS)) & Input::SHIFT) != 0);   // DESIGN: argument places
	}
	void FightAt() {                       // the Attack order's ground click for a group: (x, y, z, options, units...)
		constexpr int OPTIONS = 3, UNITS = 4;               // DESIGN: argument places
		const I::Point p{ArgNumber(0), ArgNumber(1), ArgNumber(2)};             // DESIGN: argument places
		const bool shift = (static_cast<int>(ArgNumber(OPTIONS)) & Input::SHIFT) != 0;
		Give(Decide(Listed(UNITS), p, std::nullopt, Input::FIGHT, false, false), p, shift);   // C-ATTACK: one formation attack-move
	}

	// cmd-form-attack-unit: a right press on an enemy (Attack the default order, nothing armed) starts a group's formation attack; one
	// unit's stays a plain attack, with its copy at the press while held
	static std::optional<int> EnemyUnder(float x, float y, const std::vector<int>& selected) {
		if (selected.empty() || Input::DefaultCommand().value_or(0) != Input::ATTACK) return std::nullopt;
		const auto t = Input::TraceAt(x, y);
		const bool unit = t.kind == Input::Hit::Unit;
		if (!I::FormAttackPress(selected.size(), U::ActiveId().has_value(), true, unit, unit && Input::Allied(t.id))) return std::nullopt;
		return t.id;
	}
	// original: a click is Attack (the group keeps its formation), a press held 0.5 s is FormAttack (the group closes in the dragged
	// formation); ours: a formation attack-move to the slots, then the attack on the unit
	void AttackUnit(const Drag& d, const std::optional<I::Point>& to, const U::Pressed& keys, bool settled) {
		// PARITY:faf-re sim/CWldSession.cpp DispatchOrderCommandMode, RULEUCC_Attack: the entity gone, an attack-move to the pressed ground
		if (d.lost || !U::Orderable(d.target))
			return Give(Decide(d.units, d.press, to, Input::FIGHT, keys.ctrl, settled, keys.shift), d.press, keys.shift);
		const float target = static_cast<float>(d.target);
		const auto plan = I::PlanFormAttack(d.units.size(), settled, keys.shift);
		if (plan.fight) Give(Decide(d.units, d.press, to, Input::FIGHT, keys.ctrl, settled, keys.shift), d.press, plan.fightShift);
		Input::Give(L, d.units, Input::ATTACK, {target}, plan.attackShift ? Input::SHIFT : 0);
	}

	// a selection of factories only: a right click on the ground is their rally order (ORD-010 R7)
	bool FactoryRally(float x, float y) const {
		bool any = false;
		for (const int u: M::Selection()) {
			const auto* d = U::Of(L, u);
			if (d == nullptr || d->speed > 0.0f || d->canFly) return false;
			any = any || d->factory;
		}
		return any && Input::GroundAt(x, y, true);
	}
	// RR-4b: an armed Move, attack-move or Patrol goes out as the left button goes down, each unit to its place in the group, as a
	// quick right click gives it; a drag after it changes nothing. PARITY:faf-re ui/UiRuntimeTypes.cpp:21649-21705
	bool PressArmed(float x, float y) {
		if (drag || stroke || OnMap(x, y) || HudKit::OverHud()) return false;   // the overview map's press is InputMinimap's
		const auto active = U::ActiveId();
		const auto units = M::Selection();
		if (!active || units.empty()) return false;
		const int order = I::ArmedPressOrder(*active, GroundOrder(*active), Input::GUARD, Core::Orders::CUSTOM_GUARD_GROUND, Input::TraceAt(x, y).kind == Input::Hit::Unit);
		if (order == 0) return false;
		const auto p = Ground(x, y);
		if (!p) return false;
		U::ClaimLeftOrder();   // a following drag belongs to this order even after Disarm
		const auto keys = U::Keys();
		if (order == Core::Orders::CUSTOM_GUARD_GROUND) GuardSpot(units, *p, keys.shift);
		else Give(hard && order == Input::MOVE ? Plain(units, *p) : Decide(units, *p, std::nullopt, order, false, false), *p, keys.shift);   // of the keys only Shift counts
		if (!keys.shift) Input::Disarm();
		return true;
	}
	bool Press(float x, float y) {
		if (OnMap(x, y) || HudKit::OverHud()) return false;               // the overview map's press is InputMinimap's
		const auto selected = M::Selection();
		const auto keys = U::Keys();
		if (Forced()) {                                     // DS-000219: over an enemy, a wreck or an armed order too
			const auto p = Ground(x, y);
			if (!p) return false;
			drag = Drag{x, y, *p, std::nullopt, Input::FIGHT, selected, false};
			drag->orient.last = *p;
			drag->lastTick = HudKit::Now();
			drag->shift = keys.shift;
			ClearPreview();
			return true;
		}
		if (const auto id = U::ActiveId() ? std::nullopt : EnemyUnder(x, y, selected)) {    // cmd-form-attack-unit: the original's FormAttack
			const auto p = Ground(x, y);
			if (!p) return false;
			drag = Drag{x, y, *p, std::nullopt, Input::FIGHT, selected, false, false, *id};
			drag->orient.last = *p;
			drag->lastTick = HudKit::Now();
			drag->shift = keys.shift;
			ClearPreview();
			return true;
		}
		if (const auto active = U::ActiveId()) {            // UI-149 v5 R3: a right-drag is the armed order's formation
			// C-GUARD: the original turns a guard drag whose formation settled into a formation move; a press on a unit stays a guard
			const bool guard = I::GuardDrag(*active == Input::GUARD, Input::TraceAt(x, y).kind == Input::Hit::Ground);
			const auto p = (GroundOrder(*active) || guard) && !selected.empty() ? Ground(x, y) : std::nullopt;
			if (!I::ArmedDragStarts(GroundOrder(*active), guard, !selected.empty(), p.has_value())) return false;
			drag = Drag{x, y, *p, std::nullopt, I::ArmedDragOrder(*active, guard, Input::MOVE), selected, true, guard};
			drag->orient.last = *p;
			drag->lastTick = HudKit::Now();
			drag->shift = keys.shift;
			ClearPreview();
			return true;
		}
		const auto p = Ground(x, y);
		if (selected.empty()) return StartStroke(p, keys);
		int cmd = Input::DefaultCommand().value_or(0);
		if (!GroundOrder(cmd) && FactoryRally(x, y)) cmd = Input::MOVE;
		if (!GroundOrder(cmd) || !p) return false;
		drag = Drag{x, y, *p, std::nullopt, keys.alt ? Input::FIGHT : cmd, selected, false};   // REQ UI-141: Alt is attack-move
		drag->orient.last = *p;
		drag->lastTick = HudKit::Now();
		drag->shift = keys.shift;
		ClearPreview();
		return true;
	}
	void Move(float x, float y) {
		if (stroke) StrokeTo(x, y);
		else if (drag && ((drag->armed && !drag->to && Past(x, y, drag->x, drag->y, DRAG)) || HudKit::Now() - drag->at >= EVERY)) Refresh(x, y);
	}
	// 03-037, OR10: the timer runs from the press; the facing (drag->to) moves only on an accepted point
	void Turn(float x, float y) {
		const auto mouse = !drag->armed || Past(x, y, drag->x, drag->y, DRAG) ? Ground(x, y) : std::nullopt;
		const float now = HudKit::Now();
		const float dt = now - drag->lastTick;
		drag->lastTick = now;
		float fx = 0.0f, fz = 0.0f;
		if (I::TickPreviewFacing(drag->orient, dt, drag->press, mouse.value_or(drag->press), fx, fz, drag->armed && !drag->to)) drag->to = mouse;
	}
	// a formation move: the button held long enough; an armed order's drag (ours) goes by distance
	static bool Settled(const Drag& d) { return d.armed ? d.to.has_value() : !d.left && d.orient.timeLeft <= 0.0f; }
	void Refresh(float x, float y) {
		Turn(x, y);
		const float now = HudKit::Now();
		preview.reset();
		if (Settled(*drag)) preview = Decide(drag->units, drag->press, drag->to, drag->cmd, U::Keys().ctrl, true, drag->shift);
		std::string key;
		if (preview && !preview->plan) {
			preview->plan = preview->lone;
			if (!preview->plan) preview.reset();
		} else if (preview) {
			const auto& plan = *preview->plan;
			const float turn = std::floor(std::atan2(plan.fx, plan.fz) * HALF_TURN / std::numbers::pi_v<float> / STEP_DEG + 0.5f);   // DESIGN: rounded
			key = std::to_string(static_cast<int>(plan.kind)) + ":" + std::to_string(plan.slots.size()) + ":" + HudKit::Number(turn, "%.0f");
		}
		if (!key.empty() && key != heard) Sound("formation_preview");
		heard = key;
		drag->at = now;
	}
	void Release(float x, float y) {
		if (stroke) {
			StrokeTo(x, y);
			stroke.reset();
			return;
		}
		if (drag) Turn(x, y);
		const auto d = std::exchange(drag, std::nullopt);
		ClearPreview();
		if (!d) return;
		std::optional<I::Point> to = d->to;                 // off the ground: the last point seen
		if (d->armed) {
			to.reset();
			if (Past(x, y, d->x, d->y, DRAG)) {
				to = Ground(x, y);
				if (!to) to = d->to;
			}
		}
		const bool settled = d->armed ? to.has_value() : Settled(*d);
		auto keys = U::Keys();
		const bool liveShift = keys.shift;
		keys.shift = I::QueueKeyFromPress(true, d->shift, liveShift);   // DS-000006: append or replace as at the press
		if (d->target >= 0) return AttackUnit(*d, to, keys, settled);
		if (I::GuardClickKeepsArmed(d->guard, to.has_value())) return;                        // C-GUARD: a guard click on the ground gives nothing, and the order stays armed
		if (d->armed && !to) return Input::Disarm();        // UI-140: a right-click cancels the armed order
		Give(hard && !settled && d->cmd == Input::MOVE ? Plain(d->units, d->press) : Decide(d->units, d->press, to, d->cmd, keys.ctrl, settled, keys.shift), d->press, keys.shift);
		if (d->armed && !liveShift) Input::Disarm();   // the armed order stays while Shift is held now
	}
	void ClearPreview() { preview.reset(); }

	// map drawing (UI-SPEC 6.11, UI-187): a right drag with nothing selected; Alt erases. The drawing option: everyone
	// (default), spectators only, or off (false and "off"; the older "observing" value reads as spectators only)
	bool DrawingAllowed() const {
		return I::DrawingAllowed(ProfileString("drawing"), ProfileIs("drawing", false), M::Spectating());
	}
	bool StartStroke(const std::optional<I::Point>& p, const U::Pressed& keys) {
		if (keys.shift || !p || !DrawingAllowed()) return false;
		stroke = Stroke{*p, keys.alt, keys.alt && keys.ctrl};
		if (keys.alt) Brush(*p);
		return true;
	}
	void Brush(const I::Point& p) {
		for (const auto& name : MapDrawing::Brush(p.x, p.z, stroke->mute))
			Call("WG.hudAlerts.Raise", {std::string("draw_mute"), std::string("input"), "Muted drawings from " + name, std::string("caution")});
	}
	void StrokeTo(float x, float y) {
		const auto p = Ground(x, y);
		if (!p) return;
		if (stroke->erase) return Brush(*p);
		const auto camera = M::CameraState();
		float far = STROKE_FAR;
		for (const char* key: {"height", "dist"}) if (const auto found = camera.state.find(key); found != camera.state.end()) far = found->second;
		const auto& l = stroke->last;
		const float step = std::max(STROKE_LEAST, far * STROKE_SHARE);
		if (std::sqrt(SquareTo(p->x, p->z, l.x, l.z)) < step || stroke->n >= STROKE_MOST) return;
		Call("Spring.MarkerAddLine", {l.x, l.y, l.z, p->x, p->y, p->z, M::Replay()});
		stroke->drawn.push_back(l);   // the model erases by the segment's start, even for a long stroke
		stroke->last = *p;
		++stroke->n;
		++strokes;
	}
	// UI-187: Escape takes back the stroke being drawn and says so briefly
	bool CancelStroke() {
		if (!stroke) return false;
		for (const auto& at: stroke->drawn) Call("Spring.MarkerErasePosition", {at.x, at.y, at.z, false, M::Replay()});
		stroke.reset();
		Call("WG.hudAlerts.Raise", {std::string("draw_cancel"), std::string("input"), std::string("Drawing cancelled"), std::string("caution")});
		return true;
	}
	// 18-086: each viewer chooses how long received lines stay visible, including those from replays.
	void Fade() {
		const float life = M::Spectating() ? ProfileNumber("drawlifewatch", 14.0f) : ProfileNumber("drawlife", 24.0f);   // DESIGN (2026-12-11): the options' defaults
		MapDrawing::Lifetime(life);
	}
	void Ping(const std::string& label) {  // older drivers'; hud_pings has the keys
		const std::map<std::string, std::string> kinds{{"Alert", "alert"}, {"Move here", "move"}, {"Attack here", "attack"}};
		if (const auto found = kinds.find(label); found != kinds.end()) return Call("WG.hudPings.Ping", {found->second});
		const auto m = Input::Mouse();
		if (const auto p = Ground(m.x, m.y)) Call("Spring.MarkerAddPoint", {p->x, p->y, p->z, label, false});
	}

	// UIA-027: an armed order the engine gives: ships ordered onto land are left out, the far edge comes back on the map
	bool Order() {
		constexpr int PLACE = 3;           // DESIGN: x, y, z
		const int n = Args();
		const int id = static_cast<int>(ArgNumber(0));
		if (n >= 1 + PLACE && U::TakeSpotOrder(id)) {       // a right click whose target was lost (Core/Input/PressTarget.h)
			const I::Point at{ArgNumber(1), ArgNumber(2), ArgNumber(3)};   // DESIGN: argument places
			const bool shift = n > 1 + PLACE && (static_cast<int>(ArgNumber(n - 1)) & Input::SHIFT) != 0;
			if (id == Core::Orders::CUSTOM_GUARD_GROUND) GuardSpot(M::Selection(), at, shift);
			else Give(Decide(M::Selection(), at, std::nullopt, id, false, false), at, shift);
			return true;
		}
		if (!GroundOrder(id) || n < 1 + PLACE) return false;
		std::vector<float> given;
		for (int i = 1; i < n && given.size() < PLACE; ++i) given.push_back(ArgNumber(i));
		const unsigned char options = n > 1 + PLACE ? static_cast<unsigned char>(ArgNumber(n - 1)) : 0;
		const auto map = Input::MapSize();
		const I::Point p{given[0], given[1], given[2]};     // DESIGN: x, y, z
		const auto on = I::OnMap(p, map.x, map.z);
		const auto selected = M::Selection();
		std::vector<int> can;
		const char* why = nullptr;
		for (const int u: selected) {
			if (const char* w = I::Refusal(U::Of(L, u), on.y)) why = why != nullptr ? why : w;
			else can.push_back(u);
		}
		if (can.empty() && why != nullptr) {
			refusal = why;
			Tell("Order refused: " + refusal);
		}
		if (can.size() == selected.size() && on.x == p.x && on.z == p.z) return false;
		if (!can.empty()) Input::Give(L, can, id, {on.x, on.y, on.z}, options);
		return true;
	}
	// port 17-109: while hard move is on, a plain move click sends every unit to the exact point, with no formation slots
	void ToggleHard() {
		hard = !hard;
		Tell(hard ? "Hard move on: a click sends every unit to the point" : "Hard move off");   // PLACEHOLDER wording
	}
	I::Decision Plain(const std::vector<int>& units, const I::Point& at) const {
		I::Decision out;
		I::FormationOrder o;
		o.cmd = Input::MOVE;
		o.params = {at.x, at.y, at.z};
		for (const int u: units) if (!U::Transporter(u).has_value()) o.units.push_back(u);
		if (!o.units.empty()) out.orders.push_back(std::move(o));
		return out;
	}
	void CycleShape() {
		constexpr int LINE_PICK = 0, COMPACT = 1;           // DESIGN: the layout's kinds
		pick = pick < 0 ? LINE_PICK : pick == LINE_PICK ? COMPACT : -1;
		Tell(std::string("Formation: ") + (pick < 0 ? "from the units" : pick == LINE_PICK ? "line" : "compact"));   // PLACEHOLDER wording
	}

	// PARITY: faf-re moho/sim/CWldSession.cpp:11320-11420 (the formation mesh previews) and the original's effects/mesh.fx,
	// UnitFormationPreview: a copy of each unit at its slot in one colour under the sun, see-through, and nothing else: no
	// chevron, ring, arrow or label (seen in the original, 2026-12-23, UI-149 R6). Sent or dropped units have no slot.
	void Draw() {
		ghosts = 0;
		if (hidden || !preview || !drag) return;
		const auto& plan = *preview->plan;
		const float alpha = I::GhostOpacity(ProfileNumber("orderopacity", 1.0f));
		if (alpha <= 0.0f || plan.slots.empty()) return;
		const auto view = HudKit::ViewSize();
		const float yaw = I::GhostYaw(plan.fx, plan.fz);
		const int team = M::MyTeam();
		glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT | GL_POLYGON_BIT | GL_LIGHTING_BIT);
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LESS);              // PARITY: mesh.fx Depth_Enable_Less writes depth too
		glDepthMask(GL_TRUE);
		glDisable(GL_TEXTURE_2D);
		glEnable(GL_CULL_FACE);
		glCullFace(GL_BACK);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		DrawShape::SunLit(I::GHOST_COLOUR, alpha);
		struct Copy { int def; float x, y, z; };
		std::vector<Copy> copies;
		std::map<int, DrawShape::Rise> rises;   // by type
		for (const auto& slot: plan.slots) {
			const auto facts = U::Seen(slot.id);
			if (!facts.valid || facts.beingBuilt || facts.team != team || facts.def <= 0) continue;
			auto known = rises.find(facts.def);
			if (known == rises.end()) known = rises.emplace(facts.def, DrawShape::RiseOf(facts.def)).first;
			const auto& rise = known->second;
			const float y = I::GhostHeight(U::Height(slot.x, slot.z), rise.sizeY, rise.elevation);
			if (DrawShape::PastCutoff(slot.id, slot.x, y, slot.z)) continue;
			const auto screen = HudScene::OnScreen({slot.x, y, slot.z});
			if (screen.z >= 1.0f || screen.x < 0 || screen.x > view.width || screen.y < 0 || screen.y > view.height) continue;
			copies.push_back({facts.def, slot.x, y, slot.z});
		}
		if (!copies.empty()) {
			const DrawShape::Copies models;
			for (const auto& c: copies) {
				glPushMatrix();
				glTranslatef(c.x, c.y, c.z);
				glRotatef(yaw, 0.0f, 1.0f, 0.0f);
				models.Draw(c.def);
				glPopMatrix();
			}
		}
		ghosts = static_cast<int>(copies.size());
		glPopAttrib();
	}

	I::FormationValues values;
	std::map<int, I::FormationUnit> defs;
	std::optional<Drag> drag;
	std::optional<I::Decision> preview;
	std::optional<Stroke> stroke;
	std::optional<float> unplaced;
	std::string heard, refusal;
	int pick = -1, strokes = 0, ghosts = 0;
	bool hard = false;                     // port 17-109: the hard move toggle
};

} // namespace

KT1_REGISTER_SYSTEM(InputFormation, 8307, InputFormation)

} // namespace KT1
