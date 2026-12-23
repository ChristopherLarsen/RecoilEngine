/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 multiplayer stress harness: a mock player's orders on their way over the network, and what the meter counts of them.
// No engine include. Host/MockPlayers.cpp is the engine side; game-build docs/net/HARNESS.md is the doc.

#ifndef KT1_CORE_MOCKPLAYERS_OUTBOX_H
#define KT1_CORE_MOCKPLAYERS_OUTBOX_H

#include <algorithm>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::MockPlayers {

// off: no mock players. net: the orders go over the network. sim: every client gives them by itself, as for a computer army.
enum class Mode { Off, Net, Sim };
inline Mode ModeOf(std::string_view text) {
	if (text == "1" || text == "net") return Mode::Net;
	return text == "sim" ? Mode::Sim : Mode::Off;
}

struct Order {
	int32_t unit = 0, cmd = 0;
	uint8_t opts = 0;
	std::vector<float> params;
	bool SameAs(const Order& o) const { return cmd == o.cmd && opts == o.opts && params == o.params; }
};

// One packet: one order for one or more units, as a player's order for a selection.
struct Batch {
	Order order;                    // of its first unit
	std::vector<int32_t> units;
};

inline constexpr std::size_t UNITS_PER_BATCH = 1000;   // DESIGN: 2 bytes each; the engine refuses a packet over 8192 bytes

// Neighbours with one order become one batch. A unit named twice starts a new batch, so each unit's orders keep their order.
inline std::vector<Batch> Group(const std::vector<Order>& orders) {
	std::vector<Batch> out;
	for (const auto& o: orders) {
		if (out.empty() || !out.back().order.SameAs(o) || out.back().units.size() >= UNITS_PER_BATCH
				|| std::find(out.back().units.begin(), out.back().units.end(), o.unit) != out.back().units.end())
			out.push_back({o, {}});
		out.back().units.push_back(o.unit);
	}
	return out;
}

// Smallest, mean and largest of the values since the last Take.
class Spread {
public:
	void Add(float v) {
		low = count == 0 ? v : std::min(low, v);
		high = count == 0 ? v : std::max(high, v);
		sum += v;
		++count;
	}
	int32_t Count() const { return count; }
	float Low() const { return low; }
	float High() const { return high; }
	float Mean() const { return count == 0 ? 0.0f : sum / static_cast<float>(count); }
	void Clear() { *this = {}; }

private:
	float low = 0, high = 0, sum = 0;
	int32_t count = 0;
};

// When each batch left and when it came back to be carried out. The connection keeps packets in order, so one that comes
// back before an older one means that the server threw the older one away.
class OrderClock {
public:
	void Sent(const Batch& b, int64_t ms) { waiting.push_back({b.units.front(), static_cast<int32_t>(b.units.size()), b.order.cmd, ms}); }
	// the delay in ms; negative: this process did not send it (it came back from before a rejoin)
	int64_t Arrived(int32_t firstUnit, int32_t units, int32_t cmd, int64_t ms) {
		const auto it = std::find_if(waiting.begin(), waiting.end(),
			[&](const Entry& e) { return e.unit == firstUnit && e.units == units && e.cmd == cmd; });
		if (it == waiting.end()) return -1;
		const int64_t delay = ms - it->ms;
		lost += static_cast<int32_t>(it - waiting.begin());
		waiting.erase(waiting.begin(), it + 1);
		return delay;
	}
	int32_t Waiting() const { return static_cast<int32_t>(waiting.size()); }
	int32_t Lost() const { return lost; }
	int64_t OldestSince() const { return waiting.empty() ? -1 : waiting.front().ms; }

private:
	struct Entry { int32_t unit, units, cmd; int64_t ms; };
	std::deque<Entry> waiting;
	int32_t lost = 0;
};

// A player who comes back plays the match again from the start at full speed. The orders of that time are already in the
// match, so none is sent until the process has caught up.
class CatchUp {
public:
	explicit CatchUp(int32_t stepsPerSecond): away(3 * stepsPerSecond), close(stepsPerSecond / 3), first(2 * stepsPerSecond) {}   // DESIGN
	void ServerFrame(int32_t server, int32_t mine) {
		target = std::max(target, server);
		if (!seen && server > mine + away) behind = true;
		seen = true;
	}
	// after each step: how many steps wait to be played. True: it caught up in this step.
	bool Step(int32_t mine, int32_t queued) {
		if (mine <= first && queued > away) behind = true;
		if (!behind || mine < target || queued > close) return false;
		behind = false;
		return true;
	}
	bool Behind() const { return behind; }

private:
	int32_t away, close, first;      // steps: 3 s behind, a third of a second, the first 2 s
	int32_t target = 0;
	bool behind = false, seen = false;
};

// "<step>:<player name>" of the option that plants a difference, which proves that the check finds one.
struct Planted { int32_t frame = -1; std::string player; };
inline Planted PlantedOf(const std::string& text) {
	const auto at = text.find(':');
	if (at == std::string::npos || at == 0 || at > 8 || text.find_first_not_of("0123456789") != at) return {};   // DESIGN: 8 digits
	return {static_cast<int32_t>(std::stol(text.substr(0, at))), text.substr(at + 1)};
}

} // namespace KT1::Core::MockPlayers

#endif
