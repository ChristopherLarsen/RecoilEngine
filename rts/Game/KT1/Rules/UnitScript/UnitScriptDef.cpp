/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the definition of a unit kind, from its model, its descriptor and its weapons' custom parameters
// (scripts/m3_unit.lua, pm/anim.lua Attach, pm/loco.lua Init, pm/aim.lua Init, pm/work.lua Init, pm/death.lua Init).
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>
#include <utility>

#include "Game/KT1/Core/Toggles/ToggleCaps.h"
#include "Game/KT1/Core/UnitAnim/Death.h"
#include "Game/KT1/Core/UnitAnim/RadarClip.h"
#include "Game/KT1/Core/UnitScript/TreadScroll.h"
#include "Game/KT1/Core/UnitScript/Desc.h"
#include "Game/KT1/Core/UnitScript/FxBones.h"   // airfx-hover-naval-bones
#include "Game/KT1/Core/UnitScript/Locomotion.h"
#include "Game/KT1/Core/UnitScript/MovingParts.h"
#include "Game/KT1/Core/UnitScript/NamedPieces.h"
#include "Game/KT1/Core/Wrecks/DeathTiming.h"
#include "Game/KT1/Rules/Common/FactoryDeck.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/Settle/SettleApi.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptApi.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptPose.h"
#include "Lua/LuaParser.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/Exceptions.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"

using namespace KT1::UnitScripts;
namespace US = KT1::Core::UnitScript;
namespace UA = KT1::Core::UnitAnim;

namespace {

using Params = spring::unordered_map<std::string, std::string>;

float Param(const Params& cp, const char* key, float fallback) {
	const auto it = cp.find(key);
	float v = 0;
	return (it != cp.end() && US::ToNumber(it->second, v)) ? v : fallback;
}

std::map<int, bool> selected;   // by unit def id: the def is this class's


namespace CP = UA::ClipPlayer;

// One clip of a model package's file (tools/art/model3d/convert.py); false: a track that does not fit the model. A clip the file
// does not have is an empty one. `scale`: the size the model is loaded at, which its moves take too.
template<class PieceOf>
bool ReadClip(const LuaTable& clip, const std::string& name, float scale, const PieceOf& pieceOf, CP::Clip& out) {
	const LuaTable tracks = clip.SubTable("pieces");
	std::vector<std::string> names;
	tracks.GetKeys(names);
	std::sort(names.begin(), names.end());
	out.loop = clip.GetBool("loop", false);
	out.seconds = clip.GetFloat("seconds", 0);
	for (const auto& key : names) {
		const LuaTable t = tracks.SubTable(key);
		const std::string kind = t.GetString("kind", ""), axis = t.GetString("axis", "");
		const LuaTable keys = t.SubTable("keys");
		const int piece = pieceOf(t.GetString("piece", key));
		if (piece < 0 || (kind != "turn" && kind != "move") || axis.size() != 1 || axis[0] < 'x' || axis[0] > 'z' || keys.GetLength() < 1) {
			LOG_L(L_WARNING, "[KT1] UnitScript: %s: clip track %s does not fit the model, the generic motion stays", name.c_str(), key.c_str());
			return false;
		}
		CP::Track track{piece, axis[0] - 'x', kind == "turn", {}};
		for (int i = 1; i <= keys.GetLength(); ++i)
			track.keys.push_back({keys.SubTable(i).GetFloat(1, 0), keys.SubTable(i).GetFloat(2, 0) * (track.turn ? 1.0f : scale)});
		out.tracks.push_back(std::move(track));
	}
	return true;
}

// The clips a file has, by name. A missing file, clip or piece gives an empty clip: the generic motion stays until the model that
// carries it is in. `all`: one that does not fit empties the others too.
template<size_t N, class PieceOf>
void ReadClips(const std::string& name, float scale, const char* const (&clipNames)[N], bool all, const PieceOf& pieceOf, CP::Clip* out) {
	LuaParser file("scripts/clips/" + name, SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	file.SetLowerKeys(false);
	file.SetLowerCppKeys(false);
	if (!file.Execute()) {
		LOG_L(L_WARNING, "[KT1] UnitScript: no clip file %s, the generic motion stays", name.c_str());
		return;
	}
	for (size_t c = 0; c < N; ++c) {
		if (ReadClip(file.GetRoot().SubTable(clipNames[c]), name, scale, pieceOf, out[c])) continue;
		if (all) {
			for (size_t k = 0; k < N; ++k) out[k] = {};
			return;
		}
		out[c] = {};
	}
}

} // namespace

// what the readers share: the model's pieces by name, and the descriptor
struct DefReader {
	std::map<std::string, int> pieces;
	std::vector<float> modelX;              // by piece number: its place across the model
	US::Desc desc;
	float scale = 1;                        // the size the model is loaded at (Data/ModelScale.h): lengths measured on its file take it
	int P(const std::string& name) const {
		const auto it = pieces.find(name);
		return it != pieces.end() ? it->second : -1;
	}
	int First(std::initializer_list<int> list) const {
		for (const int p : list) if (p >= 0) return p;
		return -1;
	}
	std::vector<int> List(const std::string& prefix) const {   // prefix1, prefix2 ... up to the first missing one
		std::vector<int> out;
		for (int n = 1; P(prefix + std::to_string(n)) >= 0; ++n) out.push_back(P(prefix + std::to_string(n)));
		return out;
	}
};

namespace {

// ---- gamedata/loco_gait.lua: leg timing by leg count
struct Gait { bool thirds; float bob; };
Gait GaitOf(int legs) {
	constexpr int THREE = 3;                                  // PLACEHOLDER: loco_gait.lua G.counts, the three-legged pattern
	constexpr float THREE_BOB = 1.5f;                         // PLACEHOLDER: loco_gait.lua
	return legs == THREE ? Gait{true, THREE_BOB} : Gait{false, 1.0f};
}
float LegOffset(int j, int legs) {
	constexpr int THREE = 3;                                  // PLACEHOLDER: loco_gait.lua, legs of a "thirds" cycle
	constexpr float HALF = 0.5f;                              // PLACEHOLDER: loco_gait.lua, the alternating half cycle
	if (GaitOf(legs).thirds) return float(j % THREE) / THREE;
	return ((j / 2 + j % 2) % 2) * HALF;   // DESIGN: anim.lua's alternating phase
}
constexpr float MIN_STRIDE = 6;                             // DESIGN: loco_gait.lua G.MIN_STRIDE (ANM-001 art tuning)

float Band(const std::string& band, float slight, float moderate, float marked) {
	if (band == "slight") return slight;
	if (band == "moderate") return moderate;
	return band == "marked" ? marked : 0.0f;
}
// KT1 lint: allow-file number-label the degree tables of scripts/pm/loco.lua, named once here
constexpr float CAP[3] = {10, 20, 35}, ROCK[3] = {1.5f, 3, 5};   // DESIGN: loco.lua CAP and ROCK (ANM-001 fixture bands)
constexpr float RECOIL[3] = {0.5f, 1.0f, 1.8f};                  // DESIGN: aim.lua RECOIL, elmos

float GaitBob(const std::string& g) {
	if (g == "stride") return 0.03f;    // DESIGN: loco.lua GAIT_BOB
	if (g == "stomp") return 0.12f;     // DESIGN: loco.lua GAIT_BOB
	return 0.04f;                        // DESIGN: loco.lua GAIT_BOB
}
float GaitSwing(const std::string& g) {
	if (g == "none") return 28;         // DESIGN: loco.lua GAIT_SWING, degrees
	if (g == "stomp") return 22;        // DESIGN: loco.lua GAIT_SWING, degrees
	if (g == "skitter") return 38;      // DESIGN: loco.lua GAIT_SWING, degrees
	return 30;                           // DESIGN: loco.lua GAIT_SWING, degrees; KT1 lint: allow frame-literal degrees
}

int BodyOf(const std::string& s) {
	if (s == "follow_terrain") return UA::B_TERRAIN;
	if (s == "bank") return UA::B_BANK;
	return s == "rock" ? UA::B_ROCK : UA::B_STATIC;
}
int TrailBit(const std::string& s) {
	static const std::map<std::string, int> BITS = {{"dust", UA::T_DUST}, {"tread_marks", UA::T_TREADS}, {"footprints", UA::T_FEET},
		{"contrail", UA::T_CONTRAIL}, {"exhaust", UA::T_EXHAUST}, {"thruster_glow", UA::T_GLOW}, {"spray", UA::T_SPRAY},
		{"silt", UA::T_SILT}, {"bubbles", UA::T_BUBBLES}};
	const auto it = BITS.find(s);
	return it != BITS.end() ? it->second : 0;
}
KT1::Core::Fx::SizeBucket SizeOf(float w, float l) {
	using B = KT1::Core::Fx::SizeBucket;
	const float side = std::max(w, l);
	if (side <= 10) return B::S;        // PLACEHOLDER: track_classes.lua T.sizes, elmos
	if (side <= 22) return B::M;        // PLACEHOLDER: track_classes.lua T.sizes, elmos
	return side <= 44 ? B::L : B::X;   // PLACEHOLDER: track_classes.lua T.sizes, elmos
}
constexpr float WASH_AGL = 60;      // PLACEHOLDER: track_classes.lua T.class.rotor.max_agl, elmos

// pm/work.lua STAGE_B and STAGE_C: a name with digits after it (least: how many it needs)
bool Numbered(const std::string& name, std::string_view word, int least) {
	if (!name.starts_with(word)) return false;
	const std::string_view rest = std::string_view(name).substr(word.size());
	return static_cast<int>(rest.size()) >= least && std::all_of(rest.begin(), rest.end(), [](char c) { return c >= '0' && c <= '9'; });
}
bool Between(const std::string& name, std::string_view a, std::string_view b) {   // a<digits>b
	return name.starts_with(a) && name.ends_with(b) && name.size() > a.size() + b.size()
		&& Numbered(name.substr(0, name.size() - b.size()), a, 1);
}
int StageGroup(const std::string& n) {
	for (const char* w : {"spin", "door", "lamp", "act", "dep", "upg", "gear"}) if (Numbered(n, w, 1)) return 1;
	for (const char* w : {"arm_yaw", "arm", "nano"}) if (Numbered(n, w, 0)) return 1;
	if (n == "cdoor" || n == "wrist" || Between(n, "ram", "_body") || Between(n, "ram", "_rod")) return 1;
	for (const char* w : {"turret", "barrel", "muzzle", "lid", "glow"}) if (Numbered(n, w, 1)) return 2;   // DESIGN: 2 is a visual piece
	if (Between(n, "barrel", "b") || n == "shield") return 2;   // DESIGN: 2 is a visual piece
	const size_t bar = n.find('_');
	return (bar != std::string::npos && Numbered(n.substr(0, bar), "gun", 1) && Numbered(n.substr(bar + 1), "", 1)) ? 2 : 0;   // DESIGN: 2 is a visual piece
}

std::map<int, bool>::const_iterator SelectedOf(const UnitDef& def) {
	const auto it = selected.find(def.id);
	if (it != selected.end()) return it;
	static constexpr const char* NAMES[] = {"scripts/pm_unit.lua", "scripts/m3_unit.lua", "scripts/m2_builder.lua", "scripts/m2_factory.lua",
		"scripts/m1_static.lua", "scripts/m0_testbox.lua", "scripts/m0_placeholder.lua", "scripts/m0_swatch.lua", "scripts/dvp_unit.lua",
		"scripts/dvs_unit.lua"};   // the last five: the pipeline and effect fixtures
	const bool is = std::any_of(std::begin(NAMES), std::end(NAMES), [&](const char* n) { return def.scriptName == n; });
	return selected.emplace(def.id, is).first;
}

} // namespace

bool CKT1UnitScript::Selected(const UnitDef& def) { return On() && SelectedOf(def)->second; }

namespace {
std::map<int, std::shared_ptr<const void>>& Definitions() {
	// Leaked: units may be destroyed after static destructors began.
	static auto* definitions = new std::map<int, std::shared_ptr<const void>>();
	return *definitions;
}
} // namespace

void CKT1UnitScript::ResetDefinitions() {
	Definitions().clear();
	selected.clear();
}

const CKT1UnitScript::Definition& CKT1UnitScript::DefinitionFor(const UnitDef& def) {
	auto& all = Definitions();
	auto it = all.find(def.id);
	if (it == all.end()) it = all.emplace(def.id, std::make_shared<const Definition>(ReadDefinition(def))).first;
	return *static_cast<const Definition*>(it->second.get());
}

bool CKT1UnitScript::Prepare(const UnitDef& def) {
	if (!Selected(def)) return true;
	try {
		DefinitionFor(def);
		return true;
	} catch (const content_error& e) {
		LOG_L(L_ERROR, "[KT1] UnitScript: %s: %s", def.name.c_str(), e.what());
		return false;
	}
}

int CKT1UnitScript::ShieldPiece(const UnitDef& def) { return Selected(def) && Prepare(def) ? DefinitionFor(def).shield : -1; }

CKT1UnitScript::Definition CKT1UnitScript::ReadDefinition(const UnitDef& def) {
	const S3DModel* model = def.LoadModel();
	if (model == nullptr) throw content_error("the model could not load");
	DefReader in;
	in.scale = model->kt1Scale;
	for (size_t i = 0; i < model->pieceObjects.size(); ++i) {
		const S3DModelPiece* piece = model->pieceObjects[i];
		in.pieces[piece->name] = static_cast<int>(i);
		in.modelX.push_back(piece->goffset.x);
	}
	Definition d;
	d.scale = in.scale;
	d.animated = def.scriptName == "scripts/pm_unit.lua";
	if (d.animated) d.kind = def.HasWeapons() ? Base::Combat : (def.IsFactoryUnit() ? Base::Factory : (def.canmove ? Base::Builder : Base::Static));
	else if (def.scriptName == "scripts/m3_unit.lua") d.kind = Base::Combat;
	else if (def.scriptName == "scripts/m2_builder.lua") d.kind = Base::Builder;
	else if (def.scriptName == "scripts/m2_factory.lua") d.kind = Base::Factory;
	else if (def.HasWeapons()) d.kind = Base::Combat;   // an armed fixture
	const auto& cp = def.customParams;
	const auto gun = cp.find("cmb_fixture_gun");
	d.holdExempt = gun != cp.end() && gun->second == "1";
	{ const auto sg = cp.find("supcom_surface_guns"); d.surfaceGuns = sg != cp.end() && sg->second == "1"; }
	d.deckGunOpenS = std::max(0.0f, Param(cp, "supcom_deck_gun_open_s", 0.0f));
	{ const auto ac = cp.find("armour_class"); d.commandUnit = ac != cp.end() && ac->second == "command"; }
	d.ownDeathDelay = Param(cp, "death_delay", -1);
	d.deathAnimS = std::max(0.0f, Param(cp, "death_anim_s", 0.0f));
	d.deathLandS = std::max(0.0f, Param(cp, "death_land_s", 0.0f));
	{ const auto list = cp.find("death_variants"); if (list != cp.end()) d.deathDraws = KT1::Core::Wrecks::DeathVariants::Parse(list->second); }
	d.deathMinBuilt = Param(cp, "death_clip_built", UA::DeathClip::MIN_BUILT);
	d.floorTouch = {Param(cp, "death_floor_s", 0.0f), Param(cp, "death_floor_per_mu", 0.0f)};
	{ const auto m = cp.find("eco_mode"); d.ship = m != cp.end() && (m->second == "surface ship" || m->second == "submarine");
		d.floats = m != cp.end() && KT1::Core::Wrecks::Timing::Floats(m->second); }
	d.naval = KT1::Core::Wrecks::Timing::Naval(def.ident);
	if (def.IsImmobileUnit() && (def.storage.metal > 0 || def.storage.energy > 0)) {
		d.gaugeBars = in.List("gauge_bar_");
		if (!d.gaugeBars.empty())
			d.gaugeSpan = model->pieceObjects[d.gaugeBars.back()]->offset.y - model->pieceObjects[d.gaugeBars.front()]->offset.y;
		if (d.animated && def.name == "t1_mstor_z" && d.gaugeBars.size() == 5 && d.gaugeSpan > 0.0f) {
			const auto& lo = *model->pieceObjects[d.gaugeBars.front()];
			const auto& hi = *model->pieceObjects[d.gaugeBars.back()];
			d.tiltedGauge = lo.offset.x != hi.offset.x && lo.offset.z != hi.offset.z
				&& std::all_of(d.gaugeBars.begin(), d.gaugeBars.end(), [&](int i) { return model->pieceObjects[i]->parent == lo.parent; });
		}
	}
	d.hullFloor = std::max(0.0f, Param(cp, "supcom_hull_floor", 0.0f));
	d.hullDrop = std::max(0.0f, Param(cp, "supcom_hull_drop", 0.0f));
	d.hullEvery = std::max(1, static_cast<int>(Param(cp, "supcom_hull_period", 0.0f) * GAME_SPEED + 0.5f));
	d.base = in.P("base");
	d.nano = d.base;
	// named pieces by exact name only, so placeholder_* pieces are never chosen or turned (owner)
	d.attachPoints = KT1::Core::UnitScript::NumberedList("attach_point", [&](const std::string& n) { return in.P(n); });
	d.attachMedium = KT1::Core::UnitScript::NumberedList("attach_point_med", [&](const std::string& n) { return in.P(n); });
	d.attachLarge = KT1::Core::UnitScript::NumberedList("attach_point_lrg", [&](const std::string& n) { return in.P(n); });
	d.bay = US::FindBayDoors([&](const std::string& n) { return in.P(n); });
	if (d.animated) {
		const auto desc = cp.find("pm_desc");
		if (desc != cp.end()) in.desc = US::Parse(desc->second);
		d.nano = in.First({in.P("nano"), in.P("arm"), in.P("arm_yaw"), d.base});
	}
	if (d.kind == Base::Combat) ReadWeapons(def, in, d);
	d.walk = KT1::UnitScripts::ReadClipWalk(def, *model);   // the plain scripts too: the Hadean commander's is m3_unit.lua (L21274)
	if (!d.animated) {
		if (d.commandUnit) RestMounts(d);   // torso-rest (L23715): the plain script's command unit rests its mounts too
		return d;
	}
	const auto modelName = cp.find("art_model");
	if (in.desc.Is1("vector_rig"))   // the description's word for it: two outlets, a twin nose gun on slides, sinking feet
		d.vtol = US::RocketVtol::Bind([&](const char* name) { return in.P(name); });
	if (d.kind == Base::Combat) ReadAimWeapons(def, in, d);
	if (d.vtol.Active()) {
		if (!d.vtol.Twin() || d.base < 0 || in.P("gear1") < 0 || in.P("gear2") < 0 ||
		    d.weapons.empty() || d.weapons[0].yaw < 0 || d.weapons[0].pitch < 0 ||
		    d.weapons[0].barrelb < 0 || in.P("muzzle1") < 0)
			throw content_error(def.name + ": vector_rig, but the model lacks some of its pieces");
		if (d.weapons.size() > 1 && (d.weapons[1].yaw < 0 || d.weapons[1].pitch < 0 || in.P("muzzle2") < 0))
			throw content_error(def.name + ": vector_rig, but the model lacks the rail gun's pieces");
	}
	// Spit Mound R2 encodes its parked bore in a single direction vertex.
	// R1's empty muzzle keeps its original binding. Preserve the weapon's arc and recoil band.
	if (def.name == "t2_arty_x" && d.weapons.size() == 1) {
		auto& w = d.weapons.front();
		const int tip = in.P("muzzle1");
		if (tip >= 0 && model->pieceObjects[tip]->GetVerticesVec().size() == 1) {
			const auto* muzzle = model->pieceObjects[tip];
			const int slide = in.P("gun1");
			const auto axis = muzzle->GetEmitDir();
			if (w.pitch < 0 || w.muzzle != tip || slide < 0 || muzzle->parent != model->pieceObjects[slide] ||
			    muzzle->parent->parent != model->pieceObjects[w.pitch] || axis.x != 0 || !(axis.y > 0 && axis.z > 0))
				throw content_error("invalid Spit Mound pitch, slide or muzzle axis");

			// Aim subtracts the rest angle. The slide travels in the pitch piece's local frame.
			w.rest = math::atan2(axis.y, axis.z);
			w.gunKick = slide;
			w.kick.angle = w.rest;
			w.kick.back = std::min(w.kick.back, 0.8f);   // DESIGN: R2 slide travel in elmos, limited by the breech well
		}
	}
	ReadAnimation(def, in, d);
	ReadLooks(def, in, d);
	// DESIGN: Human R3 and Grey R2 tactical silos. Only the matching leaf pair, never an authored clip.
	if ((def.name == "t2_tml_a" || def.name == "t2_tml_y") && modelName != cp.end() && modelName->second == def.name
		&& d.launchDoor && d.func.d.openS > 0 && in.desc.Str("a_work") == "none" && def.IsImmobileUnit()
		&& !d.upgrade && !d.hasLayers && !d.hasRoleClips && !d.crane.Active() && cp.find("clips") == cp.end()
		&& !def.collisionVolume.DefaultToPieceTree() && !def.selectionVolume.DefaultToPieceTree()
		&& d.weapons.size() == 1 && d.weapons.front().shot.unpack) {
		const int base = in.P("base"), front = in.P("lid1"), rear = in.P("lid2");
		const auto leaf = [&](int i) {
			return i >= 0 && model->pieceObjects[i]->parent == model->pieceObjects[base] && model->pieceObjects[i]->children.empty();
		};
		if (base >= 0 && front != rear && front == d.weapons.front().lid && leaf(front) && leaf(rear)) d.tacticalRear = rear;
	}
	return d;
}

// m3_unit.lua: one turret per weapon; the shot rules
void CKT1UnitScript::ReadWeapons(const UnitDef& def, const DefReader& in, Definition& out) {
	const bool fixture = !out.animated && def.scriptName != "scripts/m3_unit.lua";
	for (size_t i = 0; i < def.NumWeapons(); ++i) {
		const Params& cp = def.GetWeapon(i).def->customParams;
		const std::string n = std::to_string(i + 1);
		// a fixture has one unnumbered turret
		const int t = in.First({in.P("turret" + n), fixture ? in.P("turret") : -1});
		const int b = in.First({in.P("barrel" + n), fixture ? in.P("barrel_pitch") : -1}), m = in.First({in.P("muzzle" + n), fixture ? in.P("muzzle") : -1, in.P("muzzle_launcher")});
		WeaponDef w;
		w.mount = static_cast<int>(i) + 1;
		w.turret = in.First({t, out.base});
		w.barrel = in.First({b, t, out.base});
		w.muzzle = in.First({m, b, t, out.base});
		w.yaw = w.turret;
		w.pitch = w.barrel;
		w.aimFrom = w.turret;
		constexpr float TURN = 360, HALF_TURN = 180, QUARTER = 90, TOLERANCE = 2, MU = 8;   // PARITY: m3_unit.lua defaults; map units to elmos
		w.yawRate = Rad(Param(cp, "yaw_rate", TURN));
		w.yawRange = Rad(Param(cp, "yaw_range", HALF_TURN));
		w.yawCentre = Rad(Param(cp, "yaw_center", 0));   // PARITY:FAF unit blueprints (Weapon TurretYaw, degrees): the arc's middle; 0 = the bow
		// port 06-113: dual yaw aiming. A weapon with dual_yaw_range turns the piece dual_yaw_piece (its own limits and rate)
		// and its own yaw piece for the rest; a model without that piece gets the wider arc on its one yaw piece
		if (const float dual = Param(cp, "dual_yaw_range", -1); dual >= 0) {
			w.yaw2Range = Rad(dual);
			w.yaw2Rate = Rad(Param(cp, "dual_yaw_rate", Param(cp, "yaw_rate", TURN)));
			const auto piece = cp.find("dual_yaw_piece");
			w.yaw2 = piece != cp.end() ? in.P(piece->second) : -1;
			if (w.yaw2 < 0) {
				w.yawRange = std::min(w.yawRange + w.yaw2Range, Rad(HALF_TURN));
				w.yaw2Range = 0;
			}
		}
		w.pitchRate = Rad(Param(cp, "pitch_rate", TURN));
		w.pitchRange = Rad(Param(cp, "pitch_range", QUARTER));
		w.pitchCentre = Rad(Param(cp, "pitch_center", 0));
		w.yawOnly = Param(cp, "yaw_only_on_target", 0) > 0;
		w.tolerance = Rad(Param(cp, "fire_tolerance", TOLERANCE));
		w.rangeMin = Param(cp, "range_min", 0) * MU;
		w.manual = def.GetWeapon(i).def->manualfire;
		w.restDelayS = std::max(0.0f, Param(cp, "scan_interval", 0));   // PARITY: the weapon's TargetCheckInterval also times its reset
		w.shot.aimCharge = out.animated ? Param(cp, "charge_time", 0) : 0.0f;
		w.shot.charge = Param(cp, "charge_time", 0) + Param(cp, "muzzle_charge_delay", 0);
		w.shot.energyFirst = Param(cp, "muzzle_charge_delay", 0) > 0 && !(Param(cp, "charge_time", 0) > 0);
		w.shot.muzzle = Param(cp, "muzzle_charge_delay", 0);
		w.shot.cost = Param(cp, "shot_cost_energy", 0);
		w.shot.pulse = cp.contains("beam_on_time") ? Param(cp, "beam_on_time", 0) : Param(cp, "beam_duration", 0);
		w.shot.period = Param(cp, "beam_period", 0);
		w.shot.clock = Param(cp, "fire_period", 0);
		w.shot.unpackS = std::max(0.0f, Param(cp, "unpack_s", w.shot.unpackS));   // PARITY: the unpack clip's length over its rate
		w.shot.unpack = w.shot.unpacksMoving = Param(cp, "unpacks", 0) > 0;   // for a model descriptor without the unpack flag
		w.shot.repackS = std::max(0.0f, Param(cp, "repack_s", w.shot.repackS));   // PARITY: the weapon's repack timeout
		w.hideFired = Param(cp, "hide_muzzle", 0) > 0;
		w.shot.again = US::ChargeEverySalvo(w.shot.charge);
		w.shot.keepCharge = !KT1::MatchFacts::Design();   // CMB-001: the original's rule in the parity set only
		const auto fx = cp.find("fx_muzzle");
		if (fx != cp.end()) w.effect = fx->second;
		out.weapons.push_back(std::move(w));
	}
	if (std::any_of(out.weapons.begin(), out.weapons.end(), [&](const WeaponDef& w) { return out.commandUnit && w.manual; })) ReadSpecialShot(out);
}

// DS-000074: the launch delay and the stored energy of the command units' special shot, the values CommanderScript reads
void CKT1UnitScript::ReadSpecialShot(Definition& out) {
	LuaParser values("gamedata/kt1/ara_commander.lua", SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	KT1::Data::AddModOptions(values);
	if (!values.Execute()) throw content_error(values.GetErrorLog());
	const LuaTable v = values.GetRoot();
	out.shotMinEnergy = v.GetFloat("min_energy", 0);
	constexpr int TICKS = 10, HALF = 5;   // DESIGN: units_helpers.lua ticks_to_frames, 10 ticks a second, rounded
	out.shotLaunchDelay = static_cast<int>(std::ceil(v.GetFloat("launch_ticks", 0) * std::max(1, (GAME_SPEED + HALF) / TICKS)));
}

// pm/aim.lua Init: the aim kind of each weapon row decides which pieces move
void CKT1UnitScript::ReadAimWeapons(const UnitDef& def, const DefReader& in, Definition& out) {
	const US::Desc& D = in.desc;
	// Older Crane models do not have a second launch tube. Keep their descriptor unchanged.
	if (def.name == "t3_land_msl_a" && out.weapons.size() == 1 && in.P("muzzle1b") >= 0) {
		out.crane = US::CraneBattery::Bind([&](const char* name) { return in.P(name); });
		if (!out.crane.Active()) throw content_error("incomplete Crane Battery lift or paired launcher pieces");
	}
	const auto deputy = US::FindDeputyCannons(def.name, out.weapons.size(), [&](const char* name) { return in.P(name); });
	out.pairedYaw = deputy.yaw;
	std::vector<US::TurretRow> rows;
	std::map<int, int> first;   // the first weapon of each mount
	for (size_t i = 0; i < out.weapons.size(); ++i) {
		const auto it = D.turrets.find(static_cast<int>(i) + 1);
		US::TurretRow row = it != D.turrets.end() ? it->second : US::TurretRow{};
		if (deputy.Active()) {
			// One reload clock. ShotSlot and Kicked share the saved count, left first.
			row.dual = true;
			row.order = "alternate";
		}
		if (row.mount == 0) row.mount = static_cast<int>(i) + 1;
		first.emplace(row.mount, static_cast<int>(i) + 1);
		rows.push_back(std::move(row));
	}
	const float length = D.Num("l", 8) * in.scale;   // PLACEHOLDER: anim.lua's default length, elmos
	// a turret on another weapon's turret (T2-LAND-BOT-A's launcher on its waist)
	const auto carrierOf = [&](const WeaponDef& gun) {
		if (gun.yaw < 0 || gun.yaw2 >= 0) return -1;
		const S3DModel* model = def.LoadModel();
		if (model == nullptr) return -1;
		const auto& all = model->pieceObjects;
		for (const auto* p = all[gun.yaw]->parent; p != nullptr; p = p->parent)
			for (const WeaponDef& other : out.weapons)
				if (other.yaw >= 0 && other.yaw != gun.yaw && all[other.yaw] == p) return other.yaw;
		return -1;
	};
	std::vector<int> kickers;
	for (const std::string& name : US::SplitNames(D.Str("kick"))) if (in.P(name) >= 0) kickers.push_back(in.P(name));
	const int kickPiece = kickers.empty() ? -1 : kickers.front();
	constexpr float BACK = 0.72f, KICK_OUT = 9.0f, HOME = 4.8f, HOLD_MS = 80;   // DESIGN: aim.lua KickGun (model report pointdef_stage_a)
	for (size_t i = 0; i < out.weapons.size(); ++i) {
		const US::TurretRow& t = rows[i];
		WeaponDef& w = out.weapons[i];
		const std::string n = std::to_string(i + 1), p = std::to_string(first[t.mount]);
		w.mount = first[t.mount];
		std::string aim = t.aim;
		if (out.crane.Active()) aim = "elevate_only";   // common pitch axle, hull steering
		else if (aim == "hull_fixed" && in.P("traversing_pods" + p) >= 0) aim = "traverse_elevate";
		w.turret = aim != "hull_fixed" ? in.P("turret" + p) : -1;
		w.barrel = in.P("barrel" + p);
		w.barrelb = deputy.Active() ? deputy.barrel : in.P("barrel" + p + "b");
		w.lid = in.P("lid" + p);
		w.glow = in.P("glow" + p);
		w.yaw = (aim == "traverse_only" || aim == "traverse_elevate") ? w.turret : -1;
		w.pitch = (aim == "traverse_elevate" || aim == "elevate_only") ? w.barrel : -1;
		w.aimFrom = in.First({w.turret, in.P("turret" + p), out.base});
		w.muzzle = in.First({in.P("muzzle" + n), in.P("muzzle_launcher"), in.P("barrel" + p), in.P("turret" + p), out.base});
		const std::string loco = D.Str("loco");
		w.aimFrom = US::LookoutPiece(w.aimFrom, out.base, w.muzzle, loco == "ship" || loco == "sub", def.GetWeapon(i).def->fireSubmersed);
		w.barrels.clear();
		if (t.dual) {   // a Lua list ends at its first missing piece
			for (const int b : {w.barrel, w.barrelb}) { if (b < 0) break; w.barrels.push_back(b); }
		} else if (t.barrels > 1) {
			for (int k = 1; k <= t.barrels; ++k) w.barrels.push_back(in.P("gun" + p + "_" + std::to_string(k)));
			while (!w.barrels.empty() && w.barrels.back() < 0) w.barrels.pop_back();
		} else if (w.barrel >= 0) {
			w.barrels.push_back(w.barrel);
		}
		w.barrelCount = std::max(1, static_cast<int>(w.barrels.size()));
		w.order = t.order == "together" ? US::BarrelOrder::Together : (t.order == "alternate" ? US::BarrelOrder::Alternate : US::BarrelOrder::Single);
		const bool ordered = w.order != US::BarrelOrder::Single || def.GetWeapon(i).def->projectilespershot > 1;   // several in one step: a barrel each
		if (t.dual)
			w.muzzles = US::DualMuzzles(ordered, w.barrelCount, w.muzzle, deputy.Active() ? deputy.muzzle : in.P("muzzle" + p + "b"), in.P("muzzle_right"), in.P("muzzle_left"));
		else   // DS-000193: as many as the row's barrels; a model may have the muzzles without gun<n>_<k> pieces to kick
			w.muzzles = US::MountMuzzles(ordered, t.barrels, in.P("muzzle" + n), [&](int k) { return in.P("muzzle" + n + "_" + std::to_string(k)); });
		if (kickers.size() > 1) w.kickers = kickers;
		const auto& shots = *def.GetWeapon(i).def;
		// a salvo that leaves shot by shot; one that leaves at once spans both sides in the original as well (DRLK001)
		const bool inTurn = US::SalvoInTurn(shots.salvosize, Param(shots.customParams, "salvo_delay", shots.salvodelay), shots.projectilespershot, GAME_SPEED);
		if (!t.dual && w.order == US::BarrelOrder::Alternate && inTurn && (w.barrels.empty() || w.barrels.size() == w.muzzles.size())) {
			std::vector<float> across;
			for (const int piece : w.muzzles) across.push_back(in.modelX[piece]);
			const std::vector<int> order = US::SideOrder(across, shots.salvosize);
			if (!order.empty()) {
				std::vector<int> muzzles, barrels, tubes;
				for (const int k : order) {
					muzzles.push_back(w.muzzles[k]);
					if (!w.barrels.empty()) barrels.push_back(w.barrels[k]);
					if (w.kickers.size() == w.muzzles.size()) tubes.push_back(w.kickers[k]);
				}
				w.muzzles = std::move(muzzles);
				w.barrels = std::move(barrels);
				if (!tubes.empty()) w.kickers = std::move(tubes);
				w.barrelCount = std::max(1, static_cast<int>(w.barrels.size()));
			}
		}
		// no gun<n>_<k> pieces: the mount's one barrel still kicks (after the side order, which wants one a muzzle or none)
		if (w.barrels.empty() && w.barrel >= 0) w.barrels.push_back(w.barrel);
		w.shot.unpacksMoving = w.shot.unpacksMoving && !t.unpack;
		w.shot.unpack = w.shot.unpack || t.unpack;
		w.unpackLocks = t.unpackLocks;
		constexpr float SHORT = 0.4f, LONG = 3, UNIT = 8, RETURN_S = 0.3f, FAST = 40, KICK_MS = 60;   // DESIGN: aim.lua travel and Kick
		float travel = Band(t.recoil, RECOIL[0], RECOIL[1], RECOIL[2]) * std::max(SHORT, std::min(LONG, length / UNIT));
		// DESIGN: the R6 internal rail has just 0.06 elmos behind its breech.
		if (out.vtol.Active() && i == 1) travel = std::min(travel, US::RocketVtol::RECOIL * in.scale);
		// DESIGN: R4 trunnion clearance is 0.01725 m at 3 elmos/m; it grows with the drawn size as the rail's does.
		if (deputy.Active()) travel = std::min(travel, 0.05f * in.scale);
		w.kick = {travel, travel * FAST, travel / RETURN_S, 0, KICK_MS};
		w.kicks = travel > 0;
		w.gunKick = kickPiece;
		// "piece:axis:degrees per second:degrees per second squared" (axis 0 x, 1 y, 2 z)
		const std::string fire = D.Str("fire_spin" + n);
		char name[32] = {};
		int axis = 2;
		float dps = 0, dps2 = 0;
		float after = 0;   // the fifth value, seconds
		if (std::sscanf(fire.c_str(), "%31[^:]:%d:%f:%f:%f", name, &axis, &dps, &dps2, &after) >= 4 && axis >= 0 && axis <= 2) {
			w.fireSpinAfter = static_cast<int>(std::max(0.0f, after) * GAME_SPEED + 0.5f);
			w.fireSpin = in.P(name);
			w.fireSpinAxis = axis;
			w.fireSpinSpeed = Rad(dps);
			w.fireSpinAccel = Rad(dps2) / GAME_SPEED;
		}
		const int rack = static_cast<int>(D.Num("rack", 0));
		if (rack > 1 && t.mount == w.mount) {
			w.rack = true;
			w.barrels.clear();
			w.muzzles.clear();
			for (int k = 1; k <= rack; ++k) {
				const std::string at = std::to_string(k);
				w.barrels.push_back(in.P("gun" + p + "_" + at));
				w.muzzles.push_back(in.First({in.P(k == 1 ? "muzzle" + p : "muzzle" + p + "_" + at), w.muzzle}));
			}
			w.barrelCount = rack;
			w.order = US::BarrelOrder::Alternate;
			w.kick = {D.Num("kick_back", BACK) * in.scale, D.Num("kick_out", KICK_OUT) * in.scale, D.Num("kick_home", HOME) * in.scale, Rad(D.Num("kick_ang", 0)), HOLD_MS};
			w.kicks = true;
		} else if (kickPiece >= 0) {
			w.kick = {BACK, KICK_OUT, HOME, 0, HOLD_MS};
			w.kicks = true;
		}
		if (D.Has("elev_max")) {
			w.elevation = true;
			w.elevMin = Rad(D.Num("elev_min", 0));
			w.elevMax = Rad(D.Num("elev_max", 0));
			w.rest = Rad(D.Num("elev_rest", 0));
		}
		// The third turrets of T3-NAV-BATT-Y and T3-NAV-BATT-Z are modelled facing the stern; the muzzle's one direction vertex
		// says so. Without this they stopped on the bearing with the barrel the other way and fired away from the target.
		if (w.yaw >= 0 && w.yaw2 < 0 && w.muzzle >= 0) {
			const auto* tip = def.LoadModel()->pieceObjects[w.muzzle];
			const auto axis = tip->GetEmitDir();
			w.aft = tip->GetVerticesVec().size() == 1 && -axis.z > math::fabs(axis.y) && -axis.z > math::fabs(axis.x);
			if (w.aft) w.kick.back = -w.kick.back;   // back along this barrel is towards the bow
		}
	}
	for (WeaponDef& w : out.weapons) w.carrier = carrierOf(w);
}

// pm/loco.lua Init and the idle kinds of pm/anim.lua Loop
void CKT1UnitScript::ReadAnimation(const UnitDef& def, const DefReader& in, Definition& out) {
	const US::Desc& D = in.desc;
	UA::UnitState& U = out.unit;
	out.builder = def.IsBuilderUnit();
	out.size = SizeOf(D.Num("w", 4), D.Num("l", 8));                     // PLACEHOLDER: anim.lua's defaults, elmos
	US::ReadLocomotion(D, U, out.submarine);
	U.body = BodyOf(D.Str("a_body", "static"));
	U.base = out.base;
	for (const int n : US::NumberedAll(in.pieces, "wheel")) U.wheels.push_back(in.P("wheel" + std::to_string(n)));   // a model may leave numbers out
	U.legs = in.List("leg"); U.knees = in.List("knee"); U.feet = in.List("foot");
	if (const auto walk = def.customParams.find("walk_clips"); walk != def.customParams.end()) {
		ReadClips(walk->second, in.scale, US::WalkClips::NAMES, true, [&](const std::string& n) { return in.P(n); }, out.clips.clips);
		if (out.clips.Active() && U.loco == UA::L_LEGS && U.locoWater != U.loco) {
			ReadClips(walk->second, in.scale, US::WalkClips::AFLOAT_NAMES, true, [&](const std::string& n) { return in.P(n); }, out.clips.afloat);
			out.clips.Join();
		}
		// the pose goes over in the time the hull takes to change its height (SupComGroundMoveType.cpp)
		if (out.clips.HasWater()) U.transTime = Param(def.customParams, "supcom_layer_transition_time", U.transTime);
	}
	out.clips.rate = std::max(0.0f, Param(def.customParams, "walk_anim_rate", 0.0f));
	U.walksBack = Param(def.customParams, "walk_directional", 0.0f) == 1.0f;
	U.rotors = in.List("rotor"); U.jets = in.List("jet"); U.fans = in.List("fan");
	{   // airfx-hover-naval-bones: the original's named effect bones
		const auto find = [&](const std::string& n) { return in.P(n); };
		out.wakeBones = US::FindWakeBones(find, US::BoneListOf(def.customParams, D, "fx_wake_bones"));
		out.kickBones = US::FindKickBones(find, US::BoneListOf(def.customParams, D, "fx_kick_bones"));
	}
	U.rotSpun.assign(U.rotors.size(), 0); U.rotSet.assign(U.rotors.size(), 0);
	U.jetSpun.assign(U.jets.size(), 0); U.jetSet.assign(U.jets.size(), 0);
	U.fanSpun.assign(U.fans.size(), 0); U.fanSet.assign(U.fans.size(), 0);
	ReadParts(D, [&](const std::string& n) { return in.P(n); }, in.modelX, out);
	{   // ANM-001 v4: the texture scroller (scroll=thread|manual|pingpong; ping-pong only with all eight values)
		US::ScrollerDef& S = out.scroller;
		S.side = D.Num("scroll_side", S.side);
		S.mult = D.Num("scroll_mult", S.mult);
		S.manual[0] = D.Num("scroll_du", 0);
		S.manual[1] = D.Num("scroll_dv", 0);
		const std::string scroll = D.Str("scroll");
		if (scroll == "thread") {
			S.mode = US::ScrollMode::Thread;
			std::vector<int> treads;   // 20-015: scroll_tread, the tread piece names; none: the whole model scrolls
			for (const std::string& n : US::SplitNames(D.Str("scroll_tread"))) {
				const int p = in.P(n);
				if (p < 0) LOG_L(L_WARNING, "[KT1] UnitScript: scroll_tread names no piece %s", n.c_str());
				else treads.push_back(p);
			}
			if (US::Dropped(treads) > 0) LOG_L(L_WARNING, "[KT1] UnitScript: scroll_tread pieces past index %d do not scroll", US::TREAD_MAX_PIECE - 1);
			S.treadMask = US::TreadMask(treads);
			if (S.pitch = std::max(0.0f, static_cast<float>(D.Num("scroll_pitch", 0))); S.pitch > 0) {   // belts: the fields are in the model file's lengths
				S.side *= in.scale;
				S.mult /= in.scale;
				std::vector<int> left, right;
				const auto& parts = def.LoadModel()->pieceObjects;
				for (const int p : treads) (parts[p]->goffset.x + (parts[p]->mins.x + parts[p]->maxs.x) * 0.5f > 0 ? left : right).push_back(p);   // DESIGN: its middle
				S.leftMask = US::TreadMask(left);
				S.treadMask = US::TreadMask(right);
			}
		}
		else if (scroll == "manual") S.mode = US::ScrollMode::Manual;
		else if (scroll == "pingpong" && D.Has("ping1") && D.Has("ping1_dur") && D.Has("pong1") && D.Has("pong1_dur")
			&& D.Has("ping2") && D.Has("ping2_dur") && D.Has("pong2") && D.Has("pong2_dur")) {
			S.mode = US::ScrollMode::PingPong;
			S.ping[0] = D.Num("ping1", 0); S.pingDur[0] = D.Num("ping1_dur", 0);
			S.pong[0] = D.Num("pong1", 0); S.pongDur[0] = D.Num("pong1_dur", 0);
			S.ping[1] = D.Num("ping2", 0); S.pingDur[1] = D.Num("ping2_dur", 0);
			S.pong[1] = D.Num("pong2", 0); S.pongDur[1] = D.Num("pong2_dur", 0);
		}
	}
	U.wingL = in.P("wing_l"); U.wingR = in.P("wing_r"); U.prop = in.P("prop"); U.wakeP = in.P("wake");
	U.wings = D.Str("fac") == "arach" && U.wingL >= 0 && U.wingR >= 0;
	out.prop2 = in.First({in.P("prop2"), in.P("prop_starboard"), in.P("starboard_propeller")});
	for (const char* n : {"propeller_l", "propeller_r", "propeller_rear_l", "propeller_rear_r"}) if (in.P(n) >= 0) out.nacelleBlades.push_back(in.P(n));
	if (out.nacelleBlades.size() != U.rotors.size()) out.nacelleBlades.clear();
	for (const int wheel : U.wheels) {
		const float x = in.modelX[wheel];
		U.wside.push_back(x >= 0 ? 1.0f : -1.0f);
		out.wheelTrack = std::max(out.wheelTrack, math::fabs(x));
	}
	U.wang.assign(U.wheels.size(), 0);
	const int legs = static_cast<int>(U.legs.size());
	U.feet.resize(U.legs.size(), -1);
	for (int j = 0; j < legs; ++j) U.legOff.push_back(LegOffset(j, legs));
	U.legAng.assign(U.legs.size(), 0);
	U.plantHip.assign(U.legs.size(), 0); U.kneeAng.assign(U.legs.size(), 0);
	U.bobMul = GaitOf(legs).bob;
	U.vmax = D.Num("vmax", 0);
	U.wr = D.Num("wr", 1) * in.scale;
	const bool rolling = U.loco == UA::L_TREADS || U.loco == UA::L_WHEELS;
	U.stride = D.Num("stride", rolling ? TAU * U.wr : std::max(MIN_STRIDE, U.vmax * D.Num("gait", 1)));
	if (out.clips.Active() && out.clips.rate > 0 && def.speed > 0) {   // own clips at the original's walk rate, reached at the unit's own top speed
		U.vmax = def.speed;                                             // the art's description may hold an older one
		U.stride = out.clips.Stride(def.speed);
	}
	// Only the authored biped has both complete jack assemblies and sole markers.
	const auto code = def.customParams.find("eco_code");
	if (code != def.customParams.end() && code->second == "T2-LAND-SUICIDE-X" && U.loco == UA::L_LEGS &&
		U.base >= 0 && legs == 2 && U.knees.size() == 2 && U.feet[0] >= 0 && U.feet[1] >= 0) {
		out.burster = US::Burster::Bind([&](const std::string& n) { return in.P(n); });
		if (out.burster.active) U.stride = US::Burster::STRIDE;
	}
	U.swing = Rad(D.Num("swing", GaitSwing(D.Str("a_gait", "stride"))));
	U.bob = D.Num("bob", GaitBob(D.Str("a_gait", "none")));
	U.lift = Rad(D.Num("lift", 35));                                     // PLACEHOLDER: loco.lua's default lift, degrees
	U.bankRate = Rad(D.Num("bank_rate", 60));                            // DESIGN: loco.lua, the turn rate that reaches the band cap
	const std::string band = D.Str("a_band", "none");
	U.cap = D.Num("band_cap", Band(band, CAP[0], CAP[1], CAP[2]));
	U.rockAmp = Band(band, ROCK[0], ROCK[1], ROCK[2]);
	U.h = D.Num("h", 4) * in.scale;                                                 // PLACEHOLDER: anim.lua's default height, elmos
	U.plantFall = D.Num("plant_fall", 0);                                // MaxFootFall, elmos (0: the foot)
	// the hover move class holds its height itself (SupComGroundMoveType, supcom_hover_height)
	U.hoverH = US::HoverLift(D.Num("hover_h", 0.5f), def.pathType != -1U   // PLACEHOLDER: loco.lua's default
		&& moveDefHandler.GetMoveDefByPathType(def.pathType)->speedModClass == MoveDef::Hover);
	U.spin = D.Is1("a_spin");
	U.pfwd = D.Is1("a_pfwd");
	U.air = def.canfly;
	U.washAgl = WASH_AGL;
	for (const std::string& kind : D.trail) U.trails |= TrailBit(kind);
	if (out.submarine && D.Has("a_trail")) U.trails |= UA::T_SPRAY;      // R7: a wake shows only while surfaced and moving
	const std::string tilt = D.Str("tilt");
	if (tilt.starts_with("x:")) U.tilt = US::ToNumber(std::string_view(tilt).substr(2), U.tiltWant);   // after "x:"; DESIGN: 2 characters
	const std::string open = D.Str("a_open"), work = D.Str("a_work"), sensor = D.Str("a_sensor"), shield = D.Str("a_shield");
	const bool link = D.Num("link", 0) == 1;
	U.quiet = !link && U.loco == UA::L_FIXED && D.Num("nweap", 0) == 0 && sensor == "none" && open == "none" && !D.Is1("a_lights")
		&& shield == "none" && work == "none" && D.spins.empty() && !D.Has("spin_parts") && !D.Is1("a_actv") && !D.Is1("a_upg") && !D.Is1("a_depl");
	const bool air = (U.loco == UA::L_ROTOR || U.loco == UA::L_JET) && U.air;
	const std::string body = D.Str("a_body");
	const bool still = body.empty() || body == "static" || body == "level" || body == "follow_terrain" || (air && body == "bank");
	const bool ground = rolling || U.loco == UA::L_FIXED || U.loco == UA::L_LEGS;
	U.canIdle = (ground || air) && !link && still && ((work == "none" && !out.builder) || (out.builder && U.loco != UA::L_FIXED)) && (air || !U.air);
	U.slowIdle = (U.loco == UA::L_WAKE || U.loco == UA::L_HOVER) && body == "rock" && !link && work == "none" && !out.builder && !U.air;
	U.slowIdle = U.slowIdle || (link && U.loco == UA::L_FIXED && work == "none" && !out.builder);   // a neighbour comes or goes: seen within a second
	out.landedOnly = air;
	U.wakeAt = 0;
	RestMounts(out);
}

// the rest pose's view of each weapon's pieces and rates (the animated units, and torso-rest's plain-script command units)
void CKT1UnitScript::RestMounts(Definition& out) {
	UA::UnitState& U = out.unit;
	U.W.resize(out.weapons.size());
	for (size_t i = 0; i < out.weapons.size(); ++i) {
		const WeaponDef& w = out.weapons[i];
		UA::Weapon& W = U.W[i];
		W.yaw = w.yaw; W.pit = w.pitch; W.turret = w.turret; W.barrel = w.barrel; W.barrelb = w.barrelb; W.glow = w.glow;
		W.rest = w.rest; W.yawRate = w.yawRate; W.pitchRate = w.pitchRate; W.tol = w.tolerance;
		W.restDelayS = w.restDelayS;
	}
}

// every arm_yaw piece with an arm and a tool on it, for a land or air factory whose clips leave the arms alone
void CKT1UnitScript::ReadFactoryArms(const UnitDef& def, const DefReader& in, Definition& out) {
	const S3DModel* model = def.LoadModel();
	if (model == nullptr || !def.IsFactoryUnit() || !def.IsImmobileUnit() || def.raisedPlatforms.empty() || !out.raisedArms.empty()
		|| out.roleClips.Has(CP::BUILD_LOOP) || out.roleClips.Has(CP::BUILD_OPEN)) return;
	const float3 pad = model->pieceObjects[in.P("base") >= 0 ? in.P("base") : 0]->goffset;   // CFactory builds over the root
	for (const auto& [name, yaw] : in.pieces) {   // by name: the same order everywhere
		if (!name.starts_with("arm_yaw")) continue;
		const S3DModelPiece* shoulder = model->pieceObjects[yaw];
		int pitch = -1, tool = -1;
		for (const auto& [other, piece] : in.pieces) {
			if (pitch < 0 && other.starts_with("arm") && model->pieceObjects[piece]->parent == shoulder) pitch = piece;
			if (tool >= 0 || !other.starts_with("nano")) continue;
			for (const S3DModelPiece* p = model->pieceObjects[piece]->parent; p != nullptr; p = p->parent) if (p == shoulder) tool = piece;
		}
		if (pitch < 0 || tool < 0) continue;
		const float3 reach = model->pieceObjects[tool]->goffset - shoulder->goffset, place = pad - shoulder->goffset;
		out.factoryArms.push_back(UA::FactoryArm::Of(yaw, pitch, reach.x, reach.z, place.x, place.z, [](float y, float x) { return math::atan2(y, x); }));
	}
}

// the model's own clips for a job (customParams clips), by role: Core/UnitAnim/ClipPlayer.h
void CKT1UnitScript::ReadRoleClips(const UnitDef& def, const DefReader& in, Definition& out) {
	const auto file = def.customParams.find("clips");
	if (file == def.customParams.end()) return;
	CP::Set& set = out.roleClips;
	ReadClips(file->second, in.scale, CP::NAMES, false, [&](const std::string& n) { return in.P(n); }, set.clips.data());
	out.armsDeploy = CP::ArmsFit(set);
	if (!out.armsDeploy) set.clips[CP::ARMS_DEPLOY] = set.clips[CP::ARMS_STOW] = {};
	// a loop that does not start at rest needs the clips that bring the arms there and back; without them the generic arm motion stays
	if (!out.armsDeploy && set.Has(CP::BUILD_LOOP) && !UA::LayerClips::EndsAtRest(set.clips[CP::BUILD_LOOP])) set.clips[CP::BUILD_LOOP] = {};
	set.playS = std::max(0.0f, Param(def.customParams, "clip_seconds", 0.0f));
	set.aims = Param(def.customParams, "clip_aim", 0.0f) == 1.0f;
	if (out.hasFoldArm) {   // DESIGN: that arm folds clear before the product leaves, which a frozen loop would not
		for (const int piece : out.foldArm) {
			if (!set.Owns(piece)) continue;
			LOG_L(L_WARNING, "[KT1] UnitScript: %s: %s moves the fold-away arm, those tracks are left out", def.name.c_str(), file->second.c_str());
			for (int role = CP::BUILD_OPEN; role < CP::DEATH; ++role)
				std::erase_if(set.clips[role].tracks, [piece](const CP::Track& t) { return t.piece == piece; });
		}
	}
	out.hasRoleClips = set.Any();
	out.parkBerthLoop = set.Has(CP::BUILD_LOOP) && def.customParams.find("eco_berth_x") != def.customParams.end();
	// spc_unit_builder: a mobile factory (Rules/Exp); the build arms of an engineer open over nothing
	const auto maker = def.customParams.find("spc_unit_builder");
	if (set.Has(CP::BUILD_OPEN) && maker != def.customParams.end() && (maker->second == "1" || maker->second == "true")) out.productPad = in.P("pad");
}

// Cargo clamps, a deck lift and hatches only move what is drawn: a track that would take a muzzle, a turret, a cargo place or a pad along is
// left out, so that such a clip cannot change a match.
void CKT1UnitScript::KeepClear(const UnitDef& def, const Definition& d, CP::Clip& clip, const char* name) {
	const auto& parts = def.LoadModel()->pieceObjects;
	std::vector<int> read;
	for (const auto* list : {&d.attachPoints, &d.attachMedium, &d.attachLarge}) read.insert(read.end(), list->begin(), list->end());
	for (const WeaponDef& w : d.weapons) {
		for (const int p : {w.turret, w.barrel, w.yaw, w.yaw2, w.pitch, w.aimFrom, w.muzzle}) if (p != d.base) read.push_back(p);
		read.insert(read.end(), w.muzzles.begin(), w.muzzles.end());
	}
	// the places Carry::SlotPos reads: dock_01.., and pad1.. where that one is missing
	const auto named = [&](const std::string& n) {
		const auto at = std::find_if(parts.begin(), parts.end(), [&](const S3DModelPiece* p) { return p->name == n; });
		return at != parts.end() ? static_cast<int>(at - parts.begin()) : -1;
	};
	constexpr int SLOTS = 32;   // DESIGN: more than any deck has
	for (int k = 1; k <= SLOTS; ++k) {
		const int dock = named(US::DockName(k));
		read.push_back(dock >= 0 ? dock : named("pad" + std::to_string(k)));
	}
	std::erase_if(clip.tracks, [&](const CP::Track& t) {
		const bool carries = std::any_of(read.begin(), read.end(), [&](int piece) {
			if (piece < 0) return false;
			for (const S3DModelPiece* p = parts[piece]; p != nullptr; p = p->parent) if (p == parts[t.piece]) return true;
			return false;
		});
		if (carries) LOG_L(L_WARNING, "[KT1] UnitScript: %s: %s moves %s, which carries a muzzle or a cargo place; that track is left out", def.name.c_str(), name, parts[t.piece]->name.c_str());
		return carries;
	});
}

// the clips that run beside it (Core/UnitAnim/LayerClips.h), after everything else is read: which one the unit has use for, and how
// it is driven
void CKT1UnitScript::ReadLayers(const UnitDef& def, const DefReader& in, Definition& out) {
	namespace LC = UA::LayerClips;
	LC::Set& set = out.layers;
	const std::string cls = in.desc.Str("cls");
	if (const auto file = def.customParams.find("clips"); file != def.customParams.end()) {
		ReadClips(file->second, in.scale, LC::NAMES, false, [&](const std::string& n) { return in.P(n); }, set.clips.data());
		// DESIGN: T1 X has a segmented antenna instead of spin1. Only its authored loop may use this empty slot.
		if (def.name == "t1_radar_x" && cls == "radar" && out.sensorSpin && out.sensor && out.sensorPiece < 0 &&
		    in.P("radar_tentacle_rig") >= 0 && !set.clips[LC::ACTIVATE].Active() && !def.customParams.contains("clip_activate")) {
			constexpr const char* IDLE[] = {"Idle"};
			CP::Clip idle;
			ReadClips(file->second, in.scale, IDLE, false, [&](const std::string& n) { return in.P(n); }, &idle);
			CP::Clip& upgrade = set.clips[LC::UPGRADE];
			// The loop turns segments 2..8 in X and Z. Upgrade bends 1..8 in X only.
			constexpr int SEGMENTS = 8;   // DESIGN: radar_tentacle_rig
			bool fits = idle.Active() && idle.loop && idle.tracks.size() == 2 * (SEGMENTS - 1) &&
			            upgrade.Active() && !upgrade.loop && upgrade.tracks.size() == SEGMENTS;
			for (int k = 1; fits && k <= SEGMENTS; ++k) {
				const std::string segment = "arm1_" + std::to_string(k);
				const int x = in.P(segment + "_x");
				fits = CP::Find(upgrade, x, 0, true) != nullptr;
				if (k > 1) fits = fits && CP::Find(idle, x, 0, true) && CP::Find(idle, in.P(segment), 2, true);
			}
			if (fits) {
				// Fade idle-only bends to bind pose on takeover. Append so older Upgrade blend offsets keep their indices.
				for (const CP::Track& t : idle.tracks)
					if (t.axis == 2) upgrade.tracks.push_back({t.piece, t.axis, true, {{0.0f, 0.0f}}});
				set.clips[LC::ACTIVATE] = std::move(idle);
				out.radarIdle = true;
			}
		}
		// idle_clip: the model's Idle loop runs while the unit works
		if (in.desc.Is1("idle_clip") && !set.clips[LC::ACTIVATE].Active()) {
			constexpr const char* IDLE[] = {"Idle"};
			ReadClips(file->second, in.scale, IDLE, false, [&](const std::string& n) { return in.P(n); }, &set.clips[LC::ACTIVATE]);
			out.idleLoop = set.clips[LC::ACTIVATE].Active();
			// the Upgrade clip has the unit alone: it takes home what only the loop bends (T2-RADAR-X sways sideways, its Upgrade only nods)
			if (CP::Clip& upgrade = set.clips[LC::UPGRADE]; out.idleLoop && upgrade.Active())
				for (const CP::Track& t : set.clips[LC::ACTIVATE].tracks)
					if (CP::Find(upgrade, t.piece, t.axis, t.turn) == nullptr) upgrade.tracks.push_back({t.piece, t.axis, t.turn, {{0.0f, 0.0f}}});
		}
		// Only a complete radar rig with its own mast clip can replace the PM thread. Keep spin1 in both clips.
		if (out.hasRadar && !out.spinners && !set.clips[LC::ACTIVATE].Active() && !def.customParams.contains("clip_activate")) {
			constexpr const char* MAST[] = {"RadarDeploy"};
			CP::Clip mast;
			ReadClips(file->second, in.scale, MAST, false, [&](const std::string& n) { return in.P(n); }, &mast);
			const UA::RadarClip::Head head{in.P("lift"), in.P("tilt"), in.P("feed"),
				{in.P("slide1"), in.P("slide2"), in.P("slide3"), in.P("slide4"), in.P("slide5"), in.P("slide6")}};
			if (UA::RadarClip::Fits(mast, out.radar, head)) {
				set.clips[LC::ACTIVATE] = std::move(mast);
				out.radarClip = true;
				out.hasRadar = false;
			}
		}
	}
	// an Open clip that is the unit's weapon unpacking or its arm folding out is the main clip of that job
	CP::Clip& open = set.clips[LC::OPEN];
	const bool unpacks = cls == "counter" || std::any_of(out.weapons.begin(), out.weapons.end(), [](const WeaponDef& w) { return w.shot.unpack; });
	const auto adopt = [&](CP::Role role) {
		if (!out.roleClips.Has(role)) out.roleClips.clips[role] = std::move(open);
		open = {};
	};
	if (open.Active() && !open.loop) {
		if (def.customParams.find("spc_egg_unit") != def.customParams.end()) open = {};   // the Exp rule opens an egg (KT1Exp.cpp PoseEgg)
		else if (unpacks) adopt(CP::UNPACK);
		else if (cls == "engstn") {
			adopt(CP::BUILD_OPEN);
			// PARITY: XEB0104_script.lua: the arm points at the work once it is out
			out.roleClips.aims = std::any_of(out.roleClips.clips[CP::BUILD_OPEN].tracks.begin(), out.roleClips.clips[CP::BUILD_OPEN].tracks.end(),
				[&](const CP::Track& t) { return t.piece >= 0 && (t.piece == out.work.armYaw || t.piece == out.work.arm); });
			out.foldsWhenPaused = in.desc.Str("fac") == "arach";
		}
		out.hasRoleClips = out.roleClips.Any();
	}
	if (out.hasRam) open = {};   // DESIGN: Ram.h plays the same stroke, with its flash and its sound
	if (!def.IsFactoryUnit()) set.clips[LC::FINISH_LAND] = {};
	else if (const auto clips = def.customParams.find("clips"); def.IsImmobileUnit() && !set.clips[LC::FINISH_LAND].Active() && clips != def.customParams.end()) {
		// DESIGN: a factory whose original has no FinishBuildLand must not hold its product for one. Its launch shuttle only follows an aircraft out
		constexpr const char* LAUNCH[] = {"Launch"};
		ReadClips(clips->second, in.scale, LAUNCH, false, [&](const std::string& n) { return in.P(n); }, &set.clips[LC::FINISH_LAND]);
		out.launches = set.clips[LC::FINISH_LAND].Active();
	}
	if (!def.canfly) set.clips[LC::LAND] = set.clips[LC::TAKE_OFF] = {};
	KeepClear(def, out, set.clips[LC::CARGO], LC::NAMES[LC::CARGO]);
	KeepClear(def, out, set.clips[LC::DECK], LC::NAMES[LC::DECK]);
	// what a spinner turns stays the spinner's; the clip only moves that piece
	std::vector<std::pair<int, int>> spins;
	for (size_t i = 0; i < out.spinPieces.size(); ++i) if (out.spinners) spins.emplace_back(out.spinPieces[i], out.spinAxes[i]);
	if (out.sensor || out.hasRadar) spins.emplace_back(out.sensorPiece, 1);   // DESIGN: the engine's y axis
	for (int role = 0; role < LC::N_ROLE; ++role) {
		CP::Clip& clip = set.clips[role];
		for (const auto& [piece, axis] : spins) std::erase_if(clip.tracks, [&](const CP::Track& t) { return t.turn && t.piece == piece && t.axis == axis; });
		if (!clip.Active()) continue;
		LC::Drive& drive = set.drives[role];
		switch (role) {
			case LC::ACTIVATE: drive = clip.loop ? LC::Drive::LOOP : (LC::EndsAtRest(clip) ? LC::Drive::ONCE : LC::Drive::HELD); break;
			// an armed structure opens at its first target, and stays open
			case LC::OPEN: drive = clip.loop ? LC::Drive::LOOP : ((!out.weapons.empty() && def.IsImmobileUnit()) ? LC::Drive::ONCE : LC::Drive::HELD); break;
			case LC::PERM_OPEN: drive = LC::Drive::ONCE; break;
			case LC::WATER:
			case LC::FINISH_LAND:
			case LC::TRANSFORM:
			case LC::CARGO:
			case LC::DECK: drive = LC::Drive::HELD; break;
			default: drive = LC::Drive::OWN; break;
		}
	}
	// customParams clip_activate: "none", the original never plays it; "built", it runs with the end of the unit's own construction
	if (const auto how = def.customParams.find("clip_activate"); how != def.customParams.end() && set.Has(LC::ACTIVATE)) {
		if (how->second == "none") { set.clips[LC::ACTIVATE] = {}; set.drives[LC::ACTIVATE] = LC::Drive::NONE; }
		else if (how->second == "built") set.drives[LC::ACTIVATE] = LC::Drive::BUILT;
	}
	// customParams clip_transform_s: the seconds it takes in play, where the original's differs from the clip's own length
	if (const float s = Param(def.customParams, "clip_transform_s", 0.0f); s > 0) set.paces[LC::TRANSFORM] = set.clips[LC::TRANSFORM].seconds / s;
	if (!set.Has(LC::LAND)) set.drives[LC::TAKE_OFF] = LC::Drive::NONE;
	if (!set.Has(LC::FOLD)) set.drives[LC::UNFOLD] = LC::Drive::NONE;
	if (set.Has(LC::WATER) || set.Has(LC::TRANSFORM)) out.unit.transDeg = 0;   // the clip folds the running gear, not the generic pose too
	// customParams fired_pieces "missile:clamp missile:clamp": what a salvo takes with it, in the order it goes, and what holds each
	for (size_t i = 0; i < out.weapons.size() && out.carried.empty(); ++i) {
		const Params& cp = def.GetWeapon(i).def->customParams;
		const auto it = cp.find("fired_pieces");
		if (it == cp.end()) continue;
		std::istringstream list(it->second);
		for (std::string word; list >> word; ) {
			const size_t cut = word.find(':');
			const int missile = in.P(word.substr(0, cut));
			if (missile < 0) continue;   // a model without it
			out.carried.push_back(missile);
			out.clamps.push_back(cut != std::string::npos ? in.P(word.substr(cut + 1)) : -1);
		}
		if (!out.carried.empty()) out.reloadWeapon = static_cast<int>(i);
	}
	if (out.weapons.empty()) set.drives[LC::RELOAD] = LC::Drive::NONE;
	// the descriptor's hatches: the one over each tube
	const auto clipFile = def.customParams.find("clips");
	if (const std::string hatches = in.desc.Str("hatches"); !hatches.empty() && clipFile != def.customParams.end()) {
		constexpr const char* HATCH[] = {UA::Hatches::NAME};
		UA::Hatches::Rig rig;
		ReadClips(clipFile->second, in.scale, HATCH, false, [&](const std::string& n) { return in.P(n); }, &rig.clip);
		KeepClear(def, out, rig.clip, UA::Hatches::NAME);
		UA::Hatches::Read(rig, hatches, out.weapons.size(), [&](const std::string& n) { return in.P(n); });
		if (rig.Active()) out.hatches = std::move(rig);
	}
	out.hasLayers = set.Any() || !out.carried.empty();
	out.settles = KT1::SettleApi::Settles(def.id);
	out.settleLight = out.settles ? in.P("lamp1") : -1;
	if (const float rise = KT1::SettleApi::RiseSeconds(def.id), clip = set.clips[LC::ACTIVATE].seconds; out.settles && set.Has(LC::ACTIVATE) && math::fabs(rise - clip) > 0.01f)   // DESIGN: under one step
		LOG_L(L_WARNING, "[KT1] UnitScript: %s rises for %.2f s before it drives, its Activate clip takes %.2f s", def.name.c_str(), rise, clip);
}

// pm/work.lua Init, pm/link.lua, pm/ram.lua, pm/radar.lua, pm/death.lua Init
void CKT1UnitScript::ReadLooks(const UnitDef& def, const DefReader& in, Definition& out) {
	const US::Desc& D = in.desc;
	const float h = out.unit.h;
	if (!def.canmove && !def.canfly) {
		for (const auto& [name, piece] : in.pieces) {
			const int group = name != "base" ? StageGroup(name) : 0;
			if (group == 0) continue;
			out.stage.pieces.push_back(piece);
			out.stage.groups.push_back(group);
		}
	}
	const std::string work = D.Str("a_work");
	out.hasWork = work != "none" || out.builder;
	UA::WorkSaved& W = out.work;
	out.armLimits.yaw = Rad(std::clamp(Param(def.customParams, "anm_arm_yaw_range", 180.0f), 0.0f, 180.0f));
	out.armLimits.pitch = Rad(std::clamp(Param(def.customParams, "anm_arm_pitch_range", 90.0f), 0.0f, 90.0f));
	out.hatchery = KT1::IsHatchery(def);
	if (out.hatchery) out.armLimits = UA::Work::HatcheryLimits(out.armLimits);
	W.armYaw = in.P("arm_yaw"); W.arm = in.P("arm"); W.act = in.P("act1");
	if (work == "arm_emit" && in.P("arm_yaw_r") >= 0 && in.P("arm_r") >= 0) {
		out.secondArmYaw = in.P("arm_yaw_r");
		out.secondArm = in.P("arm_r");
		if (in.P("arm_yaw_c") >= 0 && in.P("arm_c") >= 0) {
			out.thirdArmYaw = in.P("arm_yaw_c");
			out.thirdArm = in.P("arm_c");
		}
	}
	if (out.hatchery) {
		if (in.P("arm_yaw_b") >= 0 && in.P("arm_b") >= 0) {
			out.secondArmYaw = in.P("arm_yaw_b");
			out.secondArm = in.P("arm_b");
		}
		out.hasFoldArm = true;
		for (int k = 0; k < UA::FoldArm::N_PIECE; ++k) {
			out.foldArm[k] = in.P(UA::FoldArm::NAMES[k]);
			out.hasFoldArm = out.hasFoldArm && out.foldArm[k] >= 0;   // an incomplete arm stays folded
		}
	}
	const auto model = def.customParams.find("art_model");
	if (model != def.customParams.end() && UA::RaisedArm::Model(model->second)) {
		for (const char* suffix : UA::RaisedArm::SUFFIXES) {
			std::array<int, UA::RaisedArm::N_PIECE> arm{};
			for (int k = 0; k < UA::RaisedArm::N_PIECE; ++k) arm[k] = in.P(std::string(UA::RaisedArm::NAMES[k]) + suffix);
			if (std::all_of(arm.begin(), arm.end(), [](int p) { return p >= 0; })) out.raisedArms.push_back(arm);
		}
		out.ramBody = in.P(UA::RaisedArm::RAM_BODY);
		out.ramRod = in.P(UA::RaisedArm::RAM_ROD);
	}
	ReadRoleClips(def, in, out);
	if (work == "pad_build" && !out.hatchery && !D.Is1("a_armfix")) ReadFactoryArms(def, in, out);
	W.kind = (work.empty() || work == "none") ? UA::WKD_NONE : (work == "dock_service" ? UA::WKD_DOCK : (work == "pad_build" ? UA::WKD_PAD : UA::WKD_OTHER));
	out.buildS = std::max(0.0f, static_cast<float>(D.Num("a_build_s", 0)));   // anim-open-clips: the unit's build clip length
	W.armfix = D.Is1("a_armfix"); W.prel = D.Is1("a_prel"); W.wcyc = D.Is1("a_wcyc"); W.h = h;
	// 22-004: CFactory::UpdateBuild aligns the product to its exit. Only animate a
	// continuous turn when explicitly requested, or it fights that heading every tick.
	W.pspin = D.Is1("a_pspin");
	UA::FuncSpec& F = out.func.d;
	const std::string open = D.Str("a_open", "none");
	F.open = open == "none" ? UA::FN_OPEN_NONE : (open == "opens_once" ? UA::FN_OPEN_ONCE : UA::FN_OPEN_FUNCTION);
	F.actv = D.Is1("a_actv"); F.depl = D.Is1("a_depl"); F.lights = D.Is1("a_lights") || !out.gaugeBars.empty(); F.dock = work == "dock_service"; F.wcyc = W.wcyc;
	F.carrier = D.Is1("a_carrier"); F.cpose = D.Is1("a_cpose"); F.gear = D.Is1("a_gear"); F.h = h;
	out.padPiece = in.P(D.Str("pad_piece"));
	out.orbitBase = def.customParams.contains("kt1_orbitbase_child");
	F.openS = std::max(0.0f, static_cast<float>(D.Num("a_open_s", 0)));   // anim-open-clips: the unit's open clip length
	out.holdS = std::max(0.0f, static_cast<float>(D.Num("a_hold_s", 0)));
	// a model with a "missile" piece has its door halves moved by the Silo rule, and t2_tml_x turns its own lids
	out.launchDoor = F.open == UA::FN_OPEN_FUNCTION && in.P("missile") < 0 && def.name != "t2_tml_x";
	static constexpr const char* FUNC[UA::N_FUNC_PIECE] = {"door1", "act1", "dep1", "lamp1", "cdoor", "gear1", "gear2"};
	for (int k = 0; k < UA::N_FUNC_PIECE; ++k) out.func.pieces[k] = in.P(FUNC[k]);
	if (out.func.pieces[UA::FP_GEAR1] < 0) out.func.pieces[UA::FP_GEAR2] = -1;   // the Lua list ends at its first missing piece
	for (const US::GearLeg& leg : F.gear ? US::ReadGearLegs(D.Str("gear_legs")) : std::vector<US::GearLeg>{}) {
		if (in.P(leg.name) < 0) LOG_L(L_WARNING, "[KT1] UnitScript: gear_legs names no piece %s", leg.name.c_str());
		else out.gearParts.push_back({in.P(leg.name), leg.axis, Rad(leg.down), Rad(leg.up)});
	}
	if (!out.gearParts.empty()) {
		out.func.pieces[UA::FP_GEAR1] = out.func.pieces[UA::FP_GEAR2] = -1;
		out.gearLift = D.Num("gear_lift", 0) * in.scale;
	}
	out.hasFunc = F.open != UA::FN_OPEN_NONE || F.actv || F.depl || F.lights || F.carrier || F.cpose || F.gear;
	out.upgrade = D.Is1("a_upg");
	const std::string sensor = D.Str("a_sensor");
	out.sensor = sensor != "none" && D.Num("radar", 0) != 1;
	out.sensorSpin = sensor == "spin";
	out.sensorPiece = in.First({in.P("spin1"), in.P("sensor_head")});
	out.upgradePiece = in.P("upg1");
	{   // the switch the def names says what stops a structure's parts, and a mobile shield generator's
		namespace TC = KT1::Core::Toggles;
		const auto kinds = def.customParams.find("spc_toggles");
		uint32_t caps = kinds != def.customParams.end() ? TC::MaskFromKinds(kinds->second) : 0;
		// other mobile units with a switch (personal shields, sonar ships) carry parts it does not run
		// PARITY: units/UEL0307/UEL0307_script.lua OnShieldDisabled stops its rotor
		const bool generator = def.ident.Is(KT1::Core::Ident::Domain::Land, KT1::Core::Ident::Role::Shield);
		if (!def.IsImmobileUnit()) caps = generator && TC::Test(caps, TC::Cap::Shield) ? caps : 0;
		const auto point = def.customParams.find("eco_needs_point");
		if (TC::Test(caps, TC::Cap::Production) && point != def.customParams.end() && point->second == "1") {
			out.parts = UA::Misc::Parts::Extractor;
			out.partsStopInUpgrade = D.Str("fac") != "arach";
		}
		else if (TC::Test(caps, TC::Cap::Shield)) out.parts = UA::Misc::Parts::Shield;
		else if (TC::Test(caps, TC::Cap::Intel) || TC::Test(caps, TC::Cap::Stealth)) out.parts = UA::Misc::Parts::Intel;
	}
	std::vector<US::Spinner> spins = D.spins;
	for (US::Spinner& more : US::ReadSpinParts(D.Str("spin_parts"))) spins.push_back(std::move(more));
	for (const US::Spinner& s : spins) {
		if (out.sensorSpin && out.sensorPiece >= 0 && in.P(s.name) == out.sensorPiece) continue;   // the sensor turns that one
		out.spinPieces.push_back(in.P(s.name));
		out.spinAxes.push_back(s.axis);
		out.spinRads.push_back(Rad(s.dps));
	}
	out.spinners = !out.spinPieces.empty();
	out.dock = F.dock;
	for (int k = 0; k < UA::Misc::N_CRANE; ++k) {
		out.craneYaw[k] = in.P("arm_yaw" + std::to_string(k + 1));
		out.craneArm[k] = in.P("arm" + std::to_string(k + 1));
	}
	if (out.dock) {   // the pads' models lay their arms and places out differently: each crane's way is read from its model
		const S3DModel* model = def.LoadModel();
		for (int k = 0; model != nullptr && k < UA::Misc::N_CRANE; ++k) {
			const int yaw = out.craneYaw[k], tool = in.P(k == 0 ? "nano" : "nano" + std::to_string(k + 1)), pad = in.P("pad" + std::to_string(k + 1));
			if (yaw < 0 || tool < 0 || pad < 0) { out.craneWays.clear(); break; }
			const float3 pivot = model->pieceObjects[yaw]->goffset;
			const float3 reach = model->pieceObjects[tool]->goffset - pivot, place = model->pieceObjects[pad]->goffset - pivot;
			out.craneWays.push_back(UA::Misc::WayOf(reach.x, reach.z, place.x, place.z, [](float y, float x) { return math::atan2(y, x); }));
		}
	}
	out.hasMisc = out.upgrade || out.sensor || out.spinners || out.dock;
	out.needsOperating = out.sensor || F.actv || F.lights;
	if (D.Other("a_shield")) {
		out.hasShield = true;
		out.shield = in.P("shield");
		out.shieldIdle = Param(def.customParams, "anm_shield_idle_opacity", out.shieldIdle);
		out.shieldLife = Param(def.customParams, "anm_shield_impact_life", out.shieldLife);
	}
	static constexpr const char* RAM[UA::N_RAM_PIECE] = {"ram", "ring_hot", "band_hot", "ring_glow", "band_glow"};
	for (int k = 0; k < UA::N_RAM_PIECE; ++k) out.ram.pieces[k] = in.P(RAM[k]);
	out.hasRam = D.Num("ram", 0) == 1 && out.ram.pieces[UA::RP_RAM] >= 0;
	static constexpr const char* RADAR[UA::N_RADAR_PIECE] = {"mast1", "mast2", "mast3", "spin1", "petal1", "petal2", "petal3", "petal4", "petal5", "petal6"};
	out.hasRadar = D.Num("radar", 0) == 1;
	for (int k = 0; k < UA::N_RADAR_PIECE; ++k) {
		out.radar.pieces[k] = in.P(RADAR[k]);
		out.hasRadar = out.hasRadar && out.radar.pieces[k] >= 0;   // an incomplete model has no animation
	}
	out.hasLink = D.Num("link", 0) == 1;
	for (int k = 0; k < UA::N_LINK_PIECE; ++k) out.link.pieces[k] = in.P(UA::Link::PIECE_NAMES[k]);
	if (const int east = in.P(UA::Link::PIECE_NAMES[1]); east >= 0) UA::Link::EastIsEast(out.link, in.modelX[east]);
	out.link.cell = UA::Link::Cell(def.xsize);
	const std::string cls = D.Str("a_dclass", "burst");
	out.deathClass = cls == "burst" ? UA::DC_BURST : (cls == "crash" ? UA::DC_CRASH : (cls == "topple" ? UA::DC_TOPPLE
		: (cls == "collapse" ? UA::DC_COLLAPSE : UA::DC_SINK)));
	out.deathVariants = static_cast<int>(D.Num("a_dvar", 0));
	ReadLayers(def, in, out);
}
