/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PARITY-VALUES
// Selection, control groups, the group bar and the start selection (code/LuaUI/Widgets/hud_select.lua). Step argument: a press
// now is no selection (over a panel, an order or a structure armed). The widget answers "face" (a unit kind's tile), mirrors the
// inspected units for the Lua that reads the selection, and refuses orders to them.

#include <algorithm>
#include <array>
#include "SameInView.h"
#include <cstdlib>
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Host/HudData.h"
#include <string_view>

#include "Game/KT1/Core/HudPanels/Fold.h"
#include "Game/KT1/Core/HudSelect/Select.h"
#include "Game/KT1/Core/HudSelect/UnitLabels.h"
#include "Game/KT1/Host/HudIcons.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/Host/HudScene.h"
#include "Game/KT1/Host/ScreenTexts.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "Game/KT1/UI/ZoomFar.h"
#include "System/Platform/Misc.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace S = Core::HudSelect;
namespace M = HudMatch;
namespace U = HudUnits;
using S::Units;

// PARITY:G0-PFC. Read the current match's ranks once when this panel takes ownership.
S::BandRanks ReadRanks() {
	S::BandRanks out;
	const auto* table = HudData::Table("gamedata/sel_rank_roster");
	if (!table) return out;
	if (const auto* defaults = table->Find("default")) {
		const auto set = [&](const char* key, int& rank) {
			if (const auto* value = defaults->Find(key)) rank = std::atoi(value->text.c_str());
		};
		set("combat", out.combat);
		set("scout", out.scout);
		set("transport", out.transport);
		set("builder", out.builder);
		set("structure", out.structure);
		out.drone = out.structure + 1;
	}
	if (const auto* byKind = table->Find("kind")) {
		for (size_t i = 0; i < byKind->keys.size(); ++i)
			out.kinds.emplace(byKind->keys[i], std::atoi(byKind->items[i].text.c_str()));
	}
	return out;
}

constexpr char NAME[] = "HudSelect";
constexpr float DOUBLE_TAP_MS = 1000.0f;  // hud_options.toml grouptapdecay default, PARITY:26-037
constexpr float BAR_REFRESH = 0.5f;       // PLACEHOLDER (RE UI-113)
constexpr float SETTLE = 0.5f;            // DESIGN: seconds a box or a Shift click explains a selection change
constexpr float GLIDE = 0.3f;             // DESIGN: seconds
constexpr float FIT = 2.2f;               // PLACEHOLDER: camera distance an elmo of group radius
constexpr float CLOSEST = 600.0f;         // PLACEHOLDER
constexpr float GIVE_UP = 60.0f;          // PLACEHOLDER: seconds (UI-SPEC 3.3)
constexpr float LOST_S = 4.0f;            // PLACEHOLDER: seconds a destroyed unit's groups wait for its replacement
constexpr float NOTE_GAP = 0.25f;         // DESIGN: seconds between two notes
constexpr int RIGHT = 3;                  // DESIGN: the mouse button
constexpr int GROUPS = 10;                // DESIGN

class HudSelect final: public HudKit::Panel {
public:
	HudSelect(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_select.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		HudKit::Entry entry{-50, {   // DESIGN: the widget's layer
			{"lua", "select", ""},
			{"step", "", "", {"hudPlacement.Dragging", "hudPlacement.Stamp"}},
			{"on", "selection", "selection"},
			{"action", "group_recall_0", "recall", {"=0", "=recall"}},
			{"action", "group_set_0", "set", {"=0"}},
			{"action", "group_add_0", "recall", {"=0", "=add"}},
			{"action", "group_factories_0", "recall", {"=0", "=factories"}},
			{"action", "group_recall_1", "recall", {"=1", "=recall"}},
			{"action", "group_set_1", "set", {"=1"}},
			{"action", "group_add_1", "recall", {"=1", "=add"}},
			{"action", "group_factories_1", "recall", {"=1", "=factories"}},
			{"action", "group_recall_2", "recall", {"=2", "=recall"}},
			{"action", "group_set_2", "set", {"=2"}},
			{"action", "group_add_2", "recall", {"=2", "=add"}},
			{"action", "group_factories_2", "recall", {"=2", "=factories"}},
			{"action", "group_recall_3", "recall", {"=3", "=recall"}},
			{"action", "group_set_3", "set", {"=3"}},
			{"action", "group_add_3", "recall", {"=3", "=add"}},
			{"action", "group_factories_3", "recall", {"=3", "=factories"}},
			{"action", "group_recall_4", "recall", {"=4", "=recall"}},
			{"action", "group_set_4", "set", {"=4"}},
			{"action", "group_add_4", "recall", {"=4", "=add"}},
			{"action", "group_factories_4", "recall", {"=4", "=factories"}},
			{"action", "group_recall_5", "recall", {"=5", "=recall"}},
			{"action", "group_set_5", "set", {"=5"}},
			{"action", "group_add_5", "recall", {"=5", "=add"}},
			{"action", "group_factories_5", "recall", {"=5", "=factories"}},
			{"action", "group_recall_6", "recall", {"=6", "=recall"}},
			{"action", "group_set_6", "set", {"=6"}},
			{"action", "group_add_6", "recall", {"=6", "=add"}},
			{"action", "group_factories_6", "recall", {"=6", "=factories"}},
			{"action", "group_recall_7", "recall", {"=7", "=recall"}},
			{"action", "group_set_7", "set", {"=7"}},
			{"action", "group_add_7", "recall", {"=7", "=add"}},
			{"action", "group_factories_7", "recall", {"=7", "=factories"}},
			{"action", "group_recall_8", "recall", {"=8", "=recall"}},
			{"action", "group_set_8", "set", {"=8"}},
			{"action", "group_add_8", "recall", {"=8", "=add"}},
			{"action", "group_factories_8", "recall", {"=8", "=factories"}},
			{"action", "group_recall_9", "recall", {"=9", "=recall"}},
			{"action", "group_set_9", "set", {"=9"}},
			{"action", "group_add_9", "recall", {"=9", "=add"}},
			{"action", "group_factories_9", "recall", {"=9", "=factories"}},
			{"action", "sameall", "sameall"},
			{"action", "prevsel", "previous"},
			{"action", "selcomm", "commander", {"=selcomm"}},
			{"action", "appendcomm", "commander", {"=appendcomm", "=yes"}},
			{"action", "selcomm_cg", "commander", {"=selcomm_cg", "nil", "nil", "=yes"}},     // OR13: a second press within a second also looks
			{"action", "appendcomm_cg", "commander", {"=appendcomm_cg", "=yes", "nil", "=yes"}},
			{"action", "gocomm", "commander", {"=gocomm", "nil", "=yes"}},
			{"callin", "MousePress", "refuse", {"hudPlacement.Dragging", "hudPlacement.Stamp"}},
			{"callin", "CommandNotify", "orders"},
			{"callin", "UnitDestroyed", "destroyed"},
			{"callin", "UnitTaken", "transferred"},
			{"callin", "UnitCreated", "created"},
			{"callin", "UnitFromFactory", "made"},
			{"callin", "DrawScreen", "groupnames"},
			{"api", "hudSelect.SameAll", "sameall"},
			{"api", "hudSelect.Recall", "recallquiet"},
			{"api", "hudSelect.SetGroup", "assign"},
			{"api", "hudSelect.AddToGroup", "add"},
			{"api", "hudSelect.GroupUnits", "members"},
			{"api", "hudSelect.GroupsOf", "groupsof"},
			{"api", "hudSelect.UnitDestroyed", "destroyed"},
			{"api", "hudSelect.UnitCreated", "created"},
			{"api", "hudSelect.Tick", "tick"},
			{"api", "hudSelect.NoteBox", "box"},
			{"api", "hudSelect.SetInspected", "inspect"},
			{"api", "hudSelect.ClearInspected", "inspect"},
			{"api", "hudSelect.NoteRefused", "note"},
			{"api", "hudSelect.JumpTo", "jump"},
			{"api", "hudSelect.BarClick", "bar"},
			{"api", "hudSelect.BarEntries", "entries"},
			{"api", "hudCommander.Action", "commander"},
		}};
		// the selection into a group (port leaf 17-053): "append" leaves the selection, "combine" then selects the whole group
		static const auto keys = [] {
			std::array<std::array<std::string, 3>, GROUPS> out;
			for (int n = 0; n < GROUPS; ++n)
				out[n] = {"group_append_" + std::to_string(n), "group_combine_" + std::to_string(n), "=" + std::to_string(n)};
			return out;
		}();
		for (const auto& k: keys) {
			entry.doors.push_back({"action", k[0].c_str(), "append", {k[2].c_str()}});
			entry.doors.push_back({"action", k[1].c_str(), "combine", {k[2].c_str()}});
		}
		return entry;
	}
	void Taken() override {
		ranks = ReadRanks();
		markup.reset();
		barSince = BAR_REFRESH;
		press.reset();
		gesture = {};
		U::HoldPress(false);
	}
	void Released() override {
		U::HoldPress(false);
		U::DragThresholds(0, 0);
		U::PickSquare(0);
		U::BoxPreview({});
	}
	void Update(float dt) override {
		const bool replay = M::Replay();
		const float scale = Scale();
		// OR11: the tolerance options size the pick square (ui-scan SEL-016); a box starts past a fixed 4 px (SEL-015)
		const float pick = S::PickHalf(ProfileNumber(replay ? "clicktol_replay" : "clicktol", replay ? S::PICK_REPLAY : S::PICK_REGULAR),
			scale, replay ? ProfileNumber("replay_select", 1.0f) : 1.0f);
		U::PickSquare(pick);
		// Reclaim is consumed by the armed command. It never enters Pointer.
		U::DragThresholds(S::BOX_LATCH, S::DragThreshold(ProfileNumber("clicktol_reclaim", S::PICK_REGULAR), scale));
		Pointer(NoBand());
		AutoSelect();
		Tick();
		SlideBar(dt);
		barSince += dt;
		if (barSince > BAR_REFRESH) {
			barSince = 0.0f;   // DESIGN: restart the bar refresh interval
			RefreshBar();
		}
	}
	int Event(const std::string& name) override {
		const int a = static_cast<int>(ArgNumber(0, -1));
		if (name == "selection") SelectionChanged();
		else if (name == "groupnames") GroupNames();
		else if (name == "recall") {
			const auto mode = ArgString(1);
			const bool quiet = ArgBool(2);
			Recall(a, mode, quiet);
			if (mode == "recall" && !quiet && !Members(a).empty()) Cue("group_recall");   // DESIGN: argument place
			RefreshBar();
		} else if (name == "set") {
			const bool silent = ArgBool(1);
			const auto units = silent ? Listed(2) : M::Selection();   // DESIGN: argument place
			groups.Assign(a, units, Steal());
			if (!silent && !units.empty()) Cue("group_assign");
			RefreshBar();
		} else if (name == "recallquiet") {
			Recall(a, ArgString(1), true);
			RefreshBar();
		} else if (name == "append" || name == "combine") {
			groups.Add(a, M::Selection(), Steal());
			if (name == "combine") Recall(a, name);
			RefreshBar();
		} else if (name == "assign") groups.Assign(a, Listed(1), Steal());
		else if (name == "add") groups.Add(a, Listed(1), Steal());
		else if (name == "bar") {
			const auto keys = U::Keys();
			Bar(a, static_cast<int>(ArgNumber(1)), {keys.shift, keys.ctrl});
			RefreshBar();
		} else if (name == "refresh") RefreshBar();
		else if (name == "sameall") SameAll();
		else if (name == "previous") {
			recallTaps.Clear();
			if (previous) U::Select(L, *previous);
		} else if (name == "commander") Commander(ArgString(0), ArgBool(1), ArgBool(2), ArgBool(3));   // DESIGN: argument place
		else if (name == "destroyed") {
			if (previous) std::erase(*previous, a);
			const bool selected = U::Selected(a);
			const auto* def = U::Of(L, a);
			if (const auto was = groups.Forget(a); selected || !was.empty()) lost[a] = {was, 0, selected, def != nullptr && def->factory};
		} else if (name == "transferred") {
			// UnitTaken fires before the team field changes.
			enum { UNIT, DEF, OLD_TEAM, NEW_TEAM };
			groups.Transferred(a, U::Commands(static_cast<int>(ArgNumber(NEW_TEAM))), previous);
		} else if (name == "created") fresh.push_back(a);
		else if (name == "fromfactory") {
			const bool own = ArgNil(1) || U::Commands(static_cast<int>(ArgNumber(1)));
			groups.Produced(a, static_cast<int>(ArgNumber(2)), own, ProfileIs("facgroup", true));   // DESIGN: argument place
		} else if (name == "made") {               // the call-in: the unit, its kind and team, the factory
			enum Place { UNIT, KIND, TEAM, FACTORY };  // DESIGN: argument places
			const bool own = U::Commands(static_cast<int>(ArgNumber(TEAM)));   // also from a factory of an army out of view
			groups.Produced(a, static_cast<int>(ArgNumber(FACTORY)), own, ProfileIs("facgroup", true));
		} else if (name == "refuse") {             // a right press with enemies alone selected is no order
			const bool refused = static_cast<int>(ArgNumber(4)) == RIGHT && EnemyOnly() && !NoBand();   // DESIGN: argument place
			if (refused) Note();
			lua_pushboolean(L, refused);
			return 1;
		} else if (name == "orders") {             // an order given with enemies alone selected
			const bool refused = EnemyOnly();
			if (refused) Note();
			lua_pushboolean(L, refused);
			return 1;
		} else if (name == "note") Note();
		else if (name == "tick") Tick();
		else if (name == "box") box = Boxed{HudKit::Now(), ArgBool(0)};
		else if (name == "inspect") Inspect(Listed(0));
		else if (name == "jump") JumpTo(Listed(0), "movezoom");
		else if (name == "members") return Push(Members(a));
		else if (name == "groupsof") return Push(groups.Of(a));
		else if (name == "entries") {
			RefreshBar();
			std::vector<int> flat;
			for (const auto& e: entries) {
				flat.push_back(e.group);
				flat.push_back(e.def);
			}
			return Push(flat);
		} else if (name == "dump") {
			lua_pushboolean(L, autoDone);
			lua_newtable(L);
			for (const auto& [n, set]: groups.All()) {
				Push(Units(set.begin(), set.end()));
				lua_rawseti(L, -2, n);    // DESIGN: the table under the list
			}
			return 2;                     // DESIGN: results
		} else if (name == "load") {
			autoDone = ArgBool(0);
			groups.Clear();
			barSince = BAR_REFRESH + 1.0f;
		} else if (name == "loadgroup") groups.Add(a, Listed(1), false);
		return 0;
	}

private:
	// a press that is no selection: over a panel, or with an order or a structure armed (its drag is the order's); arguments:
	// a placement drag, an armed template
	bool NoBand() const { return ArgBool(0) || ArgBool(1) || U::ActiveId().value_or(0) != 0 || HudKit::OverHud(); }
	bool EnemyOnly() {
		Seen();
		return M::Selection().empty() && !inspected.empty();
	}
	void Note() {                         // the one short note, at most 4 a second
		const float now = HudKit::Now();
		if (noted && now - *noted < NOTE_GAP) return;
		noted = now;
		Call("Spring.Echo", {std::string("[HUD] An enemy or allied unit is selected: it takes no orders.")});
	}

	struct Boxed { float at = 0.0f; bool shift = false; };
	struct Press { float x = 0, y = 0; Units before; bool latched = false; };
	struct Lost { Units groups; int age = 0; bool selected = false, factory = false; };
	struct Entry { int group = 0, def = 0; };

	Units Listed(int from) const {
		Units out;
		for (int i = from; !ArgNil(i); ++i) out.push_back(static_cast<int>(ArgNumber(i)));
		return out;
	}
	int Push(const Units& list) const {
		lua_createtable(L, static_cast<int>(list.size()), 0);
		int i = 0;
		for (const int u: list) {
			lua_pushnumber(L, u);
			lua_rawseti(L, -2, ++i);      // DESIGN: the table under the value
		}
		return 1;
	}
	void Cue(const char* name) { Call("WG.sound.UI", {std::string(name)}); }
	float Glide(float t) const {
		const auto v = Profile("reducemotion");
		const auto* b = std::get_if<bool>(&v);
		return (b != nullptr ? *b : !std::holds_alternative<std::monostate>(v)) ? 0.0f : t;
	}
	bool Steal() const { return ProfileIs("groupsteal", true); }
	// 18-142, 19-058: the two label positions share KT1's multi-group membership.
	void GroupNames() {
		if (hidden || ProfileIs("bars", false) || HudZoom::OverlaysHidden(ProfileNumber("overlayzoom", 0.0f))) return;
		const bool below = !ProfileIs("groupnames", false), above = ProfileIs("setnames", true);
		if ((!below && !above) || groups.All().empty()) return;
		const bool players = !ProfileIs("playernames", false), given = ProfileIs("unitnames", true);
		const bool attached = !ProfileIs("lifebars_attached", false);
		const float scale = Scale(), size = ProfileNumber("unitnamesize", S::Labels::NAME);
		{
		const HudDraw::Texts together;
		for (const auto& [u, text]: groups.LabelsByUnit(GROUPS)) {
			if (U::TeamOf(u) != M::MyTeam() || !U::LabelVisible(L, u, attached)) continue;
			const bool under = below && !U::AsIcon(u);
			if (!under && !above) continue;
			const auto unit = M::Unit(L, u);
			if (!unit.valid) continue;
			const auto at = HudScene::OnScreen({unit.x, unit.y, unit.z});
			if (!(at.z < 1.0f)) continue;
			if (under) {
				const float offset = S::Labels::Below(given && !U::GivenName(u).empty() ? size : 0.0f);
				HudDraw::Text(text, at.x, at.y - offset * scale, S::Labels::GROUP * scale, {0.15f, 0.75f, 0.2f, 1.0f}, HudDraw::Align::Middle);   // DESIGN: default green
			}
			if (above) {
				const auto* d = players ? U::Of(L, u) : nullptr;
				float offset = S::Labels::Above(size, d != nullptr && d->CommandUnit()) * scale;
				if (const auto top = ScreenTexts::nameTops.find(u); top != ScreenTexts::nameTops.end()) offset = std::max(offset, top->second + size * scale * 0.5f + 1.0f);   // DESIGN: a pixel clear
				HudDraw::Text(text, at.x, at.y + offset, size * scale, {1.0f, 1.0f, 1.0f, 1.0f}, HudDraw::Align::Middle);   // DESIGN: white
			}
		}
		}
		HudDraw::End();
	}
	Units Members(int g) { return groups.Members(g, [](int u) { return U::Valid(u) && U::Commands(U::TeamOf(u)); },
		[](int u) { return U::CanSelectTeam(U::TeamOf(u)); }); }

	// what the player sees as selected: my units, then the inspected ones
	Units Seen() {
		auto out = M::Selection();
		std::erase_if(inspected, [](int u) { return !U::Valid(u); });
		out.insert(out.end(), inspected.begin(), inspected.end());
		return out;
	}
	void Inspect(Units list) {
		if (list == inspected) return;
		inspected = std::move(list);
		std::vector<HudKit::Value> args;
		for (const int u: inspected) args.emplace_back(static_cast<float>(u));
		Call("WG.hudSelect.Mirror", args);
	}
	Units Boxable(const Units& list, bool shift = false) const {
		return S::Boxable(list, shift, [this, shift](int u) -> std::optional<int> {
			if (!U::CanSelectTeam(U::TeamOf(u)) || !U::Selectable(u) || U::Transporter(u)) return {};
			const auto* d = U::Of(L, u);
			if (d == nullptr) return {};
			// PARITY:faf-re SelectionDragger.cpp:381-383: an upgrading structure is taken; the original skips only the
			// unfinished new half, and we have one unit during an upgrade
			if (shift) return 0;
			return ranks.Rank(*d, M::Unit(L, u).build);
		});
	}
	Units OfKind(const U::Def* def, int team) const {
		Units out;
		if (def != nullptr) for (const int u: U::OfTeam(team)) if (U::Of(L, u) == def
		    && S::KindAcrossMap({true, U::Selectable(u), U::Transporter(u).has_value(), M::Unit(L, u).build})) out.push_back(u);
		return out;
	}

	// PARITY:gamemain.lua DeselectSelens (OR6b): every selection change, a box too, drops the scouts that hide from a mixed selection
	void DropLow() {
		const auto own = M::Selection();
		const auto keep = S::NonBox(own, [this](int u) {
			const auto* d = U::Of(L, u);
			return d != nullptr && d->Param("low_priority") == "1" && U::Rule(u, "spc_toggle_cloak").value_or(0.0f) > 0.0f;
		});
		if (keep.size() != own.size()) U::Select(L, keep);
	}
	void SelectionChanged() {
		const bool boxed = box && HudKit::Now() - box->at < SETTLE && !box->shift;
		box.reset();
		// A band that left the selection unchanged produces no callback. Never exempt a later hotkey selection.
		if (const auto applied = std::exchange(bandApplied, std::nullopt); applied && *applied == M::Selection()) return;
		const auto seen = Seen();
		if (boxed) {                      // a box the engine applied: SEL-001
			const auto out = Boxable(seen);
			if (out.size() != seen.size()) U::Select(L, out);
			DropLow();
			return;
		}
		DropLow();
		if (!M::Selection().empty() && !inspected.empty() && !(shiftInspect && HudKit::Now() - *shiftInspect < SETTLE)) Inspect({});
	}

	void Pointer(bool noBand) {
		const auto m = U::Mouse();
		using Phase = S::BandGesture::Phase;
		const auto phase = gesture.Sample(m.left, m.leftOrder, noBand);
		if (phase == Phase::Idle) return;
		if (phase == Phase::Begin) {
			press = Press{m.pressX, m.pressY, M::Selection()};
			U::HoldPress(true);            // the host tells no change from the release until it is answered below
			bandApplied.reset();
			return;
		}
		if (phase == Phase::Holding) {   // PARITY: faf-re ui/SelectionDragger.cpp:508-531: the box's units are bracketed while it is dragged
			if (press && !press->latched) press->latched = S::BoxLatched(m.x - press->x, m.y - press->y);
			if (press && press->latched && U::ActiveId().value_or(0) == 0) U::BoxPreview(Boxable(U::InRectangle(L, press->x, press->y, m.x, m.y), U::Keys().shift));
			return;
		}
		U::HoldPress(false);
		U::BoxPreview({});
		const auto p = std::exchange(press, std::nullopt);
		if (!p || phase == Phase::Cancelled) return;
		const auto keys = U::Keys();   // 17-163: modifiers at release apply to the selection at press.
		const bool armed = U::ActiveId().value_or(0) != 0;
		if (p->latched || S::BoxLatched(m.x - p->x, m.y - p->y)) {   // once a box, a box, as the original's latch
			lastClick.reset();
			const auto band = Boxable(U::InRectangle(L, p->x, p->y, m.x, m.y), keys.shift);
			if (!keys.shift) Inspect({});
			U::Select(L, S::Band(band, p->before, keys.shift));
			DropLow();
			bandApplied = M::Selection();
			return;
		}
		const auto u = U::UnitNear(L, static_cast<int>(p->x), static_cast<int>(p->y));   // OR11: the pick square
		if (u && !U::Selectable(*u)) {
			lastClick.reset();
			// PARITY:faf-re CWldSession.cpp:10707: a plain click on a unit of one's own that cannot be selected empties the selection
			if (!armed && !keys.shift && !keys.ctrl) {
				Inspect({});
				U::Select(L, {});
			}
			return;
		}
		if (u && !armed && !U::CanSelectTeam(U::TeamOf(*u))) {
			lastClick.reset();
			// PARITY: faf-re sim/CWldSession.cpp:10674-10679,10705-10710 (OR12): a plain click on another army's unit empties the
			// selection; Shift or Ctrl keep it. Inspecting the clicked unit is an extra, on only with the option (ui-scan SEL-005, UI25)
			if (ProfileIs("inspectclick", true) && !keys.ctrl) {
				Seen();
				Inspect(keys.shift ? S::Toggled(inspected, *u) : Units{*u});
				if (keys.shift) shiftInspect = HudKit::Now();
			} else if (!keys.shift) Inspect({});
			if (!S::KeepOnForeignClick(keys.shift, keys.ctrl)) U::Select(L, {});
		} else if (u && !armed) {
			if (!keys.shift) Inspect({});
			const float now = HudKit::Now();
			const bool twice = lastClick && lastClick->first == *u && now - lastClick->second <= Platform::DoubleClickSeconds();
			if (twice) lastClick.reset();
			else lastClick = {*u, now};
			const auto all = keys.ctrl ? OfKind(U::Of(L, *u), U::TeamOf(*u)) : Units{};
			const auto shown = twice && !keys.ctrl ? U::SameInView(L, U::TeamOf(*u), *u) : Units{};
			U::Select(L, S::Click(p->before, *u, {keys.shift, keys.ctrl}, twice, [this](int v) { return U::Of(L, v); }, all, shown));
		}
		if (!u) {
			lastClick.reset();
			if (!keys.shift && !armed) Inspect({});
		}
	}

	void SameAll() {                      // OR16: Ctrl+Z from the selection, walls left out (ui-scan SEL-026)
		const auto kindOf = [this](int u) { return U::Of(L, u); };
		const auto wall = [this](int u) { const auto* d = U::Of(L, u); return d != nullptr && Core::HudKit::ClassOf(*d).kind == "Wall"; };
		U::Select(L, S::Expanded(M::Selection(), U::OfTeam(M::MyTeam()), kindOf, wall));
	}

	void Recall(int g, std::string_view mode, bool quiet = false) {
		const auto units = Members(g);
		if (units.empty()) return;        // INT-11: Members cleared an emptied group; one of an army out of view stays
		// PARITY:selection.lua:344-364 (OR6b): Shift with nothing selected does nothing; else it ends a pair of presses, as the
		// call there names no group
		if (mode == "add") {
			if (M::Selection().empty()) return;
			recallTaps.Clear();
		}
		const auto pick = S::RecallUnits(units, mode, [this](int u) { return U::Of(L, u); });
		if (mode != "factories" && mode != "add") {
			if (recallTaps.Tap(g, HudKit::Now(), ProfileNumber("grouptapdecay", DOUBLE_TAP_MS)))
				JumpTo(pick, ProfileString("grouptap"));
		}
		if (S::KeepsPrevious(mode)) previous = M::Selection();
		U::Select(L, pick, mode == "add");
		if (quiet) Call("WG.soundNative.QuietSelection");
	}
	void JumpTo(const Units& units, std::string mode) {
		if (mode.empty()) mode = "movezoom";
		if (mode == "none") return;
		float x0 = 0, x1 = 0, z0 = 0, z1 = 0;
		bool found = false;
		for (const int id: units) {
			const auto f = M::Unit(L, id);
			if (!f.valid) continue;
			if (!found) {
				x0 = x1 = f.x;
				z0 = z1 = f.z;
				found = true;
			}
			x0 = std::min(x0, f.x);
			x1 = std::max(x1, f.x);
			z0 = std::min(z0, f.z);
			z1 = std::max(z1, f.z);
		}
		if (!found) return;
		const float x = (x0 + x1) * 0.5f, z = (z0 + z1) * 0.5f;
		const auto camera = M::CameraState();
		auto state = std::make_shared<HudKit::Table>();
		state->fields = {{"px", x}, {"py", U::Height(x, z)}, {"pz", z}, {"ry", 0.0f}, {"track", 0.0f}};
		if (mode != "move") {
			if (camera.name == "kardashev") {
				// C-9: the camera owns the map-unit margin and width limits.
				state->fields["frameX0"] = x0;
				state->fields["frameZ0"] = z0;
				state->fields["frameX1"] = x1;
				state->fields["frameZ1"] = z1;
				if (mode == "zoomout") state->fields["frameOutOnly"] = 1.0f;
			} else {
				const float fit = std::max(CLOSEST, std::hypot(x1 - x, z1 - z) * FIT);
				for (const char* key: {"dist", "height"}) {
					const auto it = camera.state.find(key);
					if (it != camera.state.end()) state->fields[key] = mode == "zoomout" ? std::max(it->second, fit) : fit;
				}
			}
		}
		Call("Spring.SetCameraState", {state, Glide(GLIDE)});
		auto jump = std::make_shared<HudKit::Table>();
		jump->fields = {{"x", x}, {"z", z}, {"mode", mode}};
		const auto after = M::CameraState();
		if (const auto it = after.state.find("dist"); it != after.state.end()) jump->fields["dist"] = it->second;
		Call("WG.hudSelect.NoteJump", {jump});
	}

	// UI-GAP-016 v1; a carried commander stands in as its transport (R5)
	// OR13: only the _cg actions, unbound as in the original, look on a second press; selcomm and appendcomm only select
	void Commander(const std::string& id, bool append, bool look, bool twice) {
		Units list;
		for (const int u: U::OfTeam(M::MyTeam())) if (const auto* d = U::Of(L, u); d != nullptr && d->CommandUnit()) list.push_back(U::Transporter(u).value_or(u));
		std::sort(list.begin(), list.end());
		if (list.empty()) {
			Call("Spring.Echo", {std::string("[HUD] no commander alive")});   // R7
			return;
		}
		const float now = HudKit::Now();
		const auto last = lastPress.find(id);
		const bool again = last != lastPress.end() && S::CommanderLooks(twice, now - last->second);
		lastPress[id] = now;
		U::Select(L, list, append);
		if (look || again) if (const auto f = M::Unit(L, list.front()); f.valid) Call("Spring.SetCameraTarget", {f.x, f.y, f.z, Glide(GLIDE)});
	}

	void Bar(int g, int button, S::Mods mods) {
		const auto action = S::BarAction(button, mods);
		if (action == "append") groups.Add(g, M::Selection(), Steal());
		else Recall(g, action);
	}
	void RefreshBar() {
		entries.clear();
		const bool deck = Bulkhead();
		std::string rml;
		for (int n = 1; n <= GROUPS; ++n) {
			const int g = n % GROUPS;
			S::GroupMix mix;
			const U::Def* best = nullptr;
			float score = 0.0f;
			for (const int u: Members(g)) {
				const auto* d = U::Of(L, u);
				if (d == nullptr) continue;
				if (deck) mix.Add(d->id);
				if (best != nullptr && S::FaceScore(*d) <= score) continue;
				best = d;
				score = S::FaceScore(*d);
			}
			if (best == nullptr) continue;
			entries.push_back({g, best->id});
			if (deck) {
				const auto tip = mix.Tip([](int def) {
					const auto* d = U::Find(def);
					return HudData::UnitName(d->name, d->title);
				});
				rml += "<div class=\"gbtn\" id=\"gb-" + std::to_string(entries.size()) + "\" tip=\"Group " + std::to_string(g)
					+ "\" tipdesc=\"" + Core::HudKit::Esc(tip) + "\"><span class=\"gnum\">" + std::to_string(g)
					+ "</span><span class=\"gcount" + (mix.Wide() ? " wide" : "") + "\">" + std::to_string(mix.count) + "</span></div>";
			}
		}
		Show("groups", !entries.empty());
		if (!deck) {
			HudKit::Class("groups", "folded", fold.Gone());   // UI24: the collapse arrow
			rml = "<div class=\"gfold\" id=\"gb-fold\" tip=\"Hide or show the control groups\">" + std::string(fold.Arrow(false)) + "</div>";
		}
		for (size_t i = 0; !deck && !fold.Gone() && i < entries.size(); ++i) {
			rml += "<div class=\"gbtn\" id=\"gb-" + std::to_string(i + 1) + "\" tip=\"" + Core::HudKit::Esc(HudData::UnitName(U::Find(entries[i].def)->name, U::Find(entries[i].def)->title)) + "\"><span class=\"gnum\">"
				+ std::to_string(entries[i].group) + "</span>" + Face(entries[i].def) + "</div>";
		}
		if (rml == markup) return;
		markup = rml;
		if (auto* e = HudKit::El("groups")) {
			if (!deck) FitRail(*e);
			e->SetInnerRML(rml);
		}
		if (!deck) HudKit::Slide("groups", "gb-fold", fold.Px(false));   // UI24: new tiles stand where the slide is
		// HudKit queues the callback. A refresh may reorder tiles and keys may be released before it runs.
		if (!deck) On("gb-fold", "mousedown", [this](const Rml::Dictionary&) {
			Call("WG.sound.UI", {std::string(fold.Toggle())});
			fold.Step(0.0f, Animate());
			markup.reset();
			RefreshBar();
		});
		for (size_t i = 0; (deck || !fold.Gone()) && i < entries.size(); ++i) On("gb-" + std::to_string(i + 1), "mousedown", [this, group = entries[i].group](const Rml::Dictionary& d) {
			if (const auto* hud = HudKit::El("hud"); Bulkhead() && hud && hud->IsClassSet("edit")) return;
			Bar(group, Rml::Get(d, "button", 0), {Rml::Get(d, "shift_key", 0) != 0, Rml::Get(d, "ctrl_key", 0) != 0});
			RefreshBar();
		});
	}

	bool Animate() const { return !ProfileIs("uianim", false); }
	void FitRail(Rml::Element& bar) const {
		if (entries.empty()) return;
		constexpr float CARD = 316.0f;   // DESIGN: the Glass unit card ends 170dp from the bottom and is 146dp high
		const float dp = HudKit::DpRatio();
		float edge = HudKit::ViewSize().height - CARD * dp;
		const auto reserve = [&](Rml::Element* tile) {
			if (tile && tile->IsVisible(true) && tile->GetOffsetHeight() > 0.0f && tile->GetAbsoluteTop() > 0.0f)
				edge = std::min(edge, static_cast<float>(tile->GetAbsoluteTop()));
		};
		reserve(HudKit::El("info"));
		if (const auto* hud = HudKit::El("hud"); hud && hud->IsClassSet("orders-expanded")) {
			if (auto* grid = HudKit::El("orders-grid"))
				for (int i = 0; i < grid->GetNumChildren(); ++i) reserve(grid->GetChild(i));
		}
		std::optional<S::GlassBox> map;
		if (auto* m = HudKit::El("minimap"); m && m->IsVisible(true) && m->GetOffsetWidth() > 0.0f) {
			const float x = m->GetAbsoluteLeft(), y = m->GetAbsoluteTop();
			map = S::GlassBox{x / dp, y / dp, (x + m->GetOffsetWidth()) / dp, (y + m->GetOffsetHeight()) / dp};
		}
		const auto rail = S::PlaceGlassGroups(fold.Gone() ? 0 : entries.size(), edge / dp, map);
		// beside the open map; the sheet has the place without it
		const auto stand = [&](const char* side, float at, float home) {
			if (at != home) HudKit::Style(bar, side, HudKit::Number(at, "%.1f") + "dp");
			else if (bar.GetLocalProperty(side) != nullptr) bar.RemoveProperty(side);
		};
		stand("left", rail.left, 0.0f);
		stand("top", rail.top, S::GLASS_TOP);
		if (fold.Gone()) return;
		bar.SetClass("paired", rail.columns == S::GLASS_PAIRED);
		bar.SetClass("packed", rail.columns == S::GLASS_PACKED);
	}
	void SlideBar(float dt) {             // UI24: the groups slide to the left edge and back
		if (Bulkhead()) return;
		if (auto* bar = HudKit::El("groups")) {
			FitRail(*bar);
			fold.Measure(bar->GetOffsetWidth());
		}
		if (!fold.Step(dt, Animate())) return;
		HudKit::Slide("groups", "gb-fold", fold.Px(false));
		if (fold.Moving()) return;
		markup.reset();
		RefreshBar();
	}

	static std::string Face(int def) {    // a group tile: the lexicon's icon, the engine's image, the name
		constexpr int ICON = 32, SMALL_ICON = 28;   // DESIGN: dp, and in the Bulkhead look's 41 x 38 tile
		const auto lex = HudIcons::Lexicon(def, Bulkhead() ? SMALL_ICON : ICON);
		if (!lex.empty()) return "<div class=\"gicon\">" + lex + "</div>";
		const auto image = HudIcons::Image(def, "class=\"gicon\"");
		return image.empty() ? Core::HudKit::Esc(U::Find(def)->title) : image;
	}

	// UI-111: an upgraded structure's replacement takes over its place in the selection and its groups, when it was selected
	// (PARITY:faf-re UserUnit.cpp:1979-1993, OR9c)
	void Tick() {
		for (const int u: fresh) {
			const auto from = U::Rule(u, "upgraded_from");
			const auto found = from ? lost.find(static_cast<int>(*from)) : lost.end();
			if (found == lost.end()) continue;
			groups.Upgraded(u, found->second.groups, found->second.selected, found->second.factory);
			if (found->second.selected) U::Select(L, {u}, true);
			lost.erase(found);
		}
		fresh.clear();
		std::erase_if(lost, [most = Core::Rate::Steps(LOST_S)](auto& item) { return ++item.second.age > most; });
	}

	void AutoSelect() {                   // UI-SPEC 3.3, UIA-007: the camera at the start, the selection after the command unit's arrival
		const int frame = M::Frame();
		if (autoDone || frame < 1) return;
		if (static_cast<float>(frame) > GIVE_UP * M::FramesPerSecond()) {
			autoDone = true;
			return;
		}
		if (hidden || M::Spectating()) return;
		for (const int u: U::OfTeam(M::MyTeam())) {
			const auto* d = U::Of(L, u);
			if (d == nullptr || !d->CommandUnit()) continue;
			const auto f = M::Unit(L, u);
			const bool early = U::Rule(u, "cmd_early").value_or(0.0f) != 0.0f;   // the long arrival: the ship is seen from the start
			if (f.valid && ((early && !cameraDone) || S::StartCameraDue(frame, M::FramesPerSecond(), cameraDone))) {
				cameraDone = true;
				Call("Spring.SetCameraTarget", {f.x, f.y, f.z, Glide(S::START_CAMERA_GLIDE)});
			}
			if ((U::Rule(u, "cmd_arriving").value_or(0.0f) != 0.0f && !early) || !cameraDone) return;
			U::Select(L, {u});
			if (M::Selection().empty()) return;
			autoDone = true;
			Call("WG.hudSelect.NoteAuto", {static_cast<float>(u), static_cast<float>(frame)});
			return;
		}
	}

	S::Groups groups;
	S::BandRanks ranks;
	Units inspected, fresh;               // inspected: clicked units that are not mine, in click order
	std::optional<Units> previous;
	std::map<int, Lost> lost;
	std::vector<Entry> entries;
	std::map<std::string, float> lastPress;
	std::optional<std::string> markup;
	Core::HudPanels::Fold fold;           // UI24
	std::optional<Press> press;
	std::optional<Boxed> box;
	std::optional<Units> bandApplied;
	std::optional<std::pair<int, float>> lastClick;
	S::RecallTaps recallTaps;
	std::optional<float> shiftInspect, noted;
	float barSince = 0.0f;
	S::BandGesture gesture;
	bool autoDone = false, cameraDone = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudSelect, 8005, HudSelect)

} // namespace KT1
