/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 crowd step cost (KT1CrowdFast 1): GetUnitsExactMirrored finds the units GetUnitsExact finds, in the same order, while
// units move, change size, change owner, leave and give their id away. The functions are QuadField.cpp's own, cut from it at
// build time; the class around them is a small one. Not covered: that the engine calls Kt1Mirror wherever it moves or
// resizes a unit, and the copies after a load.

#include "CrowdShim.h"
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
};
GlobalSynced globalSynced;
GlobalSynced* gs = &globalSynced;

struct CUnit {
	int id = 0;
	int allyteam = 0;
	float3 pos;
	float radius = 8.0f;
	int mtTempNum[1] = {0};
	std::vector<int> quads;
	KT1::Core::Move::QuadMirror* kt1Mirror = nullptr;
	void Kt1Mirror() {
		if (kt1Mirror != nullptr)
			*kt1Mirror = {pos.x, pos.z, radius};
	}
};

float UnitQuadReach(const CUnit* unit) { return unit->radius; }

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
	void MovedUnit(CUnit* unit);
	void RemoveUnit(CUnit* unit);
	bool InsertUnitIf(CUnit* unit, const float3& wpos);
	bool RemoveUnitIf(CUnit* unit, const float3& wpos);

	std::vector<Quad> baseQuads;
	std::array<QueryVectorCache<CUnit*>, 1> tempUnits;
	std::array<QueryVectorCache<int>, 1> tempQuads;

private:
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
	long lists = 0, found = 0, different = 0, badIds = 0;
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

}

TEST_CASE("KT1 crowd: the query on the copies lists the same units in the same order")
{
	for (const unsigned seed: {1u, 2u, 3u}) {
		const Tally tally = Run(seed, false);
		CHECK(tally.different == 0);
		CHECK(tally.badIds == 0);
		CHECK(tally.lists > 80000);
		CHECK(tally.found > tally.lists);
	}
}

TEST_CASE("KT1 crowd: the comparison sees a unit whose copy was not told of a move")
{
	CHECK(Run(1, true).different > 100);
}
