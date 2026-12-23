/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core cases (10-004): the work a station drone picks from its scan's candidates (SPC-008 v2).

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;

constexpr int32_t POD_REPAIR = 40, POD_RECLAIM = 90;   // DESIGN: the engine's CMD_REPAIR and CMD_RECLAIM
constexpr int32_t REPAIR_CMD = 40, RECLAIM_CMD = 90;   // DESIGN: the engine's CMD_REPAIR and CMD_RECLAIM

PodCandidate At(bool eligible, float distSq, int32_t cmd, int32_t target) {
	return PodCandidate{eligible, distSq, Work{cmd, static_cast<float>(target)}};
}
}

KT1_CASE("POD-PLAYER", "explicit same-target orders and queued follow-ups take priority over automated work") {
	const Work job{POD_REPAIR, 12};
	KT1_CHECK(PodQueue(&job, true, 1, job, false) == PodControl::Automatic);
	KT1_CHECK(PodQueue(&job, true, 1, job, true) == PodControl::WithdrawHead);
	KT1_CHECK(PodQueue(&job, false, 1, job, false) == PodControl::Player);
	KT1_CHECK(PodQueue(&job, true, 4, job, true) == PodControl::Player);
	KT1_CHECK(PodQueue(&job, true, 1, {POD_REPAIR, 13}, true) == PodControl::Player);
	KT1_CHECK(PodQueue(nullptr, true, 1, job, true) == PodControl::Player);
}

KT1_CASE("POD-REACH", "the resolved work target must be in range even when the builder itself is nearby") {
	const Work job{POD_RECLAIM, 100};
	KT1_CHECK(PodCandidate::InReach(100, 10, 3, true, job).eligible);
	KT1_CHECK(!PodCandidate::InReach(121, 10, 3, true, job).eligible);
	KT1_CHECK(PodCandidate::InReach(121, 10, 3, false, job).eligible);
	KT1_CHECK(!PodCandidate::InReach(196, 10, 3, false, job).eligible);
}

KT1_CASE("POD-CAPABILITY", "a non-builder drone cannot take a station's work, and a build site requires assist") {
	const PodSkills visual{false, true, true, true};
	KT1_CHECK(!visual.CanTake(false, false) && !visual.CanTake(false, true) && !visual.CanTake(true, false));
	const PodSkills repair{true, false, true, false};
	KT1_CHECK(repair.CanTake(false, false) && !repair.CanTake(false, true) && !repair.CanTake(true, false));
	const PodSkills helper{true, true, false, true};
	KT1_CHECK(!helper.CanTake(false, false) && helper.CanTake(false, true) && helper.CanTake(true, false));
}

KT1_CASE("POD-DELEGATED", "a drone's accepted assignment suppresses only that job on its own station") {
	Station first, other;
	const Work job{POD_REPAIR, 7};
	first.given[5] = job;
	KT1_CHECK(first.Delegated(job) && !other.Delegated(job));
	KT1_CHECK(!first.Delegated({POD_REPAIR, 8}) && !first.Delegated({POD_RECLAIM, 7}));
	first.given.clear();
	KT1_CHECK(!first.Delegated(job));
}

KT1_CASE("POD-NEAR", "a healthy idle candidate is no work; a damaged one nearer than a site under construction takes the drone (10-004)") {
	const std::vector<PodCandidate> scan = {
		At(false, 1.0f, 0, 0),        // finished and idle: no focus, no work
		At(true, 25.0f, POD_REPAIR, 7),   // damaged: repaired itself
		At(true, 100.0f, POD_REPAIR, 9),  // under construction, farther
	};
	const std::optional<Work> work = NearestPodWork(scan);
	KT1_CHECK(work && *work == (Work{POD_REPAIR, 7}));
}

KT1_CASE("POD-FOCUS", "a healthy candidate's own work is taken up; a unit already being reclaimed is no candidate at all (10-004)") {
	const std::vector<PodCandidate> scan = {
		At(true, 4.0f, POD_RECLAIM, 12),   // finished, its front order reclaims 12
		At(false, 1.0f, 0, 0),         // 12 itself: already being reclaimed, nearest but never picked
	};
	const std::optional<Work> work = NearestPodWork(scan);
	KT1_CHECK(work && *work == (Work{POD_RECLAIM, 12}));
}

KT1_CASE("POD-MOVE", "moving, enemy and the drone itself are no candidates, even nearest; with none eligible there is no work (10-004)") {
	const std::vector<PodCandidate> scan = {
		At(false, 0.0f, 0, 0),   // the drone
		At(false, 0.5f, 0, 0),   // an enemy
		At(false, 1.0f, 0, 0),   // walking
	};
	KT1_CHECK(!NearestPodWork(scan));
	const std::vector<PodCandidate> none;
	KT1_CHECK(!NearestPodWork(none));
}

KT1_CASE("POD-LOOKS", "a pod at home looks for work once a second, one away from it with none every tick, a working one each half second (BP3b)") {
	// PARITY:faf-re CUnitPodAssist.cpp:338-352, 416-418, 495
	const auto looks = [](PodState pod) {
		int n = 0;
		for (int32_t step = 1; step <= 90; ++step) n += PodLooks(pod, step, 3);
		return n;
	};
	KT1_CHECK_EQ(looks(PodState::Home), 3);
	KT1_CHECK_EQ(looks(PodState::Free), 30);
	KT1_CHECK_EQ(looks(PodState::Busy), 6);
}

KT1_CASE("POD-UPGRADE", "a finished healthy unit mid-upgrade is repaired itself, as a damaged or unfinished one is; an idle one is not (11-034)") {
	KT1_CHECK(RepairedItself(false, false, true));
	KT1_CHECK(RepairedItself(true, false, false));
	KT1_CHECK(RepairedItself(false, true, false));
	KT1_CHECK(!RepairedItself(false, false, false));
	KT1_CHECK(KeepPodAssignment(true, false, false, false));
	KT1_CHECK(KeepPodAssignment(false, true, true, true));
	KT1_CHECK(!KeepPodAssignment(false, true, true, false));
	KT1_CHECK(!KeepPodAssignment(false, true, false, true));
	KT1_CHECK(!KeepPodAssignment(false, false, true, true));
}
