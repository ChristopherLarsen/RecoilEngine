/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The plates beside the info card (code/LuaUI/Widgets/hud_infocard.lua): the selected transport's cargo, the selected silo's
// stock, the refused-load notes over transports, the queue of the factory under the pointer (RE UI-164).

#ifndef KT1_UI_HUD_INFO_CARD_PLATES_H
#define KT1_UI_HUD_INFO_CARD_PLATES_H

#include "Game/KT1/Core/HudKit/UnitInfo.h"
#include "Game/KT1/Core/HudUnitPanel/Condition.h"
#include "Game/KT1/Host/HudDraw.h"
#include "Game/KT1/Host/HudIcons.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/Host/HudUnitReads.h"

namespace KT1::HudPlates {

namespace D = HudDraw;
namespace K = Core::HudKit;
namespace M = HudMatch;
namespace U = HudUnits;

constexpr float FONT = 12.0f, PAD = 4.0f, WIDTH = 244.0f;   // PLACEHOLDER: dp of a plate
constexpr float ICON = 20.0f;             // PLACEHOLDER: dp of a carried unit's picture
constexpr float BAR = 4.0f;               // DESIGN: dp of the silo's bar
constexpr float HUB_GAP = 180.0f;         // PLACEHOLDER: dp, clear of the order buttons round the hub
constexpr float MARGIN = 8.0f;            // PLACEHOLDER: dp to the screen's edge
constexpr float NOTE_TIME = 6.0f;         // PLACEHOLDER: seconds a refused-load note stays
constexpr float NOTE_LIFT = 40.0f;        // PLACEHOLDER: elmos over the transport
constexpr float NOTES_EVERY = 0.5f;       // DESIGN: seconds
constexpr float STRIP_DELAY = 0.35f;      // PLACEHOLDER: seconds the pointer rests
constexpr float STRIP_GAP = 18.0f;        // PLACEHOLDER: dp
constexpr float QUEUE_ICON = 28.0f, INSET = 2.0f;   // PLACEHOLDER: dp
constexpr size_t QUEUE_MAX = 6;           // PLACEHOLDER: entries shown
constexpr int GUARD_LOOK = 8;             // DESIGN: same limit as the factory assist rule
constexpr int CMD_SILO_BUILD = 39512;     // DESIGN: spc_silo.lua's build toggle
constexpr D::Rgba PLATE{0.05f, 0.07f, 0.09f, 0.82f}, WORDS{0.85f, 0.9f, 0.95f, 1.0f}, REFUSED{0.95f, 0.35f, 0.3f, 1.0f}, WHITE{1.0f, 1.0f, 1.0f, 1.0f};   // DESIGN
constexpr D::Rgba FULL{0.45f, 0.85f, 0.5f, 1.0f}, HELD{0.95f, 0.75f, 0.3f, 1.0f}, TRACK{0.055f, 0.067f, 0.086f, 1.0f};   // DESIGN
constexpr D::Rgba HELD_FILL{0.55f, 0.45f, 0.3f, 1.0f}, FILL{0.9f, 0.627f, 0.235f, 1.0f};   // DESIGN
constexpr D::Rgba STRIP{0.0f, 0.0f, 0.0f, 0.65f}, CELL{0.15f, 0.15f, 0.15f, 0.9f};         // DESIGN
struct Class { const char* name; const char* total; const char* used; };
constexpr Class CLASSES[] = {{"Small", "spc_slots_small", "cargo_used_s"}, {"Medium", "spc_slots_medium", "cargo_used_m"}, {"Large", "spc_slots_large", "cargo_used_l"}};

inline bool Ours(int unit) {
	const int team = U::TeamOf(unit);
	return team >= 0 && M::Allied(team, M::MyTeam());
}
inline std::string Note(int unit) {
	const auto n = U::Rule(unit, "cargo_refused_n"), f = U::Rule(unit, "cargo_refused_f");
	if (!n || !f || *n <= 0.0f || static_cast<float>(M::Frame()) - *f > NOTE_TIME * M::FramesPerSecond()) return {};
	return K::Fmt("No room: %d unit%s left behind", static_cast<int>(*n), *n == 1.0f ? "" : "s");
}
inline bool Slots(const U::Def& d) {
	for (const auto& c: CLASSES) if (d.params.contains(c.total)) return true;
	return false;
}
inline std::string Room(float v) {        // ORD-011 v3: room is fractional
	constexpr float WHOLE = 0.05f, HALF = 0.5f;   // DESIGN: the Lua's tolerance
	const float near = std::floor(v + HALF);
	return std::fabs(v - near) < WHOLE ? K::Fmt("%d", static_cast<int>(near)) : K::Fmt("%.1f", v);
}

// a plate's lower left corner: on the card, else beside the hub, else at the screen's bottom centre
inline D::Box Plate(bool card, float height, float s) {
	constexpr float BOTTOM = 180.0f, HALF = 0.5f;   // PLACEHOLDER: dp
	const auto view = HudKit::ViewSize();
	const float w = WIDTH * s;
	const auto element = [](const char* id) {
		auto* e = HudKit::El(id);
		return e != nullptr && e->GetOffsetWidth() > 0.0f ? e : nullptr;
	};
	float x = view.width * HALF - w * HALF, y = BOTTOM * s;
	if (auto* info = card ? element("info") : nullptr) {
		x = info->GetAbsoluteLeft();
		y = view.height - info->GetAbsoluteTop();
	} else if (auto* hub = element("ucard")) {
		x = hub->GetAbsoluteLeft();
		y = view.height - hub->GetAbsoluteTop() + HUB_GAP * s;
	}
	x = std::max(MARGIN * s, std::min(x, view.width - w - MARGIN * s));
	y = std::max(MARGIN * s, std::min(y, view.height - height - MARGIN * s));
	return {x, y, x + w, y + height};
}

// where a carried unit's picture was last drawn: a click on it unloads that unit alone (port 11-071)
struct CargoCell { D::Box box; int transport = 0, unit = 0; };

inline void Cargo(lua_State* L, int unit, const U::Def& def, bool card, float s, std::vector<CargoCell>& cells) {
	const float fs = FONT * s, pad = PAD * s, icon = ICON * s;
	std::string line = "Cargo  ";
	bool first = true;
	for (const auto& c: CLASSES) {
		const float total = def.Number(c.total).value_or(0.0f);
		if (total <= 0.0f) continue;
		line += (first ? "" : "   ") + std::string(c.name) + " " + Room(std::min(U::Rule(unit, c.used).value_or(0.0f), total)) + "/" + Room(total);
		first = false;
	}
	const auto carried = U::Carried(L, unit);
	const auto ids = U::CarriedIds(L, unit);
	const auto note = Note(unit);
	const int perRow = std::max(1, static_cast<int>(std::floor((WIDTH * s - pad) / (icon + pad))));
	const int rows = (static_cast<int>(carried.size()) + perRow - 1) / perRow;
	const auto box = Plate(card, pad + fs + static_cast<float>(rows) * (icon + pad) + (note.empty() ? 0.0f : fs + pad) + pad, s);
	D::Rect(PLATE, box);
	const float y = box.y1 - pad - fs;
	D::Text(line, box.x0 + pad, y, fs, WORDS);
	for (int i = 0; i < static_cast<int>(carried.size()); ++i) {
		const float x = box.x0 + pad + static_cast<float>(i % perRow) * (icon + pad), top = y - pad - icon - static_cast<float>(i / perRow) * (icon + pad);
		const D::Box cell{x, top, x + icon, top + icon};
		D::BuildPicture(carried[i], cell);
		if (i < static_cast<int>(ids.size())) cells.push_back({cell, unit, ids[i]});
	}
	if (!note.empty()) D::Text(note, box.x0 + pad, box.y0 + pad, fs, REFUSED);
}

// Selection and hover must agree even while a partial build is stopped.
inline K::SiloText SiloStatus(lua_State* L, int unit, const U::Def& def) {
	K::SiloFacts f;
	f.kind = def.Param("spc_silo_kind");
	f.most = def.Number("spc_silo_storage_max").value_or(1.0f);
	f.store = U::Rule(unit, "spc_silo_store").value_or(def.Number("spc_silo_storage_start").value_or(0.0f));
	f.progress = U::Rule(unit, "spc_silo_progress").value_or(0.0f);
	const auto waits = [](const auto& orders) { return !orders.empty() && orders.front().id == U::CMD_WAIT_ID; };
	f.paused = waits(U::Orders(L, unit, 1)) || (def.factory && waits(U::FactoryOrders(L, unit, 1)));
	f.buildOn = U::ButtonState(L, unit, CMD_SILO_BUILD).value_or(1.0f) != 0.0f || U::Rule(unit, "spc_silo_queued").value_or(0.0f) > 0.0f;
	return K::SiloOf(f);
}

inline void Silo(lua_State* L, int unit, const U::Def& def, bool card, float s) {
	const auto text = SiloStatus(L, unit, def);
	const float fs = FONT * s, pad = PAD * s, bar = BAR * s;
	const auto box = Plate(card, pad + fs + pad + bar + pad, s);
	D::Rect(PLATE, box);
	const float y = box.y1 - pad - fs, by = box.y0 + pad;
	const bool held = text.state == "paused" || text.state == "off";
	D::Text(text.line, box.x0 + pad, y, fs, WORDS);
	D::Text(text.word, box.x1 - pad, y, fs, text.state == "full" ? FULL : held ? HELD : WORDS, D::Align::Right);
	D::Rect(TRACK, {box.x0 + pad, by, box.x1 - pad, by + bar});
	D::Rect(held ? HELD_FILL : FILL, {box.x0 + pad, by, box.x0 + pad + (WIDTH * s - 2.0f * pad) * text.part, by + bar});
}

// the refused-load note over each own or allied transport that has one
class Notes {
public:
	void Update(lua_State* L, float dt) {
		since += dt;
		if (since < NOTES_EVERY) return;
		since = 0.0f;
		units.clear();
		for (const auto& army: M::Armies()) {
			if (army.allyTeam != M::MyAllyTeam()) continue;
			for (const int u: U::OfTeam(army.team)) if (U::Rule(u, "cargo_refused_f") && !Note(u).empty() && U::OnScreen(L, u)) units.push_back(u);
		}
	}
	void Draw(lua_State* L, float s) const {
		for (const int u: units) {
			const auto note = U::Valid(u) ? Note(u) : std::string();
			const auto at = HudSites::Place(L, u);
			if (note.empty() || !at) continue;
			const auto p = HudSites::OnScreen(at->x, at->y + NOTE_LIFT, at->z);
			D::Text(note, p.x, p.y, FONT * s, REFUSED, D::Align::Centre);
		}
	}
private:
	std::vector<int> units;
	float since = 0.0f;
};

class Queue {
public:
	// unit: the hovered one, none; mode: OPT-HOVERQUEUE
	void Update(lua_State* L, float dt, std::optional<int> unit, const std::string& mode, std::optional<int> selected) {
		entries.clear();
		if (!unit || U::Mouse().left) {
			over.reset();
			return;
		}
		if (over != unit) rest = 0.0f;
		over = unit;
		rest += dt;
		if (rest >= STRIP_DELAY) Read(L, *unit, mode, selected);
	}
	void Draw(float s) const {
		if (entries.empty()) return;
		const float fs = FONT * s, pad = PAD * s, icon = QUEUE_ICON * s, inset = INSET * s;
		const auto view = HudKit::ViewSize();
		const auto mouse = U::Mouse();
		const float count = static_cast<float>(entries.size());
		const float w = std::max(D::TextWidth(name) * fs + 2.0f * pad, count * (icon + pad) + pad), h = fs + 2.0f * pad + icon + pad;
		const float x0 = std::min(mouse.x + STRIP_GAP * s, view.width - w), y1 = std::max(view.height - 1.0f - mouse.y - STRIP_GAP * s, h);
		D::Rect(STRIP, {x0, y1 - h, x0 + w, y1});
		D::Text(name, x0 + pad, y1 - pad - fs, fs, WHITE);
		const float y = y1 - pad - fs - pad - icon;
		float x = x0 + pad;
		for (const auto& e: entries) {
			D::Rect(CELL, {x, y, x + icon, y + icon});
			const auto* d = U::Find(e.def);
			const auto file = HudIcons::ImagePath(e.def);
			if (!file.empty()) D::Image(file, {x + inset, y + inset, x + icon - inset, y + icon - inset});
			else D::Text((d == nullptr ? "?" : d->title).substr(0, SHORT), x + icon / 2.0f, y + icon / 2.0f, fs * SMALL, WHITE, D::Align::Middle);
			if (e.count > 1) D::Text(std::to_string(e.count), x + icon - inset, y + inset, fs, WHITE, D::Align::Right);
			x += icon + pad;
		}
	}
private:
	static constexpr size_t SHORT = 3;    // DESIGN: letters of a kind without an icon
	static constexpr float SMALL = 0.8f;  // DESIGN
	struct Entry { int def = 0, count = 0; };

	// the factory whose queue is really used: the unit, or the one its builders' guard orders lead to
	static std::optional<int> Owner(lua_State* L, int unit) {
		return Core::HudUnitPanel::QueueOwner(unit, [L](int id) -> Core::HudUnitPanel::QueueSource {
			const auto* d = U::Of(L, id);
			if (d == nullptr || (!d->builder && !d->factory)) return {false};
			for (const auto& order : U::Orders(L, id, GUARD_LOOK)) {
				if (order.id == U::CMD_GUARD_ID && order.params.size() == 1) {
					const int next = static_cast<int>(order.params.front());
					const auto* target = U::Of(L, next);
					if (target != nullptr && (!d->factory || target->factory)) return {d->factory, next};
				}
				if (!d->factory && !order.internal) break;
			}
			return {d->factory};
		});
	}
	void Read(lua_State* L, int unit, const std::string& mode, std::optional<int> selected) {
		const bool spectator = M::Spectating();
		if (mode == "off" || (mode == "spectator" && !spectator)) return;
		const auto factory = Owner(L, unit);
		if (!factory || (!spectator && (selected == factory || !Ours(*factory)))) return;   // live players already see the selected factory's queue
		for (const auto& o: U::FactoryOrders(L, *factory)) {
			if (o.id >= 0) continue;
			if (!entries.empty() && entries.back().def == -o.id) ++entries.back().count;
			else if (entries.size() < QUEUE_MAX) entries.push_back({-o.id, 1});
			else break;
		}
		const auto* d = U::Of(L, *factory);
		name = d == nullptr ? "?" : d->title;
	}

	std::vector<Entry> entries;
	std::string name;
	std::optional<int> over;
	float rest = 0.0f;
};

} // namespace KT1::HudPlates

#endif
