/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: the looks as data (the baked table gamedata/fx_largelook of the match's set).

#ifndef KT1_LARGE_LOOK_H
#define KT1_LARGE_LOOK_H

#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Ident/UnitIdent.h"
#include "Game/KT1/Draw/FxFields/NukeBlast.h"
#include "Game/KT1/Draw/FxFields/Strategic.h"

namespace KT1::FxFields {

struct NamedPool { std::string name; KT1::FxDraw::ParticlePoolConfig config; };

struct PuffPart { float count = 0.0f, dur = 0.0f, drag = 0.0f; Range up, out, size0, size1, life; float color[4] = {1, 1, 1, 1}; };
struct PuffLook { PuffPart column, skirt; };

struct FlightPhaseSet { float tick = 0.0f; std::vector<NukeLayer> layers; };
struct FlightClass {                  // a strategic warhead class
	std::vector<NukeLayer> launch, exitWater, under;
	std::vector<FlightPhaseSet> phases;
	bool beam = false;
	float beamLength = 0.0f, beamWidth = 0.0f, a0 = 1.0f, a1 = 0.0f;
	float rgb0[3] = {1, 1, 1}, rgb1[3] = {1, 1, 1}, rgb[3] = {1, 1, 1};
	float width = 0.0f;
	LaunchGlow glow;
};

struct TacticalLook {
	bool on = false;
	float every = 1.0f, offset = 0.0f;
	Range life, size0, size1, speed;
	float color[4] = {1, 1, 1, 1};
	KT1::FxDraw::ParticlePoolConfig pool;
	std::vector<NukeLayer> launch;
	float exhaust = 0.0f, length = 0.0f, width = 0.0f;
	float cutoff = 0.0f, bodyCutoff = 0.0f, exhaustCutoff = 0.0f;   // of the trail, the body and the beam (elmos of view width); <= 0: none
	int blendCode = -1;              // the trail row's, for the effect log only
	float minHeight = 0.0f, heightFactor = 1.0f, maxSpeed = 1.0f, launchTicks = 0.0f, terminalFactor = 0.0f;
	float Height(float p, float length, float launchHeight) const;   // elmos over the ground at progress p
};

// The model a launcher's missile flies as: gamedata/fx_largelook "missiles", by kind and unit name
enum class MissileKind : uint8_t { Strategic, Tactical, Interceptor };
struct MissileLook {
	std::string model;               // under objects3d/
	float scale = 1.0f, cutoff = 0.0f;   // elmos of view width; <= 0: never cut
	// a tactical missile or an interceptor with effects of its own (explosion generators) in place of the shared look; "": the shared one
	std::string launch, hit, unitHit;    // unitHit "": as hit
	float trail[3] = {1.0f, 1.0f, 1.0f}; // times the shared trail's colour; an interceptor's: the colour itself
	bool Told() const { return !model.empty() || !launch.empty() || !hit.empty(); }   // a row that says nothing of these is left out
};

// A missile defence's shot at a silo's tactical missile, by the defence's race: no engine shot flies there either
struct DefenceShotLook {
	bool beam = false;                            // a line from the defence to the missile, and no light in flight
	float colour[3] = {0.55f, 0.85f, 1.0f};       // DESIGN: of a race without a row
	float width = 3.0f, glow = 14.0f;             // DESIGN: of the line, pixels; of the light at its head, elmos
	std::string hit;                              // its hit on the missile (an explosion generator); "": none
};

struct LargeLook {
	NukeConfig nuke;
	std::vector<NamedPool> pools;                    // sorted by name
	std::string puffTexture;
	int puffFrames = 1;
	float puffReduced = 1.0f;
	PuffLook strategicPuff, tacticalPuff;
	TacticalLook tactical;
	std::map<std::string, FlightClass> classes;
	std::map<std::pair<MissileKind, std::string>, MissileLook> missiles;
	std::map<char, DefenceShotLook> shots;            // by faction slot
	std::map<std::string, std::vector<float>> tubes;   // a defence's further launch tubes, by unit name (TubeOff)
	std::map<std::string, std::string> trees;        // faction slot, or a unit's whole name (a commander): the detonation variant

	bool Read();                                     // false: no table
	const FlightClass* ClassOf(const Core::Ident::Unit& launcher) const;   // by the launcher's race, a ship's apart
	const MissileLook* MissileOf(MissileKind kind, const std::string& launcher) const;   // nullptr: none told
	std::string TreeOf(const std::string& launcher, const Core::Ident::Unit& is) const;   // "": none
	DefenceShotLook ShotOf(const Core::Ident::Unit& defence) const;  // its race's; the plain one without a row
};

// the puffs of one launch from `t0` (fx_warheads.lua Puffs)
std::vector<KT1::FxDraw::ParticleAdd> Puffs(const PuffLook& look, const Core::Fx::Vec3& at, float t0, float seed, float count);

} // namespace KT1::FxFields

#endif
