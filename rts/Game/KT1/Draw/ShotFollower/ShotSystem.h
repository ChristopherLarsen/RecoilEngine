/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ShotFollower: the system's class, shared by its engine files (LUA-FREE D05): KT1ShotFollower.cpp (life and the
// sim steps), ShotFollowerDraw.cpp (renderers and drawing), ShotFollowerApi.cpp (API and bridge). The follower itself
// is engine-free (ShotTrack.h).

#ifndef KT1_SHOT_SYSTEM_H
#define KT1_SHOT_SYSTEM_H

#include <array>
#include <memory>
#include <string_view>
#include <vector>

#include "Game/KT1/Draw/FxCommon/FxRandom.h"
#include "Game/KT1/Draw/FxCommon/FxRender.h"
#include "Game/KT1/Draw/ShotFollower/ShotOwnership.h"
#include "Game/KT1/Draw/ShotFollower/ShotTrack.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Rule.h"

namespace KT1::ShotFollower {

struct HeavyStats { uint32_t frames = 0, heavy = 0, maxShots = 0; };   // steps, steps over the extras limit, most shots
struct Costs { float planMs = 0.0f, drawMs = 0.0f; uint32_t steps = 0, draws = 0; };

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
	// Capture switches only world ownership. Keep consuming steps and shot ends while its off arm is displayed.
	bool Active() const override { return SwitchMode() == Mode::On; }
	void Draw(const DrawContext& ctx) override;
	void Kill() override;

	// the API (ShotFollowerApi.h)
	static System* Running();                 // nullptr while the system is not on
	static System* Installed();               // also while it is switched off: who draws is set at any time
	void SetHosted(bool on) { hosted = on; }  // the Lua gadget draws the world pass, by Spring.KT1.ShotFollower.Draw
	bool Ready() const;
	bool Settled() const;
	bool DidDraw() const;
	const ShotRecipe* RecipeForWeapon(int weaponDefId) const;
	RecipeCoverage Coverage(const ShotRecipe& recipe) const;
	uint32_t MappingGeneration() const { return mappingGeneration; }
	bool DrawHosted();                        // true once this hosted world pass has drawn
	bool Reload(const char* why);
	const FollowerState& State() const { return state; }
	const HeavyStats& Heavy() const { return heavy; }
	const Costs& Cost() const { return costs; }
	void ResetCost() { costs = {}; }
	Plan::Setting Setting() const;
	float Scale() const;
	bool Limiting() const;
	Plan::Mode ModeNow() const;

private:
	// KT1ShotFollower.cpp
	void Genesis(const DrawContext& ctx);
	bool DrawReady(const DrawContext& ctx);
	bool PreparePlan(const DrawContext& ctx);
	bool PrepareDraw();
	void ReadWeapons(const DrawContext& ctx);
	FollowIn MakeIn(const DrawContext& ctx, int32_t step) const;
	FollowWorld MakeWorld();
	void Gather(const DrawContext& ctx);      // the shots in view into `shots`
	void Stains(float now);
	void DropStains();
	static float GroundOf(void* ctx, float x, float z);
	static bool OwnerIcon(void* ctx, int32_t unit);
	static bool OwnerNear(void* ctx, int32_t unit, const Vec3& pos, float radius);
	static bool UnitNear(void* ctx, const Vec3& pos, float radius);

	// ShotFollowerDraw.cpp
	bool MakeRenderers();
	void KillRenderers();
	void DrawAll(const DrawContext& ctx);
	void DrawPrims(const DrawContext& ctx);
	void DrawRibbons(const DrawContext& ctx, bool smoke);

	FollowerConfig config;
	const DrawView* view = nullptr;           // the frame's, from Genesis: what a hosted draw is given
	bool hosted = false;
	bool primProofOnly = false;           // the held prim fixture isolates primitive pixels
	KT1::FxDraw::RosterConfig roster;
	FollowerState state;
	struct RibbonPair { std::unique_ptr<KT1::FxDraw::RibbonRenderer> core, head; };
	std::vector<RibbonPair> ribbonRenderers;                          // as state.ribbons
	std::array<KT1::FxDraw::BodyRenderer, 3> bodyRenderers;           // by BodyLook
	PrimRenderer primRenderer;
	std::array<KT1::FxDraw::ParticleRenderer, 3> puffRenderers;       // smoke, glow, bubble
	std::vector<std::unique_ptr<KT1::FxDraw::ParticleRenderer>> layerRenderers;   // as state.layers
	std::vector<Core::Fx::WeaponFx> weapons;  // by weapon def id, `look` set to the recipe's key
	std::vector<const Core::Fx::WeaponFx*> weaponPointers;
	std::vector<Core::Fx::ShotEnd> ends;      // since the last step followed, in order
	std::vector<Core::Fx::RemnantBeam> strikes;   // likewise
	std::vector<ShotIn> shots;
	// Only the two Commander looks fan out by owner. Build this tiny table once per match.
	std::array<std::array<Core::Fx::RosterKey, static_cast<size_t>(Core::Fx::Faction::Count)>, 2> commanderKeys{};
	std::vector<Core::Fx::RosterKey> pieceKeys;   // by weapon: the ".frag" row of a shell that bursts, or NO_KEY
	bool anyUnseen = false;                   // a recipe has a stream made unseen
	Core::Fx::RosterKey CommanderLook(const DrawContext&, const Core::Fx::ShotSample&, bool drawn) const;
	bool EmitsUnseen(Core::Fx::RosterKey commanderLook, int32_t weaponDef) const;
	KT1::FxDraw::FxTime clock;
	KT1::FxDraw::EffectView effectView;
	HeavyStats heavy;
	Costs costs;
	const DrawContext* drawing = nullptr;     // while the follower runs: what its questions are answered from
	int32_t excluded = -1;                    // the unit a unit-near question leaves out
	float bodiesAt = 0.0f, glowPulse = 0.0f;
	int32_t lastStainStep = -1;
	DrawOwnership ownership;
	int followedWeapons = 0;
	uint32_t mappingGeneration = 0;
	bool planReady = false, planFailed = false;
	bool hasStainRecipes = false, stainsReady = false;
	bool prepared = false, drawFailed = false, warned = false;
	bool logOnly = false;     // kt1_fxlog without drawable pools
};

} // namespace KT1::ShotFollower

#endif
