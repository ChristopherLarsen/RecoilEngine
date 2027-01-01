/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// HUD picture reuse in parts, engine-free: a picture brought up to date in its changed parts is the picture drawn anew.
// Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only DRAWHOST-PARTS

#include "../KT1Test.h"

#include "Game/KT1/Core/DrawHost/PictureParts.h"
#include "Game/KT1/Core/DrawHost/PictureReuse.h"

#include <optional>
#include <vector>

using namespace KT1::Core::DrawHost;

namespace {

constexpr int WIDE = 48, HIGH = 30;
constexpr PixelBox SCREEN{0, 0, WIDE, HIGH};

struct Dice {
	uint32_t s;
	int Below(int n) { s = s * 1664525u + 1013904223u; return static_cast<int>((s >> 8) % static_cast<uint32_t>(n)); }
};

struct Call {
	enum class Kind { Draw, Scissor, ScissorOff, MaskOn, ToMask, Move } kind = Kind::Draw;
	int shape = 0;            // Draw, ToMask: what; MaskOn: on or off; Move: how far to the right
	PixelBox box;
	bool operator==(const Call&) const = default;
};

// Each pixel remembers all that was drawn on it, in order: a wrong or missing layer shows.
struct Canvas {
	std::vector<uint64_t> pixels = std::vector<uint64_t>(WIDE * HIGH), mask = std::vector<uint64_t>(WIDE * HIGH);

	void Play(const std::vector<Call>& calls, const PixelBox& part) {
		PixelBox open = part;
		bool masked = false;
		int moved = 0;
		const auto each = [](const PixelBox& b, auto&& f) {
			for (int y = b.y0; y < b.y1; ++y) for (int x = b.x0; x < b.x1; ++x) f(static_cast<size_t>(y * WIDE + x));
		};
		each(part, [&](size_t p) { pixels[p] = 0; mask[p] = 0; });
		for (const Call& c : calls) {
			const PixelBox at = PixelBox{c.box.x0 + moved, c.box.y0, c.box.x1 + moved, c.box.y1}.Within(open);
			switch (c.kind) {
				case Call::Kind::Draw: each(at, [&](size_t p) { if (!masked || mask[p] % 2 == 0) pixels[p] = MixWord(pixels[p] + 1, static_cast<uint64_t>(c.shape)); }); break;
				case Call::Kind::Scissor: open = c.box.Within(part); break;
				case Call::Kind::ScissorOff: open = part; break;
				case Call::Kind::MaskOn: masked = c.shape != 0; break;
				case Call::Kind::ToMask: each(at, [&](size_t p) { mask[p] = MixWord(mask[p] + 1, static_cast<uint64_t>(c.shape)); }); break;
				case Call::Kind::Move: moved = c.shape; break;
			}
		}
	}
};

std::vector<PicturePiece> Pieces(const std::vector<Call>& calls) {
	PieceList list(SCREEN);
	for (const Call& c : calls) {
		uint64_t shape = MixWord(MIX_START, static_cast<uint64_t>(c.shape));
		for (const int v : {c.box.x0, c.box.y0, c.box.x1, c.box.y1}) shape = MixWord(shape, static_cast<uint32_t>(v));
		switch (c.kind) {
			case Call::Kind::Draw: list.Draw(shape, c.box); break;
			case Call::Kind::Scissor: list.Scissor(c.box); break;
			case Call::Kind::ScissorOff: list.ScissorOff(); break;
			case Call::Kind::MaskOn: list.MaskOn(c.shape != 0); break;
			case Call::Kind::ToMask: list.ToMask(shape); break;
			case Call::Kind::Move: list.Transform(c.shape != 0 ? std::optional<uint64_t>(static_cast<uint64_t>(c.shape)) : std::nullopt); break;
		}
	}
	return list.Pieces();
}

Call Any(Dice& dice) {
	Call c;
	const int kind = dice.Below(20);
	c.kind = kind < 14 ? Call::Kind::Draw : kind == 14 ? Call::Kind::Scissor : kind == 15 ? Call::Kind::ScissorOff
		: kind == 16 ? Call::Kind::MaskOn : kind == 17 ? Call::Kind::ToMask : kind == 18 ? Call::Kind::Move : Call::Kind::Draw;
	c.shape = c.kind == Call::Kind::MaskOn || c.kind == Call::Kind::Move ? dice.Below(2) * 3 : dice.Below(9);
	const int x = dice.Below(WIDE + 6) - 6, y = dice.Below(HIGH + 6) - 6;
	c.box = {x, y, x + 1 + dice.Below(9), y + 1 + dice.Below(7)};
	return c;
}

} // namespace

KT1_CASE("DRAWHOST-PARTS-RANDOM", "a picture redrawn in its changed parts is the one drawn anew, whatever the frames change") {
	Dice dice{7};
	std::vector<Call> calls;
	for (int i = 0; i < 40; ++i) calls.push_back(Any(dice));
	Canvas kept;
	kept.Play(calls, SCREEN);
	int partly = 0, full = 0, small = 0;
	bool right = true;
	for (int frame = 0; frame < 6000; ++frame) {
		const auto before = calls;
		for (int n = dice.Below(4); n > 0; --n) {
			const size_t at = static_cast<size_t>(dice.Below(static_cast<int>(calls.size())));
			switch (dice.Below(5)) {
				case 0: calls[at] = Any(dice); break;
				case 1: if (calls.size() < 60) calls.insert(calls.begin() + static_cast<std::ptrdiff_t>(at), Any(dice)); break;
				case 2: if (calls.size() > 20) calls.erase(calls.begin() + static_cast<std::ptrdiff_t>(at)); break;
				case 3: std::swap(calls[at], calls[static_cast<size_t>(dice.Below(static_cast<int>(calls.size())))]); break;
				default: calls[at].shape = calls[at].kind == Call::Kind::Draw ? dice.Below(9) : calls[at].shape; break;
			}
		}
		const auto parts = ChangedParts(Pieces(before), Pieces(calls), SCREEN, 1 + static_cast<size_t>(dice.Below(6)), 0.6f);
		if (parts) {
			int64_t area = 0;
			for (const PixelBox& part : *parts) {
				kept.Play(calls, part);
				area += part.Area();
			}
			++partly;
			small += area < SCREEN.Area() / 4;
		} else {
			kept.Play(calls, SCREEN);
			++full;
		}
		Canvas anew;
		anew.Play(calls, SCREEN);
		right = right && kept.pixels == anew.pixels;
	}
	KT1_CHECK(right);
	KT1_CHECK(partly > 1000 && full > 10 && small > 500);   // the cases above did happen
}

KT1_CASE("DRAWHOST-PARTS-SMALL", "a tile that pulses and a figure that changes are redrawn where they are, and nowhere else") {
	const auto frame = [](int pulse, int figure) {
		return std::vector<PicturePiece>{{1, {0, 0, 40, 5}}, {100u + static_cast<uint64_t>(figure), {2, 1, 6, 4}}, {2, {0, 20, 48, 30}},
			{200u + static_cast<uint64_t>(pulse), {20, 22, 26, 28}}, {3, {21, 23, 25, 27}}};
	};
	const auto parts = ChangedParts(frame(1, 1), frame(2, 2), SCREEN, 8, 0.5f);
	KT1_CHECK(parts && parts->size() == 2);
	KT1_CHECK((parts && (*parts)[0] == PixelBox{2, 1, 6, 4} && (*parts)[1] == PixelBox{20, 22, 26, 28}));
	const auto none = ChangedParts(frame(1, 1), frame(1, 1), SCREEN, 8, 0.5f);
	KT1_CHECK(none && none->empty());
	KT1_CHECK((!ChangedParts({}, {{9, SCREEN}}, SCREEN, 8, 0.5f)));   // all of it
	// one that goes and one that comes: both places
	auto less = frame(1, 1);
	less.erase(less.begin() + 1);
	const auto gone = ChangedParts(frame(1, 1), less, SCREEN, 8, 0.5f);
	KT1_CHECK((gone && gone->size() == 1 && (*gone)[0] == PixelBox{2, 1, 6, 4}));
	// two that lie on each other and change places
	const auto swapped = ChangedParts({{1, {0, 0, 4, 4}}, {2, {2, 2, 6, 6}}}, {{2, {2, 2, 6, 6}}, {1, {0, 0, 4, 4}}}, SCREEN, 8, 0.5f);
	KT1_CHECK(swapped && !swapped->empty());
}

KT1_CASE("DRAWHOST-PARTS-HOLD", "with parts a call that differs draws nothing until the end; what cannot wait still draws the frame at once") {
	using Reuse = PictureReuse<int>;
	Reuse reuse;
	std::vector<int> drawn;
	int asked = 0;
	bool can = true;
	const auto draw = [&](int call) { drawn.push_back(call); };
	const auto parts = [&](const std::vector<int>& before, const std::vector<int>& now) { ++asked; return can && before.size() == now.size(); };
	const auto Frame = [&](const std::vector<int>& calls, bool allowed = true) {
		drawn.clear();
		reuse.Begin(allowed, true);
		for (const int call : calls) reuse.Add(call, draw);
		return reuse.End(draw, parts);
	};
	KT1_CHECK(Frame({1, 2, 3}) == Reuse::Shown::Anew && drawn.size() == 3 && asked == 0);   // there was no picture
	KT1_CHECK(Frame({1, 2, 3}) == Reuse::Shown::Kept && drawn.empty() && asked == 0);
	KT1_CHECK(Frame({1, 4, 3}) == Reuse::Shown::Parts && drawn.empty() && asked == 1);
	KT1_CHECK(Frame({1, 4, 3}) == Reuse::Shown::Kept);                                      // the next frame compares with that one
	KT1_CHECK(Frame({1, 2, 3}) == Reuse::Shown::Parts && asked == 2);
	KT1_CHECK(Frame({1, 2}) == Reuse::Shown::Anew && (drawn == std::vector<int>{1, 2}) && asked == 3);
	can = false;
	KT1_CHECK(Frame({5, 2}) == Reuse::Shown::Anew && (drawn == std::vector<int>{5, 2}));
	can = true;
	asked = 0;
	drawn.clear();                                    // a held shape goes away halfway: all is drawn, once
	reuse.Begin(true, true);
	reuse.Add(6, draw);
	reuse.DrawHeld(draw);
	reuse.Add(2, draw);
	KT1_CHECK(reuse.End(draw, parts) == Reuse::Shown::Anew && (drawn == std::vector<int>{6, 2}) && asked == 0);
	KT1_CHECK(Frame({6, 2}) == Reuse::Shown::Kept);
	reuse.Forget();
	KT1_CHECK(Frame({6, 2}) == Reuse::Shown::Anew && drawn.size() == 2);
	KT1_CHECK(Frame({6, 2}, false) == Reuse::Shown::Anew);
	KT1_CHECK(Frame({6, 2}) == Reuse::Shown::Anew && asked == 0);
}
