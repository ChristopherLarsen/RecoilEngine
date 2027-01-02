/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: the system's class, shared by its engine files (LUA-FREE D03): KT1UnitFx.cpp (life and drawing),
// UnitFxFrame.cpp (the sim steps: polls and emitters), UnitFxWorld.cpp (what the logic asks, what arrives),
// UnitFxApi.cpp and UnitFxBridge.cpp. The logic itself is engine-free (UnitFxLogic.h).

#ifndef KT1_UNIT_FX_SYSTEM_H
#define KT1_UNIT_FX_SYSTEM_H

#include <array>
#include <map>
#include <string_view>
#include <string>
#include <variant>
#include <vector>

#include "Game/KT1/Draw/UnitFx/PadFxRender.h"
#include "Game/KT1/Core/Damage/CombatEvents.h"
#include "Game/KT1/Draw/FxCommon/FxRender.h"
#include "Game/KT1/Draw/UnitFx/UnitFxBook.h"
#include "Game/KT1/Draw/UnitFx/UnitFxLogic.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Rule.h"

namespace KT1::UnitFx {

constexpr int32_t POOLS = static_cast<int32_t>(Pool::Count);

struct FootAsk { int32_t unit = -1; Vec3 at; Core::Fx::SizeBucket size = Core::Fx::SizeBucket::S; int32_t legs = 0, step = 0; };
struct BlastAsk {
	Core::Fx::BlastClass cls = Core::Fx::BlastClass::None;
	Vec3 at;
	int32_t weaponDef = -1;
	bool criteria = true;     // the criteria effects mark deaths
};
// what arrived since the last drawn frame, in order
using Ask = std::variant<Core::Fx::Teleport, Core::Fx::TeleportPad, Core::Fx::Sacrifice, Core::Fx::Remnant, Core::Fx::Crash, Core::Fx::Death,
	Core::TimedRules::ChargeProgress, Core::TimedRules::ChargeFired, Core::Damage::DotTick, FootAsk, BlastAsk>;

struct Wreck {
	int32_t feature = -1;
	float radius = 0.0f;
	uint32_t serial = 0;
	uint8_t look = 0;     // FeatureDefFx::wreckLook
	bool waiting = false; // observed at creation, still hidden behind the death animation
};

class System final : public Rule, public DrawSystem {
public:
	System();

	// Rule
	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override;
	void Start() override;
	void ConfigReloaded() override;
	void PushLua(lua_State* L) override;

	// DrawSystem
	const char* Name() const override;
	unsigned Phases() const override;
	int Order() const override;
	bool Active() const override { return Enabled(); }
	bool ReadsVisibleUnits() const override { return true; }
	void Resumed() override;
	void Draw(const DrawContext& ctx) override;
	void Kill() override;

	// the API (UnitFxApi.h)
	static System* Running();                 // nullptr while the system is not on
	static System* Installed();               // also while it is switched off: who draws is set at any time
	void SetHosted(bool on) { hosted = on; }  // the Lua gadget draws the world pass, by Spring.KT1.UnitFx.Draw
	bool DrawHosted();                        // false: not hosted, or no frame stepped yet
	void Push(const Ask& ask);
	int32_t HealthBandOfUnit(int32_t unit) const;
	uint32_t Particles() const;
	void SetWreckPass(bool oldPass);
	const Counters& Stats() const { return counters; }
	struct PadStats { uint32_t ends = 0, pops = 0, cancels = 0; };
	PadStats Pads() const { return {static_cast<uint32_t>(padEnds.size()), pads.pops, pads.cancels}; }   // ends: drawn now
	const std::vector<PadInstance>& PadEnds() const { return padEnds; }
	const std::vector<PadSound>& PadSounds() const { return padSounds; }   // of the last drawn frame (the sound hook)
	AmbientLane* TraceAmbient(int32_t unit, bool reset);
	int32_t Damaged() const { return state.damaged.Size(); }
	int32_t Walking() const { return walkers.counted; }

private:
	// KT1UnitFx.cpp
	bool Prepare(const DrawView& view);       // false: not ready, or no GL
	bool MakeRenderers();
	void ReadMap();                           // the biome and its scorch textures
	void DrawPools(const DrawContext& ctx);

	// UnitFxFrame.cpp
	void Genesis(const DrawContext& ctx);
	void RunStep(const DrawContext& ctx, int32_t step);
	void Polls(const DrawContext& ctx, const Frame& f, const Env& e);
	void PollPulsing(const DrawContext& ctx, const Frame& f, const Env& e);
	void ScanWrecks(const DrawContext& ctx, const Frame& f, const Env& e);
	void Trails(const DrawContext& ctx, const Frame& f, const Env& e);
	void Pulse(const DrawContext& ctx, const Frame& f, const Env& e);
	void Plants(const DrawContext& ctx, const Frame& f, const Env& e);
	void Carriers(const DrawContext& ctx, const Frame& f, const Env& e);   // the commanders' ships
	void DrawnPads(const DrawContext& ctx);        // the teleport pads, every drawn frame
	void Gather(const DrawContext& ctx);      // the units in view into `seen`
	void Tint(const Wreck& wreck) const;
	void Apply(const DecalOut& out);

	// UnitFxWorld.cpp
	Frame MakeFrame(const DrawContext& ctx, int32_t step) const;
	Env MakeEnv(const DrawContext& ctx);
	Gates ReadGates() const;
	void HandleAsks(const DrawContext& ctx, int32_t step);
	void Handle(const Ask& ask, const Frame& f, Env& e);
	void HandleTeleport(const Core::Fx::Teleport& m, const Frame& f, const Env& e);
	void HandleBlast(const BlastAsk& m, const Frame& f, Env& e);
	void HandleFoot(const FootAsk& m, const Frame& f, const Env& e);
	static bool UnitAt(void* ctx, int32_t unit, UnitNow& out);
	static bool MuzzleAt(void* ctx, int32_t unit, int32_t weapon, Vec3& out);
	static bool ChargeAt(void* ctx, int32_t unit, int32_t weapon, ChargeLook& out);
	static bool BoneAt(void* ctx, int32_t unit, int32_t pick, Vec3& out);
	static int32_t ExhaustAt(void* ctx, int32_t unit, int32_t index, Vec3& out, int32_t& flags);
	static int32_t NozzlesAt(void* ctx, int32_t unit, Vec3 (&out)[2]);
	static float GroundOf(void* ctx, float x, float z);
	static bool PlantAt(void* ctx, int32_t feature, PlantNow& out);

	UnitFxConfig config;
	const DrawView* view = nullptr;           // the frame's, from Genesis: what a hosted draw is given
	bool hosted = false;
	KT1::FxDraw::RosterConfig roster;
	Book book;
	UnitFxState state;
	Counters counters;
	Walkers walkers;
	std::array<KT1::FxDraw::ParticleRenderer, POOLS> renderers;
	std::array<bool, POOLS> drawable{};
	KT1::FxDraw::RibbonRenderer contrailRenderer;
	bool contrailDrawable = false;
	std::vector<Ask> asks;
	PadFxState pads;
	std::vector<PadInstance> padEnds;
	std::vector<PadSound> padSounds;
	PadRenderer padRenderer;
	std::vector<SeenUnit> seen;               // gathered this drawn frame
	std::vector<int32_t> pulsing;             // admitted ambient units, ascending id
	std::vector<SeenUnit> pulsingNow;
	std::vector<Wreck> wrecks;                // unit wrecks on the map, ascending feature id
	std::vector<CarrierSeen> carriers;        // the ships of the last step
	std::vector<std::string> scars;
	std::string biome = "meadow";
	std::map<std::string, std::string_view, std::less<>> terrainBiomes;
	std::string_view BiomeAt(const Vec3& at) const;
	KT1::FxDraw::FxTime clock;
	KT1::FxDraw::EffectView viewer;
	const DrawContext* drawing = nullptr;     // while the logic runs: what its questions are answered from
	int zoomFull = -1, zoomAny = -1;
	int32_t lastStep = -1;
	bool gathered = false;                    // `seen` is of this drawn frame
	Gates lastPollGates;                      // refresh the nearest sets immediately when the frame guard changes
	bool prepared = false, failed = false, warned = false, criteriaDeaths = true, wrecksKnown = false, oldWreckPass = false;
};

} // namespace KT1::UnitFx

#endif
