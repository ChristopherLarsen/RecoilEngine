/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <array>
#include <map>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>

namespace KT1::Core::HudUnitPanel {

// Selection/layout changes must replace the portrait immediately, but cannot
// trigger another full roster scan before the next quarter-second boundary.
class SummaryClock {
	static constexpr float INTERVAL = 0.25f;   // DESIGN: Bulkhead, four aggregate passes per second
	float since = INTERVAL;
public:
	enum class Pass { Skip, Portrait, Totals };
	Pass Tick(float dt, bool changed) {
		since += dt;
		if (since < INTERVAL) return changed ? Pass::Portrait : Pass::Skip;
		since = 0.0f;
		return Pass::Totals;
	}
};

// the card says every state as a sentence does: "Idle", beside "Building" and "Stalled"
inline std::string Capital(std::string text) {
	if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] = static_cast<char>(text[0] - 'a' + 'A');
	return text;
}
// A line of the Bulkhead card has room for 25 letters at its full size; longer ones are written smaller, never cut (bulkhead.rcss .fit1 to .fit3)
inline std::string FitClass(std::string_view line) {
	constexpr int FULL = 25, SMALLER = 31, SMALL = 35;   // DESIGN: letters
	const auto letters = std::count_if(line.begin(), line.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; });
	return letters > SMALL ? "fit3" : letters > SMALLER ? "fit2" : letters > FULL ? "fit1" : "";
}

enum class Task { Attack, Move, Patrol, Assist, Reclaim, Repair, Capture, Build, Forming, Hold, Active, Idle, Unknown, None };   // None: no orders or work of its own, no word

struct Summary {
	static constexpr std::array names{"attacking", "moving", "patrolling", "assisting", "reclaiming", "repairing", "capturing",
		"building", "under construction", "waiting", "active", "idle", "unknown"};
	std::array<int, names.size()> tasks{};
	int kills = 0, veterans = 0, level = 0;
	void Add(Task task, int scored, int rank) {
		if (task != Task::None) ++tasks[static_cast<size_t>(task)];
		kills += std::max(0, scored);
		if (rank > 0) ++veterans;
		level = std::max(rank, level);
	}
	std::string ActivityLine(bool single) const {
		std::array<size_t, names.size()> order;
		std::iota(order.begin(), order.end(), 0);
		std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
			return tasks[a] != tasks[b] ? tasks[a] > tasks[b] : a < b;
		});
		std::string line;
		for (const auto i: order) {
			if (!tasks[i]) break;
			if (!line.empty()) line += ", ";
			if (!single) line += std::to_string(tasks[i]) + " ";
			line += names[i];
		}
		return line;
	}
	std::string Chevrons() const {
		std::string out;
		for (int i = 0; i < 5; ++i)   // DESIGN: five ranks, Bulkhead R12
			out += std::string("<span class=\"uc-chevron") + (i < level ? " lit" : "") + "\">^</span>";
		return out;
	}
};

// A send-off alone can also be an orbital transfer. Ordinary factories signal
// handoff; mobile builders signal only completion, even for stored aircraft.
class FactoryOutput {
	struct Counter { unsigned life; int count = 0; bool complete = false; };
	struct Origin { int factory; unsigned life; bool mobile; };
	std::map<int, Counter> counters;
	std::map<int, Origin> started;
	unsigned generation = 0;
public:
	void Forget(int id) { counters.erase(id); started.erase(id); }
	void CreatedFactory(int id) { counters[id] = {++generation, 0, true}; }
	void Started(int product, int factory, bool mobile = false) {
		auto it = counters.find(factory);
		if (it == counters.end()) it = counters.emplace(factory, Counter{++generation}).first;
		started[product] = {factory, it->second.life, mobile};
	}
	void Finished(int product) { Complete(product, std::nullopt); }
	void Sent(int product, int factory) { Complete(product, factory); }
	struct Total { int count; bool complete; };
	Total Read(int factory) const {
		const auto it = counters.find(factory);
		return it == counters.end() ? Total{0, false} : Total{it->second.count, it->second.complete};
	}
private:
	void Complete(int product, std::optional<int> sender) {
		const auto child = started.find(product);
		if (child == started.end()) return;
		const Origin origin = child->second;
		if (origin.mobile ? sender.has_value() : sender != origin.factory) return;
		const auto counter = counters.find(origin.factory);
		if (counter != counters.end() && counter->second.life == origin.life) ++counter->second.count;
		started.erase(child);
	}
};

} // namespace KT1::Core::HudUnitPanel
