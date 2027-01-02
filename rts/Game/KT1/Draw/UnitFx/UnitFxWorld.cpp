/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: what the logic asks of the engine's draw side (its World callbacks and switches) and what arrives between
// two drawn frames: display events, footfalls, blasts, charge messages and damage ticks (LUA-FREE D03).

#include "Game/KT1/Draw/UnitFx/UnitFxSystem.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "Game/GameSetup.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Draw/Decals/DecalSystem.h"
#include "Game/KT1/Draw/FxCommon/CommanderFx.h"
#include "Game/KT1/Draw/FxCommon/FxView.h"
#include "Game/KT1/Draw/ViewSettings/ZoomGatesApi.h"
#include "Game/KT1/Host/DrawSight.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/LocalModel.hpp"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Sim/Units/UnitDef.h"        // KT1 lint: allow draw-sim-include damage bone definitions, read only
#include "Sim/Units/Unit.h"           // KT1 lint: allow draw-sim-include model piece positions, read only
#include "Sim/Units/UnitHandler.h"    // KT1 lint: allow draw-sim-include model piece positions, read only
#include "Sim/Weapons/Weapon.h"       // KT1 lint: allow draw-sim-include a weapon's own charge look, read only
#include "Sim/Weapons/WeaponDef.h"    // KT1 lint: allow draw-sim-include a weapon's own charge look, read only
#include "System/Config/ConfigHandler.h"

namespace KT1::UnitFx {
namespace {

using KT1::FxDraw::Switch;

// the tracks option as the gadget reads it: the mod option track_scale when it is a number, else the player's setting
float TrackScale() {
	const auto& options = CGameSetup::GetModOptions();
	const auto it = options.find("track_scale");
	if (it != options.end() && !it->second.empty()) {
		char* end = nullptr;
		const float v = std::strtof(it->second.c_str(), &end);
		if (end != nullptr && *end == '\0') return v;
	}
	return configHandler->IsSet("KardashevTrackScale") ? configHandler->GetFloatSafe("KardashevTrackScale", 1.0f) : 1.0f;
}

bool Admitted(void*, Core::Fx::Priority priority) { return KT1::FxDraw::View().Admit(priority); }
bool SeenPlace(void*, const Vec3& at) { return DrawSight::PosSeen(at.x, at.y, at.z); }

} // namespace

Frame System::MakeFrame(const DrawContext& ctx, int32_t step) const {
	KT1::FxDraw::FxTime t;
	t.step = step;
	t.frame = ctx.facts.Frame();
	t.now = t.simNow = static_cast<float>(step) * Core::Rate::StepSeconds();
	const KT1::FxDraw::FxView& view = KT1::FxDraw::View();
	return {config, roster, t, view.Scale(), view.FullView(), view.PlayerScale()};
}

Gates System::ReadGates() const {
	const KT1::FxDraw::FxView& view = KT1::FxDraw::View();
	Gates g;
	const auto set = [&g](Gate gate, const KT1::FxDraw::SwitchState& s) { g.why[static_cast<size_t>(gate)] = WhyNot(s); };
	set(Gate::Damage, view.State(Switch::Damage));
	KT1::FxDraw::SwitchState feet = view.State(Switch::Tracks);
	if (TrackScale() <= 0.0f) feet.on = false;
	set(Gate::Foot, feet);
	set(Gate::Abilities, view.State(Switch::Abilities));
	set(Gate::Ambient, view.State(Switch::Ambient));
	set(Gate::Decals, view.State(Switch::Decals));
	set(Gate::Trees, view.State(Switch::Blasts));     // burning plants come from blasts and follow their switch
	return g;
}

Env System::MakeEnv(const DrawContext& ctx) {
	Env e;
	e.book = &book;
	e.world.ctx = this;
	e.world.admit = &Admitted;
	e.world.unit = &System::UnitAt;
	e.world.muzzle = &System::MuzzleAt;
	e.world.charge = &System::ChargeAt;
	e.world.bone = &System::BoneAt;
	e.world.exhaust = &System::ExhaustAt;
	e.world.nozzles = &System::NozzlesAt;
	e.world.seen = &SeenPlace;
	e.world.ground = &System::GroundOf;
	e.world.plant = &System::PlantAt;
	e.world.biomeAt = [](void* self, const Vec3& at) { return static_cast<System*>(self)->BiomeAt(at); };
	e.gates = ReadGates();
	e.counters = &counters;
	const auto& facts = ctx.facts.Camera();
	const float3 camera = facts.pos;
	e.camera = {camera.x, camera.y, camera.z};
	if (facts.tanHalfHFov > 0.0f) {
		const float eye[3] = {camera.x, camera.y, camera.z}, dir[3] = {facts.forward.x, facts.forward.y, facts.forward.z};
		e.viewWidth = Core::MeshDissolve::WidthRowOf(eye, dir, facts.tanHalfHFov);
		e.viewWidthKnown = true;
	}
	e.allyTeam = KT1::FxDraw::View().LocalAllyTeam();
	e.biome = biome;
	e.scars = scars;
	e.criteriaDeaths = criteriaDeaths;
	e.fullOpen = ZoomGates::GateOpen(zoomFull);
	e.anyOpen = ZoomGates::GateOpen(zoomAny);
	return e;
}

bool System::UnitAt(void* ctx, int32_t unit, UnitNow& out) {
	const System& s = *static_cast<const System*>(ctx);
	const DrawContext& draw = *s.drawing;
	UnitView u;
	if (!draw.view.Unit(unit, u) || u.hidden) return false;
	out.pos = {u.drawPos.x, u.drawPos.y, u.drawPos.z};
	const auto* defs = draw.view.Snapshots<Core::Fx::UnitDefFx>();
	const auto* def = defs != nullptr ? defs->Current(u.defId) : nullptr;
	if (def != nullptr) {
		out.faction = def->faction;
		out.size = UnitSize(s.config, *def);
		out.radius = def->radius;
		out.height = def->height;
	}
	out.dist = draw.facts.Camera().pos.distance(u.drawPos);
	out.icon = u.icon;
	out.visible = u.inLos;
	if (out.visible && u.allyTeam != KT1::FxDraw::View().LocalAllyTeam()) {
		const auto* samples = draw.view.Snapshots<Core::Fx::UnitFxSample>();
		const auto* sample = samples != nullptr ? samples->Current(unit) : nullptr;
		if (sample != nullptr && (sample->flags & Core::Fx::UnitFlag::Cloaked) != 0) out.visible = false;
	}
	out.commander = out.visible && def != nullptr ? KT1::FxDraw::CommanderFaction(*def) : out.faction;
	return true;
}

bool System::MuzzleAt(void* ctx, int32_t unit, int32_t weapon, Vec3& out) {
	const DrawContext& draw = *static_cast<const System*>(ctx)->drawing;
	const auto* samples = draw.view.Snapshots<Core::Fx::MuzzleSample>();
	const Core::Fx::MuzzleSample* m = samples != nullptr ? samples->Current(unit) : nullptr;
	for (int i = 0; m != nullptr && i < m->count && i < Core::Fx::CHARGE_WEAPONS; i++) {
		if (m->weapon[i] != weapon) continue;
		out = m->muzzle[i];
		return true;
	}
	return false;
}

// the weapon's customParams fx_charge "size,red,green,blue" (elmos at full charge; colours 0 to 1); without it no glow gathers
bool System::ChargeAt(void* ctx, int32_t unit, int32_t weapon, ChargeLook& out) {
	const DrawContext& draw = *static_cast<const System*>(ctx)->drawing;
	UnitView seen;
	const CUnit* u = draw.view.Unit(unit, seen) ? unitHandler.GetUnit(unit) : nullptr;
	if (u == nullptr || weapon < 1 || static_cast<size_t>(weapon) > u->weapons.size()) return false;   // numbered from 1
	const auto& params = u->weapons[weapon - 1]->weaponDef->customParams;
	const auto it = params.find("fx_charge");
	if (it == params.end()) return false;
	constexpr int FIELDS = 4;   // DESIGN: the size and three colours
	return std::sscanf(it->second.c_str(), "%f,%f,%f,%f", &out.size, &out.colour.r, &out.colour.g, &out.colour.b) == FIELDS;
}

namespace {
// customParams fx_damage_bones "piece,x,y,z;piece,x,y,z": the blueprint's damage-effect bones with their offsets (elmos, model space)
struct ListedBone { std::string piece; float3 offset; };
std::vector<ListedBone> ListedBones(const std::string& text) {
	std::vector<ListedBone> out;
	size_t from = 0;
	while (from < text.size()) {
		size_t to = text.find(';', from);
		if (to == std::string::npos) to = text.size();
		const std::string item = text.substr(from, to - from);
		from = to + 1;
		const size_t comma = item.find(',');
		if (comma == std::string::npos) continue;
		ListedBone b;
		b.piece = item.substr(0, comma);
		if (std::sscanf(item.c_str() + comma + 1, "%f,%f,%f", &b.offset.x, &b.offset.y, &b.offset.z) != 3) b.offset = {};
		out.push_back(b);
	}
	return out;
}
} // namespace

// the exhaust bones the def lists (customParams fx_exhaust_bones "piece,x,y,z;..."; fx_exhaust_idle / fx_exhaust_cruise "0" turn a beam
// off, both default on): the count, and with a valid index the bone's place now and its flags
int32_t System::ExhaustAt(void* ctx, int32_t unit, int32_t index, Vec3& out, int32_t& flags) {
	const DrawContext& draw = *static_cast<const System*>(ctx)->drawing;
	UnitView seen;
	const CUnit* u = draw.view.Unit(unit, seen) ? unitHandler.GetUnit(unit) : nullptr;
	if (u == nullptr) return 0;
	const auto& params = u->unitDef->customParams;
	const auto it = params.find("fx_exhaust_bones");
	if (it == params.end()) return 0;
	// M032 pilot. These sockets carry a movement effect. Preserve the no-beam flags in the game data.
	const bool banks = u->unitDef->name == "t4_air_mega_z" && it->second == "base,0,0,0";
	const std::vector<ListedBone> listed = banks
		? ListedBones("socket_exhaust_l,0,0,0;socket_exhaust_r,0,0,0")
		: ListedBones(it->second);
	if (index < 0 || static_cast<size_t>(index) >= listed.size()) return static_cast<int32_t>(listed.size());
	const auto off = [&](const char* key) { const auto f = params.find(key); return f != params.end() && f->second == "0"; };
	flags = (off("fx_exhaust_idle") ? 0 : EXHAUST_IDLE) | (off("fx_exhaust_cruise") ? 0 : EXHAUST_CRUISE);
	if (banks && flags == 0) flags = FLIGHT_BANK;
	const ListedBone& b = listed[static_cast<size_t>(index)];
	for (const LocalModelPiece& p : u->localModel.pieces) {
		if (p.original->name != b.piece) continue;
		const float3 world = u->GetObjectSpacePos(p.GetAbsolutePos() + b.offset) + (seen.drawPos - u->pos);
		out = {world.x, world.y, world.z};
		return static_cast<int32_t>(listed.size());
	}
	return 0;
}

// M031: the innermost pair of exhaust sockets the model has, or its single one
int32_t System::NozzlesAt(void* ctx, int32_t unit, Vec3 (&out)[2]) {
	const DrawContext& draw = *static_cast<const System*>(ctx)->drawing;
	UnitView seen;
	const CUnit* u = draw.view.Unit(unit, seen) ? unitHandler.GetUnit(unit) : nullptr;
	if (u == nullptr) return 0;
	constexpr const char* NAMES[][2] = {{"socket_exhaust_l", "socket_exhaust_r"},
		{"socket_exhaust_lower_l", "socket_exhaust_lower_r"}, {"socket_exhaust", nullptr}};
	for (const auto& pair : NAMES) {
		int32_t n = 0;
		for (const char* name : pair) {
			if (name == nullptr) continue;
			for (const LocalModelPiece& p : u->localModel.pieces) {
				if (p.original->name != name) continue;
				const float3 world = u->GetObjectSpacePos(p.GetAbsolutePos()) + (seen.drawPos - u->pos);
				out[n++] = {world.x, world.y, world.z};
				break;
			}
		}
		if (n > 0) return n;
	}
	return 0;
}

// where one of the unit's model pieces is drawn now: `pick` >= 0 chooses at random among the def's listed damage bones (with their
// offsets) when it lists any, else a piece with a mesh; below 0 the highest one
bool System::BoneAt(void* ctx, int32_t unit, int32_t pick, Vec3& out) {
	const DrawContext& draw = *static_cast<const System*>(ctx)->drawing;
	UnitView seen;
	const CUnit* u = draw.view.Unit(unit, seen) ? unitHandler.GetUnit(unit) : nullptr;
	if (u == nullptr) return false;
	const auto& pieces = u->localModel.pieces;
	if (pick >= 0) {
		const auto it = u->unitDef->customParams.find("fx_damage_bones");
		const std::vector<ListedBone> listed = it != u->unitDef->customParams.end() ? ListedBones(it->second) : std::vector<ListedBone>();
		if (!listed.empty()) {
			const ListedBone& b = listed[static_cast<size_t>(pick) % listed.size()];
			for (const LocalModelPiece& p : pieces) {
				if (p.original->name != b.piece) continue;
				const float3 world = u->GetObjectSpacePos(p.GetAbsolutePos() + b.offset) + (seen.drawPos - u->pos);
				out = {world.x, world.y, world.z};
				return true;
			}
		}
	}
	int32_t meshes = 0;
	for (const LocalModelPiece& p : pieces)
		meshes += p.original->HasGeometryData() ? 1 : 0;
	if (meshes == 0) return false;
	// DESIGN: a stride that spreads neighbouring picks over the model
	int32_t skip = pick < 0 ? -1 : static_cast<int32_t>(static_cast<uint32_t>(pick) % static_cast<uint32_t>(meshes));
	float3 best;
	bool found = false;
	for (const LocalModelPiece& p : pieces) {
		if (!p.original->HasGeometryData()) continue;
		const float3 at = p.GetAbsolutePos();
		if (pick < 0) {
			if (!found || at.y > best.y) best = at;
			found = true;
		} else if (skip-- == 0) {
			best = at;
			found = true;
			break;
		}
	}
	if (!found) return false;
	const float3 world = u->GetObjectSpacePos(best) + (seen.drawPos - u->pos);
	out = {world.x, world.y, world.z};
	return true;
}

float System::GroundOf(void* ctx, float x, float z) {
	return static_cast<const System*>(ctx)->drawing->view.GroundHeight(x, z);
}

bool System::PlantAt(void* ctx, int32_t feature, PlantNow& out) {
	const DrawContext& draw = *static_cast<const System*>(ctx)->drawing;
	const auto* features = draw.view.Snapshots<Core::Fx::FeatureFxSample>();
	const Core::Fx::FeatureFxSample* sample = features != nullptr ? features->Current(feature) : nullptr;
	if (sample == nullptr) return false;
	out.pos = sample->pos;
	out.rotX = sample->rotX;
	out.rotZ = sample->rotZ;
	const auto* defs = draw.view.Snapshots<Core::Fx::FeatureDefFx>();
	if (const Core::Fx::FeatureDefFx* def = defs != nullptr ? defs->Current(sample->defId) : nullptr) out.radius = def->radius;
	out.dist = draw.facts.Camera().pos.distance(float3(sample->pos.x, sample->pos.y, sample->pos.z));
	return true;
}

// what arrived since the last drawn frame counts as of the newest step
void System::HandleAsks(const DrawContext& ctx, int32_t step) {
	if (asks.empty()) return;
	std::vector<Ask> now;
	now.swap(asks);
	const Frame f = MakeFrame(ctx, step);
	Env e = MakeEnv(ctx);
	for (const Ask& ask : now) {
		e.criteriaDeaths = criteriaDeaths;
		Handle(ask, f, e);
	}
}

void System::Handle(const Ask& ask, const Frame& f, Env& e) {
	if (const auto* m = std::get_if<Core::Fx::Teleport>(&ask)) {
		HandleTeleport(*m, f, e);
	} else if (const auto* pad = std::get_if<Core::Fx::TeleportPad>(&ask)) {
		OnTeleportPad(pads, config.pad, *pad, clock.now);
	} else if (const auto* sac = std::get_if<Core::Fx::Sacrifice>(&ask)) {
		UnitNow site;     // the site has to stand still
		if (UnitAt(this, sac->site, site))
			OnSacrifice(state, f, e, *sac, f.fullView || (site.visible && SeenPlace(nullptr, sac->pos) && SeenPlace(nullptr, sac->sitePos)));
	} else if (const auto* remnant = std::get_if<Core::Fx::Remnant>(&ask)) {
		OnRemnant(state, f, e, *remnant);
	} else if (const auto* crash = std::get_if<Core::Fx::Crash>(&ask)) {
		OnCrash(state, f, e, *crash);
	} else if (const auto* death = std::get_if<Core::Fx::Death>(&ask)) {
		UnitFx::UnitGone(state, death->unit);   // not Rule::UnitGone, the struct
		std::erase_if(walkers.list, [death](const Walker& w) { return w.unit == death->unit; });
	} else if (const auto* charge = std::get_if<Core::TimedRules::ChargeProgress>(&ask)) {
		UnitNow u;
		Vec3 muzzle;
		if (!MuzzleAt(this, charge->unit, charge->weapon, muzzle) && UnitAt(this, charge->unit, u)) muzzle = u.pos;
		OnCharge(state, f, *charge, muzzle);
	} else if (const auto* fired = std::get_if<Core::TimedRules::ChargeFired>(&ask)) {
		OnChargeFired(state, f, e, *fired);
	} else if (const auto* tick = std::get_if<Core::Damage::DotTick>(&ask)) {
		OnDotTick(state, f, e, *tick, {tick->pos[0], tick->pos[1], tick->pos[2]});   // DESIGN: x, y, z
	} else if (const auto* foot = std::get_if<FootAsk>(&ask)) {
		HandleFoot(*foot, f, e);
	} else if (const auto* blast = std::get_if<BlastAsk>(&ask)) {
		HandleBlast(*blast, f, e);
	}
}

void System::HandleTeleport(const Core::Fx::Teleport& m, const Frame& f, const Env& e) {
	UnitNow u;
	const bool allied = m.allyTeam == e.allyTeam;
	const bool depart = allied || Core::Fx::Sees(m.seenFrom, e.allyTeam, f.fullView);
	// Start and Cancel need no unit. An arrival from fog uses the ordinary fallback.
	if (m.kind == Core::Fx::TeleportKind::Jump && depart) UnitAt(this, m.unit, u);
	OnTeleport(state, f, e, m, u.TeleportFaction(), allied);
}

void System::DrawnPads(const DrawContext& ctx) {
	const auto& cam = ctx.facts.Camera().pos;
	PadView v;
	v.now = clock.now;
	v.eye = {cam.x, cam.y, cam.z};
	v.nearDist = ZoomGates::GateOpen(zoomFull) ? config.near_dist : 0.0f;
	v.midDist = config.mid_dist;
	v.detail = ZoomGates::GateOpen(zoomAny) ? PadDetail(KT1::FxDraw::View().State(Switch::Abilities), KT1::FxDraw::View().Scale()) : 0.0f;
	const auto who = ctx.view.Viewer();
	v.allyTeam = who.allyTeam;
	v.fullView = who.fullView;
	v.seen = &SeenPlace;
	StepPads(pads, config.pad, v, padEnds, padSounds);
}

std::string_view System::BiomeAt(const Vec3& at) const {
	const auto name = FxDecals::Engine::TerrainName(at.x, at.z);
	if (const auto it = terrainBiomes.find(name); it != terrainBiomes.end()) return it->second;
	// Painted zones may directly name the family (for example Molten Basin's Lava).
	const auto family = Core::TerrainTypes::EffectBiome(name);
	return family.empty() ? std::string_view(biome) : family;
}

void System::HandleFoot(const FootAsk& m, const Frame& f, const Env& e) {
	UnitNow walker;
	if (!UnitAt(this, m.unit, walker) || (!f.fullView && !walker.visible)) return;
	Env local = e;
	local.biome = BiomeAt(m.at);
	Footfall(state, f, local, walkers, m.unit, m.at, GroundOf(this, m.at.x, m.at.z), m.size, m.legs, m.step);
}

void System::HandleBlast(const BlastAsk& m, const Frame& f, Env& e) {
	criteriaDeaths = e.criteriaDeaths = m.criteria;
	const DrawContext& draw = *drawing;
	BlastIn in;
	in.cls = m.cls;
	in.pos = m.at;
	in.groundY = draw.view.GroundHeight(m.at.x, m.at.z);
	const auto* weapons = draw.view.Snapshots<Core::Fx::WeaponFx>();
	in.weapon = (weapons != nullptr && m.weaponDef >= 0) ? weapons->Current(m.weaponDef) : nullptr;
	std::vector<BurnCandidate> plants;     // the plants within the blast's reach that can still catch fire
	const float reach = IgniteReach(config, m.cls);
	const auto* features = draw.view.Snapshots<Core::Fx::FeatureFxSample>();
	const auto* defs = draw.view.Snapshots<Core::Fx::FeatureDefFx>();
	if (reach > 0.0f && features != nullptr && defs != nullptr) {
		for (const int id : features->Ids()) {
			const Core::Fx::FeatureFxSample* s = features->Current(id);
			if (s == nullptr || s->canIgnite == 0) continue;
			const float dx = s->pos.x - m.at.x, dz = s->pos.z - m.at.z;
			if (dx * dx + dz * dz > reach * reach) continue;
			const Core::Fx::FeatureDefFx* def = defs->Current(s->defId);
			const auto* serial = features->CurrentSerial(id);
			if (serial != nullptr && def != nullptr && def->treePoints > 0)
				plants.push_back({id, def->treePoints, s->pos, def->height, *serial});
		}
	}
	DecalOut out;
	Env local = e;
	local.biome = BiomeAt(m.at);
	OnBlast(state, f, local, in, plants, out);
	Apply(out);
}

} // namespace KT1::UnitFx
