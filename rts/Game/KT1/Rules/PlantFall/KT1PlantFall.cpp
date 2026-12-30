/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: PlantFall (version 1; LUA-FREE S23). What a contact does to a plant: it falls, lies, sinks and goes; a cluster breaks up (REQ MAP-002).
//
// Replaces:   LuaRules/Gadgets/map_plants.lua (the rule Plants finds the contacts). Its pass
//             stands in that gadget's place.
// Switch:     mod option kt1_plantfall (default off)
// Config:     gamedata/kt1/plantfall.lua; the kinds come from the feature defs (PlantFallDefs.cpp); both are saved
// Timer:      KT1::PlantFall
// Lua:        Spring.KT1.PlantFall (PlantFallLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: none intended.
// KT1 lint: allow direct-write the gadget's writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <cstdlib>
#include <algorithm>
#include <cmath>
#include <utility>

#include "Game/KT1/Core/Common/PerStep.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Sim/Misc/TeamHandler.h"
#include "Game/GameHelper.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Misc/QuadField.h"
#include "Sim/Units/UnitDef.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/PlantFall/PlantFallRule.h"
#include "Sim/Features/SupComFeatureStatic.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureDefHandler.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "System/Matrix44f.h"
#include "System/SpringMath.h"

namespace KT1 {

namespace PF = Core::PlantFall;

namespace {
constexpr const char* NAME = "PlantFall";
constexpr float SALT_SINK = 1, SALT_FIRE = 2, SALT_BURN = 3;    // DESIGN (map_plants.lua): the two draws of one plant

CFeature* At(int32_t id) { return featureHandler.GetFeature(static_cast<unsigned>(id)); }
int32_t Rounded(float v) { return static_cast<int32_t>(std::floor(v + 0.5f)); }   // DESIGN: to the nearest step
void SetShots(CFeature& t, bool fallen, bool blockShots) {   // R7: what meets a plant. The mouse pick (GuiTraceRay) does not read these bits
	const PF::Meets m = PF::MeetsOf(fallen, blockShots);
	t.UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS, m.movers);
	if (!m.movers) t.UnBlock();
	t.UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, m.shots);
	t.UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_QUADMAPRAYS, m.rays);
}
CFeature* Make(int32_t def, float x, float y, float z, int32_t heading) {   // CreateFeature: of no army
	FeatureLoadParams p;
	p.parentObj = nullptr;
	p.featureDef = featureDefHandler->GetFeatureDefByID(def);
	if (p.featureDef == nullptr) return nullptr;
	p.unitDef = nullptr;
	p.pos = float3(x, y, z);
	p.speed = ZeroVector;
	p.featureID = -1;
	p.teamID = -1;
	p.allyTeamID = -1;
	p.heading = static_cast<short>(heading);
	p.facing = GetFacingFromHeading(p.heading);
	p.wreckLevels = 0;
	p.smokeTime = 0;
	return featureHandler.LoadFeature(p);
}
constexpr int32_t ROOT_LIMIT = Core::PerStep::Budget(PF::RootQuota::LIMIT, GAME_SPEED);
} // namespace

PlantFall::PlantFall() : Rule({NAME, 1, true, "LuaRules/Gadgets/map_plants.lua", false, false, true, Core::Registry::Persist::Saved}) {}

PlantFall* PlantFall::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<PlantFall*>(r) : nullptr;
}
void PlantFall::ResetRoots() {
	rootQuota = {};
	roots.Init(ROOT_LIMIT);
}
void PlantFall::Start() {
	ResetRoots();
	if (SwitchMode() != Mode::Check) SnapshotBoard::Get().Publish(roots);
	Phases::Add(NAME, Core::SimHost::Phase::FrameEnd, 4815, 0, [this](const SimContext& c) {   // DESIGN: same order as PlantFall
		if (rootQuota.step > c.frame) ResetRoots();   // rewind without a load
		if (rootQuota.step == c.frame) roots.Commit();
	});
	BuildDefs();
	for (const int id: featureHandler.GetActiveFeatureIDs()) Created(id);   // port 02-055: map props were placed before this rule started
	SimHooks::AddExplosion(NAME, 1, [this](int, const WeaponDef* wd, const CExplosionParams& p) {   // R3b, in the explosion (after Damage, order 0)
		if (wd == nullptr) return false;   // debris
		const CUnit* o = p.owner;
		const bool death = o != nullptr && o->isDead && o->unitDef != nullptr && (wd == o->unitDef->deathExpWeaponDef || wd == o->unitDef->selfdExpWeaponDef);
		if (death) {
			// 02-051: a death fells plants only inside the unit's death weapon blast (the roster death_blast radius, given by
			// supcom_death_fell_radius); the explosion look's own radius never fells, and a unit without a death blast fells none
			const auto& cps = o->unitDef->customParams;
			const auto it = cps.find("supcom_death_fell_radius");
			const float r = (it != cps.end())? std::atof(it->second.c_str()): 0.0f;
			// 02-051: a crash a shield took whole fells nothing (PARITY: the original's crash fells only while crash damage is left)
			Core::Damage::CrashContact cc;
			const Core::Damage::BlastDef* e = Damage::EffectOf(o->unitDef->id);
			if (e != nullptr && e->present && Damage::CrashContactOf(o->id, cc) && cc.step == gs->frameNum && cc.shielded >= e->zone.damage)
				return false;
			if (r > 0.0f) Impact(p.pos.x, p.pos.z, r, wd->id, true, gs->GetLuaSimFrame());
			return false;
		}
		Impact(p.pos.x, p.pos.z, p.damageAreaOfEffect, wd->id, false, gs->GetLuaSimFrame());
		return false;
	});
}
void PlantFall::Save(Core::Registry::Writer& w) const {
	PF::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool PlantFall::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version != PF::SAVE_VERSION) return false;
	ResetRoots();
	Core::Registry::WalkIn a(r);
	a(state);
	return a.Ok();
}

void PlantFall::Created(int32_t id) {
	CFeature* t = At(id);
	const PF::Def* d = t != nullptr ? state.DefOf(t->def->id) : nullptr;
	if (d != nullptr) SetShots(*t, state.fallen.contains(id), state.values.blockShots != 0);
}
bool PlantFall::Hit(int32_t id, int32_t def) {
	const PF::Def* d = state.DefOf(def);
	if (d == nullptr) return false;
	if (d->kind == PF::CLUSTER) state.toBreak.push_back(id);
	return true;
}
bool PlantFall::CanIgnite(int32_t id) const {
	if (At(id) == nullptr) return false;
	const auto it = state.fallen.find(id);
	return it == state.fallen.end() || (!it->second.noFire && gs->GetLuaSimFrame() < it->second.noFireAt);
}
PF::DamageKind PlantFall::KindOf(int32_t weaponDef) const {
	const WeaponDef* w = weaponDef >= 0 ? weaponDefHandler->GetWeaponDefByID(weaponDef) : nullptr;
	if (w == nullptr) return PF::OTHER;   // a direct call: plain damage
	const auto it = kinds.find(DefParams::Text(*w, "damage_type"));
	return it != kinds.end() ? it->second : PF::OTHER;
}
bool PlantFall::Roll(float chance) const {   // no draw at 0 or 1: a game without fire draws nothing
	if (chance <= 0.0f) return false;
	if (chance >= 1.0f) return true;
	return gsRNG.NextFloat() < chance;
}
bool PlantFall::Damaged(int32_t id, int32_t weaponDef, int32_t f) {
	const CFeature* t = At(id);
	const PF::Def* d = t != nullptr ? state.DefOf(t->def->id) : nullptr;
	if (d == nullptr || d->kind != PF::SINGLE || state.burning.count(id) != 0 || !CanIgnite(id)) return false;
	const PF::Values& v = state.values;
	const PF::DamageKind kind = KindOf(weaponDef);
	if (kind == PF::FORCE) return false;                   // R5a: plain force damage never ignites
	const bool standing = state.fallen.count(id) == 0;
	bool lit = false;
	if (kind == PF::FIRE) lit = Roll(v.fireIgnite);
	if (kind == PF::NUKE) lit = Roll(v.nukeIgnite);
	if (!lit && kind != PF::FIRE && standing) lit = Roll(v.damageIgnite);   // every other kind, nuclear too, on a standing plant
	return lit && Ignite(id, f);
}
bool PlantFall::Ignite(int32_t id, int32_t f) {
	const PF::Values& v = state.values;
	if (v.burningCap > 0.0f && Roll(static_cast<float>(state.burning.size()) / v.burningCap)) return false;   // R5a: the cap
	state.burning[id] = f + std::max(1, Rounded(PF::Draw(id, SALT_BURN, v.burnLow, v.burnHigh) * v.stepsPerSecond));
	CFeature* m = At(id);
	SupComFeaturePre::Wake(m->id);
	LuaRulesParams::Param& p = m->modParams["plant_burning"];   // the fire effects may read this
	p.los = Doors::PUBLIC;
	p.value.emplace<float>(1.0f);
	return true;
}
void PlantFall::Burn(int32_t f) {   // R5b: a burning plant that still stands falls when its fire ends
	for (auto& [id, endAt] : state.burning) {
		if (endAt == 0 || f < endAt) continue;
		endAt = 0;
		CFeature* t = At(id);
		if (t == nullptr) continue;
		SupComFeaturePre::Wake(t->id);
		LuaRulesParams::Param& p = t->modParams["plant_burning"];
		p.los = Doors::PUBLIC;
		p.value.emplace<float>(0.0f);
		if (state.fallen.count(id) != 0) continue;
		float ux = 0, uz = 0;
		PF::Direction(t->pos.x, t->pos.z, t->pos.x, t->pos.z, id, ux, uz);   // DESIGN: no push: along x, by the id
		Fall(id, ux, uz, f);
	}
}

// 16-053: a hit kicks the plant; broken, the swing speeds up like gravity, else a spring brings it back
static constexpr float WHACK = 0.01f;   // DESIGN: the kick a felling hit gives, radians a tick
static constexpr float BLAST_KICK = 0.5f;   // PARITY: lua/proptree.lua:112, a tree felled by a blast
static constexpr float MU = 8.0f;   // DESIGN: elmos per map unit
static void Tip(CFeature& t, const PF::Fall& f) {
	float3 up;
	PF::TiltUp(math::sin(f.fallAngle), math::cos(f.fallAngle), math::sin(f.fallDir), math::cos(f.fallDir), up.x, up.y, up.z);
	t.UpdateDirVectors(up);
	t.SetHeadingFromDirection();
	t.SetFacingFromHeading();
	t.UpdateMidAndAimPos();
}

void PlantFall::Fall(int32_t id, float ux, float uz, int32_t f, bool felling, float kick) {
	CFeature* t = At(id);
	if (t == nullptr || t->deleteMe || state.fallen.count(id) != 0) return;
	const PF::Values& v = state.values;
	PF::Fallen& s = state.fallen[id];
	s.at = f;
	s.sinkAt = f + Rounded(PF::Draw(id, SALT_SINK, v.sinkLow, v.sinkHigh) * v.stepsPerSecond);
	s.noFireAt = f + Rounded(PF::Draw(id, SALT_FIRE, v.fireLow, v.fireHigh) * v.stepsPerSecond);
	s.goneAt = s.sinkAt + static_cast<int32_t>(v.remove);
	s.y0 = t->pos.y;
	s.dy = v.depth;
	s.ux = ux;
	s.uz = uz;
	s.fall = state.TakeSway(id);   // 02-043: a breaking whack adds to the existing swing
	PF::Whack(s.fall, ux, uz, kick > 0 ? kick : WHACK, true, math::atan2(ux, uz));   // 16-053: the felling hit starts the swing
	s.sinkY0 = s.y0;
	if (felling) {                     // R5a: felled by felling damage, it can no longer burn
		s.noFire = true;
		s.noFireAt = f;
	}
	t->moveCtrl.enabled = true;         // the fall motor owns the base height through sinking
	SetShots(*t, true, v.blockShots != 0);   // R7
	state.sinking.push_back(id);
	state.fell = state.fell + 1;
}

// R5a, on a standing plant the impact fells. The engine fells in the explosion event, before the shot's own damage reaches the
// plant (CGameHelper::Explosion), and a felled plant can no longer burn; so both events roll here: the shot's own damage as
// Damaged does (fire: fire; nuclear: nuclear, then any damage; force: none; other: any damage), then the felling damage
// (any damage; fire-felling also fire).
void PlantFall::FellIgnite(int32_t id, PF::DamageKind kind, int32_t f) {
	if (state.burning.count(id) != 0 || !CanIgnite(id)) return;
	const PF::Values& v = state.values;
	bool lit = false;
	if (kind == PF::FIRE) lit = Roll(v.fireIgnite);
	if (kind == PF::NUKE) lit = Roll(v.nukeIgnite);
	if (!lit && (kind == PF::NUKE || kind == PF::OTHER)) lit = Roll(v.damageIgnite);
	if (!lit && kind == PF::FIRE) lit = Roll(v.fireIgnite);   // fire-felling damage
	if (!lit) lit = Roll(v.damageIgnite);                    // felling damage
	if (lit) Ignite(id, f);
}

// R3b: a shot with a damage radius fells the standing single plants within fellFraction of it: always when far (squared ground
// distance from the last felling impact, map-wide, over fellFarSq x radius), else with fellChance; a death weapon (not a shot)
// always fells within its radius (deathFellRadius when it gives none). The shot's own damage does nothing to a plant (R3).
void PlantFall::Impact(float x, float z, float radius, int32_t weaponDef, bool death, int32_t f) {
	const PF::Values& v = state.values;
	float reach = 0;
	if (death) {
		reach = radius > 0.0f ? radius : v.deathFellRadius;
	} else {
		if (radius <= 0.0f || v.fellFraction <= 0.0f) return;
		const float dx = x - state.lastFellX, dz = z - state.lastFellZ;
		const bool far = dx * dx + dz * dz > v.fellFarSq * radius;
		if (!far) {
			const float u = PF::FellDraw(state.fellDraws);
			state.fellDraws = state.fellDraws + 1;
			if (!(u < v.fellChance)) return;
		}
		state.lastFellX = x;
		state.lastFellZ = z;
		reach = v.fellFraction * radius;
	}
	FellWithin(x, z, reach, KindOf(weaponDef), f);
}

// the force of a blast that has no weapon: every standing single plant within reach falls (DS-000260)
void PlantFall::Push(float x, float z, float reach, int32_t f) { FellWithin(x, z, reach, PF::FORCE, f); }

void PlantFall::FellWithin(float x, float z, float reach, PF::DamageKind kind, int32_t f) {
	if (reach <= 0.0f) return;
	std::vector<int32_t> hit;
	{
		QuadFieldQuery q;
		quadField.GetFeaturesExact(q, float3(x, 0.0f, z), reach, false);
		for (const CFeature* t : *q.features) {
			const PF::Def* d = state.DefOf(t->def->id);
			if (d == nullptr || d->kind != PF::SINGLE || state.fallen.count(t->id) != 0) continue;
			const float dx = t->pos.x - x, dz = t->pos.z - z;
			if (dx * dx + dz * dz <= reach * reach) hit.push_back(t->id);
		}
	}
	std::sort(hit.begin(), hit.end());   // DESIGN: by id, the same on every machine
	for (const int32_t id : hit) {
		const CFeature* t = At(id);
		if (t == nullptr) continue;
		FellIgnite(id, kind, f);   // still standing as the felling begins (R5a)
		float ux = 0, uz = 0;
		PF::Direction(t->pos.x, t->pos.z, x, z, id, ux, uz);
		Fall(id, ux, uz, f, true, BLAST_KICK);
	}
}

std::vector<int32_t> PlantFall::Break(int32_t id) {
	std::vector<int32_t> out;
	CFeature* t = At(id);
	if (t == nullptr || t->deleteMe) return out;   // 02-049: already broken this frame (deleteMe set, the slot still held)
	const PF::Def* d = state.DefOf(t->def->id);
	if (d == nullptr || d->kind != PF::CLUSTER) return out;
	struct Child { int32_t def; float3 pos; };
	std::vector<Child> children;
	// An authored child piece names a single prop, optionally with a copy
	// number. Prefer an exact name because our own variants also end in digits.
	const auto resolve = [this](const std::string& name) -> const FeatureDef* {
		if (name.empty()) return nullptr;
		const auto* fd = featureDefHandler->GetFeatureDef(name, false);
		const auto* single = fd != nullptr ? state.DefOf(fd->id) : nullptr;
		return single != nullptr && single->kind == PF::SINGLE ? fd : nullptr;
	};
	for (size_t i = 1; i < t->localModel.pieces.size(); ++i) {
		const auto& piece = t->localModel.pieces[i];
		const auto& name = piece.original->name;
		const auto* single = resolve(name);
		if (single == nullptr) single = resolve(PF::UnnumberedPiece(name));
		if (single != nullptr) children.push_back({single->id, t->GetObjectSpacePos(piece.GetAbsolutePos())});
	}
	if (children.empty()) {
		// Production scrub meshes have no child bones. Keep the four offsets
		// in the cluster's local frame and ground each stem before any falls.
		const auto& list = state.Singles(d->biome);
		if (list.empty() || state.values.singles <= 0) return out;
		static constexpr float OFF[4][2] = {{1, 1}, {-1, 1}, {-1, -1}, {1, -1}};   // DESIGN: four corners
		for (int32_t i = 0; i < state.values.singles; ++i) {
			const float* o = OFF[i % 4];
			const float k = state.values.spread * static_cast<float>(1 + i / 4);
			float3 stem = t->GetObjectSpacePos(float3(o[0] * k, 0, o[1] * k)).cClampInBounds();
			stem.y = CGround::GetHeightReal(stem.x, stem.z, true);
			children.push_back({list[static_cast<size_t>(id + i) % list.size()], stem});
		}
	}
	const PF::ClusterYield yield = PF::InheritYield(t->def->cost.metal, t->def->cost.energy,
		t->defResources.metal, t->defResources.energy, t->reclaimLeft);
	featureHandler.DeleteFeature(t);
	for (size_t i = 0; i < children.size(); ++i) {
		const int32_t heading = (id * 7 + (static_cast<int32_t>(i) + 1) * 13) % 65536 - 32768;   // DESIGN: heading by id
		const Child& child = children[i];
		CFeature* n = Make(child.def, child.pos.x, child.pos.y, child.pos.z, heading);
		if (n == nullptr) continue;
		yield.Apply(n->defResources.metal, n->resources.metal);
		yield.Apply(n->defResources.energy, n->resources.energy);
		n->reclaimLeft = yield.left;
		out.push_back(n->id);
	}
	state.broken = state.broken + 1;
	return out;
}

void PlantFall::Contact(float x, float z, int32_t id, int32_t f, float overlap) {
	const CFeature* t = At(id);
	if (t != nullptr && t->deleteMe) return;   // 02-049: broken already this frame, not broken a second time
	const PF::Def* d = t != nullptr ? state.DefOf(t->def->id) : nullptr;
	if (d == nullptr) return;
	if (d->kind == PF::SINGLE && !(overlap > 0)) return;   // PARITY (MO13a): only a tree the body touches; one beside it stands still
	int32_t falls = id;
	if (d->kind == PF::CLUSTER) {      // the one the unit touches falls
		falls = Doors::NO_UNIT;
		float best = 0;
		for (const int32_t n : Break(id)) {
			const CFeature* s = At(n);
			if (s == nullptr) continue;
			const float dd = (s->pos.x - x) * (s->pos.x - x) + (s->pos.z - z) * (s->pos.z - z);
			if (falls != Doors::NO_UNIT && dd >= best) continue;
			best = dd;
			falls = n;
		}
	}
	t = falls != Doors::NO_UNIT ? At(falls) : nullptr;
	if (t == nullptr || state.fallen.count(falls) != 0) return;
	float ux = 0, uz = 0;
	PF::Direction(t->pos.x, t->pos.z, x, z, falls, ux, uz);
	// PARITY:proptree.lua:73-86, 154-157 the first swing is the depth of the touch in map units
	Fall(falls, ux, uz, f, false, d->kind == PF::SINGLE ? std::max(WHACK, overlap / MU) : WHACK);

	// Only a new contact fall. For a broken cluster t denotes the chosen single stem.
	if (!state.fallen.contains(falls)) return;
	const float3& base = t->pos;
	if (base.y < CGround::GetWaterLevel(base.x, base.z, true)) return;
	const int32_t slot = rootQuota.Take(gs->frameNum, ROOT_LIMIT);
	if (slot < 0) return;
	if (slot == 0) roots.Begin(gs->frameNum);
	PF::RootDust dust{{base.x, base.y, base.z}, ux, uz, 0};
	const int32_t teams = std::min(teamHandler.ActiveAllyTeams(), Core::Fx::SEEN_ALLY_TEAMS);
	for (int32_t team = 0; team < teams; ++team)
		if (IntelCoverageApi::PointSeen(team, base.x, base.y, base.z, true)) dust.seen |= 1u << team;
	roots.Put(slot, static_cast<uint32_t>(falls), dust);
}

void PlantFall::Topple(int32_t f) {    // 16-053: the swing, a tick at a time, until it lies flat
	const PF::Values& v = state.values;
	for (const int32_t id : state.sinking) {
		const auto it = state.fallen.find(id);
		CFeature* t = At(id);
		if (t == nullptr || it == state.fallen.end()) continue;
		PF::Fallen& s = it->second;
		if (s.flat) continue;
		PF::StepFall(s.fall, v);
		Tip(*t, s.fall);
		float y = s.y0;
		if (s.fall.broken && s.fall.fallAngle > math::QUARTERPI) {   // the base lifts as the trunk comes over
			const float k = std::min((s.fall.fallAngle - math::QUARTERPI) * (4.0f / math::PI), 1.0f);
			y += static_cast<float>(t->xsize) * SQUARE_SIZE * v.uproot * k;
		}
		t->Move(UpVector * (y - t->pos.y), true);
		t->UpdateTransform(t->pos, true);
		if (s.fall.fallAngle >= math::HALFPI) {   // flat: the sink may start, after its drawn wait
			s.flat = true;
			s.sinkY0 = y;
			// PARITY:proptree.lua:159-169 the wait runs from the touch; a tree still falling when it ends sinks once it lies flat
			s.sinkAt = std::max(s.sinkAt, f);
			s.goneAt = s.sinkAt + static_cast<int32_t>(v.remove);
		}
	}
}

void PlantFall::SwayStep(int32_t f) {    // 20-002: the sway, a tick at a time, until settled upright; the base never moves
	(void)f;   // sway is a per-tick step like the swing's, with no timed sink to schedule
	const PF::Values& v = state.values;
	for (auto it = state.swaying.begin(); it != state.swaying.end(); ) {
		CFeature* t = At(it->first);
		if (t == nullptr) {
			it = state.swaying.erase(it);
			continue;
		}
		PF::Fall& s = it->second;
		PF::StepFall(s, v);
		if (PF::Settled(s)) {
			Tip(*t, PF::Fall{});   // one upright tip, then it stands again
			it = state.swaying.erase(it);
		} else {
			Tip(*t, s);
			++it;
		}
		t->UpdateTransform(t->pos, true);   // show the bend and the final return to upright
	}
}

void PlantFall::Sink(int32_t f) {      // R4b: lie, sink, go
	std::vector<int32_t> keep;
	const std::vector<int32_t> list = state.sinking;
	for (const int32_t id : list) {
		const auto it = state.fallen.find(id);
		CFeature* t = At(id);
		if (it == state.fallen.end() || t == nullptr) continue;
		PF::Fallen& s = it->second;
		if (s.flat && f >= s.goneAt) {   // 16-053: nothing goes until it lies flat
			state.fallen.erase(it);
			state.burning.erase(id);
			featureHandler.DeleteFeature(t);
			continue;
		}
		if (!s.noFire && f >= s.noFireAt) {   // the fire effects read this
			s.noFire = true;
			SupComFeaturePre::Wake(t->id);   // RND-003-A: the FX sample reads this param
			LuaRulesParams::Param& p = t->modParams["plant_can_ignite"];
			p.los = Doors::PUBLIC;
			p.value.emplace<float>(0.0f);
		}
		if (s.flat && f >= s.sinkAt) {   // 16-053: only once it lies flat
			t->moveCtrl.enabled = true;    // also resume a fall saved before the motor controlled base height
			featureHandler.SetFeatureUpdateable(t);
			t->ForcedMove(float3(t->pos.x, PF::SinkY(s.sinkY0, s.dy, f, s.sinkAt, s.goneAt), t->pos.z));
		}
		keep.push_back(id);
	}
	state.sinking = keep;
}

void PlantFall::Frame(int32_t f, const std::vector<int32_t>& contacts) {
	std::vector<int32_t> met;
	met.swap(state.toBreak);
	for (const int32_t id : met) Break(id);
	for (size_t i = 0; i + 1 < contacts.size(); i += 2)   // DESIGN: pairs
		if (const CUnit* u = Doors::Unit(contacts[i])) {
			const CFeature* t = At(contacts[i + 1]);
			if (t == nullptr) continue;
			const float square = std::max(u->xsize, u->zsize) * static_cast<float>(SQUARE_SIZE);
			const float wide = DefParams::Num(*u->unitDef, "supcom_footprint_x").value_or(square) * 0.5f;   // the body's box, as in contact
			const float deep = DefParams::Num(*u->unitDef, "supcom_footprint_z").value_or(square) * 0.5f;
			const float len = std::max(u->frontdir.Length2D(), 0.001f);   // DESIGN: a unit on its nose still has a facing
			Contact(u->pos.x, u->pos.z, t->id, f, PF::BodyOverTree(t->pos.x - u->pos.x, t->pos.z - u->pos.z, u->frontdir.x / len, u->frontdir.z / len, wide, deep));
		}
	const bool fallTick = f % Core::Rate::Every(PF::FALL_STEP_S) == 0;   // PARITY: the swing and sway step at the original's 10 Hz
	if (fallTick && !state.swaying.empty()) SwayStep(f);   // 20-002: after the contacts that push the plants
	if (!state.burning.empty()) Burn(f);
	if (!state.sinking.empty()) {
		if (fallTick) Topple(f);
		if (f % state.values.sinkEvery == 0) Sink(f);
	}
}

// ORDER: 4815, FrameEnd commits display samples only. The gadget still drives the rule.
KT1_REGISTER_SYSTEM(PlantFall, 4815, PlantFall)

} // namespace KT1
