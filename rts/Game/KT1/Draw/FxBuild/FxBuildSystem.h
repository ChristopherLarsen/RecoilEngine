/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: the system's class, shared by its engine files (LUA-FREE D15): KT1FxBuild.cpp (life and what arrives),
// FxBuildFrame.cpp (a drawn frame's step), FxBuildDraw.cpp (the world drawing), FxBuildApi.cpp and FxBuildBridge.cpp.
// The logic itself is engine-free (BuildBeamsLogic.h, CriteriaLogic.h, ReclaimLogic.h, FogPuffMesh.h, SiteGhost.h).

#ifndef KT1_FX_BUILD_SYSTEM_H
#define KT1_FX_BUILD_SYSTEM_H

#include <array>
#include <future>
#include <map>
#include <span>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "Game/KT1/Draw/FxBuild/BuildBeamsLogic.h"
#include "Game/KT1/Draw/FxBuild/CriteriaLogic.h"
#include "Game/KT1/Draw/FxBuild/FogPuffMesh.h"
#include "Game/KT1/Draw/FxBuild/FxBuildConfig.h"
#include "Game/KT1/Draw/FxBuild/RaceWork.h"
#include "Game/KT1/Draw/FxBuild/SiteFloor.h"
#include "Game/KT1/Draw/FxBuild/ReclaimLogic.h"
#include "Game/KT1/Draw/FxCommon/FxRender.h"
#include "Game/KT1/Draw/FxCommon/FxView.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Rule.h"

namespace KT1::FxBuild {

constexpr int32_t CRITERIA_POOLS = static_cast<int32_t>(CriteriaPool::Count);

struct HitAsk { Core::Fx::Vec3 pos; int32_t weaponDef = -1; bool underWater = false; };
struct FootShakeAsk { Core::Fx::Vec3 pos; float reach = 0.0f, strength = 0.0f, time = 0.0f, floor = 0.0f; };
struct FireAsk { Core::Fx::Vec3 pos; int32_t weaponDef = -1; };     // a shot was created: the weapon's fire shake
// what arrived since the last drawn frame, in order
using Ask = std::variant<Core::Fx::CritDeath, Core::Fx::FogDeath, HitAsk, FootShakeAsk, FireAsk>;

struct SiteDraw { int32_t defId = -1, team = 0, facing = 0; Core::Fx::Vec3 pos; float progress = 0.0f; };

// The parts of the world pass, in the order the world phase draws them. A part the Lua gadget that drew it hosts
// (Spring.KT1.FxBuild.SetHosted) is drawn by that gadget's Draw call, so it lies where the gadget's own drawing lay.
enum class Part { Puff, Criteria, Beams, Stream, Count };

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
	bool ReadsVisibleUnits() const override { return true; }   // GatherFrames
	void Resumed() override;
	void Draw(const DrawContext& ctx) override;
	void Kill() override;

	// the API (FxBuildApi.h, FxBuildBridge.cpp)
	static System* Running();                 // nullptr while the system is not on
	static System* Installed();               // also while it is switched off: who draws is set at any time
	void Push(const Ask& ask);
	void SetHosted(Part part, bool on);
	bool DrawHosted(Part part);               // false: not hosted, or no frame stepped yet
	bool CriteriaEnabled() const { return criteriaOn; }
	void DrawChunks() const;                  // ChunkDraw.cpp: the wreckage in the air, in the projectile drawer's passes
	const BuildStats& Beams() const { return beams.stats; }
	const std::vector<BuilderIn>& Builders() const { return builders; }   // the last drawn frame's
	uint32_t Reclaimers() const { return beamsMemory.reclaim; }
	uint32_t Ghosts() const { return ghostsDrawn; }
	const CriteriaStats& Criteria() const { return criteria.stats; }
	uint32_t HitCalls() const { return hitCalls; }
	const ReclaimStats& Reclaim() const { return reclaim.stats; }
	// the death marks no decal system took, for the Lua one (the list is emptied)
	std::vector<DeathMarkAsk> TakeMarks();

private:
	// KT1FxBuild.cpp
	bool Prepare();                           // false: not ready, or no GL
	void ReadSwitches();
	void LoadChunkModels();                   // ChunkDraw.cpp

	// FxBuildFrame.cpp
	void Shake(const DrawContext& ctx);       // PreDraw: the camera offset of the live shakes
	void Step(const DrawContext& ctx);        // Genesis
	void HandleAsks(const DrawContext& ctx, const CriteriaEnv& env);
	void HandleDeath(const DrawContext& ctx, const Core::Fx::CritDeath& e, const CriteriaEnv& env);
	void HandleHit(const DrawContext& ctx, const HitAsk& hit, const CriteriaEnv& env);
	void HandleFootShake(const FootShakeAsk& ask, const CriteriaEnv& env);
	void HandleFire(const DrawContext& ctx, const FireAsk& ask, const CriteriaEnv& env);
	void HandleFogDeath(const DrawContext& ctx, const Core::Fx::FogDeath& e);
	void StepBuild(const DrawContext& ctx);
	void GatherBuilders(const DrawContext& ctx);
	struct ModelSkin {
		std::vector<SkinPoint> points;
		Rim rim;
		std::future<std::pair<std::vector<SkinPoint>, Rim>> work;   // under way on a thread of its own; its end waits for it
	};
	const ModelSkin& SkinOf(int defId);       // SkinLoad.cpp: empty for the first pictures of a type
	void StepReclaimEnds(const DrawContext& ctx);
	void StepFinishes(const DrawContext& ctx);
	void GatherFrames(const DrawContext& ctx);
	void PlaceMarks();

	// FxBuildDraw.cpp
	void DrawWorldPhase(const DrawContext& ctx);
	void DrawPart(Part part, const DrawContext& ctx);
	void DrawPuffs();
	void DrawDying();
	void DrawCriteriaPools(const DrawContext& ctx);
	void DrawSites();
	void DrawStream();

	FxBuildConfig config;
	const DrawView* view = nullptr;           // the frame's, from Genesis: what a hosted draw is given
	uint32_t hosted = 0;                      // one bit a Part
	CriteriaState criteria;
	CriteriaBook book;
	BeamsState beams;
	BeamsMemory beamsMemory;
	// Only active sites and their short completion window. No saved world coordinates.
	struct FinishSite {
		uint32_t serial;
		int32_t def, team, last, start = -1;
		bool submitted = false;
	};
	std::map<int32_t, FinishSite> finishing;
	std::map<int32_t, uint32_t> spent;   // once per generation, including reverse construction
	struct EndPulse { Core::Fx::ReclaimEnd cue; int32_t start; };
	std::vector<EndPulse> reclaimEnds;   // transient display only, fixed world points
	RaceWorkDraw race;
	std::vector<SiteFloor> floors;            // the grounds of the sites whose race has its own look (SiteFloor.h)
	SiteFloorRenderer floorRenderer;
	std::vector<EmberSite> embers;
	void GatherFloor(const UnitView& u, const Core::Fx::UnitDefFx& def, const Core::Fx::UnitFxSample& sample);
	void StepRaceWork(const DrawContext& ctx);   // FxBuildFrame.cpp
	void DrawRaceWork(bool light);               // FxBuildDraw.cpp
	ReclaimState reclaim;
	ReclaimMemory reclaimMemory;
	FogPuffState fog;
	std::vector<ReclaimPair> pairs;           // the stream's, of the last frame the build effects were on
	std::vector<Ask> asks;
	std::vector<Core::Fx::BuildSample> work;  // the samples where they are drawn this frame
	std::vector<BuilderIn> builders;
	std::unordered_map<int, ModelSkin> skins;   // by unit type; `builders` points into it
	std::vector<FrameIn> frames;
	std::vector<int32_t> banded;              // the framed units, nearest first
	std::vector<int32_t> worked;              // scratch: the units a builder works at, ascending
	std::vector<SiteDraw> sites, framed;      // the ghosts to draw; scratch beside `frames`
	std::vector<DeathMarkAsk> marks, unplaced;
	std::vector<ReclaimVertex> triangles, lines;
	std::array<KT1::FxDraw::ParticleRenderer, CRITERIA_POOLS> particles;
	std::array<bool, CRITERIA_POOLS> drawable{};
	KT1::FxDraw::BeamRenderer beamRenderer;
	KT1::FxDraw::FxTime clock;
	KT1::FxDraw::EffectView viewer;
	int32_t reclaimVersion = 0;
	uint32_t hitCalls = 0, ghostsDrawn = 0;
	bool beamTextures = false;
	bool beamsDrawable = false, buildOn = false, limiting = false, criteriaOn = true, shaking = false;
	bool drawCull = true, frontend = false, prepared = false, warned = false;
};

} // namespace KT1::FxBuild

#endif
