/* SupCom: idle units update their movement every other frame (owner decision 2026-11-20, replacing profile cut G).
 * Game key: mod option supcom_half_rate; on unless it is "0" (then stock, every frame).
 * Only where two steps are no longer than the original's tick of 0.1 s (IdleOffStep): at 10 steps a second nothing is left out.
 * PRF-002 v1: an idle unit updates only on ticks where tick + id is even (period 2); it is idle from the tick after an
 * update that shows no change, and anything that changes it (order, damage, a push, a path) wakes it for the next tick.
 *   ground: idle = no orders, not hit last tick, not carried, built, stunned or skidding, standing still with no path, no
 *     pending path event and no collision push; the pre-collision step is skipped on its off ticks;
 *   air: only an aircraft at rest on the ground (LandedRest); a flying or hovering aircraft changes every update and is
 *     updated every tick (R6). All tests read synced state only, so
 * every client makes the same choice. Every 300 frames the share on half rate is logged ([HALFRATE]). */
#ifndef SUPCOM_HALF_RATE_H
#define SUPCOM_HALF_RATE_H

class CUnit;
struct lua_State;

namespace SupComHalfRate {
	/// one-line hook in GroundMoveSystem before UpdatePreCollisions: true = skip it this frame
	bool SkipGround(CUnit* u);
	/// PRF-002 v1 R1 for the rest of a ground unit's movement update: true = an idle unit's off tick, so its traversal plan
	/// (the parallel pass) and its serial move type update are skipped this frame. Decided once per frame at the plan pass
	/// (stored in the unit, read again by the serial update); synced state only. Switch: mod option supcomhalfrateplan
	/// (default on; 0: only the pre-collision step is on half rate, as before).
	bool PlanOffTick(CUnit* u);
	/// DESIGN (far-view proposal, coordinator 2026-11-26; beyond PRF-002 v1's period 2): a ground unit idle by the test of
	/// PlanOffTick and not moved for SLEEP_FRAMES frames in a row sleeps: plan, pre-collision step, its own collision
	/// detection and serial update are all skipped on its odd frames (tick + id odd) and all run on the even ones: the cap of
	/// owner 2026-12-06, a unit is skipped at most one tick in a row. An order, damage, speed, a skid or a change of position
	/// (a push found by a moving unit's collision test) wakes it the same frame. Switch: mod option supcommovesleep (default
	/// on). Set by PlanOffTick; read by the other passes.
	bool Asleep(const CUnit* u);
	/// CSupComAirMoveType, landed: true = skip this frame's UpdateLanded (at rest, not the unit's 16th frame)
	bool LandedRest(CUnit* u);
	/// a movement update ran this frame (air move types outside LandedRest)
	void Moved(CUnit* u);
	/// one-line hook in LuaSyncedRead: Spring.SupComHalfRateInfo
	void PushSyncedRead(lua_State* L);
	/// supcom (perf 2026-12-06, mod option supcomsleepbits, default on): PlanOffTick also writes this frame's plan-skip and
	/// sleep bits into an array by unit id, so the later ground passes test a sleeping unit there instead of reading the unit
	/// (the same bits, so the same skips). Prepare sizes the array before the parallel plan pass. A bit is read only in the
	/// frame it was written (else false: the pass reads the unit as before).
	void Prepare(int maxUnits);
	bool PlanSkipNow(int id);   // supcomPlanSkip as PlanOffTick set it this frame
	bool AsleepNow(int id);     // supcomSleep as PlanOffTick set it this frame
	/// Idle skips (2026-12-23): serial steps that would leave a standing unit as it is, found out in the parallel pass before them
	/// and kept as this frame's bits. The same result on the same tick, not a longer sleep: exact reuse (SupComExactVerify.h).
	/// Mod options supcomidleheading and supcomidleprecollision, default on.
	void MarkHeadingSettled(int id);      // plan pass: the main heading step would change nothing
	bool HeadingSettledNow(int id);
	void MarkPreQuiet(CUnit* u);          // position pass: SkipGround and the pre-collision step would change nothing
	bool PreQuietNow(int id);             // then TallySleep's count is all that is left to do
	/// a unit is deleted (CUnitHandler::DeleteUnit): its id's bits are cleared, so a unit given the id later never reads them
	void Forget(int id);
	void TallySleep();          // SkipGround's count for a sleeping unit ([HALFRATE] lines)
}

#endif
