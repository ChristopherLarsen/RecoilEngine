/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 crowd step cost (KT1CrowdFast 1): GetUnitsExactMirrored finds the units GetUnitsExact finds, in the same order, while
// units move, change size, change owner, leave and give their id away. The functions are QuadField.cpp's own, cut from it at
// build time; the class around them is a small one. Not covered: that the engine calls Kt1Mirror wherever it moves or
// resizes a unit. After a load the shot gather finds the same units (LoadedGather).

#include "System/Threading/SharedGuard.h"
#include "CrowdShim.h"
#include "Game/KT1/Core/Common/MidRect.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Placement/CellAt.h"
#include "Game/KT1/Core/Projectiles/ShotsAhead.h"
#include "System/ContainerUtil.h"

#include <catch_amalgamated.hpp>

namespace {

struct ThreadPool {
	static constexpr int MAX_THREADS = 1;
	static int GetThreadNum() { return 0; }
};
struct GlobalSynced {
	int tempNum = 1;
	int GetMtTempNum(int) { return tempNum++; }
	int GetTempNum() { return tempNum++; }
};
GlobalSynced globalSynced;
GlobalSynced* gs = &globalSynced;
struct TeamHandler { int ActiveAllyTeams() const { return 3; } } teamHandler;

struct CSolidObject;
struct CollisionVolume {
	float3 offsets;
	float scale = 8.0f;    // saved, as the axis scales are
	float bounds = 8.0f;   // not saved: PostLoad works it out
	void SetBounds(float b) { scale = bounds = b; }
	void Loaded() { bounds = 1.0f; }   // as a new volume's, before its PostLoad
	void PostLoad() { bounds = scale; }
	const float3& GetOffsets() const { return offsets; }
	float GetBoundingRadius() const { return bounds; }
	float3 GetWorldSpacePos(const CSolidObject* o) const;
};
struct CSolidObject {
	float3 midPos;
	float cosine = 1.0f, sine = 0.0f;   // the way it faces
	int tempNum = 0;
	CollisionVolume collisionVolume;
	float3 Turned(const float3& v) const { return {v.x * cosine + v.z * sine, v.y, v.z * cosine - v.x * sine}; }
};
float3 CollisionVolume::GetWorldSpacePos(const CSolidObject* o) const { return o->midPos + o->Turned(offsets); }
struct CFeature: CSolidObject {};
struct CPlasmaRepulser {
	int tempNum = 0;
	float3 weaponMuzzlePos;
	CollisionVolume collisionVolume;
};

struct CUnit: CSolidObject {
	int id = 0;
	int allyteam = 0;
	float3 pos;
	float radius = 8.0f;
	bool immobile = false;
	int mtTempNum[1] = {0};
	std::vector<int> quads;
	float3 relMidPos;
	void PlaceMid() { midPos = pos + Turned(relMidPos); }
	void Kt1Placed() const {}   // no shots here
	KT1::Core::Move::QuadMirror* kt1Mirror = nullptr;
	void Kt1Mirror() {
		if (kt1Mirror != nullptr)
			kt1Mirror->x = pos.x, kt1Mirror->z = pos.z, kt1Mirror->r = radius;
	}
};

float UnitQuadReach(const CUnit* unit) { return unit->radius + unit->collisionVolume.bounds; }

#include "CrowdQueryCache.inc"

struct QuadFieldQuery;

class CQuadField {
public:
	static constexpr int CELL_QUADS = 4;
	static constexpr int QUADS = 32;
	static constexpr int ALLY_TEAMS = 3;

	struct Quad {
		std::vector<CUnit*> units;
		std::vector<uint16_t> unitIds;
		std::vector<std::vector<CUnit*>> teamUnits;
		std::vector<CFeature*> features;
		std::vector<CPlasmaRepulser*> repulsers;
	};

	CQuadField(): baseQuads(QUADS * QUADS), unitMirrors(32000), allyTeamCellUnits(numCellsX * numCellsX * ALLY_TEAMS) {
		for (Quad& quad: baseQuads)
			quad.teamUnits.resize(ALLY_TEAMS);
	}

	int2 WorldPosToQuadField(const float3 p) const;
	int WorldPosToQuadFieldIdx(const float3 p) const;
	void GetQuads(QuadFieldQuery& qfq, float3 pos, float radius);
	void GetUnitsExact(QuadFieldQuery& qfq, const float3& pos, float radius, bool spherical);
	void GetUnitsExactMirrored(QuadFieldQuery& qfq, const float3& pos, float radius);
	void GetImmobileUnitsExact(QuadFieldQuery& qfq, const float3& pos, float radius);
	void GetUnitsAndFeaturesColVol(const float3& pos, const float radius, std::vector<CUnit*>& units,
		std::vector<CFeature*>& features, std::vector<CPlasmaRepulser*>* repulsers, const float boundsScale);
	void GetQuadsRectangle(QuadFieldQuery& qfq, const float3& mins, const float3& maxs);
	void GetUnitsExactMid(QuadFieldQuery& qfq, const float3& mins, const float3& maxs);
	void GetUnitsNearMid(QuadFieldQuery& qfq, const float3& pos, float radius);
	void VolumeChanged(CUnit* unit);
	void PostLoad();
	void Loaded() {   // what a save leaves out (the CR_IGNORED members)
		unitMirrors.assign(unitMirrors.size(), {});
		for (Quad& quad: baseQuads)
			quad.unitIds.clear();
	}
	void MovedUnit(CUnit* unit);
	void RemoveUnit(CUnit* unit);
	bool InsertUnitIf(CUnit* unit, const float3& wpos);
	bool RemoveUnitIf(CUnit* unit, const float3& wpos);

	std::vector<Quad> baseQuads;
	std::array<QueryVectorCache<CUnit*>, 1> tempUnits;
	std::array<QueryVectorCache<int>, 1> tempQuads;

private:
	void CountTeamUnits();
	void AttachMirror(CUnit* unit);
	void AddQuadUnit(int quadIdx, CUnit* unit);
	void EraseQuadUnit(int quadIdx, CUnit* unit);
	int CellUnitsIndex(int quadIdx, int allyTeam) const;
	void AddTeamUnit(int quadIdx, CUnit* unit);
	void EraseTeamUnit(int quadIdx, CUnit* unit);

	int numQuadsX = QUADS, numQuadsZ = QUADS;
	int quadSizeX = 128, quadSizeZ = 128;
	int numCellsX = QUADS / CELL_QUADS, numAllyTeams = ALLY_TEAMS;
	std::vector<KT1::Core::Move::QuadMirror> unitMirrors;
	std::vector<int> allyTeamCellUnits;
};

CQuadField quadField;

struct QuadFieldQuery {
	std::vector<CUnit*>* units = nullptr;
	std::vector<int>* quads = nullptr;
	int threadOwner = 0;
	~QuadFieldQuery() {
		quadField.tempUnits[0].ReleaseVector(units);
		quadField.tempQuads[0].ReleaseVector(quads);
	}
};

#include "CrowdQuadField.inc"

struct Tally {
	long lists = 0, found = 0, different = 0, badIds = 0, stillFound = 0, stillDifferent = 0;
	long scans = 0, scanned = 0, scanDifferent = 0, rectDifferent = 0, rectFound = 0;
};

// skipMirror: now and then a unit moves and its copy is not told
Tally Run(unsigned seed, bool skipMirror) {
	constexpr int UNITS = 700;
	constexpr int STEPS = 120;
	quadField = CQuadField();
	Dice dice(seed);
	std::vector<CUnit> units(UNITS);
	std::vector<float3> speed(UNITS);
	Tally tally;

	for (int i = 0; i < UNITS; ++i) {
		units[i].id = i + 1;
		units[i].allyteam = dice.Roll(CQuadField::ALLY_TEAMS);
		units[i].radius = dice.Roll(6) == 0 ? 20.0f : 9.0f;
		units[i].immobile = i % 5 == 0;
		units[i].pos = {dice.In(900.0f, 1700.0f), dice.In(0.0f, 60.0f), dice.In(900.0f, 1700.0f)};
		speed[i] = {dice.In(-6.0f, 6.0f), 0.0f, dice.In(-6.0f, 6.0f)};
		quadField.MovedUnit(&units[i]);
	}

	for (int step = 0; step < STEPS; ++step) {
		for (int i = 0; i < UNITS; ++i) {
			CUnit& unit = units[i];
			unit.pos = unit.pos + speed[i];
			if (!skipMirror || dice.Roll(50) != 0)
				unit.Kt1Mirror();
			// the lists may lag the position; the copies may not
			if (dice.Roll(3) != 0 && !skipMirror)
				quadField.MovedUnit(&unit);

			switch (dice.Roll(200)) {
				case 0: {   // resized in the field
					unit.radius = dice.In(6.0f, 24.0f);
					unit.Kt1Mirror();
				} break;
				case 1: {   // resized and given away outside it
					quadField.RemoveUnit(&unit);
					unit.radius = dice.In(6.0f, 24.0f);
					unit.allyteam = (unit.allyteam + 1) % CQuadField::ALLY_TEAMS;
					unit.Kt1Mirror();
					quadField.MovedUnit(&unit);
				} break;
				case 2: {   // two units leave and come back with each other's id
					CUnit& other = units[(i + 1 + dice.Roll(UNITS - 1)) % UNITS];
					quadField.RemoveUnit(&unit);
					quadField.RemoveUnit(&other);
					std::swap(unit.id, other.id);
					quadField.MovedUnit(&unit);
					quadField.MovedUnit(&other);
				} break;
				default: break;
			}

			// a shot is led into a quad the target does not stand in
			CUnit& target = units[dice.Roll(UNITS)];
			const float3 lead = target.pos + float3(130.0f, 0.0f, 20.0f);
			const bool led = dice.Roll(20) == 0 && quadField.InsertUnitIf(&target, lead);

			{
				const float3 at = dice.Roll(4) == 0 ? lead : unit.pos;
				const float reach = dice.In(0.0f, 200.0f);
				QuadFieldQuery plain, mirrored;
				quadField.GetUnitsExact(plain, at, reach, false);
				QuadFieldQuery still;   // the immobile ones alone
				quadField.GetImmobileUnitsExact(still, at, reach);
				std::vector<CUnit*> of = *plain.units;
				std::erase_if(of, [](const CUnit* u) { return !u->immobile; });
				tally.stillDifferent += of != *still.units;
				tally.stillFound += long(of.size());
				quadField.GetUnitsExactMirrored(mirrored, at, reach);
				++tally.lists;
				tally.found += plain.units->size();
				tally.different += (*plain.units != *mirrored.units);
			}
			if (led)
				quadField.RemoveUnitIf(&target, lead);
		}
		for (const CQuadField::Quad& quad: quadField.baseQuads) {
			bool same = quad.units.size() == quad.unitIds.size();
			for (size_t i = 0; same && i < quad.units.size(); ++i)
				same = quad.units[i]->id == quad.unitIds[i];
			tally.badIds += !same;
		}
	}
	return tally;
}


// the shot gather as it was before the copies: every unit of every quad is read
std::vector<CUnit*> PlainGather(const float3& at, float radius, float scale) {
	std::vector<CUnit*> out;
	const int tempNum = gs->GetTempNum();
	QuadFieldQuery query;
	quadField.GetQuads(query, at, radius);
	for (const int qi: *query.quads) {
		for (CUnit* u: quadField.baseQuads[qi].units) {
			if (u->tempNum == tempNum)
				continue;
			u->tempNum = tempNum;
			const float reach = radius + u->collisionVolume.bounds * scale;
			if (at.SqDistance(u->collisionVolume.GetWorldSpacePos(u)) < reach * reach)
				out.push_back(u);
		}
	}
	return out;
}

// what a targeting scan takes of a list: the mid points within its range. nearMid: of the new list, else of the old one
std::vector<CUnit*> ScanList(const float3& at, float radius, bool nearMid) {
	QuadFieldQuery query;
	if (nearMid)
		quadField.GetUnitsNearMid(query, at, radius);
	else
		quadField.GetUnitsExactMid(query, at - float3(radius, 0.0f, radius), at + float3(radius, 0.0f, radius));
	std::vector<CUnit*> out;
	for (CUnit* u: *query.units) {
		if (!(u->midPos.SqDistance2D(at) > radius * radius))
			out.push_back(u);
	}
	return out;
}

// the whole list of a rectangle, read from the units or left out on the copies first (kt1crowdfast 1024)
std::vector<CUnit*> RectList(const float3& mins, const float3& maxs, bool copies) {
	KT1::Core::Move::matchSpeed.crowdFast = copies ? 1024 : 0;
	QuadFieldQuery query;
	quadField.GetUnitsExactMid(query, mins, maxs);
	return *query.units;
}

// silent: now and then a volume grows and the field is not told
Tally Gather(unsigned seed, bool silent) {
	constexpr int UNITS = 600;
	quadField = CQuadField();
	Dice dice(seed);
	std::vector<CUnit> units(UNITS);
	Tally tally;
	const auto shape = [&dice](CUnit& u) {
		u.collisionVolume.SetBounds(dice.Roll(10) == 0 ? dice.In(40.0f, 120.0f) : dice.In(4.0f, 20.0f));
		u.collisionVolume.offsets = dice.Roll(2) == 0 ? float3() : float3(dice.In(-20.0f, 20.0f), dice.In(-20.0f, 20.0f), dice.In(-20.0f, 20.0f));
	};
	for (int i = 0; i < UNITS; ++i) {
		CUnit& u = units[i];
		u.id = i + 1;
		u.pos = {dice.In(900.0f, 1700.0f), dice.In(0.0f, 60.0f), dice.In(900.0f, 1700.0f)};
		u.relMidPos = {dice.In(-30.0f, 30.0f), dice.In(0.0f, 40.0f), dice.In(-30.0f, 30.0f)};
		shape(u);
		u.PlaceMid();
		quadField.MovedUnit(&u);
	}
	for (int step = 0; step < 100; ++step) {
		for (CUnit& u: units) {
			u.pos = u.pos + float3(dice.In(-8.0f, 8.0f), 0.0f, dice.In(-8.0f, 8.0f));
			const float turn = dice.In(0.0f, 6.28f);
			u.cosine = std::cos(turn);
			u.sine = std::sin(turn);
			u.PlaceMid();
			u.Kt1Mirror();
			if (dice.Roll(3) == 0)
				quadField.MovedUnit(&u);
			if (dice.Roll(40) == 0) {
				shape(u);
				if (!silent)
					quadField.VolumeChanged(&u);
			}
			const float3 at = u.pos + float3(dice.In(-60.0f, 60.0f), dice.In(-10.0f, 80.0f), dice.In(-60.0f, 60.0f));
			const float radius = dice.In(0.0f, 60.0f);
			const float scale = dice.Roll(4) == 0 ? 1.75f : 1.0f;
			std::vector<CUnit*> got;
			std::vector<CFeature*> features;
			quadField.GetUnitsAndFeaturesColVol(at, radius, got, features, nullptr, scale);
			const std::vector<CUnit*> want = PlainGather(at, radius, scale);
			++tally.lists;
			tally.found += want.size();
			tally.different += got != want;

			const float range = dice.In(0.0f, 400.0f);
			const std::vector<CUnit*> scanned = ScanList(at, range, false);
			++tally.scans;
			tally.scanned += scanned.size();
			tally.scanDifferent += ScanList(at, range, true) != scanned;
			const float3 mins = at - float3(dice.In(0.0f, 300.0f), 0.0f, dice.In(0.0f, 300.0f)), maxs = at + float3(dice.In(0.0f, 300.0f), 0.0f, dice.In(0.0f, 300.0f));
			const std::vector<CUnit*> inRect = RectList(mins, maxs, false);
			tally.rectDifferent += RectList(mins, maxs, true) != inRect;
			tally.rectFound += inRect.size();
		}
	}
	return tally;
}

// the shots of a loaded game at units that stand still, so that nothing files them again after the load
Tally LoadedGather(unsigned seed) {
	constexpr int UNITS = 600;
	quadField = CQuadField();
	Dice dice(seed);
	std::vector<CUnit> units(UNITS);
	Tally tally;
	for (int i = 0; i < UNITS; ++i) {
		CUnit& u = units[i];
		u.id = i + 1;
		u.pos = {dice.In(900.0f, 1700.0f), dice.In(0.0f, 60.0f), dice.In(900.0f, 1700.0f)};
		u.relMidPos = {0.0f, dice.In(0.0f, 20.0f), 0.0f};
		u.collisionVolume.SetBounds(dice.In(8.0f, 60.0f));
		u.PlaceMid();
		quadField.MovedUnit(&u);
	}
	// the engine's order (CregLoadSaveHandler): all members are read, then the quad field's PostLoad runs, then the units'
	quadField.Loaded();
	for (CUnit& u: units) {
		u.kt1Mirror = nullptr;
		u.collisionVolume.Loaded();
	}
	quadField.PostLoad();
	for (CUnit& u: units)
		u.collisionVolume.PostLoad();

	for (int shot = 0; shot < 20000; ++shot) {
		const float3 at = units[dice.Roll(UNITS)].midPos + float3(dice.In(-60.0f, 60.0f), dice.In(-20.0f, 20.0f), dice.In(-60.0f, 60.0f));
		std::vector<CUnit*> got;
		std::vector<CFeature*> features;
		quadField.GetUnitsAndFeaturesColVol(at, 0.0f, got, features, nullptr, 1.0f);
		const std::vector<CUnit*> want = PlainGather(at, 0.0f, 1.0f);
		++tally.lists;
		tally.found += want.size();
		tally.different += got != want;
	}
	for (const CQuadField::Quad& quad: quadField.baseQuads) {
		bool same = quad.units.size() == quad.unitIds.size();
		for (size_t i = 0; same && i < quad.units.size(); ++i)
			same = quad.units[i]->id == quad.unitIds[i];
		tally.badIds += !same;
	}
	return tally;
}

}

TEST_CASE("KT1 crowd: the query on the copies lists the same units in the same order")
{
	for (const unsigned seed: {1u, 2u, 3u}) {
		const Tally tally = Run(seed, false);
		CHECK(tally.different == 0);
		CHECK(tally.badIds == 0);
		CHECK(tally.stillDifferent == 0);
		CHECK(tally.stillFound > 10000);
		CHECK(tally.lists > 80000);
		CHECK(tally.found > tally.lists);
	}
}

TEST_CASE("KT1 crowd: the comparison sees a unit whose copy was not told of a move")
{
	CHECK(Run(1, true).different > 100);
}

TEST_CASE("KT1 crowd: the shot gather lists the units it listed before it used the copies, in the same order")
{
	for (const unsigned seed: {1u, 2u, 3u}) {
		const Tally tally = Gather(seed, false);
		CHECK(tally.different == 0);
		CHECK(tally.found > tally.lists);
	}
}

TEST_CASE("KT1 crowd: a targeting scan finds the units it found before it used the copies, in the same order")
{
	for (const unsigned seed: {1u, 2u, 3u}) {
		const Tally tally = Gather(seed, false);
		CHECK(tally.scanDifferent == 0);
		CHECK(tally.rectDifferent == 0);
		CHECK(tally.rectFound > 1000);
		CHECK(tally.scanned > tally.scans * 10);
	}
}

TEST_CASE("KT1 crowd: the shot gather's comparison sees a volume that grew unannounced")
{
	CHECK(Gather(1, true).different > 20);
}

TEST_CASE("KT1 crowd: after a load the shot gather still finds the units that stand still")
{
	for (const unsigned seed: {1u, 2u, 3u}) {
		const Tally tally = LoadedGather(seed);
		CHECK(tally.different == 0);
		CHECK(tally.badIds == 0);
		CHECK(tally.found > tally.lists);
	}
}
