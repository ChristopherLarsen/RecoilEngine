/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core: the step's pass, as eco_wrecks.lua's GameFrame: the posed wrecks turned back, then every wreck due is
// made, in the order the deaths made them.

#include "Book.h"

#include <algorithm>

namespace KT1::Core::Wrecks {

namespace {

template<class List> auto Find(List& posed, int feature) {
	return std::lower_bound(posed.begin(), posed.end(), feature, [](const auto& l, int id) { return l.feature < id; });
}

} // namespace

void Book::Add(const Wreck& w) {
	const int32_t seq = ++serial;
	pending.emplace_back(seq, w);
	// made while this step's due wrecks are being worked on, and due already: the Lua's walk of its list reaches it too
	const bool working = stage == Stage::Make || stage == Stage::PoseAsked || stage == Stage::Report;
	if (working && w.at <= passFrame) due.push_back(seq);
	else wheel.Schedule(seq, w.at);
}

void Book::Begin(int frame) {
	if (begun && frame == passFrame) return;
	begun = true;
	passFrame = frame;
	stage = Stage::Keep;
}

// the wrecks due up to this step, in the order they were made (a step with no pass is caught up)
void Book::Collect() {
	due.erase(due.begin(), due.begin() + static_cast<std::ptrdiff_t>(std::min(next, due.size())));
	next = 0;
	while (wheel.Now() < passFrame) {
		const auto taken = wheel.Take();
		due.insert(due.end(), taken.begin(), taken.end());
	}
	std::sort(due.begin(), due.end());
}

// A posed wreck at rest is turned back to its pose: every step while young, then once a period.
bool Book::AskPoses(Pause& pause) {
	if (posed.empty()) return false;
	passAll = passFrame % Steps(settings.posePeriod) == 0;
	asked.clear();
	for (const Lying& l : posed) {
		if (passAll || !settings.rateFix || l.young) asked.push_back(l.feature);
	}
	if (asked.empty()) return false;
	pause.kind = Pause::Kind::Poses;
	pause.features = asked;
	return true;
}

void Book::Poses(std::span<const PoseNow> answers, World& world) {
	if (stage != Stage::KeepAsked) return;
	const int hold = Steps(settings.poseHold);
	const size_t n = std::min(answers.size(), asked.size());
	for (size_t i = 0; i < n; ++i) {
		const int feature = asked[i];
		auto it = Find(posed, feature);
		if (it == posed.end() || it->feature != feature) continue;
		const bool young = passFrame - it->born < hold;
		if (!young) it->young = false;
		const PoseNow a = answers[i];
		if (!a.has || !world.Feature(feature).valid) {
			it = Find(posed, feature);
			if (it != posed.end() && it->feature == feature) posed.erase(it);
		} else if ((young || passAll) && !a.moving) {
			world.Keep(feature, a.angles);
		}
	}
	stage = Stage::Collect;
}

// the next wreck due: made and blocked, then Lua is asked for the pose its death ended in
void Book::StartWreck(int32_t seq, World& world) {
	const auto it = std::lower_bound(pending.begin(), pending.end(), seq,
		[](const std::pair<int32_t, Wreck>& p, int32_t key) { return p.first < key; });
	if (it == pending.end() || it->first != seq) return;
	const Wreck w = it->second;
	pending.erase(it);
	creation.unit = w.unit;
	creation.def = (w.def >= 0 && static_cast<size_t>(w.def) < defs.size()) ? defs[w.def].wreck : NONE;
	creation.x = w.x;
	const float ground = world.Ground(w.x, w.z);
	creation.y = w.keepY ? w.y : ground;                                         // REQ ECO-009 R7: on the ground or sea floor
	creation.afloat = w.keepY && w.y > ground + 1.0f;                            // DESIGN: an elmo, against rounding
	creation.z = w.z;
	creation.heading = w.heading;
	current = {};
	current.wreck = w;
	current.feature = world.Make(creation);
	if (current.feature != NONE) world.Block(current.feature, creation);
	stage = Stage::PoseAsked;
}

void Book::Pose(const DeathPose& pose, World& world) {
	if (stage != Stage::PoseAsked) return;
	const int feature = current.feature;
	if (feature == NONE) {
		stage = Stage::Make;
		return;
	}
	const Wreck w = current.wreck;
	const bool ownModel = w.def >= 0 && static_cast<size_t>(w.def) < defs.size() && defs[w.def].ownModel;
	if (pose.has && ownModel) {                                     // lying as the death left it
		const Angles r = world.Rotation(feature);
		current.laid = {r[0] + pose.rx, r[1], r[2] + pose.rz};
		world.Lay(feature, w.unit, current.laid);
		const auto it = Find(posed, feature);
		if (it != posed.end() && it->feature == feature) *it = {feature, passFrame, true};
		else posed.insert(it, {feature, passFrame, true});
		current.posed = true;
		current.readBack = world.Rotation(feature);
	}
	world.Finish(feature, w);
	Set(ours, feature, true);
	if (feature >= 0) {   // port 02-041: placement order, the cap's tie-break after worth
		if (static_cast<size_t>(feature) >= placedAt.size()) placedAt.resize(static_cast<size_t>(feature) + 1, 0);
		placedAt[feature] = ++placeSerial;
	}
	Record(w.unit, Made::Placed, feature);
	Cap(feature, world);
	stage = Stage::Report;
}

Pause Book::Next(World& world) {
	for (;;) {
		Pause pause;
		switch (stage) {
			case Stage::Keep:
				stage = Stage::KeepAsked;
				if (AskPoses(pause)) return pause;
				stage = Stage::Collect;
				break;
			case Stage::KeepAsked:                                  // not answered: nothing is turned
				stage = Stage::Collect;
				break;
			case Stage::Collect:
				Collect();
				stage = Stage::Make;
				break;
			case Stage::Make:
				if (next >= due.size()) {
					due.clear();
					next = 0;
					stage = Stage::Done;
					break;
				}
				StartWreck(due[next++], world);
				if (stage == Stage::PoseAsked) {
					pause.kind = Pause::Kind::Pose;
					pause.unit = current.wreck.unit;
					return pause;
				}
				break;
			case Stage::PoseAsked:                                  // not answered: no pose
				Pose({}, world);
				break;
			case Stage::Report:
				stage = Stage::Make;
				pause.kind = Pause::Kind::Placed;
				pause.placed = current;
				return pause;
			case Stage::Done:
				return pause;
		}
	}
}

} // namespace KT1::Core::Wrecks
