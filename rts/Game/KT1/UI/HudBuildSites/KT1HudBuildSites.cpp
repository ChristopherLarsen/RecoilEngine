/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Queued build sites of the selected builders, with Shift of all mine (code/LuaUI/Widgets/hud_buildsites.lua). Step
// arguments: show every builder's, a placement preview is shown.

#include "Game/KT1/Host/HudBuilderQueue.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/Core/HudUnitPanel/OrderStamp.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>

namespace KT1 {
namespace {

namespace H = HudSites;
namespace M = HudMatch;
namespace P = Core::HudPlacement;
namespace U = HudUnits;

constexpr char NAME[] = "HudBuildSites";
constexpr float REFRESH = 0.2f;           // DESIGN: seconds
constexpr float GRID = 8.0f;              // REQ OUT-0001: elmos of a site key's cell
constexpr float MODEL = 0.45f, QUEUED = 0.35f;            // DESIGN: model alpha of a hovered and a queued site (first-minute 2: hover is secondary)
constexpr float IDLE = 0.25f, IDLE_SCALE = 0.6f;          // DESIGN: outside placement and Shift
constexpr float ICON_SHARE = 0.5f, ICON_MIN = 12.0f, ICON_MAX = 40.0f, ICON_LIFT = 4.0f;   // DESIGN: of the smaller side; elmos
constexpr float LINE_WIDTH = 1.5f, LINE_LIFT = 6.0f;      // PLACEHOLDER: the lines to the builders
constexpr float PRIMARY_WIDTH = 2.5f;                     // DESIGN (first-minute 2): a builder's line to its next or current job
constexpr float LABEL_LIFT = 24.0f, LABEL_SIZE = 11.0f, LABEL_ALPHA = 0.9f;   // DESIGN
constexpr P::Colour BUILDER_LINE{0.92f, 0.86f, 0.7f, 0.45f};                 // PLACEHOLDER: construction family, hover (secondary)
constexpr P::Colour PRIMARY_LINE{0.92f, 0.86f, 0.7f, 0.9f};                  // DESIGN (first-minute 2): the job the builder works on or goes to

class HudBuildSites final: public HudKit::Panel {
public:
	HudBuildSites(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_buildsites.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-47, {   // DESIGN: the widget's layer
			{"step", "", "", {"hudBuildSites.forceAll", "hudPlacement.Shown", "hudOrderLines.QueueKey"}},
			{"action", "cancelsite", "cancel"},
			{"callin", "DrawWorld", "world"},
			{"callin", "DrawScreen", "screen"},
			{"api", "hudBuildSites.Count", "count"},
		}};
	}
	void Taken() override {
		sites.clear();
		hovered.reset();
		since = REFRESH;
	}
	void Update(float dt) override {
		const bool showAll = ArgBool(0) || (ArgNil(2) ? U::Keys().shift : ArgBool(2));
		if (showAll != all) since = REFRESH;
		all = showAll;
		placing = ArgBool(1);
		since += dt;
		if (!KT1::Core::HudUnitPanel::RefreshDue(since, REFRESH, seenOrders, KT1::Core::HudUnitPanel::OrderStamp())) return;
		seenOrders = KT1::Core::HudUnitPanel::OrderStamp();
		since = 0.0f;
		Collect();
		hovered = UnderCursor();
	}
	int Event(const std::string& name) override {
		if (name == "cancel") {
			lua_pushnumber(L, Cancel(ArgNil(0) ? hovered : KeyAt(static_cast<int>(ArgNumber(0)), ArgNumber(1), ArgNumber(2))));   // DESIGN: argument place
			return 1;
		}
		if (name == "count") {
			lua_pushnumber(L, static_cast<int>(sites.size()));
			return 1;
		}
		if (name == "world") World();
		else if (name == "screen") Labels();
		return 0;
	}

private:
	struct Key {
		int def = 0, x = 0, z = 0;
		auto operator<=>(const Key&) const = default;
	};
	struct Queued {
		H::Site site;
		std::map<int, unsigned> builders;  // unit -> the order's tag
		int index = 0;
		std::optional<float> start;
		bool started = false, cancelled = false;
	};

	std::vector<int> Builders() const {
		std::vector<int> out;
		for (const int u: all ? U::OfTeam(M::MyTeam()) : M::Selection()) {
			const auto* d = U::Of(L, u);
			if (d != nullptr && d->builder && !d->factory) out.push_back(u);
		}
		return out;
	}
	void Collect() {
		constexpr size_t PLACE = 3;        // DESIGN: x, y, z, then the facing
		std::map<Key, Queued> now;
		for (const int u: Builders()) {
			const auto* ud = U::Of(L, u);
			std::vector<P::Work> work;
			std::vector<Queued*> mine;
			int place = 0;
			for (const auto& o: U::Orders(L, u)) {
				++place;
				if (o.id >= 0 || o.params.size() < PLACE) continue;
				const auto* def = U::Find(-o.id);
				if (def == nullptr) continue;
				const int facing = o.params.size() > PLACE ? static_cast<int>(o.params[PLACE]) : 0;
				// Queued coordinates are already snapped. Camera zoom must not
				// move an existing order to a different deposit.
				const H::Site site{o.params[0], H::DrawHeight(-o.id, o.params[0], o.params[2]), o.params[2], -o.id, facing};
				const Key key{-o.id, static_cast<int>(std::floor(site.x / GRID)), static_cast<int>(std::floor(site.z / GRID))};
				const auto [at, fresh] = now.try_emplace(key);
				auto& q = at->second;
				if (fresh) {
					q.site = site;
					q.index = place;
				}
				q.builders[u] = o.tag;
				q.index = std::min(q.index, place);
				work.push_back({site.x, site.z, def->buildTime});
				mine.push_back(&q);
			}
			const auto at = H::Place(L, u);
			if (!at) continue;
			const auto times = P::StartTimes(at->x, at->z, ud->speed, ud->buildSpeed, work);
			for (size_t i = 0; i < times.size(); ++i) mine[i]->start = std::min(mine[i]->start.value_or(times[i]), times[i]);
		}
		H::Selected selected;
		for (auto& [key, q]: now) {
			q.started = H::Started(L, q.site) >= 0;
			// qa-five: once its structure stands the site is done; checking it again finds its own structure in the way
			if (!q.started && H::Standing(L, q.site) < 0) q.site.verdict = H::Check(L, q.site, selected, H::CheckMode::Queued);
		}
		for (const auto& [key, q]: sites) {                                               // UI-GAP-006 R6: its builders gave it up
			if (now.contains(key) || q.site.verdict.reason.empty() || q.cancelled) continue;
			if (!std::any_of(q.builders.begin(), q.builders.end(), [](const auto& b) { return U::Valid(b.first); })) continue;
			const auto* def = U::Find(q.site.def);
			Call("Spring.Echo", {"[HUD] build site for " + (def == nullptr ? std::string("?") : def->title) + " at " + HudKit::Number(std::floor(q.site.x), "%d") + ", "
				+ HudKit::Number(std::floor(q.site.z), "%d") + " given up: " + q.site.verdict.reason});
		}
		sites = std::move(now);
	}
	static bool Contains(const H::Site& s, float x, float z) {
		constexpr float HALF = 0.5f;       // DESIGN: halves
		const auto size = H::Footprint(s.def, s.facing);
		return std::fabs(x - s.x) <= size.w * HALF && std::fabs(z - s.z) <= size.h * HALF;
	}
	std::optional<Key> UnderCursor() const {
		const auto m = U::Mouse();
		const auto at = U::Ground(static_cast<int>(m.x), static_cast<int>(m.y));
		if (!at) return std::nullopt;
		for (const auto& [key, q]: sites) if (Contains(q.site, at->x, at->z)) return key;
		return std::nullopt;
	}
	// a site by its key's cell, or by that cell's corner on its footprint (the rules may give the order again at its centre)
	std::optional<Key> KeyAt(int def, float kx, float kz) const {
		const Key key{def, static_cast<int>(kx), static_cast<int>(kz)};
		if (sites.contains(key)) return key;
		for (const auto& [k, q]: sites) if (k.def == def && Contains(q.site, kx * GRID, kz * GRID)) return k;
		return std::nullopt;
	}
	int Cancel(const std::optional<Key>& key) {
		const auto at = key ? sites.find(*key) : sites.end();
		if (at == sites.end()) return 0;
		auto& q = at->second;
		q.cancelled = true;
		since = REFRESH;                   // the queues are read again at once
		for (const auto& [u, tag]: q.builders) U::Give(L, {u}, U::CMD_REMOVE_ID, {static_cast<float>(tag)});
		// ECO-016 v3 R5: a started site stays and decays. PARITY: faf-re CUnitMobileBuildTask.cpp:740-776, the ended job releases its site
		return static_cast<int>(q.builders.size());
	}
	bool Active() const { return all || placing; }

	void World() {
		if (hidden) return;
		const bool active = Active();
		std::vector<const std::pair<const Key, Queued>*> order;
		for (const auto& entry: sites) if (!entry.second.cancelled && !entry.second.started) order.push_back(&entry);
		std::stable_sort(order.begin(), order.end(), [](const auto* a, const auto* b) { return a->second.index < b->second.index; });
		for (const auto* entry: order) {
			const auto& [key, q] = *entry;
			const bool bright = hovered == key, valid = q.site.verdict.reason.empty();
			auto c = P::OutlineColour(valid ? P::Look::QUEUED : P::Look::BLOCKED);
			if (active || bright || !valid) {
				c.a = bright ? MODEL : QUEUED;
				H::DrawModel(q.site, c);
				const auto skirt = H::SkirtSize(q.site.def, q.site.facing);
				if (valid) {     // owner 2026-12-19: a wrench icon, not the yellow square; a blocked site keeps its outline
					const float size = std::clamp(ICON_SHARE * std::min(skirt.w, skirt.h), ICON_MIN, ICON_MAX);
					H::DrawSiteIcon(q.site.x, q.site.y + ICON_LIFT + size * 0.5f, q.site.z, size);
				} else {
					const auto at = H::SiteCentre(q.site.def, q.site.x, q.site.z, q.site.facing);
					H::DrawOutline(at.x, at.z, skirt, P::Look::BLOCKED);
				}
			} else {
				c.a = IDLE;
				H::DrawModel(q.site, c, IDLE_SCALE);
			}
			if (!bright) continue;
			for (const auto& [u, tag]: q.builders) {
				auto at = H::Place(L, u);
				if (!at) continue;
				at->y += LINE_LIFT;
				H::DrawLine(BUILDER_LINE, LINE_WIDTH, *at, {q.site.x, q.site.y + LINE_LIFT, q.site.z});
			}
		}
		Primary();
		H::DrawEnd();
	}
	// first-minute 2: each selected builder's line and outline follow its ordered work (Core/HudBuild/BuilderQueue.h):
	// the next site before construction, the actual build target during it. Nothing here follows the pointer.
	void Primary() {
		for (const int u: M::Selection()) {
			const auto* d = U::Of(L, u);
			if (d == nullptr || !d->builder || d->factory) continue;
			const auto queue = HudBuilderQueue::Read(L, u);
			const auto* t = queue.Primary();
			auto at = t == nullptr ? std::nullopt : H::Place(L, u);
			if (!at) continue;
			const float y = U::Height(t->x, t->z);
			at->y += LINE_LIFT;
			H::DrawLine(PRIMARY_LINE, PRIMARY_WIDTH, *at, {t->x, y + LINE_LIFT, t->z});
			if (t->state == Core::HudBuild::TargetState::Next) {
				const auto key = std::find_if(sites.begin(), sites.end(), [&](const auto& e) { return e.first.def == t->def && Contains(e.second.site, t->x, t->z); });
				if (key == sites.end()) continue;
				const int facing = key->second.site.facing;
				const auto centre = H::SiteCentre(t->def, t->x, t->z, facing);
				H::DrawOutline(centre.x, centre.z, H::SkirtSize(t->def, facing), P::Look::QUEUED);
			}
		}
	}
	void Labels() {
		if (hidden || sites.empty() || !Active()) return;
		auto c = P::OutlineColour(P::Look::QUEUED);
		c.a = LABEL_ALPHA;
		for (const auto& [key, q]: sites) {
			if (q.cancelled || q.started || !q.start) continue;
			const auto at = H::OnScreen(q.site.x, q.site.y + LABEL_LIFT, q.site.z);
			H::DrawLabel(P::StartLabel(*q.start), at.x, at.y, LABEL_SIZE * Scale(), c);
		}
		H::DrawEnd();
	}

	std::map<Key, Queued> sites;
	std::optional<Key> hovered;
	float since = REFRESH;
	uint32_t seenOrders = 0;   // item 7: the order stamp at the last refresh
	bool all = false, placing = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudBuildSites, 8007, HudBuildSites)

} // namespace KT1
