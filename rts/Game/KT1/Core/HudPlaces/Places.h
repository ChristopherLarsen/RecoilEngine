/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Where the Bulkhead look's panels stand: their start places on any screen, where a panel the player drags lands, and what is
// saved. Every panel has a box big enough for all it can hold, and no box lies on another, so a longer army or a second player
// never pushes a panel over its neighbour. All in dp, from the screen's top left.
// DESIGN (owner 2026-12-24 and 2026-12-26): the numbers are docs/ui/concepts/IMPLEMENTATION-PLAN.md section 4 and layout(),
// sizeOf(), starts() and settle() of the approved mock-up (docs/ui/concepts/src/bulkhead.js). No engine include.

#ifndef KT1_CORE_HUD_PLACES_H
#define KT1_CORE_HUD_PLACES_H

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::HudPlaces {

enum class Id { Res, Clk, Eco, Bars, Score, Map, Chat, Unit, Tape, Ord, Ping, Right, Groups };
inline constexpr std::array<std::string_view, 13> NAMES{"res", "clk", "eco", "bars", "score", "map", "chat", "unit", "tape", "ord", "ping", "right", "groups"};
inline constexpr std::size_t COUNT = NAMES.size();
inline constexpr std::size_t At(Id id) { return static_cast<std::size_t>(id); }
inline std::optional<Id> IdOf(std::string_view name) {
	const auto found = std::find(NAMES.begin(), NAMES.end(), name);
	return found == NAMES.end() ? std::nullopt : std::optional(static_cast<Id>(found - NAMES.begin()));
}

struct Box { float x = 0, y = 0, w = 0, h = 0; };
struct Place {
	float x = 0, y = 0, side = 0;        // side: of the map's picture; 0 for every other panel
	bool operator==(const Place&) const = default;
};

// boxes that only touch, or lie on each other by a rounding, do not meet
inline bool Meet(const Box& a, const Box& b) {
	constexpr float LEAST = 0.5f;
	return a.x < b.x + b.w - LEAST && b.x < a.x + a.w - LEAST && a.y < b.y + b.h - LEAST && b.y < a.y + a.h - LEAST;
}

struct Sizes {
	float wideOver = 1920, gap = 32;     // a screen over 16:9 has this gap round its floating panels
	float roomy = 1526;                  // from this width the groups stand beside the deck
	float unit = 250, orders = 368, right = 502, deck = 104;
	float groupsPitch = 45, groupsLine = 42, groupsRest = 30;   // KT1 lint: allow frame-literal DESIGN: dp, the mock-up's
	float mapSide = 204, mapLeast = 160, mapMost = 420, mapFrame = 12, mapStep = 40;
	float tape = 868, tapeHeight = 56;
	float barsWidth = 44, barsHeight = 464, barsLeast = 300;
	float snap = 14;
};
inline constexpr Sizes SIZE;

// The frame is snapped to whole screen pixels. Round its 6dp inset toward the
// frame on each side, just like the settled #minimap-view measurement.
inline std::array<int, 4> MapPixels(const Box& frame, float dp) {
	const int rim = static_cast<int>(std::floor(SIZE.mapFrame * dp / 2));
	return {static_cast<int>(frame.x) + rim, static_cast<int>(frame.y) + rim,
		static_cast<int>(frame.w) - 2 * rim, static_cast<int>(frame.h) - 2 * rim};
}

class Layout {
public:
	Layout() { Measure(); }
	Layout(float width, float height, bool replay, bool classic): W(std::round(width)), H(std::round(height)), replay(replay), classic(classic) { Measure(); }

	float Width() const { return W; }
	float Height() const { return H; }
	Box Pixels(const Box& b, float dp, float width, float height) const {
		const auto px = [&](float v, float end, float pixels) { return v >= end ? pixels : std::round(v * dp); };
		const float x = px(b.x, W, width), y = px(b.y, H, height);
		return {x, y, px(b.x + b.w, W, width) - x, px(b.y + b.h, H, height) - y};
	}
	bool Replay() const { return replay; }
	bool Classic() const { return classic; }

	bool Has(Id id) const {
		switch (id) {
			case Id::Res: case Id::Tape: return replay;
			case Id::Clk: case Id::Eco: case Id::Ord: case Id::Ping: case Id::Right: case Id::Groups: return !replay;
			case Id::Bars: return !replay && !classic;
			default: return true;
		}
	}
	bool Moved(Id id) const { return moved[At(id)].has_value(); }

	std::array<float, 2> SizeOf(Id id, float side = SIZE.mapSide) const {
		switch (id) {
			case Id::Res: return {760, 60};
			case Id::Clk: return {236, 38};   // DESIGN: pause, the time, the frame rate, the camera, the menu
			case Id::Eco: return EcoSize();
			case Id::Bars: return {SIZE.barsWidth, barsHeight};
			case Id::Score: return {ScoreWidth(), 34};
			case Id::Map: return {side + SIZE.mapFrame, side + SIZE.mapFrame};
			case Id::Chat: return {70, 28};
			case Id::Unit: return {SIZE.unit, SIZE.deck};
			case Id::Tape: return {SIZE.tape, SIZE.tapeHeight};
			case Id::Ord: return {SIZE.orders, SIZE.deck};
			case Id::Ping: return {184, 42};
			case Id::Right: return {SIZE.right, SIZE.deck};
			case Id::Groups: return {static_cast<float>(groupColumns) * SIZE.groupsPitch - 4, static_cast<float>(groupColumns == 5 ? 2 : 3) * SIZE.groupsLine + SIZE.groupsRest};
		}
		return {};
	}

	Place Start(Id id) const {
		const float map = MapHeight(), left = replay ? tapeLeft - SIZE.unit : deckLeft;
		const Place corner{edge, H - map - (edge + map > left ? SIZE.deck : edge), SIZE.mapSide};
		// a map made larger in its corner lifts the pings and the chat above it; nothing else moves them
		const auto& m = moved[At(Id::Map)];
		const float top = m && m->x == corner.x && std::abs(m->y + m->side - corner.y - corner.side) < 1 ? m->y : corner.y;
		const auto [ecoWidth, ecoHeight] = EcoSize();
		switch (id) {
			case Id::Res: return {W / 2 - 380, 0};
			case Id::Clk: return {W / 2 - 118, 0};
			case Id::Eco: return {edge, edge};
			case Id::Bars: return {barsLeft, edge + ecoHeight + 8};
			case Id::Score: return {W - edge - ScoreWidth(), edge};
			case Id::Map: return corner;
			case Id::Chat: return {edge > 0 ? edge : 8, top - 74};
			case Id::Unit: return {left, H - SIZE.deck};
			case Id::Tape: return {tapeLeft, H - SIZE.tapeHeight};
			case Id::Ord: return {deckLeft + SIZE.unit, H - SIZE.deck};
			case Id::Ping: return {edge, top - 42};
			case Id::Right: return {deckLeft + SIZE.unit + SIZE.orders, H - SIZE.deck};
			case Id::Groups: {
				const auto [w, h] = SizeOf(Id::Groups);
				return W >= SIZE.roomy ? Place{std::min(deckLeft + 1136, W - w), H - 8 - h} : Place{W - 8 - w, 44};
			}
		}
		return {};
	}
	Place PlaceOf(Id id) const { return moved[At(id)].value_or(Start(id)); }
	Box BoxAt(Id id, const Place& p) const {
		const auto [w, h] = SizeOf(id, p.side);
		return {p.x, p.y, w, h};
	}
	Box BoxOf(Id id) const { return BoxAt(id, PlaceOf(id)); }

	// what a panel may not lie on: the other panels' boxes, and in a replay the menu's button in the top left corner
	std::vector<Box> Others(Id id, bool skipBars = false) const {
		std::vector<Box> out;
		if (replay) out.push_back({0, 0, 52, 48});
		Each([&](Id one) { if (one != id && !(skipBars && one == Id::Bars)) out.push_back(BoxOf(one)); });
		return out;
	}

	// the nearest free place: flush with an edge, the floating gap or another panel when close to one, and never on top of one
	std::optional<Place> Settle(Id id, Place p) const {
		for (;; p.side = std::max(SIZE.mapLeast, p.side - SIZE.mapStep)) {   // no room for the map: a smaller one
			if (const auto at = SettleOnce(id, p)) return at;
			if (!(p.side > SIZE.mapLeast)) return std::nullopt;
		}
	}

	// Coming back to the starting point after lift is not a request to snap to a neighbour.
	std::optional<Place> DragTo(Id id, const Place& at) const {
		if (at == PlaceOf(id)) return at;
		return Settle(id, at);
	}

	// the end of a drag
	bool Drop(Id id, const Place& to) {
		if (to == PlaceOf(id)) return false;   // snapped back: keep any temporary fit and Undo
		const Place chat = PlaceOf(Id::Chat), ping = PlaceOf(Id::Ping);
		const float lift = Start(Id::Chat).y;
		const bool sized = id == Id::Map && to.side != PlaceOf(Id::Map).side;
		moved[At(id)] = to;
		if (id == Id::Map && !sized && Start(Id::Chat).y != lift) {   // moving the map never moves the chat or the pings
			const auto pin = [&](Id one, const Place& before) {
				if (!chosen[At(one)] && Start(one) != before) chosen[At(one)] = moved[At(one)] = before;
			};
			pin(Id::Chat, chat);
			if (Has(Id::Ping)) pin(Id::Ping, ping);
		}
		if (Start(id) == to) moved[At(id)].reset();   // put back by hand
		chosen[At(id)] = moved[At(id)];
		RefitAutomatic(id == Id::Map && !sized);
		undo.reset();
		return true;
	}
	// a double click on a grip: back to its start, or the nearest free place to it
	bool Home(Id id) {
		const auto was = moved[At(id)];
		if (!was) return false;
		const auto saved = chosen[At(id)];
		moved[At(id)].reset();
		const Place start = Start(id);
		// Removing a corner map override also changes the starts of the unsaved controls.
		// Never reset into a blocker or silently shrink to a different picture size.
		if (id == Id::Map && ((!Moved(Id::Chat) && !Whole(Id::Chat)) || (Has(Id::Ping) && !Moved(Id::Ping) && !Whole(Id::Ping)))) {
			moved[At(id)] = was;
			return false;
		}
		if (Free(id, start)) {
			chosen[At(id)].reset();
			if (*was != start) RefitAutomatic();
			return true;
		}
		const auto near = SettleOnce(id, start);
		moved[At(id)] = near ? near : was;
		if (!near) return false;
		// A taller resource card can temporarily cover the lifted controls.
		const bool covered = (id == Id::Chat || id == Id::Ping) && Has(Id::Eco) && Meet(BoxAt(id, start), BoxOf(Id::Eco));
		if (covered || id == Id::Bars) chosen[At(id)].reset();
		else chosen[At(id)] = near;
		if (near != was) RefitAutomatic();
		return near != was || chosen[At(id)] != saved;
	}
	void Reset() {
		undo = Snapshot{moved, chosen};
		moved = {};
		chosen = {};
	}
	bool CanUndo() const { return undo.has_value(); }
	void Undo() {
		if (undo) {
			moved = undo->moved;
			chosen = undo->chosen;
		}
		undo.reset();
	}
	void ForgetUndo() { undo.reset(); }

	// the map's size from its free corner, dx and dy from where the drag began; it stops growing where another panel begins, and
	// takes the pings and the chat it lifts along
	Place Resize(const Place& from, float dx, float dy) const {
		if (dx == 0 && dy == 0) return from;
		const Box b = BoxAt(Id::Map, from);
		const bool growsRight = b.x + b.w / 2 < W / 2, growsUp = b.y + b.h / 2 > H / 2;
		const auto at = [&](float side) {
			return Place{growsRight ? b.x : b.x - (side - from.side), growsUp ? b.y - (side - from.side) : b.y, side};
		};
		float side = std::round(std::clamp(from.side + std::max(growsRight ? dx : -dx, growsUp ? -dy : dy), SIZE.mapLeast, SIZE.mapMost));
		Layout tried = *this;
		for (; side > SIZE.mapLeast; --side) {
			tried.moved[At(Id::Map)] = at(side);
			if (tried.Whole(Id::Map) && tried.Whole(Id::Chat) && (!Has(Id::Ping) || tried.Whole(Id::Ping))) break;
		}
		return at(side);
	}
	// which corner of the map the resize handle is in
	std::array<bool, 2> HandleAt() const {   // right, top
		const Box b = BoxOf(Id::Map);
		return {b.x + b.w / 2 < W / 2, b.y + b.h / 2 > H / 2};
	}

	// ---- what is saved: only the panels the player moved, for each screen shape and interface size, playing and watching apart
	std::string Key() const {
		return std::string(replay ? "replay" : "play") + '-' + std::to_string(static_cast<int>(W)) + 'x' + std::to_string(static_cast<int>(H));
	}
	std::string Save() const {
		std::string out;
		for (std::size_t i = 0; i < COUNT; ++i) {
			if (!chosen[i]) continue;
			if (!out.empty()) out += ';';
			out += NAMES[i];
			out += ':' + Text(chosen[i]->x) + ',' + Text(chosen[i]->y);
			if (static_cast<Id>(i) == Id::Map) out += ',' + Text(chosen[i]->side);
		}
		return out;
	}
	// an entry that cannot be read is ignored; one that no longer fits goes to the nearest place that does
	void Load(std::string_view text) {
		moved = {};
		undo.reset();
		while (!text.empty()) {
			const auto one = Cut(text, ';'), id = one;
			auto rest = id;
			const auto name = IdOf(Cut(rest, ':'));
			if (!name) continue;
			std::array<float, 3> n{};
			std::size_t count = 0;
			bool good = true;
			while (!rest.empty() && good) {
				const auto word = Cut(rest, ',');
				good = count < n.size() && Read(word, n[count]);
				++count;
			}
			const bool map = *name == Id::Map;
			if (!good || count != (map ? 3u : 2u)) continue;
			moved[At(*name)] = Place{n[0], n[1], map ? std::clamp(n[2], SIZE.mapLeast, SIZE.mapMost) : 0.0f};
		}
		// New and Classic share a key. Keep the player's choices across temporary
		// collision fits, even when a different panel is edited before switching back.
		chosen = moved;
		// a panel put in the bars' place while the classic look was on keeps it; the bars step aside
		const bool barsStay = Moved(Id::Bars);
		Each([&](Id id) {
			if (!Moved(id) || Whole(id, !barsStay)) return;
			const bool outside = !Inside(BoxOf(id));
			moved[At(id)] = Settle(id, *moved[At(id)]);
			if (outside) chosen[At(id)] = moved[At(id)];   // repair out-of-bounds input
		});
		FitControls(barsStay);
		// A malformed layout may leave no free place. Fall back in memory only.
		Each([&](Id id) { if (!Whole(id)) moved = chosen = {}; });
	}

	template<typename Fn>
	void Each(Fn fn) const { for (std::size_t i = 0; i < COUNT; ++i) if (Has(static_cast<Id>(i))) fn(static_cast<Id>(i)); }

private:
	float W = 1920, H = 1080;
	bool replay = false, classic = false;
	float edge = 0, deckLeft = 0, tapeLeft = 0, barsLeft = 0, barsHeight = 0;
	int groupColumns = 5;
	using Positions = std::array<std::optional<Place>, COUNT>;
	struct Snapshot { Positions moved, chosen; };
	Positions moved{}, chosen{};
	std::optional<Snapshot> undo;

	void FitControls(bool barsStay) {
		// A saved corner map lifts even unsaved controls. The taller Classic card can
		// cover them although the map itself still fits. Fit never writes the profile.
		for (const Id id: {Id::Chat, Id::Ping}) {
			if (Has(id) && !Moved(id) && !Whole(id, !barsStay)) moved[At(id)] = Settle(id, PlaceOf(id));
		}
		if (Has(Id::Bars) && !Whole(Id::Bars)) moved[At(Id::Bars)] = Settle(Id::Bars, PlaceOf(Id::Bars));
	}

	// On a committed edit, resolve temporary controls from the same anchors as a
	// reload. Keep every explicit choice and leave a translated map's controls alone.
	void RefitAutomatic(bool movingMap = false) {
		const auto before = moved;
		for (const Id id: {Id::Chat, Id::Ping, Id::Bars}) {
			if (movingMap && id != Id::Bars) continue;
			if (Has(id) && !chosen[At(id)]) moved[At(id)].reset();
		}
		if (moved == before) return;
		FitControls(Moved(Id::Bars));
		for (const Id id: {Id::Chat, Id::Ping, Id::Bars}) {
			if (!Has(id)) continue;
			const bool fixed = chosen[At(id)] || (movingMap && id != Id::Bars);
			if (Whole(id) && (!fixed || moved[At(id)] == before[At(id)])) continue;
			moved = before;   // no safe fit without disturbing another choice
			return;
		}
	}

	static float MapHeight() { return SIZE.mapSide + SIZE.mapFrame; }
	float ScoreWidth() const { return W < 1500 ? 244 : 308; }
	std::array<float, 2> EcoSize() const { return classic ? std::array<float, 2>{448, 134} : std::array<float, 2>{332, 104}; }

	void Measure() {
		const bool roomy = W >= SIZE.roomy;
		edge = W > SIZE.wideOver ? SIZE.gap : 0;
		deckLeft = roomy ? std::max(222.0f, W / 2 - 560) : (W - 1124) / 2;
		tapeLeft = std::max(W / 2 - SIZE.tape / 2, roomy ? 482.0f : 260.0f);
		// the tall bars stand at the edge above the chat, or beside the map where that column is too short
		const float top = edge + EcoSize()[1] + 8, floor = H - MapHeight() - (edge + MapHeight() > deckLeft ? SIZE.deck : edge) - 74 - 46;
		const bool side = floor - top >= SIZE.barsLeast;
		barsLeft = edge + (side ? 4 : 232);
		barsHeight = std::min(SIZE.barsHeight, (side ? floor : H - SIZE.deck - 12) - top);
		groupColumns = roomy && W - deckLeft - 1136 < 5 * SIZE.groupsPitch ? 4 : 5;
	}

	bool Free(Id id, const Place& p, bool overBars = false) const {
		const Box b = BoxAt(id, p);
		const auto others = Others(id, overBars);
		return std::none_of(others.begin(), others.end(), [&](const Box& o) { return Meet(o, b); });
	}
	bool Inside(const Box& b) const { return b.x >= 0 && b.y >= 0 && b.x + b.w <= W && b.y + b.h <= H; }
	bool Whole(Id id, bool overBars = false) const {   // on the screen and clear of the others
		return Inside(BoxOf(id)) && Free(id, PlaceOf(id), overBars);
	}

	std::optional<Place> SettleOnce(Id id, const Place& p) const {
		const auto [w, h] = SizeOf(id, p.side);
		const float X = W - w, Y = H - h;
		const auto others = Others(id);
		const auto free = [&](float x, float y) {
			const Box b{x, y, w, h};
			return std::none_of(others.begin(), others.end(), [&](const Box& o) { return Meet(o, b); });
		};
		const auto lines = [&](float most, float size, auto low, auto length) {
			std::vector<float> out{0, most, edge, most - edge};
			for (const Box& o: others) for (const float v: {o.*low, o.*low + o.*length - size, o.*low - size, o.*low + o.*length}) out.push_back(v);
			std::erase_if(out, [&](float v) { return v < 0 || v > most; });
			return out;
		};
		const auto near = [](float v, const std::vector<float>& all) {
			const float best = *std::min_element(all.begin(), all.end(), [&](float a, float b) { return std::abs(v - a) < std::abs(v - b); });
			return std::abs(v - best) < SIZE.snap ? best : v;
		};
		auto xs = lines(X, w, &Box::x, &Box::w), ys = lines(Y, h, &Box::y, &Box::h);
		const float rawX = std::clamp(std::floor(p.x + 0.5f), 0.0f, X), rawY = std::clamp(std::floor(p.y + 0.5f), 0.0f, Y);
		const float atX = near(rawX, xs), atY = near(rawY, ys);
		if (free(atX, atY)) return Place{atX, atY, p.side};
		xs.insert(xs.begin(), {atX, rawX});
		ys.insert(ys.begin(), {atY, rawY});
		std::optional<Place> best;
		float least = 0;
		for (const float x: xs) for (const float y: ys) {
			const float d = std::hypot(x - rawX, y - rawY);
			if ((best && d >= least) || !free(x, y)) continue;
			best = Place{x, y, p.side};
			least = d;
		}
		return best;
	}

	static std::string_view Cut(std::string_view& text, char at) {   // the part before the sign; the text goes on after it
		const auto end = text.find(at);
		const auto out = text.substr(0, end);
		text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
		return out;
	}
	static bool Read(std::string_view word, float& out) {   // a plain number of tenths: no locale, nothing endless
		const bool minus = !word.empty() && word.front() == '-';
		if (minus) word.remove_prefix(1);
		const auto whole = Cut(word, '.');
		int a = 0, b = 0;
		const auto read = [](std::string_view digits, int& value) {
			const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), value);
			return !digits.empty() && digits.front() != '-' && error == std::errc() && end == digits.data() + digits.size();
		};
		if (!read(whole, a) || a > 100000 || word.size() > 1 || (!word.empty() && !read(word, b))) return false;
		out = (static_cast<float>(a) + static_cast<float>(b) / 10.0f) * (minus ? -1.0f : 1.0f);
		return true;
	}
	static std::string Text(float value) {
		const int tenths = static_cast<int>(std::lround(value * 10.0f));
		std::string out = (tenths < 0 ? "-" : "") + std::to_string(std::abs(tenths) / 10);
		if (tenths % 10 != 0) out += '.' + std::to_string(std::abs(tenths) % 10);
		return out;
	}
};

// ---- how a panel looks from where it stands

// A corner is cut where it stands free: not on the screen's edge and not against another panel. Free all round, two are cut: the
// one that points at the middle of the screen and the one across from it. Order: top left, top right, bottom right, bottom left.
inline std::array<bool, 4> CutCorners(const Box& b, const std::vector<Box>& others, float W, float H, bool always = false) {
	if (always) return {true, true, true, true};
	const std::array<std::array<float, 2>, 4> corner{{{b.x, b.y}, {b.x + b.w, b.y}, {b.x + b.w, b.y + b.h}, {b.x, b.y + b.h}}};
	std::array<bool, 4> cut{};
	for (std::size_t i = 0; i < cut.size(); ++i) {
		const auto [u, v] = corner[i];
		constexpr float EDGE = 1.0f, TOUCH = 1.5f;
		cut[i] = u > EDGE && v > EDGE && u < W - EDGE && v < H - EDGE && std::none_of(others.begin(), others.end(), [&](const Box& o) {
			return u > o.x - TOUCH && u < o.x + o.w + TOUCH && v > o.y - TOUCH && v < o.y + o.h + TOUCH;
		});
	}
	if (cut[0] && cut[1] && cut[2] && cut[3]) {
		const bool low = b.y + b.h / 2 > H / 2, left = b.x + b.w / 2 < W / 2;
		const std::size_t inner = low ? (left ? 1 : 0) : (left ? 2 : 3);
		for (std::size_t i = 0; i < cut.size(); ++i) cut[i] = i == inner || i == (inner + 2) % 4;
	}
	return cut;
}
// side by side, two panels share one edge line: this one reaches over its left neighbour's
inline bool SharesLeft(const Box& b, const std::vector<Box>& others) {
	return std::any_of(others.begin(), others.end(), [&](const Box& o) {
		return std::abs(o.x + o.w - b.x) < 1 && o.y <= b.y + 1 && o.y + o.h >= b.y + b.h - 1;
	});
}

// the bar that ends edit mode: a free place near the middle, never on a grip
inline Box EditBar(const Layout& layout) {
	constexpr float w = 480, h = 44;
	const float W = layout.Width(), H = layout.Height();
	std::vector<Box> all, grips;
	if (layout.Replay()) all.push_back({0, 0, 52, 48});
	layout.Each([&](Id id) {
		const Box b = layout.BoxOf(id);
		all.push_back(b);
		grips.push_back(id == Id::Res || id == Id::Groups || id == Id::Chat ? b : Box{b.x, b.y + b.h / 2 > H / 2 ? b.y : b.y + b.h - 18, b.w, 18});
	});
	const auto area = [](const Box& a, const Box& b) {
		return !Meet(a, b) ? 0.0f : (std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x)) * (std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y));
	};
	Box best;
	float least = -1;
	for (const float x: {W / 2 - w / 2, 0.0f, W - w, W / 4 - w / 2, W * 3 / 4 - w / 2}) for (float y = 60; y < H - h; y += 20) {
		const Box b{std::clamp(x, 0.0f, W - w), y, w, h};
		float n = std::abs(y - H * 0.36f) + std::abs(b.x - W / 2 + w / 2);
		for (const Box& o: all) n += area(o, b);
		for (const Box& g: grips) if (Meet(g, b)) { n += 1e6f; break; }
		if (least >= 0 && n >= least) continue;
		best = b;
		least = n;
	}
	return best;
}

} // namespace KT1::Core::HudPlaces

#endif
