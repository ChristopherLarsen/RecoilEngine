/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: StepRows<T>, the plain rows a sim system leaves at a step's end, put into its Snapshot<T> only when somebody
// reads it. A snapshot shows two steps, so of the steps since the last read only the last two are ever put; the reader sees
// exactly what it would have seen with every step put at once. Not for a carry mode snapshot, whose steps build on each other.
// Engine-free: tested in Test/DrawHost/StepRowsTest.cpp.
//
// Step:    Open(step, n), then either fill the n rows by place (threads may; a row with id -1 is no row), or n = 0 and Add.
// Reader:  Settle(snapshot) first, on the thread that also runs the step.

#ifndef KT1_HOST_STEP_ROWS_H
#define KT1_HOST_STEP_ROWS_H

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Game/KT1/Host/Snapshot.h"

namespace KT1 {

template<typename T>
class StepRows {
public:
	struct Row {
		int id = -1;
		uint32_t serial = 0;
		T value;
	};

	void Init(size_t reserve) {
		for (Step& s : steps) {
			s.rows.clear();
			s.rows.reserve(reserve);
		}
		held = 0;
	}

	// a row from an earlier step may still stand at each place: the caller fills all n, id too
	std::vector<Row>& Open(int step, size_t n) {
		at ^= 1;
		if (held < 2) ++held;     // DESIGN: the two steps a snapshot shows
		steps[at].step = step;
		steps[at].rows.resize(n);
		return steps[at].rows;
	}

	void Add(int id, uint32_t serial, const T& value) { steps[at].rows.push_back({id, serial, value}); }

	const std::vector<Row>& Last() const { return steps[at].rows; }
	bool Held() const { return held > 0; }

	void Settle(Snapshot<T>& to) {
		for (; held > 0; --held) {
			const Step& s = steps[held == 2 ? at ^ 1 : at];
			to.Begin(s.step);
			for (const Row& r : s.rows)
				if (r.id >= 0) to.Put(r.id, r.serial, r.value);
			to.Commit();
		}
	}

private:
	struct Step {
		std::vector<Row> rows;
		int step = 0;
	};
	Step steps[2];
	int at = 0, held = 0;
};

} // namespace KT1

#endif
