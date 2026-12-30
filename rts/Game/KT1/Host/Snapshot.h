/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: Snapshot<T>, the draw-facing per-unit data a sim system publishes once per step (game-build
// docs/engine/LUA-FREE-PLAN.md 2.2 principle 8 and 8.1 contract 1). No engine include: tested engine-free.
//
// It holds the current and the previous step's values and both step numbers, so a draw system can blend between two steps
// or extrapolate from the current one (which of the two is NEW-ENGINE-PLAN's choice).
//
// Publisher (sim side):  Begin(step); Put(id, serial, value) for every unit it owns; Commit().
//                        Put calls may be spread over several calls (a sliced step): they touch only a third buffer, so a
//                        reader keeps seeing the last two committed steps until Commit.
// Reader (draw side):    Current(id), Previous(id), Step(), PrevStep(), Ids().
// Commit is the one moment publisher and reader must not run at once (the sync point of a later threaded sim).
//
// Carry mode (SetCarry before Init; RND-003-A, 2026-12-05): values stay from step to step. The publisher Puts only what
// changed and Removes what is gone; Begin brings the write buffer up to date by replaying the last two steps' changes
// from the current buffer, so a step costs its changes, not its whole table. Ids() is then in no particular order.
//
// `serial` tells two units apart that had the same id one after the other: Previous returns nothing for a new serial, so a
// reused id never blends from the dead unit's place.

#ifndef KT1_HOST_SNAPSHOT_H
#define KT1_HOST_SNAPSHOT_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace KT1 {

template<typename T>
class Snapshot {
public:
	void SetCarry(bool on) { carry = on; }
	bool Carry() const { return carry; }

	// ids 0 .. capacity - 1; every allocation happens here
	void Init(int capacity) {
		cap = std::max(capacity, 0);
		for (Buffer& b : buffers) b.Init(cap, carry);
		for (auto& l : changed) l.clear();
		building.clear();
		cur = 0; prev = 1; write = 2;
		open = false;
		commits = 0;
	}

	void Begin(int step) {
		Buffer& b = buffers[write];
		if (carry) {
			const Buffer& c = buffers[cur];
			for (const auto& l : changed) {   // the write buffer is two commits old
				for (const int id : l) {
					if (c.Has(id)) b.CarryPut(id, c.serials[id], c.values[id]);
					else b.CarryRemove(id);
				}
			}
			b.step = step;
			building.clear();
		} else {
			b.Open(step);
		}
		open = true;
	}

	// carry mode: the id is gone from this step on
	void Remove(int id) {
		if (!open || !carry || id < 0 || id >= cap) return;
		buffers[write].CarryRemove(id);
		building.push_back(id);
	}

	// ignored outside Begin .. Commit and for an id out of range; a second Put of an id replaces the first
	void Put(int id, uint32_t serial, const T& value) {
		if (!open || id < 0 || id >= cap) return;
		if (carry) {
			buffers[write].CarryPut(id, serial, value);
			building.push_back(id);
			return;
		}
		buffers[write].Put(id, serial, value);
	}

	void Commit() {
		if (!open) return;
		open = false;
		if (carry) {
			std::swap(changed[0], changed[1]);
			std::swap(changed[1], building);
			building.clear();
		}
		const int free = prev;
		prev = cur;
		cur = write;
		write = free;
		commits++;
	}

	int Capacity() const { return cap; }
	bool Ready() const { return commits > 0; }
	int Step() const { return buffers[cur].step; }              // meaningful once Ready()
	int PrevStep() const { return buffers[prev].step; }         // equals nothing until the second Commit: see HasPrevious
	bool HasPrevious() const { return commits > 1; }
	const std::vector<int>& Ids() const { return buffers[cur].ids; }   // the current step's ids, in Put order

	// nullptr: the id is not in the current step
	const T* Current(int id) const { return buffers[cur].Has(id) ? &buffers[cur].values[id] : nullptr; }

	// Optional identity for a reader spanning more than two commits. Zero is a valid serial.
	const uint32_t* CurrentSerial(int id) const { return Ready() && buffers[cur].Has(id) ? &buffers[cur].serials[id] : nullptr; }

	// the same unit's value one step earlier; nullptr when it is new (or gone) in the current step
	const T* Previous(int id) const {
		const Buffer& c = buffers[cur];
		const Buffer& p = buffers[prev];
		if (!c.Has(id) || !p.Has(id) || c.serials[id] != p.serials[id]) return nullptr;
		return &p.values[id];
	}

private:
	struct Buffer {
		std::vector<T> values;
		std::vector<uint32_t> serials, stamps;
		std::vector<int> ids;
		std::vector<int> slot;  // carry mode: the id's place in ids
		uint32_t epoch = 0;     // 0: never opened; carry mode: always 1
		int step = 0;

		void Init(int n, bool carryMode) {
			values.assign(n, T{});
			serials.assign(n, 0u);
			stamps.assign(n, 0u);
			ids.clear();
			ids.reserve(n);
			slot.assign(carryMode ? n : 0, -1);
			epoch = carryMode ? 1u : 0u;
			step = 0;
		}
		void CarryPut(int id, uint32_t serial, const T& v) {
			if (stamps[id] != epoch) { stamps[id] = epoch; slot[id] = static_cast<int>(ids.size()); ids.push_back(id); }
			serials[id] = serial;
			values[id] = v;
		}
		void CarryRemove(int id) {
			if (stamps[id] != epoch) return;
			stamps[id] = 0u;
			const int at = slot[id], last = ids.back();
			ids[at] = last; slot[last] = at;
			ids.pop_back(); slot[id] = -1;
		}
		void Open(int s) {
			if (++epoch == 0) {   // the counter wrapped: old stamps could match again
				std::fill(stamps.begin(), stamps.end(), 0u);
				epoch = 1;
			}
			ids.clear();
			step = s;
		}
		void Put(int id, uint32_t serial, const T& v) {
			if (stamps[id] != epoch) ids.push_back(id);
			stamps[id] = epoch;
			serials[id] = serial;
			values[id] = v;
		}
		bool Has(int id) const {
			return epoch != 0 && id >= 0 && static_cast<size_t>(id) < stamps.size() && stamps[id] == epoch;
		}
	};

	Buffer buffers[3];
	int cap = 0;
	int cur = 0, prev = 1, write = 2;
	int commits = 0;
	bool open = false;
	bool carry = false;
	std::vector<int> changed[2];   // carry mode: the ids each of the last two commits changed, oldest first
	std::vector<int> building;     // carry mode: this step's changed ids
};

// Where draw code finds a snapshot without naming the sim system that publishes it: one snapshot per value type T.
// A value type lives in a small header of its own that both sides may include.
class SnapshotBoard {
public:
	static SnapshotBoard& Get() {
		static SnapshotBoard board;
		return board;
	}

	// the publisher keeps ownership; it calls Clear (or the host does at game end) before the snapshot dies
	template<typename T> void Publish(const Snapshot<T>& s) {
		for (auto& e : entries) {
			if (e.first == Key<T>()) { e.second = &s; return; }
		}
		entries.emplace_back(Key<T>(), &s);
	}

	// a publisher that leaves its steps as rows (StepRows.h) puts them here, before any reader gets a snapshot
	using Settle = void (*)(void* owner);
	void SetSettle(Settle call, void* owner) { settle = call; settleOwner = owner; }
	void DropSettle(const void* owner) { if (settleOwner == owner) SetSettle(nullptr, nullptr); }

	template<typename T> const Snapshot<T>* Find() const {
		if (settle != nullptr) settle(settleOwner);
		for (const auto& e : entries) {
			if (e.first == Key<T>()) return static_cast<const Snapshot<T>*>(e.second);
		}
		return nullptr;
	}

	void Clear() { entries.clear(); SetSettle(nullptr, nullptr); }

private:
	template<typename T> static const void* Key() {
		static const char key = 0;
		return &key;
	}

	std::vector<std::pair<const void*, const void*>> entries;
	Settle settle = nullptr;
	void* settleOwner = nullptr;
};

} // namespace KT1

#endif
