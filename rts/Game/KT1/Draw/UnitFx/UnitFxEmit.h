/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: what the logic files share (LUA-FREE D03): seeding, step arithmetic, colours, one particle of a part, and
// the placement numbers of gfx_unit_fx.lua that UnitFxConfig.h has no field for. Engine-free.

#ifndef KT1_UNIT_FX_EMIT_H
#define KT1_UNIT_FX_EMIT_H

#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Draw/UnitFx/UnitFxLogic.h"

namespace KT1::UnitFx {

using KT1::FxDraw::ParticleAdd;
using KT1::FxDraw::PaletteRole;
using KT1::FxDraw::Rgb;
using KT1::FxDraw::Rgba;

// DESIGN: the look's placement numbers, as gfx_unit_fx.lua has them (a header gap: no config field; rules/unitfx.md)
namespace Shape {
constexpr float PI = 3.14159265358979323846f, TAU = PI + PI;
// a part's spread, life and rise are varied: least share + random share
constexpr float SPREAD_MIN = 0.4f, SPREAD_VAR = 0.6f, LIFE_MIN = 0.8f, LIFE_VAR = 0.4f, RISE_MIN = 0.7f, RISE_VAR = 0.6f;
// where a unit's part comes from: on the body (radius share, height from, height random), else near the top
constexpr float BODY_SPREAD = 0.45f, BODY_LOW = 0.25f, BODY_RANGE = 0.5f, TOP_SPREAD = 0.2f, TOP_HEIGHT = 0.8f;
constexpr float WRECK_SIDE = 0.7f;                       // DESIGN: half a square footprint's side, of the radius round it
constexpr float LINGER_HEIGHT = 0.4f, LINGER_FADE_MIN = 0.3f, LINGER_FADE_VAR = 0.7f;
constexpr float AMBIENT_TOP = 0.9f, AMBIENT_BASE = 0.2f, AMBIENT_LIFT = 1.0f, AMBIENT_SPREAD = 0.25f, RIPPLE_RADIUS = 6.0f;
constexpr int32_t AMBIENT_STAGGER = 7;                   // steps between two unit ids' pulses
constexpr float CHARGE_LOW = 0.3f, CHARGE_GAIN = 0.7f;   // a teleport charge's strength by progress
constexpr float CHARGE_LIFT = 4.0f, CHARGE_RISE = 8.0f, CHARGE_END = 0.5f, CHARGE_GLOW_LIFT = 14.0f,
	CHARGE_GLOW_RISE = 10.0f, CHARGE_GLOW_ALPHA = 0.6f, CHARGE_GLOW_LIVES = 2.0f, TELEPORT_MIN_S = 0.2f, TELEPORT_AFTER_S = 1.0f, TELEPORT_DEST_AT = 0.4f;
constexpr float DEPART_LIFT = 12.0f, DEPART_NEAR = 0.7f, DEPART_RANGE = 0.3f, DEPART_TILT_LOW = 0.3f, DEPART_TILT = 0.5f,
	DEPART_END = 0.4f;
constexpr float COLUMN_RISE = 40.0f, COLUMN_TAPER = 0.5f, COLUMN_END = 0.3f;
constexpr float RING_LIFT = 3.0f, RING_END = 1.6f, SPARK_LIFT = 6.0f, SPARK_UP = 0.3f, SPARK_UP_VAR = 0.7f,
	SPARK_SPEED = 0.6f, SPARK_SPEED_VAR = 0.6f, LINE_LIFT = 20.0f;
constexpr float REMNANT_LIFE = 0.7f, REMNANT_LIFE_VAR = 0.5f, REMNANT_IN = 0.5f, REMNANT_RISE = 0.6f, REMNANT_RISE_VAR = 0.8f,
	REMNANT_MOTE_END = 0.5f, REMNANT_RING_LIFT = 6.0f, REMNANT_RING_SPEED = 12.0f, REMNANT_RING_DELAY = 0.5f,
	REMNANT_RING_END = 1.5f;
constexpr float SAC_LIFE = 0.7f, SAC_LIFE_VAR = 0.5f, SAC_LOW = 8.0f, SAC_RANGE = 12.0f, SAC_TARGET = 0.3f, SAC_TOP = 0.8f,
	SAC_MOTE_END = 0.6f, SAC_RING_SPEED = 10.0f, SAC_DELAY = 0.7f, SAC_RING_END = 1.5f, SAC_FLASH_END = 1.4f,
	SAC_FLASH_ALPHA = 0.8f;
constexpr float SAC_DEFAULT = 30.0f;                     // KT1 lint: allow frame-literal DESIGN: elmos, a site of unknown size
constexpr float CHARGE_COLLAPSE_END = 0.2f, CHARGE_GLOW_STEPS = 2.0f;
// motes drawn into a weapon's charge: where they start (share of its size), how long they fly, their size at start and end
constexpr float GATHER_REACH = 1.6f, GATHER_S = 0.25f, GATHER_SIZE = 0.22f, GATHER_END = 0.08f;
constexpr float DOT_LIFT = 0.5f, DOT_HEIGHT = 20.0f, DOT_AREA = 0.6f, DOT_AREA_LIFT = 4.0f;
constexpr float FOOT_LIFT = 1.0f, FOOT_MEMORY_S = 1.0f;
constexpr float PIECE_SPARK_S = 0.13333334f;             // the piece spark's cadence (4 frames at 30 Hz)
constexpr float CONTRAIL_BACK_S = 0.06666667f;           // a contrail starts this far behind (2 frames at 30 Hz)
constexpr float PLANT_RADIUS = 8.0f, PLANT_RADIUS_MIN = 6.0f, PLANT_HEIGHT_MIN = 12.0f, PLANT_POINT = 0.6f,
	CROWN_LOW = 0.55f, CROWN_RANGE = 0.4f, FALLEN_HEIGHT = 0.12f, STANDING_HEIGHT = 0.3f, FALLEN_ROT = 0.6f;
constexpr float WRECK_CHAR = 0.8f;                       // a wreck's scorch: share of its radius
constexpr float BURN_ALPHA = 0.9f, BURN_TINT_ALPHA = 0.5f;
constexpr float BURN_MAX_HEIGHT = 30.0f;                 // KT1 lint: allow frame-literal DESIGN: elmos above ground, no burn mark higher
constexpr float HIT_LIFT = 6.0f, HIT_END = 1.4f, HIT_RING_LIFT = 4.0f, HIT_RING_SIZE = 4.0f, HIT_RING_END = 6.0f,
	HIT_RING_ALPHA = 0.9f, BEAM_LIFT = 8.0f, BEAM_END = 1.2f, BEAM_ALPHA = 0.8f;
constexpr float TINT_R = 0.6f, TINT_R_ADD = 0.4f, TINT_G = 0.5f, TINT_B = 0.3f;   // an XL beam's burn tint from its colour
} // namespace Shape

// what a random draw is about: with the id and the step it seeds the generator, so a held capture repeats
enum class Seed : uint32_t { Damage = 1, Lingering, Ambient, Teleport, Sacrifice, Remnant, Falling, Charge, Dot, Foot,
	Piece, Wreck, Contrail, Blast, Tree, Char, Exhaust, Carrier };
inline void Reseed(UnitFxState& s, Seed what, int32_t id, int32_t step) {
	s.random.SeedFrom(static_cast<uint32_t>(what), static_cast<uint32_t>(id), static_cast<uint32_t>(step));
}

// the state keeps times as seconds of the step they are of
inline float TimeOfStep(int32_t step) { return static_cast<float>(step) * Core::Rate::StepSeconds(); }
inline int32_t StepOfTime(float seconds) { return Core::Rate::Steps(seconds); }

inline Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 Up(const Vec3& a, float dy) { return {a.x, a.y + dy, a.z}; }
float Distance(const Vec3& a, const Vec3& b);

void Count(const Env& e, uint32_t Counters::* field, uint32_t n = 1);
void CountSkip(const Env& e, Skip why);
void CountClosed(const Env& e, Gate gate);                // the skip of a closed gate
bool Admit(const Env& e, Core::Fx::Priority priority);          // the budget
bool AdmitOrSkip(const Env& e, Core::Fx::Priority priority);    // and counts a refusal, where the Lua did
bool SeenAt(const Frame& f, const Env& e, const Vec3& at);
float GroundAt(const Env& e, float x, float z);
bool Made(const UnitFxState& s, Pool pool);
KT1::FxDraw::ParticlePool& PoolIn(UnitFxState& s, Pool pool);

Rgb Role(const Frame& f, Core::Fx::Faction faction, PaletteRole role);
Rgb Energy(const Frame& f, Core::Fx::Faction faction);
Rgb PartColour(const Frame& f, Core::Fx::Faction faction, const Part& p);   // its role's colour, else its own
Rgb DustColour(const Frame& f, std::string_view biome);

// one particle born now at `pos`, moving at `vel`
void Mote(KT1::FxDraw::ParticlePool& pool, const Vec3& pos, const Vec3& vel, float birth, float life, float size0,
	float size1, const Rgb& colour, float alpha, float gravity = 0.0f, float drag = 0.0f);
// one particle of a part (the textured pool when it was made), its size times `mul` (the Lua's Emit)
void EmitPart(UnitFxState& s, const Frame& f, const Part& p, const Vec3& pos, const Rgb& colour, float mul,
	const Vec3* inherited = nullptr);

} // namespace KT1::UnitFx

#endif
