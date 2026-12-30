/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: the publisher's start, its events and the samples of every unit, shot and feature (FxEventsPublish.h;
// the builders, walkers and charged weapons: FxEventsPublishWork.cpp). Values are read as the Lua draw files' Spring
// calls answer them, at the end of the step, without any sight filter: the draw side filters. Synced code, outputs only.

#include "Game/KT1/Rules/FxEvents/FxEventsPublish.h"

#include <string>

#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Rules/FxEvents/FxEventsRuntime.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Game/KT1/Rules/Intel/IntelFactsApi.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Lua/LuaRulesParams.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Features/SupComFeatureStatic.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include "System/Matrix44f.h"
#include "System/Threading/ThreadPool.h"
#include "System/TimeProfiler.h"
#include "System/float3.h"

CONFIG(int, KT1FxLate).defaultValue(1).minimumValue(0).maximumValue(2).description("What the effects read of units and shots: 0 every step puts it into their tables, 1 a step only leaves rows and a picture puts the last two steps' into the tables, 2 as 1 with every row checked against 0. The effects are the same.");

namespace KT1::Fx {

namespace {

namespace CoreFx = Core::Fx;

constexpr size_t PIECE_NAMES = 256;     // DESIGN: room for a model's piece names (a larger model grows it once)

// the rules params the draw files read (made once: a step builds no string)
const std::string CLOAK_PARAM = "int_cloak";
const std::string IGNITE_PARAM = "plant_can_ignite";
const std::string BURNING_PARAM = "plant_burning";

// the rules param is the number `value` (a boolean or a string is not, as in the Lua's comparison)
bool ParamIs(const LuaRulesParams::Params& params, const std::string& key, float value) {
	if (params.empty()) return false;
	const auto found = params.find(key);
	if (found == params.end()) return false;
	const float* number = std::get_if<float>(&found->second.value);
	return number != nullptr && *number == value;
}

template<class T> void Table(Snapshot<T>& snapshot, const std::vector<std::pair<int32_t, T>>& rows, int32_t count, int step) {
	snapshot.Init(count);
	snapshot.Begin(step);
	for (const auto& [id, row] : rows)
		snapshot.Put(id, 0u, row);
	snapshot.Commit();
	SnapshotBoard::Get().Publish(snapshot);
}

template<class T> void Samples(Snapshot<T>& snapshot, int count) {
	snapshot.Init(count);
	SnapshotBoard::Get().Publish(snapshot);
}

uint32_t SerialOf(const std::vector<uint32_t>& serials, int id) {
	return (id >= 0 && id < static_cast<int>(serials.size())) ? serials[id] : 0u;
}

void Next(std::vector<uint32_t>& serials, int id) {
	if (id >= 0 && id < static_cast<int>(serials.size())) ++serials[id];
}

} // namespace

void Publisher::Start(const CoreFx::FxDrawDefs& defs, const CoreFx::BuildWorkConfig& workConfig, int step, bool sampleShotVelocities) {
	work = workConfig;
	const int maxUnits = static_cast<int>(unitHandler.MaxUnits());
	Defs(defs, step);
	Samples(units, maxUnits);
	Samples(builds, maxUnits);
	Samples(boarding, maxUnits);
	Samples(tracks, maxUnits);
	Samples(muzzles, maxUnits);
	Samples(contrails, maxUnits);
	Samples(shots, MAX_PROJECTILES);
	features.SetCarry(true);   // RND-003-A: only changed features are put (FeaturesChanged)
	Samples(features, MAX_FEATURES);
	placed.SetCarry(true);
	Samples(placed, maxUnits);
	placements.clear();
	placements.reserve(maxUnits);
	deathStamps.assign(maxUnits, {});
	featureGone.clear();
	unitSerial.assign(maxUnits, 0u);
	shotSerial.assign(MAX_PROJECTILES, 0u);
	shotVelocities.assign(sampleShotVelocities ? MAX_PROJECTILES : 0, {});
	featureSerial.assign(MAX_FEATURES, 0u);
	rotations.assign(MAX_FEATURES, {});
	sampled.Init(MAX_FEATURES);
	pieceNames.reserve(PIECE_NAMES);
	swept = false;
	unitRows.Init(0);     // grown by the first steps that use them (KT1FxLate)
	shotRows.Init(0);
	buildRows.Init(0);
	boardingRows.Init(0);
	trackRows.Init(0);
	muzzleRows.Init(0);
	contrailRows.Init(0);
	unitPlace.assign(maxUnits, -1);
	SnapshotBoard::Get().SetSettle([](void* self) { static_cast<Publisher*>(self)->Settle(); }, this);
}

// the def tables, and what a step needs to know of each def
void Publisher::Defs(const CoreFx::FxDrawDefs& defs, int step) {
	Table(weaponDefs, defs.weapons, defs.weaponCount, step);
	Table(unitDefs, defs.units, defs.unitCount, step);
	Table(featureDefs, defs.features, defs.featureCount, step);
	chargedWeapon.assign(defs.weaponCount, 0);
	for (const auto& [id, row] : defs.weapons)
		chargedWeapon[id] = (row.flags & CoreFx::WeaponFlag::Charged) != 0;
	// a glow needs its barrel tip too when the charge costs nothing (without the tip it was drawn in the unit's middle)
	for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
		for (const UnitDefWeapon& w : ud.weapons)
			if (w.def != nullptr && w.def->id < defs.weaponCount && w.def->customParams.contains("fx_charge")) chargedWeapon[w.def->id] = 1;
	}
	needs.assign(defs.unitCount, {});
	pieces.assign(defs.unitCount, {});
	for (const auto& [id, row] : defs.units) {
		needs[id] = CoreFx::NeedOf(row);
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
		if (ud == nullptr) continue;
		for (const UnitDefWeapon& w : ud->weapons) {
			if (w.def != nullptr && w.def->id < defs.weaponCount && chargedWeapon[w.def->id] != 0) needs[id].charged = true;
		}
	}
	featureKind.assign(defs.featureCount, 0);
	for (const auto& [id, row] : defs.features)
		featureKind[id] = CoreFx::FeatureSampled(row) ? static_cast<uint8_t>(1 + row.treePoints) : 0;
}

void Publisher::UnitCreated(int id) { Next(unitSerial, id); }

void Publisher::ProjectileCreated(int id) {
	Next(shotSerial, id);
	if (static_cast<size_t>(id) < shotVelocities.size()) shotVelocities[id].step = -1;
}

void Publisher::FeatureCreated(const CFeature& feature) {
	Next(featureSerial, feature.id);
	AddFeature(feature);
}

void Publisher::NoteDeath(int unit, int step) {
	if (unit < 0 || unit >= placed.Capacity()) return;
	auto& stamp = deathStamps[unit];
	if (stamp.last == step) stamp.ambiguousThrough = step;
	stamp.last = step;
}

void Publisher::Placed(int unit, int deathStep, int feature) {
	if (unit < 0 || unit >= placed.Capacity() || deathStep < 0 || !sampled.Has(feature)) return;
	// Latch the generation at placement, even if this slot is reused before the next publication.
	placements.push_back({unit, {deathStep, feature, SerialOf(featureSerial, feature)}});
}

void Publisher::FeatureDestroyed(int id) {
	if (sampled.Has(id)) featureGone.push_back(id);
	sampled.Remove(id);
}

void Publisher::AddFeature(const CFeature& feature) {
	const int def = feature.def->id;
	if (def >= 0 && def < static_cast<int>(featureKind.size()) && featureKind[def] != 0) sampled.Add(feature.id);
}

void Publisher::Step(int step, const CoreFx::WorldQuery& world) {
	SCOPED_TIMER("KT1::FxEvents::Publish");
	if (!swept) {   // the map's features were made before the event client
		swept = true;
		for (const int id : featureHandler.GetActiveFeatureIDs())
			if (const CFeature* f = featureHandler.GetFeature(id)) { AddFeature(*f); SupComFeaturePre::Wake(id); }   // put once (carry mode)
	}
	const int late = configHandler->GetInt("KT1FxLate");
	if (late == 0) Settle();     // rows of the steps before the switch was turned off
	lateStep = late != 0;
	{ SCOPED_TIMER("KT1::FxEvents::Units"); if (lateStep) UnitsLate(step); else Units(step); }
	{ SCOPED_TIMER("KT1::FxEvents::Shots"); if (lateStep) ShotsLate(step, world); else Shots(step, world); }
	if (late == 2) CheckLate(step, world);
	lateStep = false;
	{ SCOPED_TIMER("KT1::FxEvents::Features"); Features(step); }
}

CoreFx::UnitFxSample Publisher::SampleOf(const CUnit& u, const CoreFx::UnitNeed& need, bool askSonar) const {
	CoreFx::UnitFxSample s;
	s.pos = ToVec(u.pos);
	s.vel = ToVec(u.speed);
	s.front = ToVec(u.frontdir);
	s.health = u.health;
	s.maxHealth = u.maxHealth;
	s.build = u.buildProgress;
	s.radius = u.radius;
	s.height = u.height;
	if (u.activated) s.flags |= CoreFx::UnitFlag::Active;
	if ((need.mayCloak || u.isCloaked) && IntelCoverageApi::Cloaked(u.id, u.isCloaked || ParamIs(u.modParams, CLOAK_PARAM, 1.0f)))
		s.flags |= CoreFx::UnitFlag::Cloaked;
	if (u.beingBuilt) s.flags |= CoreFx::UnitFlag::BeingBuilt;
	if (u.isDead) s.flags |= CoreFx::UnitFlag::Dead;
	if (u.GetTransporter() != nullptr) s.flags |= CoreFx::UnitFlag::Carried;
	if (askSonar && IntelCoverageApi::SonarWorks(u.id)) s.flags |= CoreFx::UnitFlag::SonarWorks;       // 12-053
	if (IntelCoverageApi::InCloakField(u.id)) s.flags |= CoreFx::UnitFlag::InCloakField;   // 12-006
	if (float fuel = 0.0f; u.unitDef->canfly && FuelApi::Get(u.id, fuel) && fuel <= 0.0f) s.flags |= CoreFx::UnitFlag::NoFuel;   // empty tank: no contrail
	if (need.submarine) {
		const auto* mover = dynamic_cast<const CSupComGroundMoveType*>(u.moveType);
		if (mover != nullptr && mover->IsSubmarine() && !mover->IsSubmergedOrdered() && mover->IsDiving()) s.flags |= CoreFx::UnitFlag::Surfacing;
	}
	s.facing = static_cast<uint8_t>(static_cast<int>(u.buildFacing));
	return s;
}

CoreFx::UnitNeed Publisher::NeedOf(const CUnit& u) const {
	const size_t def = static_cast<size_t>(u.unitDef->id);
	return def < needs.size() ? needs[def] : CoreFx::UnitNeed{};
}

// The samples only read what the step left; nothing in the serial pass below changes a unit, so they may all be read before it.
// KT1 hot
void Publisher::ReadUnits() {
	const auto& list = unitHandler.GetActiveUnits();
	unitAhead.resize(list.size());
	for_mt_chunk(0, static_cast<int>(list.size()), [&](const int i) { unitAhead[i] = SampleOf(*list[i], NeedOf(*list[i])); }, Core::Move::LISTEN_CHUNK);
}

// what other rules say of the unit; reads their tables, so after the parallel pass
void Publisher::AddRuleFlags(const CUnit& u, const CoreFx::UnitNeed& need, CoreFx::UnitFxSample& sample) const {
	if (need.field != CoreFx::AmbientKind::None) {
		// Read the owner's stamped reach after the parallel pass. Never advance a recharge timer here.
		Core::IntelCoverage::RingRadii reach;
		const bool ready = IntelCoverageApi::ReadRadii(u.id, u.allyteam, reach);
		if (CoreFx::FieldOff(need.field, ready || IntelCoverageApi::Active(), reach)) sample.flags |= CoreFx::UnitFlag::FieldOff;
	}
	if (need.builder && !u.beingBuilt) {
		// PARITY: the stealth upgrade of a commander or deputy has a look of its own while it works. The cloak upgrade takes its place.
		using Core::Toggles::Cap;
		if (!Toggles::Test(u.id, Cap::Stealth) && Toggles::Working(u.id, Cap::Stealth) && !Toggles::Allowed(u.id, Cap::Cloak)
			&& IntelFactsApi::KindWorks(u.id, Core::Intel::Kind::Stealth)) sample.flags |= CoreFx::UnitFlag::SelfStealth;
	}
	if (need.extractor) {
		// Read the saved switch, not the button (locked during upgrade) or the income rate.
		const auto cap = Core::Toggles::Cap::Production;
		if (Toggles::Test(u.id, cap) && !Toggles::Working(u.id, cap)) sample.flags |= CoreFx::UnitFlag::ExtractorOff;
	}
}

// KT1 hot
void Publisher::Units(int step) {
	units.Begin(step);
	builds.Begin(step);
	boarding.Begin(step);
	tracks.Begin(step);
	muzzles.Begin(step);
	contrails.Begin(step);
	const auto& list = unitHandler.GetActiveUnits();
	const bool ahead = Core::Move::ListensAhead(Core::Move::LISTEN_FX, list.size());
	if (ahead) ReadUnits();
	for (size_t i = 0; i < list.size(); ++i) {
		const CUnit* u = list[i];
		if (Fakes::Is(u)) continue;
		const CoreFx::UnitNeed need = NeedOf(*u);
		if (ahead && Core::Move::ListenChecks() && !(unitAhead[i] == SampleOf(*u, need))) LOG_L(L_ERROR, "[KT1Crowd] MISMATCH fxunit f=%d unit=%d", step, u->id);
		auto sample = ahead ? unitAhead[i] : SampleOf(*u, need);
		AddRuleFlags(*u, need, sample);
		units.Put(u->id, SerialOf(unitSerial, u->id), sample);
		if (need.builder) Build(*u, need, step);
		if ((sample.flags & CoreFx::UnitFlag::Carried) != 0) Boarding(*u);
		if (need.legs > 0) Track(*u);
		if (need.charged) Muzzle(*u);
		if (need.contrail) Contrail(*u);
	}
	units.Commit();
	builds.Commit();
	boarding.Commit();
	tracks.Commit();
	muzzles.Commit();
	contrails.Commit();
}

// KT1 hot
void Publisher::CaptureShotVelocities(int step) {
	if (shotVelocities.empty()) return;
	const auto& projectiles = projectileHandler.GetActiveProjectiles(true);
	for (size_t i = 0; i < projectiles.size(); ++i) {
		const CProjectile* p = projectiles[i];
		if (p->weapon && static_cast<size_t>(p->id) < shotVelocities.size())
			shotVelocities[p->id] = {ToVec(p->speed), step};
	}
}

// KT1 hot
CoreFx::ShotSample Publisher::ShotOf(const CProjectile& p, int step, const CoreFx::WorldQuery& world) const {
	CoreFx::ShotSample s;
	s.pos = ToVec(p.pos);
	s.vel = ToVec(p.speed);
	s.preFramePos = ToVec(p.preFrameTra.t);
	if (p.weapon) {
		s.launchPos = ToVec(static_cast<const CWeaponProjectile&>(p).GetStartPos());
		s.preFrameVelocity = s.vel;
		if (static_cast<size_t>(p.id) < shotVelocities.size()) {
			const ShotVelocity& before = shotVelocities[p.id];
			if (before.step == step) s.preFrameVelocity = before.velocity;
		}
		const WeaponDef* wd = static_cast<const CWeaponProjectile&>(p).GetWeaponDef();
		s.weaponDef = (wd != nullptr) ? wd->id : -1;
	}
	const int owner = static_cast<int>(p.GetOwnerID());
	if (owner >= 0 && owner < static_cast<int>(unitHandler.MaxUnits())) s.owner = owner;
	// The owner can disappear, change teams or have its id reused while the effect is alive.
	s.ownerAllyTeam = p.GetAllyteamID();
	s.seen = world.seen(world.ctx, p.hitscan ? ToVec(p.pos + p.speed) : s.pos);
	s.piece = p.piece;
	return s;
}

// KT1 hot
void Publisher::Shots(int step, const CoreFx::WorldQuery& world) {
	shots.Begin(step);
	const auto& list = projectileHandler.GetActiveProjectiles(true);
	const bool ahead = Core::Move::ListensAhead(Core::Move::LISTEN_FX, list.size());
	if (ahead) {   // who sees each shot is most of this
		shotAhead.resize(list.size());
		for_mt_chunk(0, static_cast<int>(list.size()), [&](const int i) {
			if (const CProjectile* p = list[i]; p->weapon || p->piece) shotAhead[i] = ShotOf(*p, step, world);
		}, Core::Move::LISTEN_CHUNK);
	}
	for (size_t i = 0; i < list.size(); ++i) {
		const CProjectile* p = list[i];
		if (!p->weapon && !p->piece) continue;
		if (ahead && Core::Move::ListenChecks() && !(shotAhead[i] == ShotOf(*p, step, world))) LOG_L(L_ERROR, "[KT1Crowd] MISMATCH fxshot f=%d shot=%d", step, p->id);
		shots.Put(p->id, SerialOf(shotSerial, p->id), ahead ? shotAhead[i] : ShotOf(*p, step, world));
	}
	shots.Commit();
}

// KT1 hot
void Publisher::Features(int step) {
	// RND-003-A (2026-12-05): the snapshot carries values over (Snapshot.h carry mode); a feature is put only while it is
	// awake (SupComFeatureStatic.h: new, or changed within its last QUIET checks), and a gone one is removed. 9,000 idle
	// props cost 0.88 ms a frame when every feature was sampled every step.
	features.Begin(step);
	for (const int id : featureGone) features.Remove(id);
	featureGone.clear();
	for (const int id : SupComFeaturePre::Hot()) {
		if (!sampled.Has(id)) continue;
		const CFeature* f = featureHandler.GetFeature(id);
		if (f == nullptr) continue;
		CoreFx::FeatureFxSample s;
		s.pos = ToVec(f->pos);
		s.defId = f->def->id;
		const CMatrix44f& m = f->GetTransformMatrixRef(true);
		const std::array<float, 9> basis = {m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]};
		FeatureRot& rot = rotations[id];
		if (basis != rot.basis) {   // GetFeatureRotation, only for a feature that turned
			const float3 angles = m.GetEulerAnglesLftHand();
			rot = {basis, angles[CMatrix44f::ANGLE_P], angles[CMatrix44f::ANGLE_R]};
		}
		s.rotX = rot.x;
		s.rotZ = rot.z;
		const bool plant = featureKind[s.defId] > 1;
		s.canIgnite = (plant && ParamIs(f->modParams, IGNITE_PARAM, 0.0f)) ? 0 : 1;
		s.burning = plant && ParamIs(f->modParams, BURNING_PARAM, 1.0f);
		features.Put(id, featureSerial[id], s);
	}
	features.Commit();
	placed.Begin(step);
	for (const Placement& p : placements) {
		if (p.wreck.deathStep <= deathStamps[p.unit].ambiguousThrough) continue;
		placed.Put(p.unit, p.wreck.serial, p.wreck);
	}
	placed.Commit();
	placements.clear();
}

} // namespace KT1::Fx
