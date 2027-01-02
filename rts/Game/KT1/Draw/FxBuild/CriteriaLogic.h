/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: what the criteria effects remember beyond CriteriaFx.h (LUA-FREE D15). Header gap of CriteriaFx.h: a
// death's facts between the kill and its main blast, the arcs on a dying structure and a plume's kind and start have no
// field, so they are in CriteriaBook, which the system holds beside CriteriaState. The forms of CriteriaFx.h forward here
// with a book that is thrown away: the system does not call them, and a caller that does gets the flashes and shakes of the
// call only. Engine-free.

#ifndef KT1_CRITERIA_LOGIC_H
#define KT1_CRITERIA_LOGIC_H

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Game/KT1/Draw/FxBuild/CriteriaFx.h"

namespace KT1::FxBuild {

// numbers of gfx_criteria_fx.lua and gamedata/fx_criteria.lua that CriteriaFx.h has no config field for
namespace Crit {
constexpr float TURN = 6.28318530717958647692f;  // DESIGN: a full turn
// Flash
constexpr float FLASH_LIFT = 0.3f;           // DESIGN: the flash sits this share of its radius up
constexpr float RIM_GROWTH = 1.15f;          // DESIGN: the rim's size at death over birth
constexpr float CORE_SHARE = 0.6f;           // DESIGN: the core's share of the radius (a hit, a chain blast)
constexpr float CORE_GROWTH = 0.05f;         // DESIGN: the core grows by this share of the radius
constexpr float DEATH_RIM_ALPHA = 0.75f;     // DESIGN: a death's rim a little thinner
// the fire cloud under a hit
constexpr int32_t HIT_PUFFS = 2;             // DESIGN
constexpr float HIT_PUFF_SPREAD = 0.4f;      // DESIGN: of the flash radius
constexpr float HIT_PUFF_LIFT = 3.0f;        // DESIGN: elmos
constexpr float HIT_PUFF_RISE = 14.0f;       // DESIGN: elmos per second
constexpr float HIT_PUFF_LIFE = 0.9f;        // DESIGN: seconds
constexpr float HIT_PUFF_SIZE0 = 0.5f;       // DESIGN: of the flash radius
constexpr float HIT_PUFF_SIZE1 = 1.1f;       // DESIGN
constexpr float HIT_PUFF_DRAG = 0.1f;        // DESIGN
constexpr float HIT_PUFF_ALPHA = 0.55f;      // DESIGN
// debris
constexpr float DEBRIS_SPEED = 40.0f;        // DESIGN: elmos per second ...
constexpr float DEBRIS_SPEED_PER_ELMO = 12.0f;   // DESIGN: ... plus this per U of bound radius, per map unit
constexpr float DEBRIS_UP_FLOOR = 0.3f;      // DESIGN
constexpr float DEBRIS_UP_SPAN = 0.7f;       // DESIGN
constexpr float DEBRIS_SPEED_LOW = 0.5f;     // DESIGN: share of the speed, plus up to one more
constexpr float DEBRIS_LIFT = 2.0f;          // DESIGN
constexpr float DEBRIS_LIFE = 0.6f;          // DESIGN
constexpr float DEBRIS_LIFE_SPAN = 0.8f;     // DESIGN
constexpr float DEBRIS_SIZE0 = 2.4f;         // DESIGN
constexpr float DEBRIS_SIZE1 = 1.0f;         // DESIGN
constexpr float DEBRIS_GRAVITY = -220.0f;    // DESIGN
constexpr float DEBRIS_DRAG = 0.8f;          // DESIGN
constexpr float DEBRIS_GREEN = 0.5f;         // DESIGN: orange, the green at random from here ...
constexpr float DEBRIS_GREEN_SPAN = 0.2f;    // DESIGN
constexpr float DEBRIS_BLUE = 0.15f;         // DESIGN
// water mark and structure cloud
constexpr float MARK_MIN_SIZE = 16.0f;       // DESIGN: elmos
constexpr float FOAM_SIZE_PER_RADIUS = 1.5f; // DESIGN
constexpr float FOAM_EMIT_S = 6.0f;          // DESIGN
constexpr float CLOUD_TAIL_S = 2.5f;         // DESIGN: the cloud stops emitting this long before its end
constexpr float CLOUD_THIN_FLOOR = 0.15f;    // DESIGN
constexpr float CLOUD_LIFT = 4.0f;           // DESIGN
constexpr float CLOUD_DRIFT = 8.0f;          // DESIGN: sideways elmos per second, either way by half
constexpr float CLOUD_FIRE_RISE = 18.0f;     // DESIGN
constexpr float CLOUD_RISE = 6.0f;           // DESIGN
constexpr float CLOUD_FIRE_PUFF_S = 1.2f;    // DESIGN
constexpr float CLOUD_PUFF_S = 3.0f;         // DESIGN
constexpr float CLOUD_SIZE0 = 0.4f;          // DESIGN: of the cloud size
constexpr float CLOUD_FIRE_SIZE1 = 0.8f;     // DESIGN
constexpr float CLOUD_SIZE1 = 1.0f;          // DESIGN
constexpr float CLOUD_DRAG = 0.1f;           // DESIGN
constexpr float CLOUD_FIRE_ALPHA = 0.6f;     // DESIGN
constexpr float CLOUD_ALPHA = 0.45f;         // DESIGN
constexpr float FOAM_HEIGHT = 1.0f;          // DESIGN
constexpr float FOAM_RISE = 2.0f;            // DESIGN
constexpr float FOAM_PUFF_S = 9.0f;          // DESIGN
constexpr float FOAM_GROWTH = 3.0f;          // DESIGN
constexpr float FOAM_DRAG = 0.05f;           // DESIGN
constexpr float FOAM_ALPHA = 0.35f;          // DESIGN
// a land wreck's plume: a small fire and a thin wisp
constexpr float WISP_MIN_SPAN_S = 0.1f;      // DESIGN
constexpr float WISP_FIRE_SHARE = 0.3f;      // DESIGN: the fire flickers while more than this share of the emission is left
constexpr float WISP_SIZE = 3.0f;            // DESIGN: elmos per plume scale (fire and smoke)
constexpr float WISP_FIRE_SPREAD = 3.0f;     // DESIGN: elmos, either way by half
constexpr float WISP_FIRE_LIFT = 3.0f;       // DESIGN
constexpr float WISP_DRIFT = 2.0f;           // DESIGN
constexpr float WISP_FIRE_RISE = 8.0f;       // DESIGN
constexpr float WISP_FIRE_LIFE = 0.5f;       // DESIGN
constexpr float WISP_FIRE_GROWTH = 1.4f;     // DESIGN
constexpr float WISP_DRAG = 0.1f;            // DESIGN
constexpr float WISP_FIRE_ALPHA = 0.75f;     // DESIGN
constexpr float WISP_LIFT = 5.0f;            // DESIGN
constexpr float WISP_RISE = 10.0f;           // DESIGN: elmos per second ...
constexpr float WISP_RISE_PER_SCALE = 4.0f;  // DESIGN: ... plus this per plume scale
constexpr float WISP_LIFE = 2.5f;            // DESIGN
constexpr float WISP_GROWTH = 2.5f;          // DESIGN
constexpr float WISP_SMOKE_DRAG = 0.15f;     // DESIGN
constexpr float WISP_ALPHA = 0.2f;           // DESIGN
constexpr float WISP_ALPHA_FLOOR = 0.4f;     // DESIGN
constexpr float WISP_ALPHA_SPAN = 0.6f;      // DESIGN
// a chain blast
constexpr float CHAIN_LIFT = 4.0f;           // DESIGN
constexpr float CHAIN_HEIGHT_PER_U = 4.0f;   // DESIGN: elmos of height per U of radius
constexpr float CHAIN_FLASH_S = 0.35f;       // DESIGN
constexpr int32_t CHAIN_DEBRIS = 8;          // DESIGN
constexpr float CHAIN_DEBRIS_BOUND = 0.6f;   // DESIGN: U
constexpr float CHAIN_FIRE_RISE = 10.0f;     // DESIGN
constexpr float CHAIN_FIRE_S = 0.7f;         // DESIGN
constexpr float CHAIN_FIRE_SIZE0 = 0.6f;     // DESIGN
constexpr float CHAIN_FIRE_SIZE1 = 1.4f;     // DESIGN
constexpr float CHAIN_FIRE_DRAG = 0.1f;      // DESIGN
constexpr float CHAIN_FIRE_ALPHA = 0.7f;     // DESIGN
// arcs on a dying structure
constexpr float ARC_LIFT = 2.0f;             // DESIGN
constexpr float ARC_HEIGHT_PER_U = 4.0f;     // DESIGN
constexpr int32_t ARC_SPARKS = 4;            // DESIGN
constexpr float ARC_SPARK_SPEED = 60.0f;     // DESIGN
constexpr float ARC_SPARK_RISE = 20.0f;      // DESIGN
constexpr float ARC_SPARK_RISE_SPAN = 40.0f; // DESIGN
constexpr float ARC_SPARK_S = 0.2f;          // DESIGN
constexpr float ARC_SPARK_S_SPAN = 0.15f;    // DESIGN
constexpr float ARC_SPARK_SIZE0 = 1.8f;      // DESIGN
constexpr float ARC_SPARK_SIZE1 = 0.6f;      // DESIGN
constexpr float ARC_SPARK_GRAVITY = -120.0f; // DESIGN
constexpr float ARC_SPARK_DRAG = 0.9f;       // DESIGN
constexpr float ARC_FLASH_S = 0.12f;         // DESIGN
constexpr float ARC_FLASH_SIZE0 = 4.0f;      // DESIGN
constexpr float ARC_FLASH_SIZE1 = 5.0f;      // DESIGN
constexpr float ARC_FLASH_ALPHA = 0.8f;      // DESIGN
// the dying model's cull sphere: this many unit radii plus the height
constexpr float GHOST_CULL_RADII = 3.0f;     // DESIGN
// a hull that stood this long after the kill was its death to see (an animation, a giant's delay): no stand-in after it.
// A shorter one only waited to be removed (0.3 s on land), and the body still has to stand until the blast
constexpr float HULL_DEATH_S = 0.5f;         // DESIGN
// death marks kept for the Lua decals until they are taken
constexpr size_t MARKS_WAITING_MAX = 800;    // DESIGN: gfx_scorch.lua's cap of marks at its highest setting (400 x 2)
// camera shake wobble (gfx_criteria_shake.lua)
constexpr float SHAKE_RATE = 37.0f;          // DESIGN: radians per second times the axis rate
constexpr float SHAKE_SIDE_SHARE = 0.48f;    // DESIGN: less movement across than along the blast direction
constexpr float SHAKE_Z_PHASE = 2.0f;        // DESIGN
}

// a finished unit's death, kept until its main blast is done
struct WispOwner {
	int32_t unit = -1, deathStep = -1, feature = -1;
	uint32_t serial = 0;
	Core::Fx::Vec3 origin;
	bool shown = false;
};
enum class WispState : uint8_t { Waiting, Hidden, Visible, Lost };

struct DeathRec {
	WispOwner owner;
	int32_t id = 0;
	Core::Fx::Vec3 pos;
	Core::Fx::Vec3 sight;                    // the unit's top: where current sight is asked
	float radius = 0.0f, bound = 0.0f;       // U
	Core::Fx::DeathMedium medium = Core::Fx::DeathMedium::Land;
	bool structure = false;
	bool smokes = false;                     // no death animation of its own
	int32_t marks = 1;                       // the ordinary marks to lay
	bool sets = false;                       // its own effect sets play, foam included
	int32_t parts = 0;
	int32_t xsize = 0, zsize = 0;           // footprint in engine squares (1 square = 1 U)
	ChunkSource chunks;                      // what its chunks are thrown from
};

enum class PlumeKind : uint8_t { Wisp, Cloud, Foam };
struct PlumeMore { PlumeKind kind = PlumeKind::Wisp; float from = 0.0f, fireUntil = 0.0f, sightLift = 0.0f; WispOwner owner{}; };
struct Arc { int32_t death = 0; float from = 0.0f, until = 0.0f, next = 0.0f; };

struct CriteriaBook {
	std::vector<DeathRec> deaths;
	std::vector<PlumeMore> plumes;           // one for each of CriteriaState::plumes, in its order
	std::vector<Arc> arcs;
	int32_t nextDeath = 0;
};

struct CriteriaEnv {
	bool optional = true;                    // effects and the switch are on and the guard does not limit
	bool shakeOn = true;                     // the player's camera shake switch
	bool underWater = false;                 // OnHit: the hit is under water, no flash or fire there
	bool (*seen)(float, float, float) = nullptr;  // recheck queued bursts and plumes against current sight
	const void* world = nullptr;             // for `ground`
	float (*ground)(const void*, float, float) = nullptr;     // where a thrown chunk lands
	Core::Fx::Vec3 eye;                      // the camera: far chunks do not smoke
	int32_t sourceStep = -1;
	bool (*hull)(const void*, int32_t, int32_t) = nullptr;    // the killed unit (id, def) is still in the game, and drawn as itself
	WispState (*wreck)(const void*, int32_t, WispOwner&, Core::Fx::Vec3&) = nullptr;
	bool Visible(const Core::Fx::Vec3& pos) const { return seen == nullptr || seen(pos.x, pos.y, pos.z); }
};

void InitCriteria(CriteriaState& s, CriteriaBook& book, const CriteriaConfig& c);
// a weapon hit's flash and fire cloud; the caller has checked that effects are on and the point is seen
void OnHit(CriteriaState& s, const CriteriaConfig& c, const ShakeConfig& shake, const Core::Fx::Vec3& pos,
	const Core::Fx::WeaponFx* weapon, const CriteriaEnv& env, float now);
// a finished unit's death, the same preconditions
void OnDeath(CriteriaState& s, CriteriaBook& book, const CriteriaConfig& c, const Core::Fx::CriteriaTimingConfig& timing,
	const Core::Fx::CritDeath& e, const Core::Fx::UnitDefFx& def, float now);
// due blasts, then arcs, then plumes; dying models past their time are dropped; death marks are appended to `marks`
void StepCriteria(CriteriaState& s, CriteriaBook& book, const CriteriaConfig& c, const ShakeConfig& shake,
	const CriteriaEnv& env, float now, uint32_t frame, std::vector<DeathMarkAsk>& marks);

// the flash, rim and core; gain 0: a hit's or chain blast's (full rim and core)
void Flash(CriteriaState& s, const CriteriaConfig& c, const Core::Fx::Vec3& pos, float radius, float life, float now,
	float coreShare = Crit::CORE_SHARE, float gain = 0.0f);
// debris sparks, at most debris_per_frame in a drawn frame; how many
int32_t Debris(CriteriaState& s, const CriteriaConfig& c, const ShakeConfig& shake, const Core::Fx::Vec3& pos, int32_t n,
	float bound, float now, uint32_t frame);
void AddShake(CriteriaState& s, const CriteriaEnv& env, const Core::Fx::Vec3& pos, float reach, float strength, float time,
	float now, float floor = 0.0f, bool stack = false);

// a mark waits for the Lua decals: past their cap the oldest goes, as there
void KeepMark(std::vector<DeathMarkAsk>& waiting, const DeathMarkAsk& mark);
// what a drawn frame does with the camera offset
enum class ShakeWrite : uint8_t { Hold, Set, End };
// A paused game holds the last offset and computes nothing (the paused flag, as gfx_criteria_shake.lua: the drawn
// time steps back when the game pauses). Set: write `offset`. End: our own shake is over, write none. `shaking` is
// whether the offset written last is ours; with no shake of ours nothing is written (others set the offset too).
ShakeWrite ShakeStep(ShakeState& s, const ShakeConfig& c, const Core::Fx::Vec3& camera, float now, bool paused,
	bool& shaking, Core::Fx::Vec3& offset, bool ortho = false, float strength = 1.0f);

} // namespace KT1::FxBuild

#endif
