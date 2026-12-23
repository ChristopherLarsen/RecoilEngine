/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// supcom: see SupComHalfRate.h.

#include "Sim/Units/SupComUnitState.h"
#include "SupComHalfRate.h"

#include <algorithm>
#include <vector>

#include "Game/GameSetup.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Move/IdleStep.h"
#include "Game/KT1/Rules/Tiers/KT1Tiers.h" // KT1 hook: Tiers
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/AAirMoveType.h"
#include "Sim/MoveTypes/GroundMoveType.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "System/Log/ILog.h"
#include "System/SupComSimSwitch.h"

namespace {
	constexpr int IDLE_FRAMES = 1;    // PRF-002 v3 R2: the update that shows no change runs; idle (half rate) from the next tick
	constexpr int HIT_FRAMES = 1;     // PRF-002 v1 R4: damage wakes the unit for the next tick
	constexpr int SLEEP_FRAMES = KT1::Core::Rate::Of30(30, GAME_SPEED);  // PLACEHOLDER (no released value): idle and unmoved this many frames before sleeping

	bool OffStep(const CUnit* u) { return KT1::Core::Move::IdleOffStep(u->id, gs->frameNum, GAME_SPEED); }

	int countFrame = -1;
	int gTot = 0, gHalf = 0, aTot = 0, aHalf = 0;

	bool Enabled() {
		static const SupComMatch::Value<bool> enabled{[] {
			const auto& mo = CGameSetup::GetModOptions();
			const auto it = mo.find("supcom_half_rate");
			return it == mo.end() || it->second != "0";   // on unless the game turns it off
		}};
		return enabled;
	}

	void Tally(bool ground, bool half) {
		const int f = gs->frameNum;
		if (f != countFrame) {
			if (countFrame >= 0 && countFrame % 300 == 0)
				LOG("[HALFRATE] f=%d ground %d/%d air %d/%d on half rate", countFrame, gHalf, gTot, aHalf, aTot);
			countFrame = f;
			gTot = gHalf = aTot = aHalf = 0;
		}
		if (ground) { ++gTot; gHalf += half; } else { ++aTot; aHalf += half; }
	}

	// UnitIdle without its note of the health
	bool UnitIdleSameHealth(const CUnit* u) {
		return u->health == u->supcomState->supcomLastHealth && !u->beingBuilt && !u->isDead && !u->IsStunned() && !u->IsSkidding()
			&& u->GetTransporter() == nullptr && u->commandAI != nullptr && u->commandAI->commandQue.empty()
			&& u->lastAttackFrame < gs->frameNum - HIT_FRAMES;
	}

	bool UnitIdle(CUnit* u) {
		// PRF-002 v1 R2: a change of health (damage or regeneration) is a change: awake on the next tick
		const bool sameHealth = (u->health == u->supcomState->supcomLastHealth);
		u->supcomState->supcomLastHealth = u->health;
		return sameHealth && !u->beingBuilt && !u->isDead && !u->IsStunned() && !u->IsSkidding() && u->GetTransporter() == nullptr
			&& u->commandAI != nullptr && u->commandAI->commandQue.empty()
			&& u->lastAttackFrame < gs->frameNum - HIT_FRAMES;
	}

	// this frame's PlanOffTick bits by unit id (Prepare, PlanSkipNow, AsleepNow); 1 plan skip, 2 asleep, 4 heading settled, 8 pre-collision step quiet
	struct Bits { std::uint64_t stamp = SupComMatch::Stamp(-1); unsigned char b = 0; };   // stamp: the match and frame
	bool Now(const Bits& x) { return x.stamp == SupComMatch::Stamp(gs->frameNum); }
	std::vector<Bits> bits;
	bool Bit(int id, unsigned char bit) { return id >= 0 && id < (int)bits.size() && Now(bits[id]) && (bits[id].b & bit) != 0; }
	bool BitsOn() { static const SupComSimSwitch::Switch on{"SupComSleepBits", true}; return on; }

	// the run of idle frames, kept in the unit; true when the unit is on half rate this frame
	bool Half(CUnit* u, bool idle) {
		if (!idle) { u->supcomState->supcomIdleRun = 0; return false; }
		if (u->supcomState->supcomIdleRun < IDLE_FRAMES) { ++u->supcomState->supcomIdleRun; return false; }
		return true;
	}
}

bool SupComHalfRate::SkipGround(CUnit* u)
{
	if (!Enabled())
		return false;
	if (u->supcomState->supcomSleep) { Tally(true, true); return true; }
	const CGroundMoveType* mt = static_cast<const CGroundMoveType*>(u->moveType);
	const bool idle = UnitIdle(u) && u->speed.w == 0.0f && mt->SupComQuiet();
	const bool half = Half(u, idle);
	Tally(true, half);
	const bool skip = half && OffStep(u) && !KT1::Tiers::FarVisit(u);   // KT1 hook: Tiers (R7: a far unit's visit runs)
	if (!skip) u->supcomState->supcomMoveFrame = gs->frameNum;
	return skip;
}


extern AAirMoveType::GetGroundHeightFunc amtGetGroundHeightFuncs[6];   // AAirMoveType.cpp

bool SupComHalfRate::LandedRest(CUnit* u)
{
	if (!Enabled() || u->beingBuilt)
		return false;
	const bool rest = UnitIdle(u) && u->speed.x == 0.0f && u->speed.y == 0.0f && u->speed.z == 0.0f
		&& u->pos.y == amtGetGroundHeightFuncs[u->unitDef->canSubmerge](u->pos.x, u->pos.z);   // the height UpdateLanded settles to
	const bool half = Half(u, rest);
	Tally(false, half);
	const bool skip = half && OffStep(u)   // PRF-002 v1 R1: updated when tick + id is even
		&& !KT1::Tiers::FarVisit(u);   // KT1 hook: Tiers (R7: a far unit's visit runs)
	if (!skip) u->supcomState->supcomMoveFrame = gs->frameNum;
	return skip;
}

bool SupComHalfRate::PlanOffTick(CUnit* u)
{
	static const SupComSimSwitch::Switch on{"SupComHalfRatePlan", true};
	static const SupComSimSwitch::Switch sleepOn{"SupComMoveSleep", true};
	const bool odd = OffStep(u);   // never at 10 steps a second
	bool skip = false;
	if (on && Enabled() && (odd || sleepOn)) {
		// the idle test of SkipGround, read only (the health it compares with is the last pre-collision step's)
		const CGroundMoveType* mt = static_cast<const CGroundMoveType*>(u->moveType);
		skip = u->health == u->supcomState->supcomLastHealth && !u->beingBuilt && !u->isDead && !u->IsStunned() && !u->IsSkidding() && !u->IsFalling()
			&& u->GetTransporter() == nullptr && !u->requestRemoveUnloadTransportId && u->commandAI != nullptr && u->commandAI->commandQue.empty()
			&& u->lastAttackFrame < gs->frameNum - HIT_FRAMES && u->speed.w == 0.0f && mt->SupComPlanQuiet();
		// The plan pass does not wait for SkipGround's idle run (IDLE_FRAMES). 3f329647d0 made it wait, and that broke PTH-002 B and E (a
		// unit stood in the corridor for up to 1,163 frames, L15662). PRF-002 R2's update with no change is SkipGround's, which still runs.
	}
	bool sleep = false;
	if (sleepOn) {
		// SupComMoveSleep (DESIGN): idle and not moved since the last plan pass, SLEEP_FRAMES frames in a row
		const bool still = skip && u->pos == u->supcomState->supcomSleepPos;
		u->supcomState->supcomSleepRun = still ? std::min(u->supcomState->supcomSleepRun + 1, SLEEP_FRAMES) : 0;
		u->supcomState->supcomSleepPos = u->pos;
		// cap (owner 2026-12-06): a unit is skipped at most one tick in a row and processed in full on the next, so a sleeper
		// skips its passes on the odd ticks only (tick + id odd, as the half rate) and runs every pass on the even ones
		sleep = (u->supcomState->supcomSleepRun >= SLEEP_FRAMES) && odd;
		skip = skip && odd;
	}
	if (KT1::Tiers::FarVisit(u)) { skip = false; sleep = false; }   // KT1 hook: Tiers (R7: a far unit's visit runs every pass; the sleep run keeps counting)
	u->supcomState->supcomSleep = sleep;
	u->supcomState->supcomPlanSkip = skip;
	if (BitsOn() && u->id >= 0 && u->id < (int)bits.size())   // each unit its own entry: safe in the parallel pass
		bits[u->id] = Bits{SupComMatch::Stamp(gs->frameNum), static_cast<unsigned char>((skip ? 1 : 0) | (sleep ? 2 : 0))};
	return skip;
}

void SupComHalfRate::Prepare(int maxUnits) { if (BitsOn() && (int)bits.size() < maxUnits) bits.resize(maxUnits); }

bool SupComHalfRate::PlanSkipNow(int id)
{
	return Bit(id, 1);
}

bool SupComHalfRate::AsleepNow(int id)
{
	return Bit(id, 2);
}

// each unit its own entry, written after PlanOffTick wrote it this frame: safe in the parallel passes
void SupComHalfRate::MarkHeadingSettled(int id)
{
	if (id >= 0 && id < (int)bits.size() && Now(bits[id]))
		bits[id].b |= 4;
}

bool SupComHalfRate::HeadingSettledNow(int id) { return Bit(id, 4); }

void SupComHalfRate::MarkPreQuiet(CUnit* u)
{
	static const SupComSimSwitch::Switch on{"SupComIdlePreCollision", true};
	if (!on || !Enabled() || KT1::Tiers::on)
		return;
	if (u->id < 0 || u->id >= (int)bits.size() || !Now(bits[u->id]) || (bits[u->id].b & 2) != 0)
		return;
	// SkipGround with an idle run that is full: it counts the unit and notes the frame, and nothing else
	const bool idle = u->supcomState->supcomIdleRun >= IDLE_FRAMES && !u->supcomState->supcomSleep
		&& u->speed.w == 0.0f && UnitIdleSameHealth(u);
	if (!static_cast<CGroundMoveType*>(u->moveType)->SupComPreChangesNothing(idle))
		return;
	if (!OffStep(u))
		u->supcomState->supcomMoveFrame = gs->frameNum;
	bits[u->id].b |= 8;
}

bool SupComHalfRate::PreQuietNow(int id) { return Bit(id, 8); }

void SupComHalfRate::Forget(int id) { if (id >= 0 && id < (int)bits.size()) bits[id] = Bits{}; }

void SupComHalfRate::TallySleep() { Tally(true, true); }

bool SupComHalfRate::Asleep(const CUnit* u) { return u->supcomState->supcomSleep; }

void SupComHalfRate::Moved(CUnit* u) { u->supcomState->supcomMoveFrame = gs->frameNum; }

// Spring.SupComHalfRateInfo(unitID) -> lastMoveFrame, idleRun   (synced read; nil for an invalid unit; PRF-002 cases)
static int HalfRateInfo(lua_State* L)
{
	const CUnit* u = unitHandler.GetUnit(luaL_checkint(L, 1));
	if (u == nullptr)
		return 0;
	lua_pushnumber(L, u->supcomState->supcomMoveFrame);
	lua_pushnumber(L, u->supcomState->supcomIdleRun);
	return 2;
}

void SupComHalfRate::PushSyncedRead(lua_State* L)
{
	LuaPushRawNamedCFunc(L, "SupComHalfRateInfo", HalfRateInfo);
}
