/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: the engine side of the synced effect system: what the Core asks of the world (as the Lua's Spring calls
// answer it), the sim events as they are raised, and the outputs carried out. Synced.

#include "Game/KT1/Rules/FxEvents/FxEventsRuntime.h"

#include <algorithm>
#include <string_view>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Projectiles/HitBox.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Game/GameHelper.h"
#include "Map/Ground.h"
#include "Map/MapInfo.h"
#include "Map/ReadMap.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/SupComLayer.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/EventClient.h"
#include "System/EventHandler.h"
#include "System/Matrix44f.h"
#include "System/float3.h"

namespace KT1::Fx {

Core::Fx::Vec3 ToVec(const float3& v) { return {v.x, v.y, v.z}; }

namespace {

using Core::Fx::FxEnv;
using Core::Fx::UnitNow;
using Core::Fx::Vec3;

constexpr int CLIENT_ORDER = -999000;   // DESIGN: ahead of every Lua handle, after the sim host's recorder

float3 ToFloat3(const Vec3& v) { return float3(v.x, v.y, v.z); }

System& Of(void* ctx) { return *static_cast<System*>(ctx); }

} // namespace

UnitNow NowOf(const CUnit& u) {
	UnitNow n;
	n.pos = ToVec(u.pos);
	n.mid = ToVec(u.midPos);
	n.radius = u.radius;
	n.height = u.height;
	n.health = u.health;
	n.maxHealth = u.maxHealth;
	n.build = u.buildProgress;
	const float3& scales = u.collisionVolume.GetScales();
	n.box[0] = scales.x;
	n.box[1] = scales.y;
	n.box[2] = scales.z;
	// PARITY: lua/defaultexplosions.lua:216-223: a death goes by SizeX, SizeY, SizeZ, never by its shield's bubble (L21916: a T3 assault bot
	// that died with it up burst as a medium unit) nor by the sphere an aircraft flies with
	ShieldsApi::HullSize(u.id, n.box);
	if (u.unitDef->canfly) {
		const auto land = u.unitDef->customParams.find("hit_land");
		float mid[3];
		if (land != u.unitDef->customParams.end()) Core::Projectiles::ParseHitLand(land->second, n.box, mid);
	}
	n.defId = u.unitDef->id;
	n.team = u.team;
	n.allyTeam = u.allyteam;
	n.heading = u.heading;
	n.beingBuilt = u.beingBuilt;
	if (u.pos.y < 0.0f) {     // one carried over water stands on nothing
		const std::string_view layer = SupComLayer::Name(u);
		n.footing = layer == "seabed" ? UnitNow::Footing::Seabed : layer == "land" ? UnitNow::Footing::Land : UnitNow::Footing::None;
	}
	return n;
}

namespace {

float GroundHeight(void*, float x, float z) { return CGround::GetHeightReal(x, z, true); }

void GroundNormal(void*, float x, float z, Vec3& normal) { normal = ToVec(CGround::GetSmoothNormal(x, z, true)); }

// as the Lua reads a unit: it answers as long as the engine holds the unit
bool Unit(void*, int32_t id, UnitNow& out) {
	const CUnit* u = unitHandler.GetUnit(id);
	if (u == nullptr) return false;
	out = NowOf(*u);
	return true;
}

bool FeaturePos(void*, int32_t id, Vec3& out) {
	const CFeature* f = featureHandler.GetFeature(id);
	if (f == nullptr) return false;
	out = ToVec(f->pos);
	return true;
}

float FeatureMass(void*, int32_t id) {
	const CFeature* f = featureHandler.GetFeature(id);
	return (f != nullptr) ? f->resources.metal : 0.0f;
}

// Spring.GetUnitsInSphere: the rectangle's units whose mid position is inside; fake contacts are left out, as Lua's lists
bool UnitsNear(void*, const Vec3& pos, float radius) {
	const float3 centre = ToFloat3(pos);
	const float3 mins(centre.x - radius, 0.0f, centre.z - radius);
	const float3 maxs(centre.x + radius, 0.0f, centre.z + radius);
	QuadFieldQuery query;
	quadField.GetUnitsExactMid(query, mins, maxs);
	return std::any_of(query.units->begin(), query.units->end(), [&](const CUnit* u) {
		return !Fakes::Is(u) && u->midPos.SqDistance(centre) <= radius * radius;
	});
}

Core::Fx::SeenMask Seen(void*, const Vec3& pos) {
	const float3 p = ToFloat3(pos);
	const int32_t teams = std::min(teamHandler.ActiveAllyTeams(), Core::Fx::SEEN_ALLY_TEAMS);
	Core::Fx::SeenMask mask = 0;
	for (int32_t t = 0; t < teams; ++t)
		if (IntelCoverageApi::PointSeen(t, p.x, p.y, p.z, true)) mask |= (1u << t);
	return mask;
}

// the synced generator, as math.random draws it; check mode draws from a copy
float Random(void* ctx) {
	System& s = Of(ctx);
	return s.checking ? s.shadowRandom.NextFloat() : gsRNG.NextFloat();
}

int32_t RandomInRange(void* ctx, int32_t lo, int32_t hi) { return Core::Fx::RandomRange(lo, hi, Random(ctx)); }

// ---------------------------------------------------------------- outputs

// Display events and spawns go through the display queue's check gate, sim state through SimContext::Write.
struct Sink {
	const SimContext& c;

	void Event(const Core::SimHost::DisplayEvent& e) { c.Emit(e); }
	void Spawn(const Core::Fx::EffectSpawn& s) {
		// as Spring.SpawnCEG(name, pos, dir, 0, length): no radius, the length in the damage place
		DisplayEvents::Effect(s.effect, ToFloat3(s.pos), ToFloat3(s.dir), s.length, 0.0f, -1, s.end);
	}
	// SetFeatureMoveCtrl(true), SetFeaturePosition, SetFeatureRotation
	void Wreck(const Core::Fx::WreckWrite& w) {
		c.Write([&]() {
			CFeature* f = featureHandler.GetFeature(w.feature);
			if (f == nullptr) return;
			f->moveCtrl.enabled = true;
			featureHandler.SetFeatureUpdateable(f);
			f->ForcedMove(ToFloat3(w.pos));
			if (!w.setRotation) return;
			float3 angles;
			angles[CMatrix44f::ANGLE_P] = w.rot.x;
			angles[CMatrix44f::ANGLE_Y] = w.rot.y;
			angles[CMatrix44f::ANGLE_R] = w.rot.z;
			f->SetDirVectorsEuler(angles);
			f->UpdateTransform(f->pos, true);
		});
	}
	void Release(int32_t id) {
		c.Write([&]() {
			CFeature* f = featureHandler.GetFeature(id);
			if (f != nullptr) f->moveCtrl.enabled = false;
		});
	}
	void Draw(int32_t id, bool hidden) {
		c.Write([&]() {
			CFeature* f = featureHandler.GetFeature(id);
			if (f != nullptr) f->noDraw = hidden;
		});
	}
};

// ---------------------------------------------------------------- sim events

class FxEventClient final : public CEventClient {
public:
	explicit FxEventClient(System& system) : CEventClient("[KT1FxEvents]", CLIENT_ORDER, true), s(system) {
		eventHandler.AddClient(this);
	}

	bool WantsEvent(const std::string& name) override {
		for (const char* wanted: {"Explosion", "UnitCreated", "UnitFinished", "UnitDamaged", "UnitDestroyed",
			"ProjectileCreated", "ProjectileDestroyed", "FeatureCreated", "FeatureDestroyed"})
			if (name == wanted) return true;
		return false;
	}
	int GetReadAllyTeam() const override { return AllAccessTeam; }

	void UnitCreated(const CUnit* u, const CUnit*) override {
		if (Fakes::Is(u)) return;
		if (s.publisher != nullptr) s.publisher->UnitCreated(u->id);
		s.Run([&](const FxEnv& env) { Core::Fx::OnUnitCreated(env, u->id, u->unitDef->id, u->buildProgress); });
	}
	void UnitFinished(const CUnit* u) override {
		if (Fakes::Is(u)) return;
		s.Run([&](const FxEnv& env) { Core::Fx::OnUnitFinished(env, u->id); });
	}
	void UnitDamaged(const CUnit* u, const CUnit* attacker, float damage, int weaponDefID, int, bool) override {
		if (Fakes::Is(u)) return;
		const Core::Fx::UnitHitIn in = {u->id, (attacker != nullptr) ? attacker->id : -1, weaponDefID, damage, u->IsInAir()};
		s.Run([&](const FxEnv& env) { Core::Fx::OnUnitDamaged(env, in); });
	}
	void UnitDestroyed(const CUnit* u, const CUnit*, int) override {
		if (Fakes::Is(u)) return;
		if (s.publisher != nullptr) s.publisher->NoteDeath(u->id, gs->frameNum);
		const bool later = (s.driven & Core::Fx::PartBit(Core::Fx::FxPart::Deaths)) != 0;
		const Core::Fx::UnitGoneIn in = {u->id, NowOf(*u), later, u->goesQuietly};
		s.Run([&](const FxEnv& env) { Core::Fx::OnUnitDestroyed(env, in); });
	}
	void ProjectileCreated(const CProjectile* p) override {
		if (s.publisher != nullptr) s.publisher->ProjectileCreated(p->id);
		const Core::Fx::ProjectileIn in = ProjectileOf(*p);
		if (in.weaponDef >= 0) s.Run([&](const FxEnv& env) { Core::Fx::OnProjectileCreated(env, in); });
	}
	void ProjectileDestroyed(const CProjectile* p) override {
		const Core::Fx::ProjectileIn in = ProjectileOf(*p);
		if (in.weaponDef >= 0) s.Run([&](const FxEnv& env) { Core::Fx::OnProjectileDestroyed(env, in); });
	}
	bool Explosion(int weaponDefID, const WeaponDef*, const CExplosionParams& params) override {
		if (weaponDefID < 0) return false;
		const CUnit* hit = params.hitObject.GetTyped<CUnit>();
		const bool onGround = hit != nullptr && hit->IsOnGround() && !hit->IsInWater();
		// a flying shot's pos here is the hit itself; a hitscan one's is the struck object's centre
		const bool struck = hit != nullptr || params.hitObject.GetTyped<CFeature>() != nullptr;
		const bool flying = params.weaponDef != nullptr && !params.weaponDef->IsHitScanWeapon();
		const Core::Fx::ExplosionIn in = {weaponDefID, (params.owner != nullptr) ? params.owner->id : -1, ToVec(params.pos), onGround,
			(struck && flying) ? static_cast<int32_t>(params.projectileID) : -1,
			{params.hitObject.GetStruck(), params.hitObject.GetCause()}, ToVec(params.dir)};
		s.Run([&](const FxEnv& env) {
			Core::Fx::OnExplosion(env, in);
			s.PushWrecks(env, weaponDefID, params.pos);
		});
		return false;   // never claims the explosion's effects
	}
	void FeatureCreated(const CFeature* f) override {
		if (s.publisher != nullptr) s.publisher->FeatureCreated(*f);
		s.Run([&](const FxEnv& env) { Core::Fx::OnFeatureCreated(env, f->id, f->def->id, ToVec(f->pos)); });
	}
	void FeatureDestroyed(const CFeature* f) override {
		if (s.publisher != nullptr) s.publisher->FeatureDestroyed(f->id);
		s.Run([&](const FxEnv& env) { Core::Fx::OnFeatureDestroyed(env, f->id); });
	}

private:
	static Core::Fx::ProjectileIn ProjectileOf(const CProjectile& p) {
		Core::Fx::ProjectileIn in;
		if (!p.weapon) return in;
		const WeaponDef* wd = static_cast<const CWeaponProjectile&>(p).GetWeaponDef();
		in.projectile = p.id;
		in.weaponDef = (wd != nullptr) ? wd->id : -1;
		in.owner = static_cast<int32_t>(p.GetOwnerID());
		in.pos = ToVec(p.pos);
		in.vel = ToVec(p.speed);
		in.quiet = p.quietDelete;
		in.cause = static_cast<const CWeaponProjectile&>(p).GetEndCause();
		return in;
	}

	System& s;
};

} // namespace

void ClientDelete::operator()(CEventClient* client) const { delete static_cast<FxEventClient*>(client); }

ClientPtr MakeEventClient(System& system) { return ClientPtr(new FxEventClient(system)); }

void System::SetupWorld() {
	world.ctx = this;
	world.groundHeight = GroundHeight;
	world.groundNormal = GroundNormal;
	world.unit = Unit;
	world.featurePos = FeaturePos;
	world.featureMass = FeatureMass;
	world.unitsNear = UnitsNear;
	world.seen = Seen;
	world.random = Random;
	world.randomRange = RandomInRange;
	world.mapSizeX = static_cast<float>(mapDims.mapx * SQUARE_SIZE);
	world.mapSizeZ = static_cast<float>(mapDims.mapy * SQUARE_SIZE);
	// Game.gravity (elmos per second squared, as Lua is given it) over the steps per second squared
	const float perSecond = -mapInfo->map.gravity * GAME_SPEED * GAME_SPEED;
	const int32_t sps = Core::Rate::StepsPerSecond();
	gravity = perSecond / static_cast<float>(sps * sps);
	world.gravity = gravity;
}

// the wrecks in a pushing explosion's radius (feature base positions); WorldQuery has no sphere query for features
void System::PushWrecks(const FxEnv& env, int32_t weaponDef, const float3& at) {
	const Core::Fx::SynWeapon* w = Weapon(weaponDef);
	if (w == nullptr || !w->push.moves || state.wrecks.placed.Size() == 0) return;
	near.clear();
	QuadFieldQuery query;
	quadField.GetFeaturesExact(query, at, w->push.radius, true);
	for (const CFeature* f: *query.features) near.push_back({f->id, ToVec(f->pos)});
	Core::Fx::ExplodeNearWrecks(state.wrecks, config.wreck, defs.wreck, w->push, weaponDef, ToVec(at), near, env.step,
		env.world, env.out);
}

void System::Deliver(const SimContext& c) {
	if (checking) {
		for (const Core::SimHost::DisplayEvent& e: out.events) check.Native(e);
		out.Clear();
		return;
	}
	Core::Fx::DeliverFx(out, Sink{c});
}

bool System::FeatureHiddenAtSave(int32_t feature) {
	const CFeature* wreck = featureHandler.GetFeature(feature);
	return wreck != nullptr && wreck->noDraw;
}

void System::RestoreHiddenFeatures() {
	if (checking) return;
	for (const Core::Fx::HiddenFeature& h : state.hidden)
		if (h.noDraw) out.hideFeatures.push_back(h.feature);
	Flush();
}

void System::Flush() {
	static const Core::SimHost::EventBatch noEvents;
	const SimContext c = {gs->frameNum, Core::SimHost::Phase::FrameStart, Core::SimHost::IdRange::All(), noEvents, checking};
	Deliver(c);
}

} // namespace KT1::Fx
