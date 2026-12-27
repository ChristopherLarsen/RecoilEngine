/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The Bulkhead look's score: one line with a mark for each army, a gap between teams, and the place of one's own. No engine include.

#ifndef KT1_CORE_HUD_SCORE_LINE_H
#define KT1_CORE_HUD_SCORE_LINE_H

#include <array>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

namespace KT1::Core::HudScore {

struct Mark { int team = 0, side = 0; bool dead = false; std::optional<float> score = {}; };   // side: the allied team

// one's own army first, then its allies, then the other teams
inline bool MarkBefore(const Mark& a, const Mark& b, int own, int ownSide) {
	const auto rank = [&](const Mark& m) { return m.team == own ? 0 : m.side == ownSide ? 1 : 2; };   // DESIGN: the order
	if (rank(a) != rank(b)) return rank(a) < rank(b);
	return a.side != b.side ? a.side < b.side : a.team < b.team;
}

// Where a new team starts, for marks in that order. With every army for itself nothing sets them apart, but two are always apart.
inline std::vector<bool> TeamStarts(const std::vector<Mark>& marks) {
	std::vector<bool> out(marks.size());
	std::size_t teams = 0;
	for (std::size_t i = 0; i < marks.size(); ++i) {
		out[i] = i > 0 && marks[i].side != marks[i - 1].side;
		teams += i == 0 || out[i];
	}
	if (marks.size() > 2 && teams == marks.size()) out.assign(marks.size(), false);
	return out;
}

struct MarkSize { int width, gap, apart; };   // dp: a mark, between two, and what a new team adds to that

// The largest marks that fit in the room. DESIGN (the mock-up): 9 wide, 7 on a small screen; more armies make them narrower, down to 6.
inline MarkSize FitMarks(int marks, int teams, float room, bool small) {
	constexpr std::array<MarkSize, 7> SIZES{{{9, 4, 8}, {8, 3, 6}, {7, 2, 5}, {6, 2, 4}, {6, 2, 2}, {6, 1, 1}, {6, 1, 0}}};
	constexpr std::size_t SMALL = 2;
	for (std::size_t i = small ? SMALL : 0; i < SIZES.size(); ++i) {
		const auto& s = SIZES[i];
		if (static_cast<float>(marks * s.width + (marks - 1) * s.gap + (teams - 1) * s.apart) <= room) return s;
	}
	return SIZES.back();
}

// The place of an army among those still in the match, equal scores sharing one: the list shows no score for a beaten one.
// Nothing while a living army's score is withheld, or for one that is beaten itself.
inline std::optional<int> PlaceOf(const std::vector<Mark>& marks, int team) {
	const Mark* own = nullptr;
	for (const auto& m: marks) {
		if (!m.dead && !m.score) return std::nullopt;
		if (m.team == team) own = &m;
	}
	if (own == nullptr || own->dead) return std::nullopt;
	int place = 1;
	for (const auto& m: marks) if (!m.dead && *m.score > *own->score) ++place;
	return place;
}

// 412800 as "412,800"
inline std::string InThousands(float value) {
	const auto whole = static_cast<int64_t>(value);
	std::string out = std::to_string(std::abs(whole));
	for (std::size_t at = out.size(); at > 3; ) out.insert(at -= 3, ",");   // DESIGN: digits
	return (whole < 0 ? "-" : "") + out;
}

} // namespace KT1::Core::HudScore

#endif
