/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

// #undef NDEBUG

#include <array>
#include <atomic>
#include <cstring>

#include "Sim/Units/SupComUnitState.h"
#include "Sim/MoveTypes/GroundMoveType.h"
#include "Game/KT1/Host/StepCosts.h" // KT1 hook: opt-in wall times
#include "Game/KT1/Core/Move/JobRange.h"
#include "Game/KT1/Core/Move/FetchAhead.h" // KT1 hook: march cost
#include "Sim/MoveTypes/SupComMoveTimers.h"
#include "Game/KT1/Rules/Tiers/KT1Tiers.h" // KT1 hook: Tiers
#include "GroundMoveSystem.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h" // KT1 hook: march cost
#include "Sim/MoveTypes/SupComHalfRate.h"
#include "Sim/MoveTypes/SupComAvoidSnapshot.h"

#include "Sim/Ecs/Registry.h"
#include "Sim/Features/Feature.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/Components/MoveTypesComponents.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"

#include "System/EventHandler.h"
#include "System/SupComExactVerify.h"
#include "System/SupComSimSwitch.h"
#include "System/TimeProfiler.h"
#include "System/Threading/ThreadPool.h"

using namespace MoveTypes;

void GroundMoveSystem::Init() {}

template<typename T, typename F>
void issue_events(F func)
{
    auto view = Sim::registry.view<T>();
    view.each([&](T& comp){
        std::for_each(comp.value.begin(), comp.value.end(), func);
        comp.value.clear();
    });
}

// KT1 hook: retain existing MT phases, original unit indices and collision job IDs.
template<class Run>
static void MovementJobs(int n,Run run) {
	const int width=KT1::StepCosts::width;
	if (width==1) {
		for_mt(0,n,run);
		return;
	}
	for_mt(0,KT1::Core::Move::JobCount(n,width),[&](int group) {
		KT1::Core::Move::RunGroup(n,width,group,run);
	});
}

// KT1 hook: march cost. One serial pass's units (Core/Move/FetchAhead.h)
static KT1::Core::Move::AheadList aheadUnits;
static void FetchNext(int id, bool ground = false)
{
	aheadUnits.At(id, [ground](int stage, int next) { CSupComGroundMoveType::FetchUnit(stage, next, ground); });
}

void GroundMoveSystem::Update() {
    const bool fetchAhead = CSupComGroundMoveType::FetchesAhead();
    // TODO: GroundMove could become a component (or series of components) and then the extra indirection wouldn't be
    // needed. Though that will be a bigger change.
	{
		SCOPED_TIMER("Sim::Unit::MoveType::1::UpdateTraversalPlan");
		SupComMoveTimers::Begin();
		// supcom: with the plan split the path switch writes nothing the snapshot copies, so the snapshot is taken after it, and
		// only when a unit that wants to move will read it. Mod option supcomsnapshotlate (default on)
		static const SupComSimSwitch::Switch late{"SupComSnapshotLate", true};
		const bool snapshotLate = late && SupComAvoidSnapshot::PlanSplit();
		std::atomic<bool> snapshotRead{false};
		if (!snapshotLate) {
			SCOPED_TIMER("Sim::Unit::MoveType::1a::AvoidSnapshot");
			SupComAvoidSnapshot::Take(); // supcom: avoidance reads the pre-pass state (SupComAvoidSnapshot.h)
		}
        auto view = Sim::registry.view<GroundMoveType>();
		SupComHalfRate::Prepare(int(unitHandler.MaxUnits()));   // supcom: the sleep bits, sized before the parallel pass
		{
		KT1::StepCosts::Mark(KT1::StepCosts::Snapshot);
		SCOPED_TIMER("Sim::Unit::MoveType::1b::PathSwitch"); // with AvoidPlanSplit on: the new-path check only
        MovementJobs(int(view.size()), [&view, &snapshotRead](const int i){
            auto entity = (*view.storage<GroundMoveType>())[i];
            auto unitId = view.get<GroundMoveType>(entity);

            CUnit* unit = unitHandler.GetUnit(unitId.value);
			CGroundMoveType* moveType = static_cast<CGroundMoveType*>(unit->moveType);
            assert(moveType != nullptr);

            #ifndef NDEBUG
			unit->SanityCheck();
            #endif

			if (SupComHalfRate::PlanOffTick(unit)) return; // supcom: idle half rate for the plan (SupComHalfRate.h)
			moveType->UpdateTraversalPlan();
			if (!moveType->WantToStop() && !snapshotRead.load(std::memory_order_relaxed)) snapshotRead.store(true, std::memory_order_relaxed);
		});
		}
		KT1::StepCosts::Mark(KT1::StepCosts::Switch);
		if (snapshotLate && snapshotRead.load(std::memory_order_relaxed)) {
			SCOPED_TIMER("Sim::Unit::MoveType::1a::AvoidSnapshot");
			SupComAvoidSnapshot::Take();
			KT1::StepCosts::Mark(KT1::StepCosts::Snapshot);
		}
		// supcom: AvoidPlanSplit, every unit's avoidance, then every unit's speed and heading (SupComAvoidSnapshot.h)
		if (SupComAvoidSnapshot::PlanSplit()) {
			for (int part = 2; part <= 3; ++part) {
				// supcom timers: part 2 is obstacle avoidance, part 3 speed and heading (FollowPath)
				const spring_time t0 = spring_gettime();
				MovementJobs(int(view.size()), [&view, part](const int i) {
					auto entity = (*view.storage<GroundMoveType>())[i];
					const int id = view.get<GroundMoveType>(entity).value;
					if (SupComHalfRate::PlanSkipNow(id)) return; // supcom: the same bit, without reading the unit (SupComHalfRate.h)
					CUnit* unit = unitHandler.GetUnit(id);
					if (unit->supcomState->supcomPlanSkip) return; // supcom: idle half rate (SupComHalfRate.h)
					static_cast<CGroundMoveType*>(unit->moveType)->SupComPlanPart(part);
				});
				KT1::StepCosts::Mark(part==2? KT1::StepCosts::Avoid: KT1::StepCosts::Follow);
				static TimerNameRegistrar tnrAvoid("Sim::Unit::MoveType::1c::Avoidance");
				static TimerNameRegistrar tnrFollow("Sim::Unit::MoveType::1d::AccelHeadingFollowPath");
				CTimeProfiler::GetInstance().AddTime((part == 2) ? hashString("Sim::Unit::MoveType::1c::Avoidance") : hashString("Sim::Unit::MoveType::1d::AccelHeadingFollowPath"), t0, spring_gettime() - t0);
			}
		}
	}
	{
		SCOPED_TIMER("Sim::Unit::MoveType::2::UpdatePreCollisions");

        // These two sections are ST due to the numerous synced vars being changed.
        {
            auto view = Sim::registry.view<ChangeHeadingEvent>();
            aheadUnits.Begin(fetchAhead);
            if (fetchAhead)
                view.each([](const ChangeHeadingEvent& event){ if (event.changed) aheadUnits.Add(event.unitId); });
            view.each([](ChangeHeadingEvent& event){
                if (event.changed) {
                    FetchNext(event.unitId);
                    CUnit* unit = unitHandler.GetUnit(event.unitId);
                    CGroundMoveType* moveType = static_cast<CGroundMoveType*>(unit->moveType);
                    moveType->ChangeHeading(event.deltaHeading);
                    event.changed = false;
                }
            });
        }
        {
            auto view = Sim::registry.view<ChangeMainHeadingEvent>();
            aheadUnits.Begin(fetchAhead);
            if (fetchAhead)
                view.each([](const ChangeMainHeadingEvent& event){ if (event.changed) aheadUnits.Add(event.unitId); });
            view.each([](ChangeMainHeadingEvent& event){
                if (event.changed) {
                    FetchNext(event.unitId);
                    CUnit* unit = unitHandler.GetUnit(event.unitId);
                    CGroundMoveType* moveType = static_cast<CGroundMoveType*>(unit->moveType);
                    if (SupComExactVerify::On() && SupComHalfRate::HeadingSettledNow(event.unitId)) {
                        const auto Words = [unit]() { return std::array<float3, 3>{float3(unit->frontdir), float3(unit->rightdir), float3(unit->updir)}; };
                        const auto before = Words();
                        const short heading = unit->heading;
                        moveType->SetMainHeading();
                        const auto after = Words();
                        SupComExactVerify::Check(SupComExactVerify::IDLE_HEADING, std::memcmp(&before, &after, sizeof(before)) == 0
                            && unit->heading == heading && moveType->GetWantedHeading() == heading, unit->id);
                    } else {
                        moveType->SetMainHeading();
                    }
                    event.changed = false;
                }
            });
        }
    }
	{
        auto view = Sim::registry.view<GroundMoveType>();
		{
		KT1::StepCosts::Mark(KT1::StepCosts::Heading);
		SCOPED_TIMER("Sim::Unit::MoveType::2b::UnitPosition");
        MovementJobs(int(view.size()), [&view](const int i){
            auto entity = (*view.storage<GroundMoveType>())[i];
            auto unitId = view.get<GroundMoveType>(entity);

            CUnit* unit = unitHandler.GetUnit(unitId.value);
			CGroundMoveType* moveType = static_cast<CGroundMoveType*>(unit->moveType);
            assert(moveType != nullptr);

			// Released cargo is integrated once, in UpdateControlledDrop. Ground steering
			// would overwrite its fall velocity before the serial step.
			if (!unit->IsFalling())
				moveType->UpdateUnitPosition();
			SupComHalfRate::MarkPreQuiet(unit); // supcom: the serial step below has nothing to do for it (SupComHalfRate.h)
		});
		}

		KT1::StepCosts::Mark(KT1::StepCosts::Position);
		SCOPED_TIMER("Sim::Unit::MoveType::2c::PreCollisions");
		aheadUnits.Begin(fetchAhead);
		if (fetchAhead)
			view.each([](const GroundMoveType& unitId){ if (!SupComHalfRate::AsleepNow(unitId.value) && !SupComHalfRate::PreQuietNow(unitId.value)) aheadUnits.Add(unitId.value); });
		bool othersReached = false;   // a unit's step may have changed a later unit: from there on every unit is read again
		view.each([&othersReached](GroundMoveType& unitId){
			if (SupComHalfRate::AsleepNow(unitId.value)) {
				// supcom: asleep this frame: as below, Tiers first, else SkipGround's count and skip, without reading the unit
				if (KT1::Tiers::on && KT1::Tiers::Asleep(unitHandler.GetUnit(unitId.value))) return; // KT1 hook: Tiers
				SupComHalfRate::TallySleep();
				return;
			}
			const bool nothingToDo = !othersReached && SupComHalfRate::PreQuietNow(unitId.value);
			if (nothingToDo && !SupComExactVerify::On()) {
				SupComHalfRate::TallySleep(); // supcom: SkipGround's count; the rest would change nothing
				return;
			}
			FetchNext(unitId.value);
			CUnit* unit = unitHandler.GetUnit(unitId.value);
			CGroundMoveType* moveType = static_cast<CGroundMoveType*>(unit->moveType);
            assert(moveType != nullptr);

			if (nothingToDo) {
				const auto before = moveType->SupComPreWords();
				if (!SupComHalfRate::SkipGround(unit)) moveType->UpdatePreCollisions();
				SupComExactVerify::Check(SupComExactVerify::IDLE_PRE, before == moveType->SupComPreWords(), unit->id);
				return;
			}
			if (KT1::Tiers::Asleep(unit)) return; // KT1 hook: Tiers
			if (SupComHalfRate::SkipGround(unit)) return; // supcom: idle half rate (SupComHalfRate.h)
			othersReached |= moveType->UpdatePreCollisions();

            // this unit is not coming back, kill it now without any death
            // sequence (s.t. deathScriptFinished becomes true immediately)
            if (!unit->pos.IsInBounds() && (unit->speed.w > MAX_UNIT_SPEED)) {
                othersReached = true;
                unit->ForcedKillUnit(nullptr, false, true, -CSolidObject::DAMAGE_KILLED_OOB);
            }
		});
	}
    {
        KT1::StepCosts::Mark(KT1::StepCosts::PreCollision);
        SCOPED_TIMER("Sim::Unit::MoveType::3::CollisionDetection");
        auto view = Sim::registry.view<GroundMoveType>();
        //size_t count = view.storage<GroundMoveType>().size();
        MovementJobs(int(view.size()), [&view](const int i){
            auto entity = (*view.storage<GroundMoveType>())[i];
            assert( Sim::registry.valid(entity) );
            assert( Sim::registry.all_of<GroundMoveType>(entity) );
            assert( !Sim::registry.all_of<GeneralMoveType>(entity) );

            auto unitId = view.get<GroundMoveType>(entity);
            if (SupComHalfRate::AsleepNow(unitId.value)) return; // supcom: asleep (below); its job id is never read

            CUnit* unit = unitHandler.GetUnit(unitId.value);
            CGroundMoveType* moveType = static_cast<CGroundMoveType*>(unit->moveType);
            assert(moveType != nullptr);

            moveType->SetMtJobId(i);
            if (SupComHalfRate::Asleep(unit)) return; // supcom: SupComMoveSleep, a moving unit's test still finds it (SupComHalfRate.h)
            moveType->UpdateCollisionDetections();
        });
        CGroundMoveType::TakeOverlapTurns(); // KT1 hook: M21P
    }
	{
        KT1::StepCosts::Mark(KT1::StepCosts::Collision);
        SCOPED_TIMER("Sim::Unit::MoveType::4::ProcessCollisionEvents");

        issue_events<UnitCrushEvents>([](const UnitCrushEvent& event) {
            event.collidee->Kill(event.collider, event.crushImpulse, true);
        });
        issue_events<FeatureCrushEvents>([](const FeatureCrushEvent& event) {
            event.collidee->Kill(event.collider, event.crushImpulse, true);
        });
        issue_events<UnitCollisionEvents>([&](const UnitCollisionEvent& event) {
            eventHandler.UnitUnitCollision(event.collider, event.collidee);
        });
        issue_events<FeatureCollisionEvents>([](const FeatureCollisionEvent& event) {
            eventHandler.UnitFeatureCollision(event.collider, event.collidee);
        });
        issue_events<FeatureMoveEvents>([](const FeatureMoveEvent& event) {
            quadField.RemoveFeature(event.collidee);
            event.collidee->Move(event.moveImpulse, true);
            quadField.AddFeature(event.collidee);
        });
	}
	{
        // TODO: the vars are synced and that's what is stopping this being MT'ed.
        // Need an alternative method to support sync values that doesn't stop MT.
        // Same for change heading above as well.
        KT1::StepCosts::Mark(KT1::StepCosts::Events);
        SCOPED_TIMER("Sim::Unit::MoveType::5::UpdateGround");
        auto view = Sim::registry.view<GroundMoveType>();
        CSupComGroundMoveType::BeginCrossStep(true); // KT1 hook: march cost
        aheadUnits.Begin(fetchAhead);
        if (fetchAhead)
            view.each([](const GroundMoveType& unitId){ if (!SupComHalfRate::PlanSkipNow(unitId.value)) aheadUnits.Add(unitId.value); });
        view.each([&view](GroundMoveType& unitId){
            FetchNext(unitId.value, true);
            CUnit* unit = unitHandler.GetUnit(unitId.value);
            CGroundMoveType* moveType = static_cast<CGroundMoveType*>(unit->moveType);
            assert(moveType != nullptr);
            CSupComGroundMoveType::BeginCrossUnit(unit); // KT1 hook: march cost
            if (unit->supcomState->supcomPlanSkip) {
                // supcom: idle half rate (SupComHalfRate::PlanOffTick); the map edge still holds every tick (MAP-EDGE-UNIT-INSIDE)
                if (unit->GetTransporter() == nullptr && !unit->IsSkidding() && !unit->IsFalling())
                    moveType->KeepInsideMap();
                CSupComGroundMoveType::CrossUnitDone(unit);
                return;
            }
            const bool sample = KT1::StepCosts::Sample(gs->frameNum, unitId.value); // KT1 hook: Ground split, x13
            bool moved;
            {
                KT1::StepCosts::Slice timer(KT1::StepCosts::GUpdate, sample);
                moved = moveType->Update();
            }
            if (moved) {
                SupComMoveTimers::Section st(SupComMoveTimers::GMovedEvent);
                KT1::StepCosts::Slice timer(KT1::StepCosts::GMoved, sample);
                eventHandler.UnitMoved(unit);
            }
            CSupComGroundMoveType::CrossUnitDone(unit); // KT1 hook: march cost

            #ifndef NDEBUG
            unit->SanityCheck();
            #endif
        });
        CSupComGroundMoveType::BeginCrossStep(false);
    }
	SupComMoveTimers::Flush();
	KT1::StepCosts::Mark(KT1::StepCosts::Ground);
}

void GroundMoveSystem::Shutdown() {}
