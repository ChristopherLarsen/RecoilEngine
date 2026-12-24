/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: experimentals that build, carry and unfold (spc_exp.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_EXP_STATE_H
#define KT1_CORE_EXP_STATE_H

#include <cstdint>
#include <map>
#include <optional>
#include <string_view>
#include <vector>

namespace KT1::Core::Exp {

constexpr uint32_t SAVE_VERSION = 7;   // DESIGN: the save's format (v3: Hatch counts sink steps; v4: non-flying builds waiting to roll off; v5: open steps; v6: letting out; v7: homes)
constexpr uint32_t MIN_SAVE_VERSION = 4;   // DESIGN: the oldest read, the 1226 and 1227 releases'

constexpr float LET_OUT_BAY = 2.0f;       // PARITY:UEL0401_script.lua:204-229: seconds the finished unit slides out (17 ahead, 3 down, at 10 a second) before the next starts
constexpr float LET_OUT_DECK = 2.1f;      // PARITY:UAS0401_script.lua:201-211: the same for a ship let go behind its maker (21 ticks)
constexpr float HOME_SOUTH = 5.0f;        // PARITY:faf-re Unit.cpp:13318-13320, CAiBuilderImpl.cpp:359-397, RUnitBlueprint.cpp:475-476: map units, along the map's z whatever way the maker faces
constexpr float MOVE_OFF_ASTERN = 12.0f;  // PARITY:UAS0401_script.lua:193-196: 2 x 6 map units; none of its ships is longer than 6
constexpr float BEAM_MIN_RANGE = 5.0f;    // PARITY:XSL0402_unit.bp MinRadius, SEnergyBallUnit.lua weaponMinRange: map units; nearer units are left alone
constexpr int32_t BEAM_GROUND_SPREAD = 20;   // PARITY:SEnergyBallUnit.lua:75: without a target it shoots at a spot up to this far either way on x and on z, map units
// where, along one axis and in map units, for a draw of 0 to 2 * BEAM_GROUND_SPREAD
constexpr float GroundSpot(uint32_t draw) { return static_cast<float>(static_cast<int32_t>(draw) - BEAM_GROUND_SPREAD); }
// What a remnant is: a glow, no model (the game's gamedata/fx_eight.lua REMNANT, its effects fx8_remnant_blue_*)
constexpr float GLOW_HEIGHT = 20.0f;      // DESIGN (fx_eight.lua REMNANT.height): elmos over the ground
constexpr float GLOW_BODY_S = 0.1f;       // DESIGN (fx_eight.lua REMNANT.body): seconds between two of its body
constexpr float GLOW_BEAT_S = 1.2f;       // DESIGN (fx_eight.lua REMNANT.beat): seconds between two of its beat
constexpr float EGG_OPEN_RATE = 0.105f;   // DESIGN: presentation only; the original plays the open animation at 0.1
constexpr float EGG_OPEN_KEYS = 0.7f;     // DESIGN: seconds of animation played at EGG_OPEN_RATE, so the opening is 6.67 s
constexpr float EGG_PETAL_WIDEST = 1.782f;   // PARITY:units/DRLK005/DRLK005_aopen.sca: radians a petal has swung out at its widest (102.1 degrees)
constexpr float EGG_PETAL_REST = 1.552f;     // PARITY:units/DRLK005/DRLK005_aopen.sca: radians out where it comes to rest (88.9 degrees)
constexpr float EGG_PETAL_FROM = 0.2f, EGG_PETAL_PEAK = 0.75f, EGG_PETAL_SETTLED = 0.9f;   // PARITY: the same clip: shares of the opening
// PARITY:CConstructionEggUnit.lua:59 CreateSlider(self, 0, 0, -20, 0, 5): no world units asked for, so both numbers are the model's own and
// are scaled by the unit's UniformScale 0.05 (XRL0002-0005_unit.bp:53, DRLK005_unit.bp:53; faf-re CSlideManipulator.cpp:332-336, :365-366)
constexpr float EGG_SINK_DEPTH = 1.0f;    // PARITY: 20 x 0.05: map units the egg sinks below where it finished
constexpr float EGG_SINK_RATE = 0.25f;    // PARITY: 5 x 0.05: map units a second; depth/rate is 4 s at any step rate
constexpr float EGG_OVERKILL = 1.16f;     // DESIGN: forced overkill of a hatching egg killed with a spawn standing

struct Remnant {   // SPC-015 v8 R7: what a dying unit leaves
	float delay = 0, wander = 0, damage = 0, rate = 0, range = 0;
	std::optional<float> lifetime;
	bool reclaim = false;
	template<class A> void Walk(A& a) { a(delay, wander, damage, rate, range, lifetime, reclaim); }
};
struct Def {
	bool builder = false, flies = false;
	int32_t pod = 0, spawn = 0, egg = 0;   // a unit def, 0: none
	Remnant remnant;
	template<class A> void Walk(A& a) { a(builder, flies, pod, spawn, egg, remnant); }
};
struct Due {
	int32_t at = 0, def = 0, team = 0;   // def: the dead unit's
	float x = 0, y = 0, z = 0;
	template<class A> void Walk(A& a) { a(at, def, team, x, y, z); }
};
struct Order {
	int32_t cmd = 0, options = 0;
	std::vector<float> params;
	template<class A> void Walk(A& a) { a(cmd, options, params); }
};
struct Finish {   // a build's last moment: its carrier, and whether it was non-flying and leaves the hull at once
	int32_t carrier = 0;
	bool external = false;
};
// how far along the maker's facing a finished non-flying product is set down: ahead (PARITY:UEL0401_script.lua:217-221), or
// astern for a maker flagged spc_roll_astern (PARITY:UAS0401_script.lua:190-196)
constexpr float RollOffAlong(float reach, bool astern) { return astern ? -reach : reach; }
// what a mobile factory does with the product at the head of its queue
enum class ProductStep { Make, LetGo, Wait, Start };
// making: it has begun this product; held: it still holds the unit; unfinished: that unit is not done; lettingOut: State::LettingOut.
// A done unit is let go wherever it stands: it is set down out of reach of a factory that drives on
constexpr ProductStep NextProductStep(bool making, bool held, bool unfinished, bool lettingOut) {
	if (making) return held && unfinished ? ProductStep::Make : ProductStep::LetGo;
	return lettingOut ? ProductStep::Wait : ProductStep::Start;
}
struct Live {
	int32_t unit = 0, def = 0, nextBeam = 0, nextMove = 0, hits = 0, last = -1;
	float x = 0, z = 0;
	std::optional<int32_t> until;
	template<class A> void Walk(A& a) { a(unit, def, nextBeam, nextMove, hits, last, x, z, until); }
};
// one of a remnant's looks is due: every `every` steps, neighbours out of step. By the step alone, so nothing is saved
constexpr bool GlowDue(int32_t step, int32_t unit, int32_t every) { return every <= 1 || (step + unit) % every == 0; }
struct Hatch {   // a finished egg sinking away with its hatched unit standing beside it
	int32_t unit = 0, spawn = 0, def = 0, team = 0;   // spawn 0: the hatched unit was not made; the egg still sinks
	int32_t sinkSteps = 0;   // sink steps elapsed; removal is counted, never read back from a land static's pos.y
	int32_t openSteps = 0;   // the opening, before the sink
	template<class A> void Walk(A& a) { a(unit, spawn, def, team, sinkSteps); a.Since(5, openSteps); }   // DESIGN: save version 5
};

struct Spot {
	float x = 0, z = 0;
	template<class A> void Walk(A& a) { a(x, z); }
};
// Where a mobile factory's finished units gather: fixed on the ground when the maker is finished or changes owner; it does not follow
// the maker (defaultcomponents.lua:902: the attached factory is made facing 0, and its rally point is worked out once, then).
constexpr Spot HomeOf(Spot factory, float elmosPerMU) { return {factory.x, factory.z + HOME_SOUTH * elmosPerMU}; }
// PARITY:faf-re CAiBuilderImpl.cpp:419-445: once the player's rally orders are gone it is worked out anew, from where the factory hangs
// then and the way it faces then (fx, fz: the maker's facing)
constexpr Spot HomeAgain(Spot factory, float fx, float fz, float elmosPerMU) {
	return {factory.x + fx * HOME_SOUTH * elmosPerMU, factory.z + fz * HOME_SOUTH * elmosPerMU};
}
// Where the attached factory hangs: map units ahead of the maker's middle (below 0: behind it), by unit code. Our models do not mark it.
// PARITY: the rest place of the bone FactoryAttachBone names (defaultcomponents.lua:887) in units/<id>/<id>_lod0.scm x UniformScale; it lies
// on the middle line of all of them. T4-AIR-MEGA-Y (UAA0310_script.lua:28 Attachpoint02): PLACEHOLDER 0, its lod0 model was not at hand
constexpr float FactoryAhead(std::string_view code) {
	if (code == "T4-LAND-MEGA-A") return -4.759f;   // PARITY:UEL0401_lod0.scm, UEL0401_unit.bp:220
	if (code == "T4-NAV-MEGA-A") return -9.473f;    // PARITY:UES0401_LOD0.scm, UES0401_unit.bp UniformScale
	if (code == "T4-NAV-MEGA-Y") return -8.611f;    // PARITY:UAS0401_lod0.scm, UAS0401_unit.bp:178
	if (code == "T3-NAV-CARR-X") return -8.415f;    // PARITY:URS0303_lod0.scm, URS0303_unit.bp UniformScale
	if (code == "T3-NAV-CARR-Y") return -9.207f;    // PARITY:UAS0303_lod0.scm, UAS0303_unit.bp UniformScale
	if (code == "T3-NAV-CARR-Z") return -10.214f;   // PARITY:XSS0303_lod0.scm, XSS0303_unit.bp UniformScale
	return 0.0f;
}
constexpr Spot FactorySpot(float x, float z, float fx, float fz, float ahead, float elmosPerMU) {
	return {x + fx * ahead * elmosPerMU, z + fz * ahead * elmosPerMU};
}
// PARITY:defaultcomponents.lua:959-977, faf-re CFactoryBuildTask.cpp:498-500: every finished unit gets the move to the rally point; only an
// aircraft put into the hold has its orders cleared again
constexpr bool SentToRally(bool external, bool stored) { return external || !stored; }

enum class EggCue { None, Open, Sink };   // the sound a hatched egg's next step begins with

struct State {
	std::vector<Def> defs;                  // by unit def id
	std::vector<Due> due;
	std::vector<Live> live;                 // in creation order, a removed one's place taken by the last
	std::vector<Hatch> hatching;            // eggs sinking away, in the order they finished
	std::map<int32_t, Order> retry, held;   // legacy saved carrier retries, deferred mobile builder moves
	std::map<int32_t, int32_t> building;    // carrier -> aircraft under construction
	std::map<int32_t, int32_t> underBy;     // aircraft under construction -> its carrier
	std::map<int32_t, int32_t> external;    // non-flying unit under construction -> its carrier; rolls off, rides nothing
	std::map<int32_t, int32_t> letsOut;     // mobile factory -> the step its last non-flying product is out
	std::map<int32_t, Spot> homes;          // mobile factory -> where its finished units gather
	template<class A> void Walk(A& a) { a(defs, due, live, hatching, retry, held, building, underBy, external); a.Since(6, letsOut); a.Since(7, homes); }   // DESIGN: save versions 6 and 7
	void LoadedFrom(uint32_t version);   // after a record of an older version was read
	const Def& Of(int32_t def) const;
	bool QueueProduct(int32_t builderDef, bool shift, bool mobileProduct) const;
	bool IsRemnant(int32_t unit) const;
	std::vector<int32_t> RemnantUnits() const;   // the live ones, none of them selectable
	bool Hatching(int32_t unit) const;
	std::optional<float> HatchOverkill(int32_t unit) const;   // EGG_OVERKILL while hatching with a spawn standing, else none
	bool BeginHatch(const Hatch& h);
	// one step of the opening: the share of its time gone after it (1 on the last step); none once the egg is open
	std::optional<float> OpenStep(int32_t unit, int32_t stepsPerSecond);
	// PARITY:CConstructionEggUnit.lua:55, 61: one sound as the opening starts, one as the sink starts. Asked before the step is taken
	EggCue NextEggCue(int32_t unit, int32_t stepsPerSecond) const;
	float SunkShare(int32_t unit, int32_t stepsPerSecond) const;   // 0..1 of the sink depth
	bool BeginHatch(int32_t unit, int32_t spawn, int32_t def, int32_t team);
	void HatchSpawned(int32_t unit, int32_t spawn);
	void EndHatch(int32_t unit);            // out of the hatching list; absent is harmless
	bool SinkStep(int32_t unit, int32_t stepsPerSecond);   // one sink step; true when the depth is reached and the record is removed
	void Drop(size_t i);                    // out of the live list
	void BuildStarted(int32_t unit, int32_t carrier, bool flies);   // aircraft take a slot, the rest only roll off
	std::optional<Finish> BuildFinished(int32_t unit);              // out of the books; none: not a carrier's build
	float FreeAfterBuilds(int32_t carrier, float freePlaces) const;
	bool MakesInside(int32_t unit, int32_t maker) const;          // begun by BuildStarted and not finished or lost
	// V19: the maker's own product, not yet done, goes when the maker stops, dies or changes owner
	bool LostWithJob(int32_t unit, int32_t maker, bool unfinished) const { return unfinished && MakesInside(unit, maker); }
	void LetsOut(int32_t maker, int32_t step, float seconds, int32_t stepsPerSecond);   // a product done at this step
	bool LettingOut(int32_t maker, int32_t step) const;           // no next product yet
	void SetHome(int32_t maker, int32_t def, Spot factory, float elmosPerMU);   // the maker is finished, or has just changed owner, with its factory here
	void RallyEmptied(int32_t maker, int32_t def, Spot factory, float fx, float fz, float elmosPerMU);   // the player's rally orders are gone
	std::optional<Spot> Home(int32_t maker) const;                // none: a maker from a save before version 7
	void CancelOrders(int32_t builder);
	void UnitGone(int32_t unit);                                  // lost or transferred, as builder or build
	void BuildEnded(int32_t carrier);
	bool Leaves(int32_t def, bool removed, bool reclaimed, float built = 1) const;   // R7: its death or reclaim leaves a remnant
	// PARITY:XSL0401_Script.lua:38-44 a reclaim spawns it at once; only a death has the death sequence to wait out
	float RemnantDelay(int32_t def, bool reclaimed) const { return reclaimed ? 0.0f : Of(def).remnant.delay; }
};

float EggPetal(float open);                                          // radians a petal has swung out at that share of the opening
int32_t Steps(float seconds, int32_t stepsPerSecond);               // rounded

} // namespace KT1::Core::Exp

#endif
