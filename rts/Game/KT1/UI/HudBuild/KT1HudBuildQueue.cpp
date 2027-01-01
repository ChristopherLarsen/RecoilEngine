/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U07: the build panel's queue strip, its drag and its controls.

#include "Game/KT1/Core/Registry/Switch.h"
#include "Game/KT1/Host/HudData.h"
#include "KT1HudBuild.h"

#include "Game/KT1/Host/HudIcons.h"
#include "Game/KT1/Core/Common/EcoScale.h"

#include <cmath>

namespace KT1 {

namespace B = Core::HudBuild;
namespace M = HudMatch;
namespace U = HudUnits;
using Core::HudKit::Esc;
using Core::HudKit::Fmt;
using HudKit::Class;

namespace {
constexpr float STALL_HOLD = 1.0f;        // REQ UI-GAP-008 v2 R5 (proposed): seconds
constexpr float EMPTY = 0.5f, MARGIN = 0.01f;   // REQ UI-GAP-008 v2 R3, R6: an empty store, a pull above the expense, in the original's amounts
constexpr int UPGRADE_ORDER = 39300;      // eco_upgrade.lua CMD_UPGRADE: DESIGN (order id)
constexpr int ICON = 36;                  // DESIGN: the strip's icon and picture size, dp
constexpr int ASSIST_ORDERS = 3;          // DESIGN: a guard's own assist step stands in front of it

std::string CellId(int i) { return "bq-" + std::to_string(i); }
int MouseButton(const Rml::Dictionary& parameters) { return Rml::Get<int>(parameters, "button", 0); }
} // namespace

std::vector<HudBuild::Run> HudBuild::Runs(int factory) const {
	std::vector<Run> out;
	for (const auto& o: U::FactoryOrders(L, factory)) B::AppendBuild(out, o.id, o.tag);
	return out;
}
std::vector<B::Run> HudBuild::Counts(const std::vector<Run>& runs) {
	std::vector<B::Run> out;
	for (const auto& r: runs) out.push_back({r.def, static_cast<int>(r.tags.size())});
	return out;
}

// UI-GAP-008 v2: working on the same job now, or a guard or a repair of it among the first orders
int HudBuild::Assisting(int factory) const {
	const auto job = U::Building(L, factory);
	int n = 0;
	for (const int u: U::OfTeam(M::MyTeam())) {
		if (u == factory) continue;
		bool hit = job && U::Building(L, u) == job;
		for (const auto& c: U::Orders(L, u, ASSIST_ORDERS)) {
			if (c.params.empty()) continue;
			hit = hit || (c.id == U::CMD_GUARD_ID && c.params[0] == static_cast<float>(factory))
				|| (c.id == U::CMD_REPAIR_ID && job && c.params[0] == static_cast<float>(*job));
		}
		n += hit;
	}
	return n;
}

std::vector<std::string> HudBuild::Stalled(int factory) {
	std::vector<std::string> out;
	const bool working = U::Building(L, factory).has_value() && !Paused(factory);
	for (const bool metal: {true, false}) {
		const auto f = U::Spending(L, M::MyTeam(), metal);
		const int key = metal ? 0 : 1;
		const float scale = metal ? Core::Eco().mass : Core::Eco().energy;
		if (!working || !f || f->current > EMPTY * scale || f->pull <= f->expense + MARGIN * scale) {
			stallSince.erase(key);                // clears at once
			continue;
		}
		const float since = stallSince.try_emplace(key, HudKit::Now()).first->second;
		if (HudKit::Now() - since >= STALL_HOLD) out.push_back(metal ? "Material" : "Power");
	}
	return out;
}

// the factory's upgrade target is a tech 3 support factory, which the queue may not cancel
bool HudBuild::UpgradeLocked(int factory) const {
	const auto* def = U::Of(L, factory);
	return def != nullptr && B::UpgradeLocked(U::Named(def->Param("eco_upgrade_to")));
}
// the factory's own upgrade as a queue entry, with its progress while it runs; a click removes it
std::string HudBuild::UpgradeCell(int factory, int state) const {
	const float p = state == 2 ? M::Float(U::Param(L, factory, "eco_upgrade_progress"), 0.0f) : 0.0f;   // DESIGN: eco_upgrade's running state
	const int percent = static_cast<int>(std::floor(100.0f * p));   // DESIGN: percent
	const char* tip = UpgradeLocked(factory) ? "Factory upgrade" : "Factory upgrade \xC2\xB7 click: remove";
	return Fmt("<div class=\"bcell qcmd upg\" id=\"bq-u\" tip=\"%s\"><div class=\"blabel\">Upgrade %d%%</div>"
		"<div class=\"progress\"><div class=\"progress-fill\" style=\"width: %d%%;\"></div></div></div>", tip, percent, percent);
}

std::string HudBuild::FactoryQueue(int f) {
	std::string rml;
	const int need = static_cast<int>(M::Float(U::Param(L, f, "bld_needs_tier"), 0.0f));   // ECO-013 R4
	if (need > 0) rml += Fmt("<div class=\"qnote why\">Needs a tier %d factory</div>", need);
	const auto runs = Runs(f);
	const int state = static_cast<int>(M::Float(U::Param(L, f, "eco_upgrade_state"), 0.0f));
	std::optional<int> ahead;                     // builds before the upgrade
	if (state == 1) ahead = static_cast<int>(M::Float(U::Param(L, f, "eco_upgrade_ahead"), 0.0f));
	else if (state == 2) ahead = 0;               // DESIGN: eco_upgrade's running state
	for (int i = 1; i <= static_cast<int>(runs.size()); ++i) {
		const auto& run = runs[i - 1];
		const int n = static_cast<int>(run.tags.size());
		if (ahead && *ahead <= 0) {
			rml += UpgradeCell(f, state);
			ahead.reset();
		}
		std::string marks;
		if (i == 1) {
			marks = "<div class=\"progress\"><div class=\"progress-fill\" id=\"bq-prog\"></div></div>";
			if (const int helpers = Assisting(f); helpers > 0) marks += Fmt("<span class=\"qassist\">+%d</span>", helpers);
			std::string starved;
			for (const auto& r: Stalled(f)) starved += (starved.empty() ? "" : " ") + r;
			if (!starved.empty()) marks += "<span class=\"qstall\">&#9632; " + starved + "</span>";
		}
		const auto* def = U::Find(run.def);
		std::string body = Esc(def == nullptr ? std::string() : HudData::UnitName(def->name, def->title));
		if (const auto picture = Image(def, ICON, true); !picture.empty()) body = Corner(def, ICON) + picture;
		rml += std::string("<div class=\"bcell") + B::CountClass(n) + "\" id=\"" + CellId(i) + "\">" + (n > 1 ? Fmt("<span class=\"count\">%d</span>", n) : std::string()) + body + marks + "</div>";
		if (ahead) *ahead -= n;
		queue.push_back(QueueCell::Production(f, i, run));
	}
	if (ahead) rml += UpgradeCell(f, state);
	return rml;
}

// CMD-007, UI-226: commanders and deputies with their own upgrade sets.
std::optional<int> HudBuild::CommandQueueUnit() const {
	const auto sel = M::Selection();
	if (sel.size() != 1) return std::nullopt;
	if (SetOf(sel.front()).all.empty()) return std::nullopt;
	for (const auto& o: U::Orders(L, sel.front())) if (B::SlotInstall(o.id)) return sel.front();
	return std::nullopt;
}
std::string HudBuild::CommandQueue() {
	const auto unit = CommandQueueUnit();
	if (!unit) return {};
	std::string rml;
	auto orders = U::Orders(L, *unit);
	// UI-226: slot removal is part of a replacement, not a separate editable job.
	std::erase_if(orders, [](const auto& order) { return B::SlotRemoval(order.id); });
	const auto buttons = U::Buttons(*unit);
	for (int i = 1; i <= static_cast<int>(orders.size()); ++i) {
		const auto& o = orders[i - 1];
		const bool upgrade = B::SlotInstall(o.id);
		std::string name = upgrade ? std::to_string(o.id) : "order";
		if (upgrade) {
			for (const auto& b: buttons) if (b.id == o.id) name = b.name;
		} else if (const auto known = U::CommandName(o.id); !known.empty()) name = known;
		rml += std::string("<div class=\"bcell qcmd") + (upgrade ? " upg" : "") + "\" id=\"" + CellId(i) + "\" tip=\""
			+ Esc(upgrade ? name + " \xC2\xB7 click: remove" : name) + "\"><div class=\"blabel\">" + Esc(upgrade ? name : std::string()) + "</div></div>";
		queue.push_back({*unit, 0, 0, upgrade ? static_cast<int>(o.tag) : -1});
	}
	return rml;
}

void HudBuild::Queue() {
	if (drag) return; // keep the hit targets and their order identities together until release
	const auto producers = Producers();
	queue.clear();
	const bool single = B::SingleQueue(M::Selection().size());
	std::string rml;
	if (single) rml = producers.empty() ? CommandQueue() : FactoryQueue(producers.front());
	if (single && rml.empty() && !producers.empty()) rml = "<div class=\"qnote\">Queue empty</div>";
	if (deck != Deck::Plain) {
		const auto sel = M::Selection();
		if (single && rml.empty()) rml = DeckOrders(sel.front());
		if (!single && !producers.empty()) {          // several factories: the queue they share, or a note
			const auto first = Counts(Runs(producers.front()));
			const bool shared = std::all_of(producers.begin(), producers.end(), [&](int f) {
				const auto other = Counts(Runs(f));
				return std::equal(first.begin(), first.end(), other.begin(), other.end(), [](const auto& a, const auto& b) { return a.def == b.def && a.n == b.n; });
			});
			if (!shared) rml = "<div class=\"qnote\">Several queues</div>";
			else if (first.empty()) rml = "<div class=\"qnote\">Queue empty</div>";
			else for (const auto& run: first) {
				const auto* def = U::Find(run.def);
				rml += std::string("<div class=\"bcell ghost") + B::CountClass(run.n) + "\">" + (run.n > 1 ? Fmt("<span class=\"count\">%d</span>", run.n) : std::string()) + Image(def, ICON, true) + "</div>";
			}
		}
	}
	if (lastQueue != rml) {
		lastQueue = rml;
		if (auto* e = HudKit::El("build-queue")) e->SetInnerRML(rml);
		QueueListeners();
	}
	if (deck != Deck::Plain) DeckNow();
	auto* bar = HudKit::El("bq-prog");
	if (!single || producers.empty() || bar == nullptr) return;
	const auto job = U::Building(L, producers.front());
	const float p = job ? M::Unit(L, *job).build : 0.0f;
	HudKit::Style(*bar, "width", Fmt("%d%%", static_cast<int>(std::floor(100.0f * p))));   // DESIGN: percent
}

void HudBuild::QueueListeners() {
	On("bq-u", "mousedown", [this](const Rml::Dictionary& parameters) {
		if (drag || !B::SingleQueue(M::Selection().size()) || !B::QueueButton(MouseButton(parameters))) return;
		auto producers = Producers();
		std::erase_if(producers, [this](int f) { return UpgradeLocked(f); });
		if (producers.empty()) return;
		U::Give(L, producers, UPGRADE_ORDER, {}, U::RIGHT);
		dirty = true;
	});
	for (int i = 1; i <= static_cast<int>(queue.size()); ++i) {
		On(CellId(i), "mousedown", [this, i](const Rml::Dictionary& parameters) {
			const int button = MouseButton(parameters);
			if (drag || !B::SingleQueue(M::Selection().size()) || !B::QueueButton(button) || i > static_cast<int>(queue.size())) return;
			const auto q = queue[i - 1];
			if (!U::Selected(q.unit)) return;
			if (q.tag >= 0) {                     // a command unit's entry
				U::Give(L, {q.unit}, U::CMD_REMOVE_ID, {static_cast<float>(q.tag)});
				dirty = true;
				return;
			}
			if (q.run == 0) return; // command queue position marker
			if (button == 0 && ProfileIs("dragqueue", true)) DragPress(i);   // OPT-DRAGQUEUE: click or drag on release
			else ClickQueue(q, button);
		});
		On(CellId(i), "mouseup", [this](const Rml::Dictionary& parameters) {
			if (drag && MouseButton(parameters) == 0) DragRelease();
		});
		On(CellId(i), "mouseover", [this, i](const Rml::Dictionary&) {
			DragOver(i);
			const auto* def = i <= static_cast<int>(queue.size()) && queue[i - 1].def != 0 ? U::Find(queue[i - 1].def) : nullptr;
			if (def == nullptr) return;
			ShowDetail(*def, false, {});
			PlaceCard();
		});
		On(CellId(i), "mouseout", [this](const Rml::Dictionary&) { HideDetail(); });
	}
}

void HudBuild::Controls() {
	const auto sel = M::Selection();
	const auto producers = Producers();
	const bool factories = !producers.empty() && producers.size() == sel.size();
	const bool repeat = factories && All(producers, &HudBuild::RepeatOn);
	const auto pausable = PausableUnits();
	const bool pause = B::AnyPaused(pausable, [this](int u) { return Paused(u); });   // DS-000250: FAF shows on when any is paused
	const bool production = !producers.empty() && type == B::BUILD;
	std::string rml;
	if (production) rml = std::string("<div class=\"cbtn\" id=\"bk-clear\" tip=\"Stop production and clear the list\">X</div>")
		+ "<div class=\"cbtn" + (repeat ? " on" : "") + (factories ? "" : " disabled")
		+ "\" id=\"bk-repeat\" tip=\"Repeat the queue\" tipaction=\"repeat\"><div class=\"ti ic-repeat\"></div></div>";
	rml += std::string("<div class=\"cbtn") + (pause ? " on" : "") + (pausable.empty() ? " disabled" : "")
		+ "\" id=\"bk-pause\" tip=\"Pause production\" tipaction=\"pauseunit\"><div class=\"ti ic-pause\"></div></div>";
	if (production && canSaveQueue) rml += "<div class=\"cbtn\" id=\"bk-ptpl\" tip=\"Save this queue as a production template\"><div class=\"ti ic-tpl\"></div></div>";
	auto* e = HudKit::El("build-ctrl");
	if (e == nullptr || lastControls == rml) return;
	lastControls = rml;
	e->SetInnerRML(rml);
	OnClick("bk-clear", [this] {
		ClearProduction(Producers());   // the dedicated queue control, distinct from Stop (UI-228)
		dirty = true;
	});
	OnClick("bk-repeat", [this] { ToggleRepeat(); });
	OnClick("bk-pause", [this] { TogglePause(); });
	Class("build-ctrl", "tpl", production && canSaveQueue);
	OnClick("bk-ptpl", [this] {
		Call("WG.hudTemplates.SaveQueue");
		dirty = true;
	});
}

// Rebuild a changed suffix by dropping its counts from the back, then appending the new order.
void HudBuild::Apply(int unit, const B::Plan& plan) {
	for (const auto& [def, n]: plan.drop) for (int k = 0; k < n; ++k) U::Give(L, {unit}, -def, {}, U::RIGHT);
	for (const int def: plan.requeue) U::Give(L, {unit}, -def);
}
void HudBuild::RemoveRun(int unit, const std::vector<Run>& runs, int index, int n) {
	const auto tags = B::RemoveTags(runs, index, n);
	if (!tags.empty()) U::Give(L, {unit}, U::CMD_REMOVE_ID, tags, U::CTRL);   // Ctrl selects production, leaving rally orders intact
}
// keepActive: the unit a factory is building stays once it has progress, only what waits behind it goes (DS-000249)
void HudBuild::ClearProduction(const std::vector<int>& producers, bool keepActive) {
	constexpr size_t batch = 1024;   // DESIGN: stay below SendCommandsToUnits' 8192-byte packet limit
	for (const int unit: producers) {
		const auto tags = B::ClearTags(Runs(unit), keepActive && B::KeepsActive(U::BuildProgress(L, unit)));
		for (size_t i = 0; i < tags.size(); i += batch) {
			const auto end = tags.begin() + std::min(i + batch, tags.size());
			U::Give(L, {unit}, U::CMD_REMOVE_ID, {tags.begin() + i, end}, U::CTRL);
		}
	}
}
// REQ BLD-007 v5 R3: a left press adds the step to the run, a right press removes it
void HudBuild::ClickQueue(const QueueCell& cell, int button) {
	const auto runs = Runs(cell.unit);
	if (!cell.Matches(runs)) return;
	const auto mods = U::Keys();
	const int n = B::Decrease(mods.ctrl, mods.shift, B::StepOf(M::ModOption("hud_queue_step")));
	if (button == 1) {
		RemoveRun(cell.unit, runs, cell.run, n);
	} else {
		Apply(cell.unit, B::Add(Counts(runs), cell.run, n));
	}
	dirty = true;
}
void HudBuild::Reorder(int unit, int from, int to) {
	const auto runs = Runs(unit);
	if (!std::all_of(queue.begin(), queue.end(), [&](const QueueCell& cell) { return cell.unit == unit && cell.Matches(runs); })) return;
	const auto plan = B::Reorder(Counts(runs), from, to);
	if (!plan) return;
	Apply(unit, *plan);
	dirty = true;
}

// The drag on the display (5.9.4): the cells are kept until the release; only a cell whose item changes is rewritten
void HudBuild::DragPaint(int over) {
	const int n = static_cast<int>(drag->rml.size());
	const auto order = B::DragOrder(n, drag->from, over);
	for (int pos = 1; pos <= n; ++pos) {
		auto* e = HudKit::El(CellId(pos));
		if (e == nullptr) continue;
		const int shows = order[pos - 1];
		if (drag->current[pos - 1] != shows) e->SetInnerRML(drag->rml[shows - 1]);
		drag->current[pos - 1] = shows;
		e->SetClass("qdragged", pos == over);
	}
	drag->over = over;
}
void HudBuild::DragPress(int i) {
	const auto& cell = queue[i - 1];
	if (!U::Selected(cell.unit) || !cell.Matches(Runs(cell.unit))) return;
	drag.emplace();
	drag->from = drag->over = i;
	// 17-007: WAIT is a toggle. Pair the commands even for a same-frame
	// release, when the sim has not yet seen the press.
	if (!Paused(cell.unit)) {
		drag->resumeFactory = cell.unit;
		U::Give(L, {cell.unit}, U::CMD_WAIT_ID);
	}
	for (int k = 1; k <= static_cast<int>(queue.size()); ++k) {
		auto* e = HudKit::El(CellId(k));
		drag->rml.push_back(e == nullptr ? std::string() : e->GetInnerRML());
		drag->current.push_back(k);
	}
	DragPaint(i);
}
void HudBuild::DragOver(int i) {
	if (drag && i <= static_cast<int>(drag->rml.size()) && i <= static_cast<int>(queue.size()) && queue[i - 1].run > 0) DragPaint(i);
}
void HudBuild::DragEnd() {                        // the next render rebuilds the row from the real queue
	if (drag->resumeFactory) U::Give(L, {*drag->resumeFactory}, U::CMD_WAIT_ID);
	drag.reset();
	lastQueue.reset();
	dirty = true;
}
void HudBuild::DragRelease() {                    // no move is the normal add
	const int from = drag->from, over = drag->over;
	const auto q = queue[from - 1];
	if (B::SingleQueue(M::Selection().size()) && U::Selected(q.unit)) {
		if (over == from) ClickQueue(q, 0);
		else Reorder(q.unit, from, over);
	}
	DragEnd();
}
// release on the row places the item, anywhere else ends the drag
void HudBuild::DragWatch() {
	if (!drag) return;
	if (hidden || !shown || type == B::SELECTION) {
		DragEnd();
		return;
	}
	const auto m = U::Mouse();
	if (m.left) return;
	auto* row = HudKit::El("build-queue");
	const bool over = row != nullptr && m.x >= row->GetAbsoluteLeft() && m.x <= row->GetAbsoluteLeft() + row->GetOffsetWidth()
		&& m.y >= row->GetAbsoluteTop() && m.y <= row->GetAbsoluteTop() + row->GetOffsetHeight();
	if (over) DragRelease();
	else DragEnd();
}

} // namespace KT1
