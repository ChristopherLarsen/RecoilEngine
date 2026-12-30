/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: publishes what the family's draw systems read (Core/FxEvents/FxSamples.h) as Host/Snapshot<T>: the def
// tables once at Start, the samples at each step's end. Made only with the switch on (not in check mode, where the Lua
// draws). Outputs only: it reads the sim and writes nothing synced, draws no random number and is not in the sync checksum
// (a piece position it reads may fill the engine's own cache of that piece's transform, as any piece read does).
// No allocation in a step: every buffer is sized at Start, and a unit def's piece numbers are found once, at its first unit.

#ifndef KT1_FX_EVENTS_PUBLISH_H
#define KT1_FX_EVENTS_PUBLISH_H

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/Common/DenseIndex.h"
#include "Game/KT1/Core/FxEvents/FxBuildWork.h"
#include "Game/KT1/Core/FxEvents/FxSamplePlan.h"
#include "Game/KT1/Core/FxEvents/FxWorld.h"
#include "Game/KT1/Host/Snapshot.h"
#include "Game/KT1/Host/StepRows.h"

class CFeature;
class CProjectile;
class CUnit;

namespace KT1::Fx {

class Publisher {
public:
	Publisher() = default;
	~Publisher();
	Publisher(const Publisher&) = delete;
	Publisher& operator=(const Publisher&) = delete;

	// game setup: sizes every buffer, commits the def tables and puts every snapshot on the board
	void Start(const Core::Fx::FxDrawDefs& defs, const Core::Fx::BuildWorkConfig& work, int step, bool sampleShotVelocities);
	void CaptureShotVelocities(int step);                                    // after Lua GameFrame
	void Step(int step, const Core::Fx::WorldQuery& world);     // a step's end: every sample

	// a new object has its id: Snapshot::Previous must not blend it with the one that had the id before
	void UnitCreated(int id);
	void ProjectileCreated(int id);
	void FeatureCreated(const CFeature& feature);
	void FeatureDestroyed(int id);
	void Placed(int unit, int deathStep, int feature);
	void NoteDeath(int unit, int step);

private:
	// piece numbers of a unit def, found at its first unit that needs them
	struct UnitPieces {
		std::array<int32_t, Core::Fx::TRACK_FEET> foot{};
		std::array<int32_t, Core::Fx::NANO_SOURCES> nano{};
		uint8_t nanos = 0;
		std::array<int32_t, Core::Fx::CONTRAIL_POINTS> contrail{};
		uint8_t feet = 0, contrails = 0;
		bool nanoKnown = false, feetKnown = false, contrailKnown = false, wingPair = false;
	};
	struct ShotVelocity { Core::Fx::Vec3 velocity; int step = -1; };
	struct FeatureRot { std::array<float, 9> basis{}; float x = 0.0f, z = 0.0f; };   // DESIGN: a 3 x 3 rotation

	void Defs(const Core::Fx::FxDrawDefs& defs, int step);
	void Units(int step);                                                    // FxEventsPublish.cpp
	void AddRuleFlags(const CUnit& unit, const Core::Fx::UnitNeed& need, Core::Fx::UnitFxSample& sample) const;
	// KT1FxLate (FxEventsPublishLate.cpp): the step leaves rows, a picture that reads puts the last two steps' into the snapshots
	void UnitsLate(int step);
	void ShotsLate(int step, const Core::Fx::WorldQuery& world);
	void CheckLate(int step, const Core::Fx::WorldQuery& world);
	void Settle();
	template<class T> void Put(Snapshot<T>& shown, StepRows<T>& rows, int id, uint32_t serial, const T& value) {
		if (lateStep) rows.Add(id, serial, value);
		else shown.Put(id, serial, value);
	}
	void Shots(int step, const Core::Fx::WorldQuery& world);
	void Features(int step);
	void AddFeature(const CFeature& feature);
	void ReadUnits();                                                        // `unitAhead`, on all threads
	Core::Fx::ShotSample ShotOf(const CProjectile& p, int step, const Core::Fx::WorldQuery& world) const;
	Core::Fx::UnitNeed NeedOf(const CUnit& unit) const;
	Core::Fx::UnitFxSample SampleOf(const CUnit& unit, const Core::Fx::UnitNeed& need, bool askSonar = true) const;
	void Boarding(const CUnit& unit);
	void Build(const CUnit& unit, const Core::Fx::UnitNeed& need, int step);   // FxEventsPublishWork.cpp
	void Track(const CUnit& unit);
	void FindFeet(const CUnit& unit);                                        // its def's foot pieces, once
	Core::Fx::TrackSample TrackOf(const CUnit& unit) const;                  // after FindFeet
	void Muzzle(const CUnit& unit);
	void Contrail(const CUnit& unit);
	bool Aim(const Core::Fx::BuildTarget& work, Core::Fx::BuildSample& out) const;
	void Sources(const CUnit& unit, Core::Fx::BuildSample& out);
	void PieceNames(const CUnit& unit);                                      // into `pieceNames`

	Core::Fx::BuildWorkConfig work;
	Snapshot<Core::Fx::WeaponFx> weaponDefs;
	Snapshot<Core::Fx::UnitDefFx> unitDefs;
	Snapshot<Core::Fx::FeatureDefFx> featureDefs;
	Snapshot<Core::Fx::ShotSample> shots;
	Snapshot<Core::Fx::UnitFxSample> units;
	Snapshot<Core::Fx::FeatureFxSample> features;
	Snapshot<Core::Fx::PlacedWreckSample> placed;
	struct Placement { int unit; Core::Fx::PlacedWreckSample wreck; };
	std::vector<Placement> placements;
	// A unit slot can die twice in a single step. Never resolve an ambiguous placement by last writer.
	struct DeathStamp { int last = -1, ambiguousThrough = -1; };
	std::vector<DeathStamp> deathStamps;
	Snapshot<Core::Fx::BuildSample> builds;
	Snapshot<Core::Fx::BoardingSample> boarding;
	Snapshot<Core::Fx::TrackSample> tracks;
	Snapshot<Core::Fx::MuzzleSample> muzzles;
	Snapshot<Core::Fx::ContrailSample> contrails;

	std::vector<Core::Fx::UnitNeed> needs;          // by unit def id
	std::vector<UnitPieces> pieces;                 // by unit def id
	std::vector<uint8_t> chargedWeapon;             // by weapon def id
	std::vector<uint8_t> featureKind;               // by feature def id: 0 not sampled
	std::vector<uint32_t> unitSerial, shotSerial, featureSerial;
	std::vector<ShotVelocity> shotVelocities;                    // per-ID, transient presentation data
	std::vector<FeatureRot> rotations;              // by feature id: recomputed only when the feature turned
	std::vector<Core::Fx::UnitFxSample> unitAhead;  // scratch, by place in the list of active units: read before the serial pass
	std::vector<Core::Fx::ShotSample> shotAhead;    // scratch, by place in the list of active projectiles
	std::vector<int> featureGone;                   // sampled features destroyed since the last step: removed from `features` (RND-003-A)
	Core::DenseIndex sampled;                       // the features that get a sample
	std::vector<std::string_view> pieceNames;       // scratch: a model's piece names
	StepRows<Core::Fx::UnitFxSample> unitRows;      // KT1FxLate: by place in the list of active units
	StepRows<Core::Fx::ShotSample> shotRows;        // by place in the list of active projectiles
	StepRows<Core::Fx::BuildSample> buildRows;
	StepRows<Core::Fx::BoardingSample> boardingRows;
	StepRows<Core::Fx::TrackSample> trackRows;
	StepRows<Core::Fx::MuzzleSample> muzzleRows;
	StepRows<Core::Fx::ContrailSample> contrailRows;
	std::vector<uint8_t> unitMore;                  // scratch, by place: the unit needs more than its sample
	std::vector<int32_t> unitPlace;                 // by unit id: its place in this step's list
	std::vector<int32_t> sonars;                    // scratch
	std::vector<const CUnit*> legged;               // scratch: this step's walkers
	bool lateStep = false;                          // this step leaves rows
	bool swept = false;                             // the features made before the event client are in `sampled`
};

} // namespace KT1::Fx

#endif
