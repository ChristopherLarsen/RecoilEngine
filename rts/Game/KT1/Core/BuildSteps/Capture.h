/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: the capture ledger (ECO-010), as game_eco.lua has it: progress per target, what each captor added,
// the army that gets a finished capture, and the grace before unattended work is lost. Targets and captors are walked in
// ascending id. No engine include.

#ifndef KT1_CORE_BUILD_STEPS_CAPTURE_H
#define KT1_CORE_BUILD_STEPS_CAPTURE_H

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
	int32_t team = -1;          // Done: the army that did most of the work, a tie to the lower number
	float progress = 0;         // Running: what the target shows
};

class Capture {
public:
	void Init(int32_t maxUnits, int32_t graceSteps);
	void SetGrace(int32_t steps) { grace = steps; }

	// the share of `target` a captor adds this settle (the room left is shared in call order); 0: none
	float Offer(UnitId captor, int32_t captorTeam, UnitId target, int32_t now, float wanted);
	// the economy granted `share` of the step offered; nothing when the captor dropped the target meanwhile
	void Grant(UnitId captor, UnitId target, float step, float share);
	void EndOffers();                       // the room is per settle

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
		if (t.progress >= Full()) {
			std::map<int32_t, float> byTeam;
			for (const auto& [captor, added] : t.by) {
				int32_t army = -1;
				if (team(captor, army)) byTeam[army] = byTeam[army] + added;
			}
			r.end = CaptureEnd::Done;
			r.team = Best(byTeam, t.team);
		} else if (now - (t.seen >= 0 ? t.seen : now) > grace) {
			r.end = CaptureEnd::Lost;
		} else {
			r.progress = t.progress;
		}
		if (r.end != CaptureEnd::Running) {
			Release(t);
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
	void Given(UnitId target);              // a target that changes army loses the capture
	void Destroyed(UnitId unit);

	UnitId Of(UnitId captor) const { return of[static_cast<size_t>(captor)]; }
	bool Progress(UnitId target, float& out) const;

private:
	friend struct SaveAccess;   // a saved game (BuildStepsSave.h)
	struct Target {
		std::map<UnitId, float> by;
		float progress = 0;
		float room = 0;
		int32_t seen = -1;
		int32_t team = -1;
		bool hasProgress = false;
		bool hasRoom = false;
	};
	static float Full();
	static int32_t Best(const std::map<int32_t, float>& byTeam, int32_t fallback);
	void Release(const Target& t);

	std::map<UnitId, Target> targets;
	std::vector<UnitId> of;                 // by captor: the target it is capturing
	std::vector<UnitId> keys;               // scratch: the targets of the settle under way
	int32_t grace = 0;
};

} // namespace KT1::Core::BuildSteps

#endif
