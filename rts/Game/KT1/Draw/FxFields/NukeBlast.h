/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxFields: the large blast's player (LuaUI/fx/nuke_blast.lua; the timeline is the data of gamedata/fx_nuke.lua). Every
// particle is written once, at the blast, with its birth in the future. Variants are the commander's death, the strategic
// and the tactical warhead and the script trees. All layers are data. Engine-free.

#ifndef KT1_FIELD_NUKE_BLAST_H
#define KT1_FIELD_NUKE_BLAST_H

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "Game/KT1/Draw/FxCommon/FxParticles.h"

namespace KT1::FxFields {

struct GroundAt;

// The Hadean launcher's expanding, horizontal ring. Sample the grade once per blast.
float LauncherRingGrade(const Core::Fx::Vec3& base, const GroundAt& ground);
float LauncherRingSpeed(float grade, float lift, float endRadius, float life);

struct Range {                        // least, most; not given: 0, and no random number is drawn for it
	bool given = false;
	float lo = 0.0f, hi = 0.0f;
};

struct NukeLayer {
	std::string id, pool, shape;      // pool: flash, glow, smoke, spark or a textured pool; shape: single, ring, hemi, column
	int count = 0;
	float t0 = 0.0f, dur = 0.0f;      // seconds after the blast; the births spread over dur
	Range life, size0, size1, radius, speed, up, height, y0;
	float color[4] = {1.0f, 1.0f, 1.0f, 1.0f};
	float drag = 0.0f, gravity = 0.0f, topShorter = 0.0f;
	bool tangent = false;
	bool ground = false, water = false;   // not over water; only over water
	float cutoff = 0.0f;              // elmos of view width at the blast past which it lets nothing out, asked at each birth (BirthGate); <= 0: from any height
	bool extra = false;               // dropped while reduced
	bool fog = false;                 // commander arrival only: keep this layer on later sight loss by the same viewer
	bool unitOnly = false;            // a unit-hit set
	bool fromOrder = false;           // a silo launch: played from the launch order (vapour in the open silo), not from the lift-off
	std::vector<float> births;        // launch plumes: seconds
	int blendCode = -1;               // DATA: the pack row's blend code, for the effect log only; -1: none stated
};

struct NukePlan;
// the layers of a launch effect that start at the order, or those that start at the lift-off
void PlanLaunch(const std::vector<NukeLayer>& layers, bool fromOrder, NukePlan& out);

struct NukeDecal {
	float t0 = 0.0f, radius = 0.0f, life = 0.0f;
	float color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
};
// the original's own mark of a blast, laid with the ground decals, in the order of t0: elmos over its full width, seconds
// (life 0: for good) and the camera distance in elmos at which it is no longer drawn
struct NukeMark { float t0 = 0.0f, width = 0.0f, life = 0.0f, cut = 0.0f; bool crater = false; };
struct NukeDecalSet { std::string name; std::vector<NukeDecal> decals; std::vector<NukeMark> marks; };   // marks: in place of the discs
struct NukeLight { std::string name; float life = 0.0f, radius = 0.0f; float color[3] = {1.0f, 1.0f, 1.0f}; };

// one growing mesh body of the dummy's blast (UEFNukeFlavorPlume01's parts): its radius grows r0->r1 over growS from t0, and it is gone at t0+life.
struct NukeBody {
	std::string name, shape;          // shape: dome, ring, stem, cap, sphere, crater or disc
	float t0 = 0.0f, growS = 0.0f, life = 0.0f, r0 = 0.0f, r1 = 0.0f, h = 0.0f;   // h: height reached (stem, dome), or centre height (cap, sphere)
	float color[4] = {1.0f, 1.0f, 1.0f, 1.0f};
	// a mesh body (port 21-037): its scale follows the original's script in stages instead of r0->r1. k0: the scale at t0, as a share
	// of r0; stages: [t, xz, y, vy, ay] each, from t seconds after t0: scale rates per second as shares of r0 (across, up), and the
	// rise speed (elmos/s) and its acceleration (elmos/s^2). Empty: the plain growth above.
	float k0 = 1.0f;
	std::vector<float> stages;
	float cutoff = 0.0f;              // elmos of view width at the body past which it is not drawn; <= 0: always drawn
	std::string texture;              // a see-through shell in this repeating texture; empty: plain
	float scroll = 0.0f;              // the texture moves over the shell by this share of itself a second
	float fadeAt = 0.0f, fadeS = 0.0f;   // its own fade: whole from t0 until fadeAt, gone fadeS later; fadeS 0: the bodies' common one
};
struct NukeMeshScale { float xz = 1.0f, y = 1.0f, rise = 0.0f; };   // shares of r0, never below 0; rise in elmos
struct NukeBodySet { std::string name; std::vector<NukeBody> bodies; };

struct NukePhase { float t0 = 0.0f, amp = 0.0f, time = 0.0f, reach = 0.0f; };   // one stacked shake of a blast

struct NukeVariant {
	std::string name, decals, light, bodies;  // sets by name; empty: none
	std::string effect;               // an explosion generator played once at the blast's place, upwards; empty: none
	std::vector<int> layers;          // into NukeConfig::layers, ascending
	float scale = 1.0f, count = 1.0f;
	float hitRadius = 0.0f;
	bool pulse = false;
	std::vector<NukePhase> shake;     // its own shake phases (all stacked); empty: the config's pulse and extras
};

struct NukeConfig {
	std::vector<NukeLayer> layers;
	std::vector<NukeVariant> variants;
	std::vector<NukeDecalSet> decalSets;
	std::vector<NukeLight> lights;
	std::vector<NukeBodySet> bodySets;
	std::vector<std::string> shock;   // the outer shock rings: paced with the damage bands
	float reduced = 0.4f;             // DESIGN: count factor while reduced
	float flashDim = 0.35f;           // DESIGN: flashes under reduce motion
	float pulseT0 = 0.0f, pulseAmp = 0.0f, pulseTime = 0.0f, pulseReach = 0.0f;
	std::vector<NukePhase> pulseExtra;   // pulse.extra: the original's later shake phases, stacked on the first
	const NukeVariant* Find(std::string_view name) const;
};

struct NukeWave { bool on = false; float r0 = 0.0f, speed = 0.0f, reach = 0.0f, life = 0.0f, t0 = 0.0f; };

struct NukeState {                    // the viewer's side of one blast
	bool water = false, reduced = false, lights = true, decals = true, shake = true, reduceMotion = false,
		unitHit = false, marks = false;   // marks: the ground decals take a set's own marks
	bool hidden = false;              // its emitters ask whether they are seen, and they are not (a tactical hit in fog)
	NukeWave wave;
};

struct NukePlanLayer { const NukeLayer* layer = nullptr; int32_t count = 0; bool waved = false; };

struct NukePlan {
	bool ok = false;                  // false: unknown variant
	float scale = 1.0f, flashScale = 1.0f;
	bool water = false, pulse = false;
	const NukeDecalSet* decals = nullptr;
	const std::vector<NukeMark>* marks = nullptr;    // on any ground, seen or not: the decals keep an unseen one until its place is
	const NukeLight* light = nullptr;
	const NukeBodySet* bodies = nullptr;
	const std::string* effect = nullptr;             // the variant's own explosion generator, when it is played
	const std::vector<NukePhase>* shake = nullptr;   // the variant's own shake phases, when it has them
	NukeWave wave;
	std::vector<NukePlanLayer> layers;
};

struct NukeBodyNow {                  // one body at one age: radius and height already scaled by the plan
	const NukeBody* body = nullptr;
	float radius = 0.0f, height = 0.0f, alpha = 0.0f;
	float shift = 0.0f;               // how far its texture has moved, 0 to 1
	float vert = 0.0f;                // the vertical half axis: the radius, unless a mesh body's stages stretch it
};
using NukeBodyAt = NukeBodyNow;

struct NukeEmitted { int32_t total = 0; float last = 0.0f; };   // last: the latest birth plus life, seconds after now
using NukeAdd = std::function<void(const NukeLayer&, const KT1::FxDraw::ParticleAdd&)>;

// the generator of the Lua: Park and Miller's, in the Lua number type (float), so a blast draws the same numbers
class LuaRandom {
public:
	explicit LuaRandom(float seed);
	float Unit();
private:
	float s;
};

float NukeSeed(float x, float z, int32_t step);
// the pace of a damage zone delivered in bands (CMB-010 v6 R10); off when it comes at once
NukeWave WaveOf(float radius, int32_t steps, float spreadS, float delayS);
void PlanNuke(const NukeConfig& c, std::string_view variant, const NukeState& state, NukePlan& out);
NukeEmitted EmitNuke(const NukePlan& plan, const Core::Fx::Vec3& pos, float now, float seed, const NukeAdd& add);
// the plan's bodies alive at `age` seconds after the blast: before t0 and at t0+life they are absent
std::vector<NukeBodyNow> BodiesAt(const NukePlan& plan, float age);
// a staged mesh body's scale `local` seconds after its t0 (port 21-037); a body without stages: k0, k0, 0
NukeMeshScale MeshScaleAt(const NukeBody& b, float local);
// PARITY (faf-re render/CDecalBuffer.cpp:200-225, 339-371, 376-460): the owner's side sees a mark (a decal made with an army) at once, unasked. Any
// other side sees it from when it first has current vision of a part of the mark's rectangle, and keeps it from then on.
constexpr float MARK_CELL = 32.0f;                // DESIGN: elmos between the points of the rectangle that are asked
constexpr int MARK_POINTS = 16;                   // DESIGN: at most this many steps along a side
using SeesPoint = std::function<bool(float x, float z)>;
bool SeeMark(float x, float z, float radius, const SeesPoint& sees);
// PARITY (faf-re entity/Entity.cpp:2153-2156, entity/UserEntity.cpp:837-857): a mesh body is a projectile. Its own side and allies see it
// anywhere in the playable area, and not outside it; any other side only while it has vision, or water vision, of its place.
// DESIGN (owner 2026-12-31): a nuclear explosion, a warhead's or a commander's, is drawn for everyone, in fog too; its particles always were.
bool BodyShown(bool own, bool playable, bool sees, bool everyone = false);
// when the plan is over: the last body end (t0+life), or the decals' life if that is later; 0: neither
float BodyEnds(const NukePlan& plan);

} // namespace KT1::FxFields

#endif
