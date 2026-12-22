/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: independent capture counters, each captor paying for its own, and unattended work (ECO-010 v4).

#pragma once

#include <cstdint>
#include <map>
#include <vector>

#include "Game/KT1/Core/Economy/EconomyTypes.h"

namespace KT1::Core::BuildSteps {

using Core::Economy::UnitId;

enum class CaptureEnd : uint8_t { Done, Lost, Running };

// what a settle does to one target
struct CaptureResult {
	UnitId target = -1;
	CaptureEnd end = CaptureEnd::Running;
	int32_t team = -1;          // Done: a finishing captor's army
	float progress = 0;         // Running: what the target shows
};

class Capture {
public:
	void Init(int32_t maxUnits, int32_t graceSteps);
	void SetGrace(int32_t steps) { grace = steps; }

	// A captor advances by the number working on its target, up to its own total tick count.
	float Offer(UnitId captor, int32_t captorTeam, UnitId target, int32_t now, float count, float ticks, float& next);
	float Prepaid(UnitId target) const;
	bool Fund(UnitId target, float needed, float paid);
	// ECO-010 v4 R3: what one captor has paid towards its own next step
	float Banked(UnitId captor) const;
	bool FundOwn(UnitId captor, float needed, float paid);
	void Grant(UnitId captor, UnitId target, float step);

	// the targets with progress, in ascending id: what a settle visits
	void Targets(std::vector<UnitId>& out) const {
		out.clear();
		for (const auto& entry : targets) {
			if (entry.second.hasProgress) out.push_back(entry.first);
		}
	}

	// one target's settle: a Done or Lost one leaves the ledger. False: it has no progress any more.
	// `team(captor, out)`: false when the captor is gone.
	template<class Team> bool Resolve(UnitId id, int32_t now, Team&& team, CaptureResult& r) {
		const auto it = targets.find(id);
		if (it == targets.end() || !it->second.hasProgress) return false;
		const Target& t = it->second;
		r = {};
		r.target = id;
		if (t.progress >= 1.0f) {
			for (const auto& [captor, added] : t.by) {
				int32_t army = -1;
				if (added >= 1.0f && team(captor, army) && (r.team < 0 || army < r.team)) r.team = army;
			}
			r.end = r.team < 0 ? CaptureEnd::Lost : CaptureEnd::Done;
		} else if (now - (t.seen >= 0 ? t.seen : now) > grace) {
			r.end = CaptureEnd::Lost;
		} else {
			r.progress = t.progress;
		}
		if (r.end != CaptureEnd::Running) {
			Release(id, t);
			targets.erase(it);
		}
		return true;
	}

	// the settle, target by target in ascending id: `apply(result)` runs after a Done or Lost target left the ledger, and
	// may destroy units (a destroyed target is skipped)
	template<class Team, class Apply> void Settle(int32_t now, Team&& team, Apply&& apply) {
		Targets(keys);
		for (const UnitId id : keys) {
			CaptureResult r;
			if (Resolve(id, now, team, r)) apply(r);
		}
	}

	// ECO-010 R6: a captor given another order loses the progress it added. True: the target has none left.
	bool Drop(UnitId captor, UnitId target);
	void Protect(UnitId target);            // stop attempts on this unit only
	void Given(UnitId target);              // a target that changes army loses the capture
	void Destroyed(UnitId unit);

	void Captors(UnitId target, std::vector<UnitId>& out) const {   // who added progress to it
		out.clear();
		const auto it = targets.find(target);
		if (it != targets.end()) for (const auto& entry : it->second.by) out.push_back(entry.first);
	}
	UnitId Of(UnitId captor) const { return of[static_cast<size_t>(captor)]; }
	bool Progress(UnitId target, float& out) const;

private:
	friend struct SaveAccess;   // a saved game (BuildStepsSave.h)
	struct Target {
		std::map<UnitId, float> by;
		float progress = 0;
		float prepaid = 0;     // fraction of target cost paid towards the next step (CMD-006 v5 R7)
		int32_t seen = -1;
		int32_t team = -1;
		bool hasProgress = false;
	};
	void Release(UnitId target, const Target& t);

	std::map<UnitId, Target> targets;
	std::map<UnitId, float> bank;            // by captor: partial grants towards its next step (ECO-010 v4 R3)
	std::vector<UnitId> of;                 // by captor: the target it is capturing
	std::vector<UnitId> keys;               // scratch: the targets of the settle under way
	int32_t grace = 0;
};

} // namespace KT1::Core::BuildSteps
