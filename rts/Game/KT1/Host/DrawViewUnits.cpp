/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: DrawView's reads of the viewer, teams, the ground and units (see DrawView.h, DrawReads.h). Each answers as
// the Spring.* call it replaces answers a widget (LuaSyncedRead, LuaUnsyncedRead).

#include "DrawView.h"
#include "DrawStatusMirror.h"
#include "WorldDraw.h"
#include "Game/KT1/Core/DrawHost/WorldWorker.h"
#include "Rendering/GlobalRendering.h"
#include <memory>

#include <bit>

#include <algorithm>
#include <iterator>
#include <utility>
#include <variant>

#include "ViewerRules.h"

#include "Game/Camera.h"
#include "Game/Game.h"
#include "Game/KT1/Core/DrawHost/UnitSphere.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Core/DrawHost/VisibleUnitOrder.h"
#include "Lua/LuaRulesParams.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Rendering/Models/ModelsMemStorage.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"

CONFIG(int, KT1WorldThread).defaultValue(0).headlessValue(0).minimumValue(0).maximumValue(2)
	.description("KT1 native display worker. 0 off, 1 compare, 2 use matching results, live fallback for late frames.");

CONFIG(int, KT1StatusCopy).defaultValue(0).headlessValue(0).minimumValue(0).maximumValue(2)
	.description("KT1 unit status for native draw phases: 0 live, 1 compare every read, 2 published values. Serial producer.");

namespace KT1 {

namespace {

// The stock LuaUnsyncedRead query walks these same visible quads and tests these same drawn bounds.
class VisibleUnitQuads : public CReadMap::IQuadDrawer {
public:
	VisibleUnitQuads(int capacity, int readAllyTeam, VisibleUnitOrder& out)
		: unitCapacity(capacity), allyTeam(readAllyTeam), order(out) {}

	void ResetState() override { order.Begin(unitCapacity); }

	void DrawQuad(int x, int y) override {
		for (const CUnit* u : quadField.GetQuadAt(x, y).units) {
			order.Visit(u->id, [&] {
				return !u->noDraw && (allyTeam < 0 || (u->losStatus[allyTeam] & LOS_INLOS))
					&& CCamera::GetActive()->InView(u->drawMidPos, u->GetDrawRadius());
			});
		}
	}

private:
	int unitCapacity;
	int allyTeam;
	VisibleUnitOrder& order;
};

constexpr float COLOUR_BYTE_MAX = 255.0f;   // DESIGN: a team colour channel is a byte (the stock GetTeamColor)

// the unit, when the viewer sees it
const CUnit* SeenUnit(int id) {
	if (id < 0) return nullptr;
	const CUnit* u = unitHandler.GetUnit(id);
	return (u != nullptr && ViewerRules::Seen(*u)) ? u : nullptr;
}

void ReadLos(const CUnit& u, UnitStatus& out) {
	if (gu->spectatingFullView) {
		out.inLos = out.inRadar = out.seenBefore = true;
		return;
	}
	const unsigned short los = u.losStatus[gu->myAllyTeam];
	constexpr unsigned short prev = LOS_PREVLOS | LOS_CONTRADAR;
	out.inLos = (los & LOS_INLOS) != 0;
	out.inRadar = (los & LOS_INRADAR) != 0;
	out.seenBefore = (los & prev) == prev;
}

// GetUnitHealth, GetUnitIsBeingBuilt, GetUnitDirection
void ReadInSight(const CUnit& u, UnitStatus& out) {
	out.hasFront = true;
	out.front = u.frontdir;
	out.hasBuild = true;
	out.buildProgress = u.buildProgress;
	out.beingBuilt = u.beingBuilt;
	out.stunned = u.IsStunned();

	const UnitDef* ud = u.unitDef;
	if (ud->hideDamage && !out.readAsAlly) return;
	// an enemy decoy reports the health its decoy type would have
	const bool decoy = !out.readAsAlly && ud->decoyDef != nullptr;
	const float scale = decoy ? (ud->decoyDef->health / ud->health) : 1.0f;
	out.hasHealth = true;
	out.health = scale * u.health;
	out.maxHealth = scale * u.maxHealth;
}

// GetUnitIsCloaked, GetUnitIsBuilding, GetUnitCommands
void ReadOrders(const CUnit& u, UnitStatus& out) {
	out.hasOrders = true;
	out.cloaked = u.isCloaked;
	out.active = u.activated;

	const CUnit* made = nullptr;
	if (const CBuilder* builder = dynamic_cast<const CBuilder*>(&u); builder != nullptr) made = builder->curBuild;
	if (made == nullptr) {
		if (const CFactory* factory = dynamic_cast<const CFactory*>(&u); factory != nullptr) made = factory->curBuild;
	}
	out.building = made != nullptr;
	if (made != nullptr) out.buildTarget = made->id;

	if (u.commandAI == nullptr) return;
	const CFactoryCAI* factoryAI = dynamic_cast<const CFactoryCAI*>(u.commandAI);
	const auto& queue = (factoryAI == nullptr) ? u.commandAI->commandQue : factoryAI->newUnitCommands;
	out.commandCount = static_cast<int>(queue.size());
	out.idle = u.buildProgress >= 1.0f && queue.empty();
}

// the param, when the viewer may read it (GetUnitRulesParamLosMask)
const LuaRulesParams::Param* ReadableParam(const CUnit& u, const std::string& name) {
	const auto it = u.modParams.find(name);
	if (it == u.modParams.end()) return nullptr;

	int mask = LuaRulesParams::RULESPARAMLOS_PUBLIC_MASK;
	if (ViewerRules::ReadsAsAlly(u) || (game != nullptr && game->IsGameOver())) {
		mask = LuaRulesParams::RULESPARAMLOS_PRIVATE_MASK;
	} else if (teamHandler.IsValidTeam(gu->myTeam) && teamHandler.AlliedTeams(u.team, gu->myTeam) && teamHandler.AlliedTeams(gu->myTeam, u.team)) {
		mask = LuaRulesParams::RULESPARAMLOS_ALLIED_MASK;
	} else {
		const unsigned short los = u.losStatus[gu->myAllyTeam];
		if (los & LOS_INLOS) mask = LuaRulesParams::RULESPARAMLOS_INLOS_MASK;
		else if (ViewerRules::Typed(u)) mask = LuaRulesParams::RULESPARAMLOS_TYPED_MASK;
		else if (los & LOS_INRADAR) mask = LuaRulesParams::RULESPARAMLOS_INRADAR_MASK;
	}
	return (it->second.los & mask) ? &it->second : nullptr;
}

} // namespace

ViewerView DrawView::Viewer() const {
	ViewerView v;
	v.team = gu->myTeam;
	v.allyTeam = gu->myAllyTeam;
	v.spectating = gu->spectating;
	v.fullView = gu->spectatingFullView;
	v.fullSelect = gu->spectatingFullSelect;
	v.globalLos = losHandler != nullptr && teamHandler.IsValidAllyTeam(gu->myAllyTeam) && losHandler->GetGlobalLOS(gu->myAllyTeam);
	return v;
}

int DrawView::TeamCount() const { return teamHandler.ActiveTeams(); }

int DrawView::TeamAllyTeam(int team) const { return teamHandler.IsValidTeam(team) ? teamHandler.AllyTeam(team) : -1; }

bool DrawView::TeamsAllied(int a, int b) const {
	return teamHandler.IsValidTeam(a) && teamHandler.IsValidTeam(b) && teamHandler.AlliedTeams(a, b);
}

bool DrawView::TeamColour(int team, float (&rgba)[4]) const {
	if (!teamHandler.IsValidTeam(team)) return false;
	const CTeam* t = teamHandler.Team(team);
	for (int i = 0; i < std::ssize(rgba); i++) rgba[i] = t->color[i] / COLOUR_BYTE_MAX;
	return true;
}

float DrawView::GroundHeight(float x, float z) const { return CGround::GetHeightReal(x, z, false); }

bool DrawView::HasLuaRulesUnitInSphere(const float3& centre, float radius, int excluded) const {
	// LuaRules has full read access. The original query uses a planar rectangle at each unit's base
	// position, then checks its true midpoint. The game's Spring wrapper discards fake contacts.
	const float3 mins(centre.x - radius, 0.0f, centre.z - radius);
	const float3 maxs(centre.x + radius, 0.0f, centre.z + radius);
	QuadFieldQuery query;
	quadField.GetUnitsExact(query, mins, maxs);
	const float radiusSquared = radius * radius;
	return std::any_of(query.units->begin(), query.units->end(), [&](const CUnit* unit) {
		return unit->id != excluded && WithinUnitSphere(centre, static_cast<float3>(unit->midPos), radiusSquared) && !Fakes::Is(unit);
	});
}

void DrawView::ReadVisibleUnitsInQuadOrder(int readAllyTeam, bool fullRead, VisibleUnitOrder& out) const {
	VisibleUnitQuads quads(UnitCapacity(), readAllyTeam, out);
	quads.ResetState();
	if (readMap == nullptr || (readAllyTeam < 0 && !fullRead)) return;
	constexpr float mapDistance = 1e9f;   // DESIGN (stock GetVisibleUnits): visit all visible quads in the map
	readMap->GridVisibility(nullptr, &quads, mapDistance, CQuadField::BASE_QUAD_SIZE / SQUARE_SIZE);
}

bool DrawView::Visible(int id) const { return SeenUnit(id) != nullptr; }

bool DrawView::Carried(int id) const {
	const CUnit* u = unitHandler.GetUnit(id);
	return u != nullptr && u->GetTransporter() != nullptr;
}

float DrawView::Heading(int id) const {
	const CUnit* u = SeenUnit(id);
	constexpr float TURN_DEGREES = 360.0f, TURN_UNITS = 65536.0f;   // DESIGN (stock): a heading is a 16-bit turn
	return u != nullptr ? u->heading * (TURN_DEGREES / TURN_UNITS) : 0.0f;
}

bool DrawView::FireClock(int id, float& done) const {
	const CUnit* u = SeenUnit(id);
	if (u == nullptr || !ViewerRules::ReadsAsAlly(*u)) return false;
	for (const CWeapon* w: u->weapons) {
		if (!w->weaponDef->customParams.contains("render_fire_clock")) continue;
		if (!Toggles::SlotVisible(u->id, u->activated, w->kt1Off, w->kt1Mode)) continue;
		const int left = w->reloadStatus - gs->frameNum;
		if (Core::UnitScript::ReloadProgress(left, w->reloadTime, u->reloadSpeed, done)) return true;
	}
	return false;
}

namespace {

// Compare fields, never struct padding. The engine's float3 comparison has a
// tolerance, whereas this diagnostic must also catch a single changed bit.
bool SameFloat(float a, float b) {
	return std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b);
}

bool SameVector(const float3& a, const float3& b) {
	return SameFloat(a.x, b.x) && SameFloat(a.y, b.y) && SameFloat(a.z, b.z);
}

bool SameStatus(const UnitStatus& a, const UnitStatus& b) {
	return a.id == b.id && a.defId == b.defId && a.team == b.team && a.allyTeam == b.allyTeam &&
		a.uniformSlot == b.uniformSlot && a.readAsAlly == b.readAsAlly && a.inLos == b.inLos &&
		a.inRadar == b.inRadar && a.seenBefore == b.seenBefore &&
		SameVector(a.pos, b.pos) && SameVector(a.midPos, b.midPos) && SameVector(a.drawPos, b.drawPos) &&
		a.hasFront == b.hasFront && SameVector(a.front, b.front) && a.hasBuild == b.hasBuild &&
		SameFloat(a.buildProgress, b.buildProgress) && a.beingBuilt == b.beingBuilt &&
		a.hasHealth == b.hasHealth && SameFloat(a.health, b.health) && SameFloat(a.maxHealth, b.maxHealth) &&
		a.hasOrders == b.hasOrders && a.cloaked == b.cloaked && a.active == b.active && a.building == b.building &&
		a.buildTarget == b.buildTarget && a.commandCount == b.commandCount && a.idle == b.idle &&
		a.paused == b.paused && a.stunned == b.stunned;
}

bool LiveStatus(int id, UnitStatus& out, float3* worldError = nullptr) {   // KT1 hot
	const CUnit* u = SeenUnit(id);
	if (u == nullptr) return false;

	out = UnitStatus{};
	out.id = id;
	out.defId = ViewerRules::DefId(*u);
	out.team = u->team;
	out.allyTeam = u->allyteam;
	if (!worldError) out.uniformSlot = static_cast<int>(std::as_const(modelUniformsStorage).GetObjOffset(u));
	out.readAsAlly = ViewerRules::ReadsAsAlly(*u);
	ReadLos(*u, out);

	const float3 error = out.readAsAlly ? float3() : u->GetLuaErrorVector(gu->myAllyTeam, false);
	out.pos = u->pos + error;
	out.midPos = u->midPos + error;
	if (worldError) *worldError = error;
	else out.drawPos = u->drawPos + error;

	if (ViewerRules::InSight(*u)) ReadInSight(*u, out);
	if (out.readAsAlly) {
		ReadOrders(*u, out);
		// PARITY (icons I-7): the pause badge: held for a pause, or a unit that switches on and off is off
		const LuaRulesParams::Param* hold = ReadableParam(*u, "hold_reason");
		const float* code = hold != nullptr ? std::get_if<float>(&hold->value) : nullptr;
		constexpr float HOLD_PAUSED = 2.0f;   // DESIGN (eco_readout.lua): the economy's pause code
		out.paused = (code != nullptr && *code == HOLD_PAUSED) || (u->unitDef->onoffable && !u->activated && !u->beingBuilt);
	}
	return true;
}

} // namespace

namespace WorldDraw {
namespace {
struct Lens {
	CCamera::Frustum frustum;
	uint8_t mask;
	bool operator()(const VisibilityFrame::Bounds& b) const {
		return frustum.IntersectSphere(float3(b.x, b.y, b.z), b.radius, mask);
	}
	bool Matches(const Lens& other) const {
		if (mask != other.mask) return false;
		for (size_t i = 0; i < frustum.planes.size(); ++i) {
			if ((mask & (1u << i)) == 0) continue;
			const auto& a = frustum.planes[i];
			const auto& b = other.frustum.planes[i];
			if (!SameFloat(a.x, b.x) || !SameFloat(a.y, b.y) || !SameFloat(a.z, b.z) || !SameFloat(a.w, b.w)) return false;
		}
		return true;
	}
};

Lens ActiveLens() {
	const CCamera* cam = CCamera::GetActive();
	// Same inViewPlanesMask as CCamera::CCamera. Only the planes participate.
	Lens lens{};
	lens.frustum.planes = cam->GetFrustum().planes;
	lens.mask = cam->GetCamType() == CCamera::CAMTYPE_SHADOW ? 0x0F : 0x3F;
	return lens;
}

struct Facts {
	UnitStatus status;
	float3 error;
};
using Worker = WorldWorker<Facts, Lens>;

// The engine thread owns all mutable host state. The worker receives only
// values, including the exact per-draw frustum and interpolated bounds.
struct Session {
	std::unique_ptr<Worker> cpu;
	int mode = 0;
	int capacity = 0;
	bool failed = false;
	uint64_t serial = 0;
	WorldViewer viewer{};
	const Worker::Channel::Frame* world = nullptr;
	uint32_t submitted = 0;
	uint32_t bound = 0;
	unsigned draws = 0, accepted = 0, cameras = 0, scans = 0;
	unsigned long long reads = 0, found = 0, fallback = 0;
};
Session state;

WorldViewer Audience(const DrawView& view) {
	const ViewerView v = view.Viewer();
	return {state.serial, v.team, v.allyTeam, v.spectating, v.fullView, v.fullSelect, v.globalLos};
}

uint64_t Generation(const CUnit& u) {
	// The epoch is fresh on EVERY completed tick, including a reload of
	// the same tick. Handles never survive that fence.
	return uint64_t(uint32_t(u.creationFrame)) + 1;
}

void Report() {
	LOG("[KT1WORLD] mode=%d steps=%llu draws=%u bound=%u scans=%u culled=%u reads=%llu hits=%llu fallback=%llu failed=%d",
		state.mode, static_cast<unsigned long long>(state.serial), state.draws, state.accepted,
		state.scans, state.cameras, state.reads, state.found, state.fallback, int(state.failed));
}
} // namespace

void Start(const DrawView& view) {
	if (state.cpu || state.failed) return;
	static const int mode = configHandler->GetInt("KT1WorldThread");
	if (mode == 0 || view.UnitCapacity() <= 0) return;
	state.mode = mode;
	state.capacity = view.UnitCapacity();
	state.cpu = std::make_unique<Worker>(state.capacity);
	LOG("[KT1WORLD] start mode=%d capacity=%d", mode, state.capacity);
}

void Shutdown() {
	if (state.cpu) Report();
	state = Session{};
}

void Reject(const char* reason) {
	if (!state.failed) LOG_L(L_ERROR, "[KT1WORLD] mismatch %s, reverting to live draw reads", reason);
	state.failed = true;
	state.world = nullptr;
}

void StepComplete() {
	if (!state.cpu || state.failed) return;
	SCOPED_TIMER("KT1::WorldCapture");
	const DrawView view{};
	state.world = nullptr;
	if (view.UnitCapacity() != state.capacity) { Reject("capacity"); return; }
	++state.serial;
	state.viewer = Audience(view);
	auto& rows = state.cpu->NewStep(state.viewer, view.Step()).rows;
	for (const CUnit* u: unitHandler.GetActiveUnits()) {
		Facts facts{};
		if (!LiveStatus(u->id, facts.status, &facts.error)) continue;
		std::optional<Worker::Channel::Sphere> sphere;
		if (facts.status.inLos && !Fakes::Is(u)) {
			const auto& p = u->midPos;
			sphere = Worker::Channel::Sphere{p.x, p.y, p.z, u->radius};
		}
		rows.push_back({u->id, Generation(*u), facts, sphere});
	}
	state.cpu->SendStep();
}

void DrawReady() {
	if (!state.cpu || state.failed || state.serial == 0) return;
	SCOPED_TIMER("KT1::WorldDrawInputs");
	const DrawView view{};
	state.world = nullptr;
	if (state.viewer != Audience(view) || view.UnitCapacity() != state.capacity) return;
	const auto* world = state.cpu->Acquire(state.viewer);
	if (!world || world->Step() != view.Step()) return;
	state.world = world;
	state.submitted = globalRendering->drawFrame;
	auto& positions = state.cpu->NewDraw(state.viewer, view.Step(), state.submitted, ActiveLens());
	// Only enumerate sighted non-fakes. Re-read visual bounds every draw,
	// even on the same step. Simulator positions cannot replace interpolated ones.
	bool ok = world->Cull(state.viewer, [](const auto&) { return true; }, [&](WorldUnit h) {
		const CUnit* u = unitHandler.GetUnit(h.id);
		if (!u || Generation(*u) != h.incarnation || !ViewerRules::InSight(*u)) return;
		const auto& p = u->drawMidPos;
		positions.Add(h.id, u->noDraw || u->IsInVoid(), true, p.x, p.y, p.z, u->GetDrawRadius());
	});
	if (!ok) { state.world = nullptr; return; }
	state.cpu->SendDraw();
}

bool Bind(const DrawView& view, uint32_t draw) {
	if (!state.cpu || state.failed) return false;
	if (++state.draws % 500 == 0) Report();
	if (!state.world || state.submitted != draw || state.world->Step() != view.Step() || Audience(view) != state.viewer) return false;
	state.bound = draw;
	++state.accepted;
	return true;
}

bool Visible(const DrawView& view, uint32_t draw, IdBits& out, bool& compare) {
	if (!state.world || state.bound != draw || state.submitted != draw || state.failed) return false;
	++state.scans;
	const auto* r = state.cpu->Ready();
	if (!r || r->draw != draw || r->tick != view.Step() || r->viewer != Audience(view)
		|| !r->lens.Matches(ActiveLens()) || r->ids.Capacity() != out.Capacity()) return false;
	out = r->ids;
	++state.cameras;
	compare = state.mode == 1;
	return true;
}

bool Read(const DrawView& view, int id, UnitStatus& out) {
	if (!state.world || state.bound != globalRendering->drawFrame || state.failed ||
		state.world->Step() != view.Step() || state.viewer != Audience(view)) {
		++state.fallback;
		return LiveStatus(id, out);
	}
	++state.reads;
	const CUnit* u = id >= 0 && id < state.capacity ? SeenUnit(id) : nullptr;
	Facts copy{};
	const bool have = u && state.world->Read(state.viewer, {state.serial, id, Generation(*u)}, copy);
	if (have) {
		++state.found;
		// Rendering owns both fields. Retain the exact order of radar error arithmetic.
		copy.status.drawPos = u->drawPos + copy.error;
		copy.status.uniformSlot = static_cast<int>(std::as_const(modelUniformsStorage).GetObjOffset(u));
	}
	if (state.mode == 1) {
		const bool live = LiveStatus(id, out);
		if (live != have || (live && !SameStatus(copy.status, out))) Reject("status");
		return live;
	}
	if (!have && u) { ++state.fallback; return LiveStatus(id, out); }
	if (have) out = copy.status;
	return have;
}
} // namespace WorldDraw

bool DrawView::Status(int id, UnitStatus& out) const {   // KT1 hot
	return statusMirror ? statusMirror->Read(*this, id, out) : LiveStatus(id, out);
}

DrawStatusMirror::Scope::Scope(DrawView& v, DrawStatusMirror* source)
	: view(v), previous(v.statusMirror)
{
	view.statusMirror = source && (source->threaded || (source->published && !source->failed)) ? source : nullptr;
}

DrawStatusMirror::Scope::~Scope() { view.statusMirror = previous; }

StatusKey DrawStatusMirror::Key(const DrawView& view) {
	const ViewerView v = view.Viewer();
	return {view.frame, view.Step(), v.team, v.allyTeam, v.spectating, v.fullView, v.fullSelect, v.globalLos};
}

void DrawStatusMirror::Reset() {
	published = nullptr;
	exchange.Reset([](Frame& f) { f.Init(0); });
	capacity = 0;
	threaded = false;
	mode = 0;
	failed = false;
	captures = 0;
	reads = hits = 0;
}

void DrawStatusMirror::Capture(const DrawView& view) {   // KT1 hot
	WorldDraw::Start(view);
	threaded = WorldDraw::Bind(view, view.frame);
	if (threaded) { published = nullptr; return; }
	static const int configured = configHandler->GetInt("KT1StatusCopy");
	if (configured == 0 || failed) return;
	mode = configured;
	published = nullptr;
	SCOPED_TIMER("KT1::StatusCapture");
	if (capacity != view.UnitCapacity()) {
		capacity = view.UnitCapacity();
		exchange.Reset([this](Frame& f) { f.Init(capacity); });
	}
	Frame& frame = exchange.Writing();
	const StatusKey key = Key(view);
	frame.Begin(key);
	// Status is a direct query, including by id for contacts absent from UnitIds.
	// Use the original visibility, decoy, radar error and allied-order rules.
	for (const CUnit* u: unitHandler.GetActiveUnits()) {
		UnitStatus value;
		if (!LiveStatus(u->id, value)) continue;
		if (!frame.Add(value)) {
			failed = true;
			LOG_L(L_ERROR, "[KT1STATUS] invalid publication draw=%u step=%d id=%d", key.draw, key.step, u->id);
			return;
		}
	}
	exchange.Publish();
	published = exchange.Acquire();
	if (published == nullptr || !published->Matches(key)) {
		failed = true;
		LOG_L(L_ERROR, "[KT1STATUS] missing publication draw=%u step=%d", key.draw, key.step);
		return;
	}
	if (++captures == 1 || captures % 500 == 0) {
		LOG("[KT1STATUS] mode=%d frames=%u draw=%u step=%d records=%d reads=%llu hits=%llu",
			mode, captures, key.draw, key.step, published->Count(),
			static_cast<unsigned long long>(reads), static_cast<unsigned long long>(hits));
	}
}

bool DrawStatusMirror::Read(const DrawView& view, int id, UnitStatus& out) {   // KT1 hot
	if (threaded) return WorldDraw::Read(view, id, out);
	// This guard still reads the serial host's current clock and viewer. Revalidate
	// on every query. No old spectator answer survives a change of perspective.
	const StatusKey key = Key(view);
	if (failed || published == nullptr || !published->Matches(key)) return LiveStatus(id, out);
	++reads;
	if (mode == 2) {
		const bool found = published->Read(key, id, out);
		hits += found;
		return found;
	}
	UnitStatus copy;
	const bool found = published->Read(key, id, copy);
	const bool live = LiveStatus(id, out);
	hits += found;
	if (found != live || (live && !SameStatus(copy, out))) {
		failed = true;
		LOG_L(L_ERROR, "[KT1STATUS] mismatch draw=%u step=%d id=%d live=%d copy=%d, reverting to live reads",
			key.draw, key.step, id, int(live), int(found));
	}
	return live;
}

bool DrawView::TeamUnits(int team, std::vector<int>& out) const {
	out.clear();
	if (!teamHandler.IsValidTeam(team)) return false;
	if (!gu->spectatingFullView && teamHandler.AllyTeam(team) != gu->myAllyTeam) return false;   // GetTeamUnits: the read ally team
	for (const CUnit* u : unitHandler.GetUnitsByTeam(team)) out.push_back(u->id);
	return true;
}

bool DrawView::TeamStorageFill(int team, bool energy, float& out) const {
	if (!teamHandler.IsValidTeam(team)) return false;
	if (!gu->spectatingFullView && teamHandler.AllyTeam(team) != gu->myAllyTeam) return false;
	const CTeam* t = teamHandler.Team(team);
	const float max = energy ? t->resStorage.energy : t->resStorage.metal;
	if (!(max > 0.0f)) return false;
	out = std::clamp((energy ? t->res.energy : t->res.metal) / max, 0.0f, 1.0f);
	return true;
}

bool DrawView::UnitCommands(int id, int max, std::vector<CommandView>& out) const {
	out.clear();
	const CUnit* u = SeenUnit(id);
	if (u == nullptr || !ViewerRules::ReadsAsAlly(*u) || u->commandAI == nullptr) return false;
	const CFactoryCAI* factoryAI = dynamic_cast<const CFactoryCAI*>(u->commandAI);
	const auto& queue = (factoryAI == nullptr) ? u->commandAI->commandQue : factoryAI->newUnitCommands;
	for (const Command& c : queue) {
		if (max >= 0 && static_cast<int>(out.size()) >= max) break;
		CommandView v;
		v.id = c.GetID();
		v.nParams = static_cast<int>(c.GetNumParams());
		for (int i = 0; i < v.nParams && i < CommandView::PARAMS; ++i) v.params[i] = c.GetParam(i);
		v.options = c.GetOpts();
		out.push_back(v);
	}
	return true;
}

bool DrawView::UnitDrawState(int id, ObjectDrawState& out) const {
	const CUnit* u = SeenUnit(id);
	if (u == nullptr) return false;
	out.drawMask = u->engineDrawMask;
	out.drawFlag = u->drawFlag;
	out.noDraw = u->noDraw;
	out.inVoid = u->IsInVoid();
	out.icon = u->GetIsIcon();
	return true;
}

bool DrawView::UnitRulesParam(int id, const std::string& name, float& out) const {
	const CUnit* u = SeenUnit(id);
	if (u == nullptr) return false;
	const LuaRulesParams::Param* p = ReadableParam(*u, name);
	if (p == nullptr) return false;
	if (const float* number = std::get_if<float>(&p->value); number != nullptr) {
		out = *number;
		return true;
	}
	if (const bool* flag = std::get_if<bool>(&p->value); flag != nullptr) {
		out = *flag ? 1.0f : 0.0f;
		return true;
	}
	return false;
}

bool DrawView::UnitRulesParamText(int id, const std::string& name, std::string& out) const {
	const CUnit* u = SeenUnit(id);
	if (u == nullptr) return false;
	const LuaRulesParams::Param* p = ReadableParam(*u, name);
	if (p == nullptr) return false;
	const std::string* text = std::get_if<std::string>(&p->value);
	if (text == nullptr) return false;
	out = *text;
	return true;
}

} // namespace KT1
