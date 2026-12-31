/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// HUD picture reuse, KT1HudRedrawParts: which parts of the kept picture must be drawn anew when some calls changed.
// No engine include.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace KT1::Core::DrawHost {

	// Mixes one word into a hash. For a given word the step is one to one, so two inputs that differ in one word never meet.
	inline uint64_t MixWord(uint64_t hash, uint64_t word) {
		hash = (hash ^ word) * 1099511628211ull;
		return hash ^ (hash >> 32);
	}
	inline constexpr uint64_t MIX_START = 14695981039346656037ull;

	// pixels, from the left and the top; x1 and y1 lie outside
	struct PixelBox {
		int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
		bool Empty() const { return x1 <= x0 || y1 <= y0; }
		int64_t Area() const { return Empty() ? 0 : static_cast<int64_t>(x1 - x0) * (y1 - y0); }
		bool Meets(const PixelBox& o) const { return !Empty() && !o.Empty() && x0 < o.x1 && o.x0 < x1 && y0 < o.y1 && o.y0 < y1; }
		PixelBox Within(const PixelBox& o) const {
			const PixelBox out{std::max(x0, o.x0), std::max(y0, o.y0), std::min(x1, o.x1), std::min(y1, o.y1)};
			return out.Empty() ? PixelBox{} : out;
		}
		PixelBox With(const PixelBox& o) const {
			if (Empty()) return o;
			if (o.Empty()) return *this;
			return {std::min(x0, o.x0), std::min(y0, o.y0), std::max(x1, o.x1), std::max(y1, o.y1)};
		}
		bool operator==(const PixelBox&) const = default;
	};

	// One thing drawn: `look` names all that decides its pixels, and it changes none outside `box`.
	struct PicturePiece {
		uint64_t look = 0;
		PixelBox box;
	};

	// Turns a frame's calls into its pieces: each takes the scissor, the clip mask and the transform that hold when it is drawn.
	class PieceList {
	public:
		explicit PieceList(const PixelBox& screen): screen(screen), scissor(screen) {}

		void Scissor(const PixelBox& region) { scissor = region.Within(screen); }
		void ScissorOff() { scissor = screen; }
		void Transform(std::optional<uint64_t> matrix) { transform = matrix; }
		void MaskOn(bool on) { masked = on; }
		// The mask is what all the calls that wrote to it made of it. A clear leaves what lies outside the scissor, so
		// none of them starts it over.
		void ToMask(uint64_t shape) {
			mask = MixWord(MixWord(mask, shape), Around());
		}
		void Draw(uint64_t shape, const PixelBox& box) {
			PicturePiece piece;
			piece.box = transform ? scissor : box.Within(scissor);   // where a transform puts it is not worked out
			if (piece.box.Empty()) return;
			piece.look = MixWord(MixWord(MixWord(MIX_START, shape), Around()), masked ? mask : 0);
			pieces.push_back(piece);
		}
		const std::vector<PicturePiece>& Pieces() const { return pieces; }

	private:
		uint64_t Around() const {
			uint64_t out = MixWord(MixWord(MIX_START, transform ? 1 : 0), transform.value_or(0));
			for (const int v : {scissor.x0, scissor.y0, scissor.x1, scissor.y1}) out = MixWord(out, static_cast<uint32_t>(v));
			return out;
		}
		PixelBox screen, scissor;
		std::optional<uint64_t> transform;
		bool masked = false;
		uint64_t mask = MIX_START;
		std::vector<PicturePiece> pieces;
	};

	// The parts of the picture `before` that must be drawn anew to get the picture `now`; nothing: draw all of it anew.
	// Pieces are matched in their order. Outside the parts every pixel is covered by the same pieces in the same order, so
	// it stays as it is.
	inline std::optional<std::vector<PixelBox>> ChangedParts(const std::vector<PicturePiece>& before,
			const std::vector<PicturePiece>& now, const PixelBox& screen, size_t mostParts, float mostShare) {
		std::vector<PixelBox> parts;
		const auto take = [&](PixelBox box) {
			for (size_t i = 0; i < parts.size();) {
				if (!parts[i].Meets(box)) { ++i; continue; }
				box = box.With(parts[i]);
				parts.erase(parts.begin() + static_cast<std::ptrdiff_t>(i));
				i = 0;                               // the larger box may meet one passed over
			}
			parts.push_back(box);
		};
		const auto same = [](const PicturePiece& a, const PicturePiece& b) { return a.look == b.look && a.box == b.box; };

		size_t from = 0, endBefore = before.size(), endNow = now.size();
		while (from < endBefore && from < endNow && same(before[from], now[from])) ++from;
		while (endBefore > from && endNow > from && same(before[endBefore - 1], now[endNow - 1])) { --endBefore; --endNow; }

		if (endBefore == endNow) {
			for (size_t i = from; i < endNow; ++i) {
				if (same(before[i], now[i])) continue;
				take(before[i].box);
				take(now[i].box);
			}
		} else {
			constexpr size_t AHEAD = 64;             // DESIGN: pieces looked through for the next match
			size_t at = from;
			for (size_t i = from; i < endNow; ++i) {
				size_t found = at;
				const size_t stop = std::min(endBefore, at + AHEAD);
				while (found < stop && !same(before[found], now[i])) ++found;
				if (found == stop) { take(now[i].box); continue; }
				for (; at < found; ++at) take(before[at].box);
				++at;
			}
			for (; at < endBefore; ++at) take(before[at].box);
		}

		while (parts.size() > std::max<size_t>(mostParts, 1)) {   // join the two that add the least
			size_t a = 0, b = 1;
			int64_t least = INT64_MAX;
			for (size_t i = 0; i < parts.size(); ++i)
				for (size_t j = i + 1; j < parts.size(); ++j) {
					const int64_t more = parts[i].With(parts[j]).Area() - parts[i].Area() - parts[j].Area();
					if (more < least) { least = more; a = i; b = j; }
				}
			const PixelBox joined = parts[a].With(parts[b]);
			parts.erase(parts.begin() + static_cast<std::ptrdiff_t>(b));
			parts.erase(parts.begin() + static_cast<std::ptrdiff_t>(a));
			take(joined);
		}
		int64_t area = 0;
		for (const PixelBox& p : parts) area += p.Area();
		if (static_cast<double>(area) > static_cast<double>(mostShare) * static_cast<double>(screen.Area())) return std::nullopt;
		return parts;
	}
}
