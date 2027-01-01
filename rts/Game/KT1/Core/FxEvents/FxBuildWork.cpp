/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the build work rules (gamedata/fx_build_logic.lua L.Task, L.InReach, L.NanoPiece), which the synced
// side needs to publish BuildSample. No engine include.
// Construction sound scheduling follows the same builder selection in the audio manager.

#include "Game/KT1/Core/FxEvents/FxBuildWork.h"

#include <algorithm>
#include <cctype>

namespace KT1::Core::Fx {

namespace {

constexpr int32_t ENGINE_CMD_REPAIR = 40;        // DESIGN: the engine's CMD_REPAIR (Sim/Units/CommandAI/Command.h)
constexpr int32_t ENGINE_CMD_RECLAIM = 90;       // DESIGN: the engine's CMD_RECLAIM
constexpr int32_t ENGINE_CMD_CAPTURE = 130;      // DESIGN: the engine's CMD_CAPTURE

char Lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

bool Contains(std::string_view name, std::string_view part) {
	return std::search(name.begin(), name.end(), part.begin(), part.end(),
		[](char a, char b) { return Lower(a) == b; }) != name.end();
}

bool Before(std::string_view a, std::string_view b) {
	return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
		[](char x, char y) { return static_cast<unsigned char>(Lower(x)) < static_cast<unsigned char>(Lower(y)); });
}

// the rank of the first of the "+" separated name parts that the name holds; -1: none
int32_t RankOf(std::string_view parts, std::string_view name) {
	for (int32_t rank = 0; !parts.empty(); ++rank) {
		const size_t plus = parts.find('+');
		const std::string_view part = parts.substr(0, plus);
		const bool whole = part.starts_with('=');   // "=x": the piece named x, not each name with x in it
		if (!part.empty() && (whole ? name == part.substr(1) : Contains(name, part))) return rank;
		if (plus == std::string_view::npos) break;
		parts.remove_prefix(plus + 1);
	}
	return -1;
}

int32_t NanoRank(const BuildWorkConfig& c, std::string_view name) {
	return RankOf(c.nano_skip, name) >= 0 ? -1 : RankOf(c.nano_names, name);
}

} // namespace

BuildTarget TargetOf(const BuilderOrder& order, int32_t maxUnits) {
	if (order.paused) return {};   // DS-000073: the original ends a paused builder's effects and starts them again after
	if (order.building >= 0)
		return {true, order.command == ENGINE_CMD_REPAIR ? BuildWork::Repair : BuildWork::Build, order.building, false};
	// no command, no target, or an area order (no single target yet)
	if (order.command == 0 || order.parameter < 0 || order.parameters > 1) return {};
	if (order.command == ENGINE_CMD_RECLAIM) {
		if (order.parameter >= maxUnits) return {true, BuildWork::Reclaim, order.parameter - maxUnits, true};
		return {true, BuildWork::Reclaim, order.parameter, false};
	}
	if (order.command == ENGINE_CMD_REPAIR) return {true, BuildWork::Repair, order.parameter, false};
	if (order.command == ENGINE_CMD_CAPTURE) return {true, BuildWork::Capture, order.parameter, false};
	return {};
}

bool InReach(const BuildWorkConfig& c, float distance, float buildDistance, float targetRadius) {
	return distance <= buildDistance + targetRadius + c.range_slack;
}

int32_t NanoPiece(const BuildWorkConfig& c, std::span<const std::string_view> pieces) {
	int32_t best = -1, bestRank = -1;
	for (size_t i = 0; i < pieces.size(); ++i) {
		const int32_t rank = NanoRank(c, pieces[i]);
		if (rank < 0) continue;
		if (best < 0 || rank < bestRank || (rank == bestRank && Before(pieces[i], pieces[best]))) {
			best = static_cast<int32_t>(i);
			bestRank = rank;
		}
	}
	return best;
}

int32_t NanoPieces(const BuildWorkConfig& c, std::span<const std::string_view> pieces, std::span<int32_t> out) {
	const int32_t first = NanoPiece(c, pieces);
	if (first < 0 || out.empty()) return 0;
	const int32_t rank = NanoRank(c, pieces[first]);
	std::vector<int32_t> all;
	for (size_t i = 0; i < pieces.size(); ++i)
		if (NanoRank(c, pieces[i]) == rank) all.push_back(static_cast<int32_t>(i));
	std::stable_sort(all.begin(), all.end(), [&](int32_t a, int32_t b) { return Before(pieces[a], pieces[b]); });
	const size_t n = std::min(all.size(), out.size());
	std::copy_n(all.begin(), n, out.begin());
	return static_cast<int32_t>(n);
}

void LoopsDue(const BuildWorkConfig& config, std::vector<LoopState>& state,
	std::span<const WorkingBuilder> working, float now, std::vector<int32_t>& due) {
	std::vector<WorkingBuilder> heard(working.begin(), working.end());
	std::stable_sort(heard.begin(), heard.end(), [](const auto& a, const auto& b) {
		return a.distance < b.distance;
	});
	heard.resize(std::min(heard.size(), static_cast<std::size_t>(std::max(config.hear_max, 0))));
	state.erase(std::remove_if(state.begin(), state.end(), [&](const auto& loop) {
		return std::none_of(heard.begin(), heard.end(), [&](const auto& builder) { return builder.unit == loop.unit; });
	}), state.end());

	due.clear();
	for (const auto& builder : heard) {
		auto loop = std::find_if(state.begin(), state.end(),
			[&](const auto& item) { return item.unit == builder.unit; });
		if (loop == state.end()) {
			loop = state.insert(state.end(), {builder.unit, now});
		}
		if (now >= loop->due)
			due.push_back(builder.unit);
	}
}

float NextLoopDeadline(float now, float lengthS, float minimum, float overlap) {
	return now + std::max(minimum, lengthS * overlap);
}

void LoopNext(const BuildWorkConfig& config, std::vector<LoopState>& state, int32_t unit, float now, float lengthS) {
	const auto next = NextLoopDeadline(now, lengthS, config.loop_min_s, config.loop_overlap);
	const auto incumbent = std::find_if(state.begin(), state.end(), [unit](const auto& item) { return item.unit == unit; });
	if (incumbent == state.end())
		state.push_back({unit, next});
	else
		incumbent->due = next;
}

} // namespace KT1::Core::Fx
