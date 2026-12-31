/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace KT1::Core::DrawHost {
	// Decides whether the picture of the last frame can stand for this one: it can when both frames make the same calls.
	// Calls are held back while they repeat the last frame's; the first one that differs draws the held ones and then itself.
	// Call needs ==, and two equal calls must draw the same. draw(call) makes one call for real.
	template<typename Call>
	class PictureReuse {
	public:
		enum class Shown { Kept, Parts, Anew };
		// gather: a call that differs does not end the holding; End then offers both frames' calls to draw only the parts.
		void Begin(bool allowed, bool gather = false) {
			gathering = gather;
			differs = false;
			calls.clear();
			change = SIZE_MAX;
			holding = allowed && lastValid;
			keep = allowed;
		}
		template<typename Draw> void Add(const Call& call, Draw&& draw) {
			const size_t at = calls.size();
			if (holding && !(at < last.size() && last[at] == call)) {
				if (change == SIZE_MAX) change = at;
				differs = true;
				if (!gathering) DrawHeld(draw);
			}
			calls.push_back(call);
			if (!holding) draw(calls.back());
		}
		// For the log, after End: this frame's calls and the last one's, and the first call that differed (SIZE_MAX: none did
		// while held, so the frame was forgotten or only its length changed).
		const std::vector<Call>& Now() const { return last; }
		const std::vector<Call>& Before() const { return calls; }
		size_t Change() const { return change; }
		// From here on this frame draws at once: something the held calls need is about to change.
		template<typename Draw> void DrawHeld(Draw&& draw) {
			if (!holding) return;
			holding = false;
			for (const Call& call : calls) draw(call);
		}
		// True while a call of this frame is still held back that wants(call): what it draws must stay until it is drawn.
		template<typename Wants> bool Holds(Wants&& wants) const { return holding && std::any_of(calls.begin(), calls.end(), wants); }
		// The next frame cannot compare itself with this one (or with the last one, between frames).
		void Forget() { keep = lastValid = false; }
		// True: nothing was drawn and the last picture is this frame's.
		template<typename Draw> bool End(Draw&& draw) {
			return End(draw, [](const auto&, const auto&) { return false; }) == Shown::Kept;
		}
		// parts(before, now) makes the last picture this frame's and returns true, or draws nothing and returns false.
		template<typename Draw, typename Parts> Shown End(Draw&& draw, Parts&& parts) {
			if (holding && !differs && calls.size() == last.size()) return Shown::Kept;
			Shown out = Shown::Anew;
			if (holding && gathering && parts(last, calls)) {
				holding = false;
				out = Shown::Parts;
			}
			DrawHeld(draw);
			std::swap(calls, last);
			lastValid = keep;
			return out;
		}
	private:
		std::vector<Call> calls, last;
		size_t change = SIZE_MAX;
		bool lastValid = false, holding = false, keep = false, gathering = false, differs = false;
	};
}
