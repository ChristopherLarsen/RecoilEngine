/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: the system's class, shared by KT1StrategicFx.cpp (events, steps, blasts) and StrategicDraw.cpp.

#ifndef KT1_STRATEGIC_SYSTEM_H
#define KT1_STRATEGIC_SYSTEM_H

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <map>
#include "Game/KT1/Draw/FxCommon/FxLog.h"
#include "Game/KT1/Draw/FxCommon/FxRandom.h"
#include "Game/KT1/Core/SimHost/DisplayQueue.h"
#include "Game/KT1/Draw/FxCommon/FxRender.h"
#include "Game/KT1/Draw/FxFields/FxPrim.h"
#include "Game/KT1/Draw/FxFields/LargeLook.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/DrawShots.h"
#include "Game/KT1/KT1Rule.h"

struct S3DModel;

namespace KT1::FxFields {

struct MissileModel { const S3DModel* model = nullptr; float scale = 1.0f, cutoff = 0.0f; };   // nullptr: none

struct Announcement { Warning warning; std::string kind; int pingCount = 0; MapPing pings[2]; };
struct BlastSound { std::string variant; Vec3 at; bool onScreen = true; int defId = -1, team = -1; };

class StrategicRule: public Rule, public DrawSystem {
public:
	StrategicRule();

	void Start() override;
	void PushLua(lua_State* L) override;
	const char* Name() const override;
	unsigned Phases() const override;
	int Order() const override;
	bool Active() const override;
	void Draw(const DrawContext& ctx) override;
	void Kill() override;

	// Lua
	void Commander(const Core::Fx::CommanderBlast& m);
	void Warp(const Core::Fx::CommanderWarp& m);                 // the commander's warp-in (bug 4 add-on)
	bool NoBlast(int unit) const { return removed.contains(unit); }
	void DrawModels() const;                                     // MissileModels.cpp
	void Script(const std::string& variant, const Vec3& at, int allyTeam = -1);      // a script tree at an explosion
	bool reduceMotion = false;
	bool enemyWarn = false;                                      // the option enemynukewarn (ui-scan UI25)
	bool interceptWarn = false;                                  // the option interceptwarn (ui-scan UI25)
	std::vector<Announcement> announcements;                      // for the HUD bridge, until taken
	std::vector<BlastSound> sounds;

private:
	struct Strategic {
		Core::Fx::StrategicLaunch ev;
		FlightPlan plan;
		std::string tree;
		const FlightClass* look = nullptr;
		MissileModel model;
		TrailLine trail, interceptTrail;
		bool warned = false, prep = false, launch = false, trailOn = false, vented = false, plumed = false, exited = false, hasPos = false, hasIntercept = false;
		int ended = -1;
		Vec3 pos, intercept;
		std::vector<bool> phaseDone;
	};
	struct Interceptor {
		Core::Fx::StrategicInterceptor ev;
		float startDistance = 1.0f;
		bool hasTarget = false;
		float target[2] = {0.0f, 0.0f};   // where the simulation has its missile (x, z), if that flies its own path
		MissileModel model;
		TrailLine trail;
		Vec3 pos, before, tube, way{0.0f, 1.0f, 0.0f};   // tube, way: as InterceptorDrawn takes them
		bool hasPos = false, trailOn = false;
		int ended = -1;
	};
	struct Tactical {
		MissileModel model;
		int team = 0;
		int ally = 0, step = -1, seenStep = -1, ended = -1;
		float tint[3] = {1.0f, 1.0f, 1.0f};
		float gx = 0.0f, gz = 0.0f, progress = 0.0f, length = 0.0f, owed = 0.0f;
		bool known = false, trailOn = false, hasVis = false, hasBefore = false;
		Vec3 vis, before;
		TrailLine trail;
		struct { bool on = false; float sx = 0.0f, sy = 0.0f, sz = 0.0f; Vec3 at; int step = -1; TrailLine trail; } shot;
	};
	struct Burst { Vec3 at; float t0 = 0.0f; bool on = false; };
	struct Flash { float x = 0.0f, z = 0.0f, t0 = 0.0f, y = 0.0f; };   // y: LaunchPlace's
	struct Turn { Core::Fx::MissileRedirected ev; float t0 = 0.0f; };
	struct MapMark { float x = 0.0f, z = 0.0f, t0 = 0.0f; bool intercept = false; };
	std::vector<PlumePoint> plumePoints;            // kept between frames, so a flight asks for no memory
	PlumeMesh plumeSmoke, plumeHot;
	struct Blast { Vec3 at; float t0 = 0.0f, ends = 0.0f, scale = 1.0f; NukePlan plan; const NukeBodySet* bodies = nullptr; size_t laid = 0;
		int allyTeam = -1;                              // whose blast; -1: not known, so nobody's own
		bool everyone = false;                          // nuclear: its bodies are drawn in fog too (BodyShown)
		std::map<int, std::vector<bool>> marksSeen;     // per viewing ally team (FULL_VIEW: all), the marks it has seen
	};
	static constexpr int FULL_VIEW = -2;
	struct Pool { KT1::FxDraw::ParticlePool pool; KT1::FxDraw::ParticleRenderer renderer; bool drawn = false, additive = false; };

	template<class T> void Hear(void (StrategicRule::*fn)(const T&, int));
	void OnLaunch(const Core::Fx::StrategicLaunch& m, int step);
	void OnLeave(const Core::Fx::StrategicLeave& m, int step);
	void WarnLaunch(Strategic& m, int step);
	void OnEnd(const Core::Fx::StrategicEnd& m, int step);
	void OnTacticalHit(const Core::Fx::StrategicTactical& m, int step);
	void OnInterceptor(const Core::Fx::StrategicInterceptor& m, int step);
	void OnInterceptorPos(const Core::Fx::StrategicInterceptorPos& m, int step);
	void OnInterceptorEnd(const Core::Fx::StrategicInterceptorEnd& m, int step);
	void OnTacticalLaunch(const Core::Fx::TacticalLaunch& m, int step);
	void OnTacticalPos(const Core::Fx::TacticalPos& m, int step);
	void OnTacticalEnd(const Core::Fx::TacticalEnd& m, int step);
	void OnRedirect(const Core::Fx::MissileRedirected& m, int step);
	void OnScript(const Core::Fx::ScriptBlast& m, int step);

	void ClearEvents();
	struct WarpSlot {
		KT1::FxDraw::ParticlePool* pool;
		int32_t index;
		uint32_t serial;
		bool pending;
	};
	struct WarpGroup {
		Vec3 source;
		int allyTeam;
		KT1::FxDraw::EffectView viewer;
		std::vector<WarpSlot> slots;
		float until = 0.0f;
	};
	std::vector<WarpGroup> warps;
	void CheckWarps(bool reset = false);
	bool Prepare(const DrawContext& ctx);
	Pool* AddPool(const std::string& name, const KT1::FxDraw::ParticlePoolConfig& config);
	Pool* PoolOf(const std::string& name);
	void Genesis(const DrawContext& ctx);
	void Step(int step);
	void StepStrategic(int step);
	void Fade(int step);
	void LayMarks();
	void Shake(const DrawContext& ctx);
	void ClearShake();
	void PlayBlast(const std::string& variant, const Vec3& at, bool heard, const NukeWave& wave, int defId, int team, int allyTeam,
		bool hidden = false, const MissileLook* own = nullptr, bool everyone = false);   // NukeState::hidden; own: its hit in place of the variant's layers and light; everyone: Blast::everyone
	int ViewerKey() const;                                        // of Blast::marksSeen
	void LookAtMarks();
	void PlayEffect(const std::string& name, const Vec3& at);
	void ShineLight(const NukeLight& light, const Vec3& at, float scale, bool everyone);
	void EmitLayers(const std::vector<NukeLayer>& layers, const Vec3& at, float seed, const Vec3& vel);
	void EmitPlan(const NukePlan& plan, const Vec3& at, float seed, const Vec3& vel);
	void WriteLayers(const std::map<const NukeLayer*, KT1::FxDraw::LogLayer>& log, const char* look, const char* stage, const Vec3& at);
	void StrategicPlume(Strategic& m, int step);
	void LaunchLayers(const Strategic& m, bool fromOrder);
	void TacticalPlume(int id, const Core::Fx::Vec3& at);
	void TacticalPuffs(Tactical& m);
	void Announce(Warning w, const char* kind, int team);
	EffectSwitches Switches() const;
	bool May(StrategicEffect e) const;
	bool SeesPos(float x, float z, bool radarToo) const;            // something in the air or on the surface there
	bool SeesLaunch(const Core::Fx::StrategicLaunch& e) const;      // by its launcher's layer
	struct CutView { float depth = 0.0f, scale = 0.0f; };
	static bool Within(const Vec3& at, float cutoff);              // an emitter, a beam or a mesh there is not past its own cut-off
	static CutView CutAt(const Vec3& at);                          // for the effects' own cut-offs, as the explosion generators use them
	bool Reduced() const;
	bool Overview() const;
	std::string OwnerName(int unit) const;
	std::string DefName(int defId) const;
	void LoadModels();
	void DropModels();
	MissileModel ModelOf(MissileKind kind, const std::string& launcher) const;
	bool StrategicPose(const Strategic& m, Vec3& at, Vec3& dir) const;   // this frame's place and way; false: not in flight
	bool TacticalShown(const Tactical& m) const;
	GroundAt Ground() const;
	// where the effects of a launch sit (LaunchHeight)
	template<class Launch> Core::Fx::Vec3 LaunchPlace(const Launch& e) const { return {e.sx, LaunchHeight(view->GroundHeight(e.sx, e.sz), e.hasHeight != 0, e.sy), e.sz}; }
	float Time(int step) const;

	void DrawDecals();
	void DrawWorld(const DrawContext& ctx);
	void DrawStrategic(const DrawContext& ctx);
	void DrawCarriers(const DrawContext& ctx);                    // CarrierDraw.cpp
	void DrawInterceptors(const CameraFacts& cam);
	void DrawPools(const DrawContext& ctx);
	void DrawTactical(const DrawContext& ctx);
	void DrawTacticalOne(const CameraFacts& cam, const Tactical& m, float fraction);
	void DrawMarkers(const DrawContext& ctx);
	void DrawMini(const DrawContext& ctx);

	StrategicLookConfig look;
	LargeLook large;
	const DrawView* view = nullptr;
	const FrameFacts* facts = nullptr;
	struct Waiting { int step = 0; std::function<void()> run; };
	std::vector<Waiting> waiting;                    // events, until their step is run
	std::map<int, Strategic> missiles;
	std::map<int, Interceptor> interceptors;
	std::map<std::pair<float, float>, int> tubeShots;   // by the defence's place: how many it has fired, for its tubes in turn
	std::map<int, Tactical> tacticals;
	std::map<int, Core::Fx::TacticalLaunch> tacticalFrom;   // every launch heard, seen or not: who flies it
	std::map<std::string, const S3DModel*> models;
	std::unordered_set<int> removed;
	std::vector<Burst> bursts, tacticalBursts;
	std::vector<Flash> lifts;
	std::vector<Turn> turns;
	std::vector<MapMark> marks;
	std::vector<RecentPing> recent;
	std::vector<Blast> blasts;
	std::map<std::string, std::unique_ptr<Pool>> pools;
	KT1::FxDraw::BirthGate births;                   // points into pools
	std::map<std::string, std::string> alias;        // a textured pool that could not be made: the plain one for its layer
	std::vector<std::string> texAdd, texSmoke;
	std::vector<uint8_t> beamDefs;                   // TargetBeamDefs, read at the first draw
	uint32_t random = 1;
	float edgeUntil = 0.0f, now = 0.0f;
	int lastStep = -1;
	Core::ViewSettings::ShakeState pulse;
	Vec3 lastOffset{};
	bool prepared = false, failed = false, shaking = false;
};

} // namespace KT1::FxFields

#endif
