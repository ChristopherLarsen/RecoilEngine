/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The rule is in StepReadsCheck.h.

#include "StepReadsCheck.h"

#include <array>
#include <bit>
#include <cstdint>
#include <string>

#include "Game/KT1/Core/Move/CrowdOutside.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Move/StepAhead.h"
#include "Game/KT1/Core/Move/StepReads.h"
#include "Map/MapInfo.h"
#include "Map/ReadMap.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Path/IPathManager.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/SupComUnitState.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"

namespace KT1::StepReadsCheck {

namespace {

using KT1::Core::Move::ReadCopies;
using KT1::Core::Move::crowdOutside;
using KT1::Core::Move::stepAhead;

constexpr int TELL_EVERY = 300;   // DESIGN: frames between two lines of totals
constexpr int TELL_MOST = 400;    // DESIGN: differences logged a match, then only counted
constexpr int WORDS_MOST = 6;     // DESIGN: words named of one unit at a time

// what the steps of others may read of a unit or wreck. Of a mobile one only whether it stands like a structure: the rest of it must not
// matter to them, for it changes while they are worked out (kt1hashonce 4 compares the steps themselves)
constexpr std::array<const char*, 23> SEEN = {"immobile", "holds its ground", "x", "y", "z", "radius", "height", "blocking", "collidable",
	"crushable", "crush resistance", "x size", "z size", "map x", "map z", "facing", "heading", "yard open", "yard map", "dead", "mover class", "def", "being built"};
using Seen = std::array<uint32_t, SEEN.size()>;

Seen SeenOf(const CSolidObject& o, const CUnit* u)
{
	Seen s{};
	s[0] = o.immobile;
	s[1] = u != nullptr && u->moveType->IsPushResistant();
	if (!o.immobile)
		return s;
	const auto bits = [](float f) { return std::bit_cast<uint32_t>(f); };
	s[2] = bits(o.pos.x);
	s[3] = bits(o.pos.y);
	s[4] = bits(o.pos.z);
	s[5] = bits(o.radius);
	s[6] = bits(o.height);
	s[7] = o.IsBlocking();
	s[8] = o.HasCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	s[9] = o.crushable;
	s[10] = bits(o.crushResistance);
	s[11] = uint32_t(o.xsize);
	s[12] = uint32_t(o.zsize);
	s[13] = uint32_t(o.mapPos.x);
	s[14] = uint32_t(o.mapPos.y);
	s[15] = uint32_t(int(o.buildFacing));
	s[16] = uint32_t(int(o.heading));
	s[17] = o.yardOpen;
	const uint64_t yard = reinterpret_cast<uintptr_t>(o.GetBlockMap());
	s[18] = uint32_t(yard ^ (yard >> 32));
	s[19] = u != nullptr && u->isDead;
	s[20] = o.moveDef != nullptr;
	const uint64_t def = reinterpret_cast<uintptr_t>(static_cast<const void*>(u != nullptr ? static_cast<const void*>(u->unitDef) : nullptr));
	s[21] = uint32_t(def ^ (def >> 32));
	s[22] = u != nullptr && u->beingBuilt;
	return s;
}

// what lies outside the unit and its mover: the rest of its path, its orders, its carrier
struct Beside {
	uint32_t points = 0, path = 2166136261u, orders = 0, first = 0, carrier = 0;
};
constexpr std::array<const char*, 5> BESIDE = {"path length", "path", "orders", "first order", "carrier"};

Beside BesideOf(const CUnit& u, const CGroundMoveType& mover)
{
	static std::vector<float3> points;
	static std::vector<int> starts;
	points.clear();
	starts.clear();
	Beside b;
	if (mover.GetPathID() != 0)
		pathManager->GetPathWayPoints(mover.GetPathID(), points, starts);
	b.points = uint32_t(points.size());
	for (const float3& p: points) {
		for (const float f: {float(p.x), float(p.y), float(p.z)})
			b.path = (b.path ^ std::bit_cast<uint32_t>(f)) * 16777619u;
	}
	if (u.commandAI != nullptr) {
		b.orders = uint32_t(u.commandAI->commandQue.size());
		b.first = b.orders == 0 ? 0u : uint32_t(u.commandAI->commandQue.front().GetID());
	}
	b.carrier = u.GetTransporter() == nullptr ? 0u : uint32_t(u.GetTransporter()->id + 1);
	return b;
}

struct Mover {
	const CUnit* unit = nullptr;
	const CSupComGroundMoveType* mover = nullptr;   // nullptr: takes no step ahead
	size_t ofUnit = 0, ofMover = 0, ofState = 0, beside = 0;
	bool waits = false;                             // its step is worked out and not given yet
};
struct Object {
	const CSolidObject* object = nullptr;
	const CUnit* unit = nullptr;
	size_t place = 0;
};
struct Ground {
	const char* name = "";
	const void* now = nullptr;
	size_t bytes = 0, each = 4;
	int width = 0;   // of a row, for the place; 0: no map
	size_t place = 0;
};

ReadCopies copies;
std::vector<Mover> movers;
std::vector<int> moverOf;   // by unit id, -1: none
std::vector<Object> objects;
std::vector<Ground> grounds;
size_t unitCount = 0, wreckCount = 0;
KT1::Core::Move::StepCount count;
bool open = false, looping = false;
int turnsDone = 0;
int lastTurn = -1;          // the unit whose turn came last
int told = 0, toldFrame = -1;
struct Totals { int steps = 0, worked = 0, given = 0, looks = 0, uncounted = 0, counted = 0, cut = 0; } totals;

bool CountedNow() { return count.Counted(crowdOutside, stepAhead.IsStale()); }

void Tell(bool counted, const std::string& what)
{
	(counted ? totals.counted : totals.uncounted)++;
	if (counted || ++told > TELL_MOST)
		return;
	LOG_L(L_WARNING, "[KT1StepReads] UNCOUNTED f=%d after the turn of unit %d (turn %d): %s", gs->frameNum, lastTurn, turnsDone, what.c_str());
}

void LookAt(Mover& m, bool counted, const char* when)
{
	const CUnit& u = *m.unit;
	const auto part = [&](size_t place, const void* now, size_t bytes, const char* name, ReadCopies::Skip skip) {
		std::string words;
		int n = 0;
		copies.Look(place, now, bytes, skip, [&](size_t at) {
			if (n++ < WORDS_MOST)
				words += " +" + std::to_string(at);
		});
		if (n > 0)
			Tell(counted, "own data of unit " + std::to_string(u.id) + " (" + when + "), " + name + words + ", words " + std::to_string(n));
	};
	const char* const first = reinterpret_cast<const char*>(&u);
	const size_t marks = size_t(reinterpret_cast<const char*>(&u.mtTempNum) - first);   // of the quad field's searches, on every thread
	part(m.ofUnit, &u, sizeof(CUnit), "CUnit", {marks, marks + sizeof(u.mtTempNum)});
	part(m.ofMover, m.mover, sizeof(CSupComGroundMoveType), "CSupComGroundMoveType", {});
	if (u.supcomState != nullptr)
		part(m.ofState, u.supcomState.get(), sizeof(SupComUnitState), "SupComUnitState", {});
	const Beside b = BesideOf(u, *m.mover);
	copies.Look(m.beside, &b, sizeof(b), {}, [&](size_t at) {
		Tell(counted, "own data of unit " + std::to_string(u.id) + " (" + when + "), " + BESIDE[at / 4]);
	});
}

void LookAtObject(Object& o, bool counted)
{
	const Seen s = SeenOf(*o.object, o.unit);
	copies.Look(o.place, s.data(), sizeof(s), {}, [&](size_t at) {
		Tell(counted, std::string(o.unit != nullptr ? "unit " : "wreck ") + std::to_string(o.object->id) + " as others see it: " + SEEN[at / 4]);
	});
}

// everything, against its copy
void LookAtAll(bool counted)
{
	totals.looks++;
	if (unitHandler.GetActiveUnits().size() != unitCount || featureHandler.GetActiveFeatureIDs().size() != wreckCount) {
		Tell(counted, "the list of units or wrecks");
		unitCount = unitHandler.GetActiveUnits().size();
		wreckCount = featureHandler.GetActiveFeatureIDs().size();
	}
	for (Object& o: objects)
		LookAtObject(o, counted);
	for (Mover& m: movers) {
		if (m.waits)
			LookAt(m, counted, "waits for its turn");
	}
	for (Ground& g: grounds) {
		size_t first = 0;
		int n = 0;
		copies.Look(g.place, g.now, g.bytes, {}, [&](size_t at) { first = n++ == 0 ? at : first; });
		if (n == 0)
			continue;
		const int at = int(first / g.each);
		Tell(counted, std::string("ground, ") + g.name + (g.width > 0 ? " at " + std::to_string(at % g.width) + "," + std::to_string(at / g.width) : std::string()) + ", words " + std::to_string(n));
	}
}

// once something is counted no step is given any more this time: what was counted is noted for the totals, and the check is over
bool Over()
{
	if (!CountedNow())
		return false;
	totals.cut++;
	LookAtAll(true);
	open = false;
	return true;
}

}

void Begin(const std::vector<int>& turns)
{
	open = looping = false;
	if (KT1::Core::Move::matchSpeed.stepReads == 0)
		return;
	if (gs->frameNum < toldFrame)   // another match
		told = 0;
	toldFrame = gs->frameNum;
	open = true;
	turnsDone = 0;
	lastTurn = -1;
	count.outside = crowdOutside;
	copies.Clear();
	movers.clear();
	objects.clear();
	grounds.clear();
	moverOf.assign(unitHandler.MaxUnits(), -1);

	for (const int id: turns) {
		const CUnit* u = unitHandler.GetUnit(id);
		const auto* mover = dynamic_cast<const CSupComGroundMoveType*>(u->moveType);
		if (mover == nullptr)
			continue;
		Mover& m = movers.emplace_back();
		m.unit = u;
		m.mover = mover;
		m.ofUnit = copies.Keep(u, sizeof(CUnit));
		m.ofMover = copies.Keep(mover, sizeof(CSupComGroundMoveType));
		if (u->supcomState != nullptr)
			m.ofState = copies.Keep(u->supcomState.get(), sizeof(SupComUnitState));
		const Beside b = BesideOf(*u, *mover);
		m.beside = copies.Keep(&b, sizeof(b));
		moverOf[id] = int(movers.size()) - 1;
	}
	const auto keep = [](const CSolidObject* o, const CUnit* u) {
		const Seen s = SeenOf(*o, u);
		objects.push_back({o, u, copies.Keep(s.data(), sizeof(s))});
	};
	for (const CUnit* u: unitHandler.GetActiveUnits())
		keep(u, u);
	for (const int id: featureHandler.GetActiveFeatureIDs())
		keep(featureHandler.GetFeature(id), nullptr);
	unitCount = unitHandler.GetActiveUnits().size();
	wreckCount = featureHandler.GetActiveFeatureIDs().size();

	const size_t squares = size_t(mapDims.mapx) * mapDims.mapy, halves = size_t(mapDims.hmapx) * mapDims.hmapy;
	const auto map = [](const char* name, const void* now, size_t bytes, size_t each, int width) {
		grounds.push_back({name, now, bytes, each, width, copies.Keep(now, bytes)});
	};
	map("corner heights", readMap->GetCornerHeightMapSynced(), size_t(mapDims.mapx + 1) * (mapDims.mapy + 1) * sizeof(float), sizeof(float), mapDims.mapx + 1);
	map("middle heights", readMap->GetCenterHeightMapSynced(), squares * sizeof(float), sizeof(float), mapDims.mapx);
	map("highest heights", readMap->GetMaxHeightMapSynced(), squares * sizeof(float), sizeof(float), mapDims.mapx);
	map("slopes", readMap->GetSlopeMapSynced(), halves * sizeof(float), sizeof(float), mapDims.hmapx);
	map("kinds of ground", readMap->GetTypeMapSynced(), halves, 1, mapDims.hmapx);
	map("speeds of the kinds of ground", &mapInfo->terrainTypes[0], sizeof(mapInfo->terrainTypes), 4, 0);
	map("movement classes", moveDefHandler.GetMoveDefByPathType(0), size_t(moveDefHandler.GetNumMoveDefs()) * sizeof(MoveDef), 4, 0);
}

void LoopStarts()
{
	if (!open)
		return;
	totals.steps++;
	// the loop's own count starts here: what was counted while the steps were worked out would not void them
	if (crowdOutside != count.outside)
		Tell(false, "something was counted before the first turn, which voids no step");
	count.outside = crowdOutside;
	if (stepAhead.IsStale()) {   // a unit that stands like a structure: this time no step is given
		totals.cut++;
		open = false;
		return;
	}
	for (Mover& m: movers) {
		m.waits = stepAhead.Holds(m.unit->id);
		totals.worked += m.waits;
	}
	looping = true;
	LookAtAll(false);
}

void BeforeTurn(const CUnit* unit)
{
	if (!open || !looping || moverOf[unit->id] < 0)
		return;
	Mover& m = movers[moverOf[unit->id]];
	if (!m.waits)
		return;
	m.waits = false;
	if (CountedNow() || !stepAhead.Holds(unit->id))
		return;
	totals.given++;
	LookAt(m, false, "as its step is given");
}

void AfterTurn(const CUnit* unit)
{
	if (!open || !looping)
		return;
	turnsDone++;
	lastTurn = unit->id;
	if (Over())
		return;
	if (turnsDone % KT1::Core::Move::matchSpeed.stepReads == 0)
		LookAtAll(false);
}

void LoopEnds()
{
	if (open && looping && !Over())
		LookAtAll(false);
	open = looping = false;
	if (KT1::Core::Move::matchSpeed.stepReads == 0 || gs->frameNum % TELL_EVERY != 0)
		return;
	LOG("[KT1StepReads] f=%d steps=%d cut=%d worked=%d given=%d looks=%d counted=%d uncounted=%d", gs->frameNum, totals.steps, totals.cut, totals.worked, totals.given, totals.looks, totals.counted, totals.uncounted);
	totals = {};
}

}
