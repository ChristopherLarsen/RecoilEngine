/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"

#include "Game/KT1/Core/Placement/PlacementRules.h"
#include "Game/KT1/Core/Placement/PlacementSave.h"

using namespace KT1::Core::Placement;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

namespace {

constexpr int MAX_UNITS = 64;
constexpr int RECLAIM = 90;
constexpr int BUILDER = 3;
constexpr int FEATURE = 9;

State Pending() {
	State s;
	s.lastOccupant = 21;
	s.points = {{80, 96, 3, 1}, {200, 144, 0, 0}};
	s.pointCell = 8;
	s.havePoints = true;
	s.ordered[BUILDER] = {FEATURE, 22};
	s.ordered[5] = {};   // tracked id whose last feature was destroyed
	s.watched[BUILDER] = Site{7, 80.5f, 96, 3, 0xFEDCBA98u, true, 21};
	s.watched[11] = std::nullopt;
	s.clearNext = {{11, 2, 8, 152, 160.5f, 1}, {BUILDER, 1, 7, 80.5f, 96, 3}};
	s.passing = {{17, {false, true, false, true, false, true, false}},
		{30, {true, false, true, false, true, false, true}}};
	s.letThrough[21] = {{60, 84, 100, 108}, {17, 30}, {true, false, true, false, true, false, true}};
	s.passStart = PassStart{8, 152, 160.5f, {140, 140, 164, 180}, {30, 17}};
	s.createdBy[21] = BUILDER;
	s.waiting[11] = "8:152:160";
	s.records = {{'c', 1, 22, 7, BUILDER, 41, 80.5f, 96, "rock"},
		{'p', 1, 17, 7, BUILDER, 42, 80.5f, 96, ""}};
	s.paysFeatureEnergy = true;
	s.propsHanded = true;
	s.propFixed = 2;
	s.propEnergyOnly = 4;
	return s;
}

std::string Saved(const State& s) {
	Writer w;
	Save(s, w);
	return w.Bytes();
}

} // namespace

KT1_CASE("PLACEMENT-SAVE-BUSY", "save keeps pending placement commands, original blocking and the Lua handoffs") {
	const State before = Pending();
	const std::string bytes = Saved(before);
	State after;
	Reader reader(bytes);
	const bool loaded = Load(after, reader);
	KT1_CHECK(loaded && reader.Ok() && reader.AtEnd());
	if (!loaded) return;
	KT1_CHECK(Saved(after) == bytes);

	const auto& site = after.watched.at(BUILDER);
	KT1_CHECK(site && site->def == 7 && site->x == 80.5f && site->z == 96 && site->facing == 3);
	KT1_CHECK(site && site->tag == 0xFEDCBA98u && site->refused && site->building == 21);
	KT1_CHECK(!after.watched.at(11));
	KT1_CHECK(after.createdBy.at(21) == BUILDER && after.waiting.at(11) == "8:152:160");
	KT1_CHECK(after.clearNext.at(0).builder == 11 && after.clearNext.at(1).builder == BUILDER);
	KT1_CHECK(after.clearNext.at(0).team == 2 && after.clearNext.at(0).def == 8 &&
		after.clearNext.at(0).x == 152 && after.clearNext.at(0).z == 160.5f && after.clearNext.at(0).facing == 1);

	// On the next frame, the movers regain their exact saved flags in insertion order.
	KT1_CHECK(after.passing.at(0).first == 17 && after.passing.at(1).first == 30);
	const Blocking& mover = after.passing.at(0).second;
	KT1_CHECK(!mover.blocking && mover.solid && !mover.projectiles && mover.rays &&
		!mover.crushable && mover.enemyPush && !mover.heights);
	// The structure's restoration lasts until both movers leave its saved footprint.
	const LetThrough& placed = after.letThrough.at(21);
	const Blocking& structure = placed.state;
	KT1_CHECK(structure.blocking && !structure.solid && structure.projectiles && !structure.rays &&
		structure.crushable && !structure.enemyPush && structure.heights);
	KT1_CHECK(placed.site.x1 == 60 && placed.site.z1 == 84 && placed.site.x2 == 100 && placed.site.z2 == 108);
	KT1_CHECK((placed.units == std::vector<int>{17, 30}));
	KT1_CHECK(after.passStart && after.passStart->def == 8 && after.passStart->x == 152 &&
		after.passStart->z == 160.5f && after.passStart->site.z2 == 180);
	KT1_CHECK((after.passStart && after.passStart->units == std::vector<int>{30, 17}));

	// CREg has the queue. The restored by-hand marker still distinguishes it from automatic site clearing.
	const QueueHead queue{true, true, RECLAIM, 1, MAX_UNITS + FEATURE, -7};
	const Prop prop{FEATURE, 80, 96, 1, 1};
	KT1_CHECK(!SiteClearing(queue, prop, MAX_UNITS, after.ordered.at(BUILDER).contains(FEATURE), RECLAIM, &placed.site));
	KT1_CHECK(SiteClearing(queue, prop, MAX_UNITS, after.ordered.at(5).contains(FEATURE), RECLAIM, &placed.site));
	KT1_CHECK(after.havePoints && after.pointCell == 8 && Find(after.points, {76, 92, 84, 100}, after.pointCell) == 0);
	KT1_CHECK(after.paysFeatureEnergy && after.propsHanded && after.propFixed == 2 && after.propEnergyOnly == 4);
	KT1_CHECK(after.lastOccupant == 21);
	KT1_CHECK(after.records.at(0).kind == 'c' && after.records.at(0).text == "rock" &&
		after.records.at(0).unit == 22 && after.records.at(0).frame == 41);
	KT1_CHECK(after.records.at(1).kind == 'p' && after.records.at(1).builder == BUILDER && after.records.at(1).frame == 42);
}

KT1_CASE("PLACEMENT-SAVE-EMPTY", "an empty save replaces old state while keeping absent and empty handoffs distinct") {
	State live = Pending();
	const std::string empty = Saved(State{});
	Reader reader(empty);
	KT1_CHECK(Load(live, reader) && reader.AtEnd());
	KT1_CHECK(Saved(live) == empty && !live.havePoints && !live.propsHanded && !live.passStart && live.watched.empty());

	State handedEmpty;
	handedEmpty.havePoints = true;
	handedEmpty.propsHanded = true;
	const std::string handed = Saved(handedEmpty);
	Reader emptyPoints(handed);
	KT1_CHECK(Load(live, emptyPoints) && live.havePoints && live.points.empty() && live.propsHanded && !live.paysFeatureEnergy);
}

KT1_CASE("PLACEMENT-SAVE-REFUSE", "truncated, trailing and malformed placement bytes leave the active state alone") {
	const std::string bytes = Saved(Pending());
	State live;
	live.createdBy[10] = 12;
	const std::string prior = Saved(live);
	for (const size_t cut : {size_t(0), bytes.size() / 2, bytes.size() - 1}) {
		const std::string truncated = bytes.substr(0, cut);
		Reader reader(truncated);
		KT1_CHECK(!Load(live, reader) && Saved(live) == prior);
	}
	const std::string trailing = bytes + '!';
	Reader extra(trailing);
	KT1_CHECK(!Load(live, extra) && Saved(live) == prior);

	State bad = Pending();
	bad.records.front().kind = '?';
	const std::string invalid = Saved(bad);
	Reader reader(invalid);
	KT1_CHECK(!Load(live, reader) && Saved(live) == prior);
}
