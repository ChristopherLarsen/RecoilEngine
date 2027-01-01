/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: ShotFollower (version 2). Shots in flight: ribbons, puffs along the path, bodies, energy families,
// pooled muzzle and impact layers, and the stains a hit leaves (LUA-FREE D05).
//
// Replaces:   LuaRules/Gadgets/gfx_shots.lua with LuaRules/cfx_ribbons_gl4.lua, fx_prim.lua, fx_projsnap.lua and
//             LuaUI/fx/shots.lua
// Switch:     mod option kt1_shotfollower (empty: the family's, kt1_fam_effects), default off. Unsynced: draw only.
// Config:     the baked table gamedata/fx_shotfollower of the match's set, else data/kt1/shotfollower.json (ShotTrack.h FollowerConfig) and data/kt1/fxroster.json. A weapon's recipe is
//             the row named <fx_class>.<faction>.<tier>[.<variant>]; a weapon without such a row is not followed.
// Reads:      DrawView, FrameFacts, the EFFECTS family's snapshots (Core/FxEvents/FxSamples.h: the fxevents system must
//             be on) and its ShotEnd events. No Sim/ include.
// Draws:      Genesis: the newest sim step not yet followed; World: the pools
// Lua:        Spring.KT1.ShotFollower (ShotFollowerApi.h)
// Timer:      KT1::ShotFollower
// Doc:        game-build docs/engine/rules/shotfollower.md

#include "Game/KT1/Draw/ShotFollower/ShotPieces.h"
#include "Game/KT1/Draw/ShotFollower/ShotSystem.h"
#include "Game/KT1/Draw/ShotFollower/ShotMesh.h"
#include "Game/KT1/Draw/FxCommon/FxLog.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <string>

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/Camera/CameraController.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/ShotFollower/ShotMesh.h"
#include "Game/KT1/Core/ViewSettings/EffectDepth.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Draw/Common/DisplayListen.h"
#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/Decals/DecalRequest.h"
#include "Game/KT1/Draw/Decals/DecalsApi.h"
#include "Game/KT1/Draw/FxCommon/FxView.h"
#include "Game/KT1/Draw/ViewSettings/ZoomGatesApi.h"
#include "Game/KT1/Host/FarShots.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Rendering/GlobalRendering.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"

namespace KT1 {
namespace ShotFollower {
namespace {

constexpr const char* NAME = "ShotFollower";
constexpr int VERSION = 2;               // DESIGN: ShotFollower registry version
constexpr int DRAW_ORDER = 6700;          // DESIGN: the system's run order is also its place among the draw systems
constexpr size_t ENDS_MAX = 8192;         // DESIGN: shot ends kept while no frame is drawn; later ones are dropped
constexpr float SAMPLES_DUE_S = 5.0f;     // DESIGN: no shot samples this long into a game is reported once
constexpr float STAIN_TURN_X = 0.37f;     // DESIGN (gfx_shots.lua Stain): a stain's rotation by its place
constexpr float STAIN_TURN_Z = 0.11f;     // DESIGN (gfx_shots.lua Stain)
constexpr float FULL_TURN = 6.283f;       // DESIGN (gfx_shots.lua Stain)
// DESIGN (gfx_shots.lua Stain): the selected craters.
constexpr std::string_view STAIN_TEXTURES[] = {"mainscar_1", "mainscar_2", "mainscar_3", "mainscar_4"};

constexpr const char* TABLE = "gamedata/fx_shotfollower";   // the match's set (recipes); else the config file

// a mod option's number; false: unset or not a number
bool ModNumber(const char* key, float& value) {
	const auto& options = CGameSetup::GetModOptions();
	const auto at = options.find(key);
	if (at == options.end() || at->second.empty()) return false;
	char* end = nullptr;
	value = std::strtof(at->second.c_str(), &end);
	return end != at->second.c_str();
}

} // namespace

System::System() : Rule({NAME, VERSION, false, "LuaRules/Gadgets/gfx_shots.lua", false, false}) {}

Data::Report System::ReadConfig(std::string_view text, Data::Strictness strictness) {
	return ReadFollowerConfig(text, strictness, config);
}

void System::Start() {
	const auto& options = CGameSetup::GetModOptions();
	const auto scene = options.find("shots_case");
	const auto capture = options.find("kt1_capture");
	primProofOnly = scene != options.end() && scene->second == "prim_hold"
		&& capture != options.end() && capture->second == "1";
	roster = Data::Load<KT1::FxDraw::RosterConfig>("fxroster");
	std::string table;
	if (HudData::TableText(TABLE, table)) Data::Log(Key(), ReadFollowerConfig(table, Data::GameStrictness(), config));
	KT1::FxDraw::View().Init({});
	ends.reserve(ENDS_MAX);
	DrawPhases::Add(this);
	DisplaySink::Listen<Core::Fx::ShotEnd>([this](const Core::Fx::ShotEnd& m) {
		if (ends.size() < ENDS_MAX) ends.push_back(m);
	});
	DisplaySink::Listen<Core::Fx::RemnantBeam>([this](const Core::Fx::RemnantBeam& m) {
		if (strikes.size() < ENDS_MAX) strikes.push_back(m);
	});
}

// The next Genesis binds the new rows. Keep the hosted route and any world pass already drawn this frame.
void System::ConfigReloaded() {
	Mesh::Clear();
	if (planReady) DropStains();
	KillRenderers();
	planReady = planFailed = prepared = drawFailed = logOnly = false;
	hasStainRecipes = stainsReady = false;
	lastStainStep = -1;
	ownership.plannedStep = -1;
	ownership.settledFrame = 0;
	followedWeapons = 0;
	for (auto& row : commanderKeys) row.fill(Core::Fx::NO_KEY);
	ends.clear();
	strikes.clear();
	clock = {};
	view = nullptr;
}

const char* System::Name() const { return NAME; }
unsigned System::Phases() const { return PhaseBit(DrawPhase::Genesis) | PhaseBit(DrawPhase::World); }
int System::Order() const { return DRAW_ORDER; }

bool System::Ready() const {
	return ownership.Ready(globalRendering->drawFrame, Enabled() && SwitchMode() == Mode::On,
		Fx::Active(), prepared, followedWeapons);
}

bool System::Settled() const { return ownership.Settled(globalRendering->drawFrame); }

bool System::DidDraw() const { return ownership.DidDraw(globalRendering->drawFrame); }

const ShotRecipe* System::RecipeForWeapon(int weaponDefId) const {
	if (!Ready() || weaponDefId < 0 || static_cast<size_t>(weaponDefId) >= weaponPointers.size()) return nullptr;
	const Core::Fx::WeaponFx* def = weaponPointers[weaponDefId];
	return def != nullptr ? &config.recipes[def->look] : nullptr;
}

RecipeCoverage System::Coverage(const ShotRecipe& recipe) const {
	return DescribeRecipeCoverage(state, recipe, stainsReady);
}

void System::Draw(const DrawContext& ctx) {
	if (ctx.phase == DrawPhase::Genesis) {
		Genesis(ctx);
		return;
	}
	ownership.worldFrame = ctx.facts.Frame();
	if (!hosted) DrawReady(ctx);
}

bool System::DrawReady(const DrawContext& ctx) {
	if (!Ready() || logOnly) return false;
	if (DidDraw()) return true;
	DrawAll(ctx);
	ownership.drawnFrame = ctx.facts.Frame();
	if (lastStainStep != ctx.facts.Step()) {
		lastStainStep = ctx.facts.Step();
		if (primProofOnly || !stainsReady) DiscardPendingStains(state);
		Stains(clock.simNow);
	}
	return true;
}

bool System::DrawHosted() {
	if (!ownership.InWorld(globalRendering->drawFrame)) return false;
	if (DidDraw()) return true;
	if (!hosted || view == nullptr) return false;
	return DrawReady(DrawContext{DrawPhase::World, *view, DrawPhases::Facts()});
}

void System::Kill() {
	ConfigReloaded();
	ownership = {};
	hosted = false;
}

System* System::Installed() { return static_cast<System*>(Registry::Get().Find(NAME)); }

System* System::Running() {
	System* s = Installed();
	return (s != nullptr && s->Enabled()) ? s : nullptr;
}

bool System::Reload(const char* why) {
	std::string text;
	const bool found = HudData::TableText(TABLE, text) || Data::ReadText(Key(), text);
	const Data::Report report = ReadFollowerConfig(found ? std::optional<std::string_view>(text) : std::nullopt,
		Data::GameStrictness(), config);
	Data::Log(Key(), report);
	if (!report.accepted) return false;
	ConfigReloaded();
	LOG("[KT1] ShotFollower: recipes read again (%s)", why != nullptr ? why : "");
	return true;
}

Plan::Setting System::Setting() const {
	float value = 0.0f;
	if (ModNumber("fx_shots", value)) return Plan::ParseSetting(true, value);
	const std::string& key = config.track.settings_shots;
	if (configHandler == nullptr || !configHandler->IsSet(key)) return Plan::DEFAULT_SETTING;
	const std::string text = configHandler->GetString(key);
	char* end = nullptr;
	value = std::strtof(text.c_str(), &end);
	return Plan::ParseSetting(end != text.c_str(), value);
}

float System::Scale() const {
	float value = 0.0f;
	return ModNumber("fx_scale", value) ? value : KT1::FxDraw::View().Scale();
}

bool System::Limiting() const { return KT1::FxDraw::View().State(KT1::FxDraw::Switch::Shots).limiting; }

Plan::Mode System::ModeNow() const {
	return Plan::MakeMode(config.plan, Setting(), Limiting(), Plan::CapsFor(config.plan, Scale()));
}

// the weapons with their recipe's key; the def tables are committed once, at the start
void System::ReadWeapons(const DrawContext& ctx) {
	const auto* defs = ctx.view.Snapshots<Core::Fx::WeaponFx>();
	std::vector<std::string> names;
	anyUnseen = false;
	for (const ShotRecipe& r : config.recipes) {
		names.push_back(r.name);
		anyUnseen |= r.EmitsUnseen();
	}
	KT1::FxDraw::KeyTable keys;
	KT1::FxDraw::BuildKeys(keys, names);
	weapons.assign(static_cast<size_t>(defs->Capacity()), {});
	weaponPointers.assign(weapons.size(), nullptr);
	pieceKeys.assign(weapons.size(), Core::Fx::NO_KEY);
	followedWeapons = 0;
	Mesh::Clear();
	KT1::Shots::pieceMarks.Clear();
	for (const int id : defs->Ids()) {
		const Core::Fx::WeaponFx* def = defs->Current(id);
		if (def == nullptr || def->fxClass[0] == 0) continue;
		weapons[id] = *def;
		weapons[id].look = WeaponRecipeKey(keys, *def);
		if (weapons[id].look == Core::Fx::NO_KEY) continue;
		weaponPointers[id] = &weapons[id];
		if (const MeshPart& mesh = config.recipes[weapons[id].look].mesh; !mesh.model.empty())
			Mesh::Bind(id, mesh.model, mesh.scale, mesh.cutoff, mesh.min_px, mesh.max_grow);   // main thread, before any shot of it draws
		if (const int kind = CommanderKind(*def); kind >= 0) {
			auto copy = *def;
			for (size_t i = 0; i < commanderKeys[kind].size(); ++i) {
				copy.faction = static_cast<Core::Fx::Faction>(i);
				commanderKeys[kind][i] = WeaponRecipeKey(keys, copy);
			}
		}
		auto piece = *def;
		std::snprintf(piece.fxVariant, sizeof(piece.fxVariant), "frag");
		// the key falls back to the row without a variant: only a ".frag" row is a piece's own
		if (const auto key = WeaponRecipeKey(keys, piece); key < config.recipes.size() && config.recipes[key].name.ends_with(".frag"))
			pieceKeys[id] = key;
		++followedWeapons;
	}
	LOG("[KT1] ShotFollower: %d weapons followed, %d recipes", followedWeapons, static_cast<int>(config.recipes.size()));
}

bool System::PreparePlan(const DrawContext& ctx) {
	if (planReady) return true;
	if (planFailed || config.recipes.empty() || !Core::Rate::IsSet()) return false;
	const auto* defs = ctx.view.Snapshots<Core::Fx::WeaponFx>();
	const auto* samples = ctx.view.Snapshots<Core::Fx::ShotSample>();
	if (!Fx::Active() || defs == nullptr || samples == nullptr || !defs->Ready() || !samples->Ready()) {
		if (!warned && ctx.facts.Step() > Core::Rate::Every(SAMPLES_DUE_S)) {
			warned = true;
			LOG_L(L_WARNING, "[KT1] ShotFollower: no shot samples are published (the fxevents system): no shot is followed");
		}
		return false;
	}
	SetFarTrail(config, KT1::FarShots::SnowMap());
	ReadWeapons(ctx);
	if (followedWeapons == 0) {
		planFailed = true;    // weapon defs are fixed; a later config reload can bind a different set
		return false;
	}
	InitFollower(state, config, samples->Capacity());
	bool renderable = false;
	for (const Core::Fx::WeaponFx* def : weaponPointers) {
		if (def == nullptr) continue;
		const RecipeCoverage parts = DescribeRecipeCoverage(state, config.recipes[def->look], config.track.stains_max > 0);
		renderable |= parts.Any();
		hasStainRecipes |= parts.impact.stain;
	}
	if (!renderable) {
		planFailed = true;
		LOG_L(L_WARNING, "[KT1] ShotFollower: none of the mapped recipes has supported parts");
		return false;
	}
	shots.clear();
	shots.reserve(static_cast<size_t>(std::max(config.track.scan_max, 0)));
	planReady = true;
	return true;
}

bool System::PrepareDraw() {
	if (prepared) return true;
	if (drawFailed) return false;
	if (!MakeRenderers()) {
		KillRenderers();
		if (KT1::FxDraw::LogOn()) {     // headless: no textures, but the layers are still made and logged
			LOG("[FXLOG] sys=shot draw=off");
			logOnly = prepared = true;
			++mappingGeneration;
			return true;
		}
		drawFailed = true;
		LOG_L(L_WARNING, "[KT1] ShotFollower: shot effects off (a pool cannot be drawn)");
		return false;
	}
	prepared = true;
	++mappingGeneration;
	return true;
}

FollowIn System::MakeIn(const DrawContext& ctx, int32_t step) const {
	FollowIn in{config, roster};
	in.step = step;
	in.simNow = static_cast<float>(step) * Core::Rate::StepSeconds();
	in.scale = Scale();
	in.setting = Setting();
	in.limiting = Limiting();
	const ViewerView viewer = ctx.view.Viewer();
	in.fullView = viewer.spectating && viewer.fullView;
	in.overview = camHandler != nullptr && camHandler->GetCurrentController().GetName() == "ov";
	in.allyTeam = viewer.allyTeam;
	in.far = KT1::FarShots::On();
	in.detailScale = ZoomGates::DetailFactor("effects");
	// as the CEG layers (ExplosionGenerator CutScale): cut-offs against the view's width at the shot
	const CCamera* player = CCameraHandler::GetCamera(CCamera::CAMTYPE_PLAYER);
	if (player != nullptr && configHandler->GetBool("KT1EffectCutByWidth"))
		in.detailScale = Core::View::EffectCutScale(in.detailScale, player->GetTanHalfFov() * player->GetAspectRatio());
	const CameraFacts& camFacts = ctx.facts.Camera();
	in.camPos = {camFacts.pos.x, camFacts.pos.y, camFacts.pos.z};
	if (camFacts.viewW > 0)
		in.refPixel = Core::ShotFollower::ReferencePixel(
			camFacts.tanHalfHFov * static_cast<float>(camFacts.viewH) / static_cast<float>(camFacts.viewW));
	in.forward = {camFacts.forward.x, camFacts.forward.y, camFacts.forward.z};
	return in;
}

FollowWorld System::MakeWorld() {
	return {this, &System::GroundOf, &System::OwnerIcon, &System::OwnerNear, &System::UnitNear};
}

float System::GroundOf(void* ctx, float x, float z) {
	return static_cast<System*>(ctx)->drawing->view.GroundHeight(x, z);
}

bool System::OwnerIcon(void* ctx, int32_t unit) {
	UnitView u;
	return static_cast<System*>(ctx)->drawing->view.Unit(unit, u) && u.icon;
}

bool System::OwnerNear(void* ctx, int32_t unit, const Vec3& pos, float radius) {
	UnitView u;
	if (!static_cast<System*>(ctx)->drawing->view.Unit(unit, u)) return false;
	const float dx = u.drawPos.x - pos.x, dz = u.drawPos.z - pos.z;
	return dx * dx + dz * dz < radius * radius;
}

bool System::UnitNear(void* ctx, const Vec3& pos, float radius) {
	const System& s = *static_cast<System*>(ctx);
	return s.drawing->view.HasLuaRulesUnitInSphere({pos.x, pos.y, pos.z}, radius, s.excluded);
}

// the weapon shots in view (pieces are the unit effects'), in the snapshot's order
Core::Fx::RosterKey System::CommanderLook(const DrawContext& ctx, const Core::Fx::ShotSample& shot, bool drawn) const {
	if (shot.owner < 0 || shot.weaponDef < 0 || static_cast<size_t>(shot.weaponDef) >= weapons.size()) return Core::Fx::NO_KEY;
	const int kind = CommanderKind(weapons[shot.weaponDef]);
	if (kind < 0) return Core::Fx::NO_KEY;
	UnitView unit;
	// a shot not drawn is asked only for its trail made unseen, which needs no sight of its owner either
	if (!ctx.view.Unit(shot.owner, unit) || (drawn && (!unit.inLos || unit.hidden))) return Core::Fx::NO_KEY;
	const auto* defs = ctx.view.Snapshots<Core::Fx::UnitDefFx>();
	const auto* def = defs ? defs->Current(unit.defId) : nullptr;
	if (!def || !(def->flags & Core::Fx::UnitDefFlag::Command)) return Core::Fx::NO_KEY;
	// The starting definitions use compact prefixes outside the generic FX faction table.
	const std::string_view name(def->name);
	const auto side = name == "ara_cmd_01" ? Core::Fx::Faction::Arachnid :
		name == "y_cmd_01" ? Core::Fx::Faction::Grey :
		name == "z_cmd_01" ? Core::Fx::Faction::Hadean : def->faction;
	const size_t index = static_cast<size_t>(side);
	return index < commanderKeys[kind].size() ? commanderKeys[kind][index] : Core::Fx::NO_KEY;
}

bool System::EmitsUnseen(Core::Fx::RosterKey commanderLook, int32_t weaponDef) const {
	const bool known = weaponDef >= 0 && static_cast<size_t>(weaponDef) < weaponPointers.size() && weaponPointers[weaponDef] != nullptr;
	const size_t look = commanderLook != Core::Fx::NO_KEY || !known ? commanderLook : weaponPointers[weaponDef]->look;
	return look < config.recipes.size() && config.recipes[look].EmitsUnseen();
}

void System::Gather(const DrawContext& ctx) {
	shots.clear();
	const auto* samples = ctx.view.Snapshots<Core::Fx::ShotSample>();
	if (samples == nullptr) return;
	for (const int id : samples->Ids()) {
		if (shots.size() >= static_cast<size_t>(std::max(config.track.scan_max, 0))) break;
		const Core::Fx::ShotSample* s = samples->Current(id);
		if (s == nullptr || s->piece != 0) continue;
		const bool fresh = samples->Previous(id) == nullptr;
		const bool piece = KT1::Shots::pieceMarks.Take(id, fresh);
		const bool drawn = ctx.view.VisibleWeaponProjectile(id);
		if (!drawn && !anyUnseen) continue;
		Core::Fx::RosterKey look = CommanderLook(ctx, *s, drawn);
		if (piece && look == Core::Fx::NO_KEY && s->weaponDef >= 0 && static_cast<size_t>(s->weaponDef) < pieceKeys.size())
			look = pieceKeys[s->weaponDef];
		if (!drawn && !EmitsUnseen(look, s->weaponDef)) continue;
		shots.push_back({id, s, fresh, look, drawn});
	}
}

// the ground decals of the stains: run-out ones go, new ones are made
void System::Stains(float now) {
	for (Stain& stain : state.stains) {
		if (stain.until > now || stain.decal <= 0) continue;
		KT1::FxDecals::DecalRequest r;
		r.op = KT1::FxDecals::DecalOp::Remove;
		r.handle = static_cast<uint32_t>(stain.decal);
		KT1::FxDecals::Submit(r);
		stain.decal = 0;
	}
	ExpireStains(state, now);
	for (Stain& stain : state.stains) {
		if (stain.decal != -1) continue;
		KT1::FxDecals::DecalRequest r;
		r.kind = KT1::FxDecals::MarkKind::Crater;
		const int cell = static_cast<int>(std::floor(stain.pos.x + stain.pos.z));
		const std::string_view texture = STAIN_TEXTURES[std::abs(cell) % std::size(STAIN_TEXTURES)];
		std::snprintf(r.texture, sizeof(r.texture), "%s", texture.data());
		r.x = stain.pos.x;
		r.z = stain.pos.z;
		r.halfX = r.halfZ = stain.size;
		r.rotation = std::fmod(stain.pos.x * STAIN_TURN_X + stain.pos.z * STAIN_TURN_Z, FULL_TURN);
		for (int i = 0; i < 4; ++i) r.tint[i] = config.track.stain_tint[i];     // DESIGN: red, green, blue, strength
		r.alpha = config.track.stain_alpha;
		r.alphaFalloff = r.alpha / std::max(stain.until - now, Core::Rate::StepSeconds());
		stain.decal = static_cast<int32_t>(KT1::FxDecals::Submit(r));     // 0: not placed, and not asked again
	}
}

void System::DropStains() {
	for (Stain& stain : state.stains) stain.until = 0.0f;
	if (!state.stains.empty()) Stains(0.0f);
}

// KT1 hot
void System::Genesis(const DrawContext& ctx) {
	if (ownership.HasUndrawnPlan()) DiscardPendingStains(state);
	ownership.settledFrame = 0;
	if (!PreparePlan(ctx)) {
		ends.clear();
		strikes.clear();
		return;
	}
	const bool on = Enabled();
	if (!on) DropStains();
	if (on && PrepareDraw()) {
		const bool canPlaceStains = hasStainRecipes && FxDecals::CanSubmitTextures(STAIN_TEXTURES);
		if (stainsReady != canPlaceStains) {
			stainsReady = canPlaceStains;
			++mappingGeneration;
		}
		ownership.settledFrame = ctx.facts.Frame();
	}
	view = &ctx.view;
	KT1::FxDraw::View().Frame(ctx.facts);
	clock = KT1::FxDraw::TimeOf(ctx.facts, clock);
	const int32_t step = ctx.facts.Step();
	const auto& fxView = KT1::FxDraw::View();
	if (effectView.NeedsClear(fxView.LocalAllyTeam(), fxView.FullView(), step)) {
		DropStains();
		ClearFollowerView(state);
		ends.clear();
		strikes.clear();
		ownership.plannedStep = -1;
	}
	if (!ownership.BeginPlan(step)) return;
	const spring_time from = spring_gettime();
	const FollowIn in = MakeIn(ctx, step);
	const FollowWorld world = MakeWorld();
	drawing = &ctx;
	for (const Core::Fx::ShotEnd& end : ends) {
		excluded = end.owner;
		EndShot(state, in, end, world);
	}
	ends.clear();
	for (const Core::Fx::RemnantBeam& strike : strikes)
		if (Core::Fx::Sees(strike.seen, in.allyTeam, in.fullView)) LayRemnantBeam(state, in, strike);
	strikes.clear();
	excluded = -1;
	Gather(ctx);
	FollowStep(state, in, shots, weaponPointers, world);
	if (!ownership.Settled(ctx.facts.Frame())) DiscardPendingStains(state);
	drawing = nullptr;
	if (Plan::DueAt(step, 0, Core::Rate::Every(config.track.body_write_s))) bodiesAt = in.simNow;
	const uint32_t seen = static_cast<uint32_t>(state.plan.size());
	++heavy.frames;
	heavy.maxShots = std::max(heavy.maxShots, seen);
	if (static_cast<int32_t>(seen) > config.plan.heavyExtras) ++heavy.heavy;
	costs.planMs += (spring_gettime() - from).toMilliSecsf();
	++costs.steps;
}

} // namespace ShotFollower

KT1_REGISTER_SYSTEM(ShotFollower, 6700, ShotFollower::System)   // DESIGN: run order, docs/engine/families/EFFECTS.spec.json

} // namespace KT1
