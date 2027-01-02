/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule IntelCoverage: its values (gamedata/kt1/intelcoverage.lua), its place (the pass "Intel coverage", the name the fakes' filter
// keeps), the fake units of jammers (REQ SPC-006) and the orders an army may give about what it does not see.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Draw/VisionOverlay/VisionFogApi.h"   // KT1 lint: allow sim-draw-include the army's remembered structures, told that one is gone
#include "Game/KT1/Core/Intel/IntelRecharge.h"
#include "Game/KT1/Core/Targeting/FalseContact.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/PlacedAsk.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameRule.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageRule.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Rendering/Units/SupComGhosts.h"   // KT1 lint: allow sim-draw-include the army's remembered structures, told that one is gone
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Objects/SolidObject.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/MathConstants.h"
#include "System/SpringMath.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace IC = Core::IntelCoverage;

namespace {

constexpr const char* PASS = "Intel coverage";
constexpr int LAYER = -5;                   // DESIGN: the gadget's layer
constexpr const char* BLIP = "spc_blip";
constexpr float ERROR_SIZE = 64;            // DESIGN (int_coverage.lua): the armies' radar error size, multiplier 1
constexpr float HALF = 0.5f;                // DESIGN: round half up
// the radii of gamedata/int_radii.lua
constexpr const char* RADIUS_KEYS[] = {"vision", "water_vision", "radar", "sonar", "omni", "stealth_radar", "stealth_sonar", "cloak_field"};

const std::string* Text(const UnitDef& def, const char* key) {
	const auto it = def.customParams.find(key);
	return it != def.customParams.end() ? &it->second : nullptr;
}
bool Yes(const UnitDef& def, const char* key) {
	const std::string* s = Text(def, key);
	return s != nullptr && *s == "1";
}
float Number(const UnitDef& def, const std::string& key) {   // 0: none
	const std::string* s = Text(def, key.c_str());
	return s != nullptr ? std::strtof(s->c_str(), nullptr) : 0.0f;
}
float SyncedCos(float a) { return math::cos(a); }   // the engine's trig, as the Lua's math library takes it
float SyncedSin(float a) { return math::sin(a); }
size_t KindNamed(const char* name) {
	for (size_t k = 0; k < IC::KINDS; ++k) if (std::string(IC::KIND_NAME[k]) == name) return k;
	return IC::KINDS;
}

// an order about one unit its army may not know
bool Targeted(int32_t cmd) { return cmd == CMD_ATTACK || cmd == CMD_MANUALFIRE || cmd == CMD_CAPTURE || cmd == CMD_RECLAIM || cmd == CMD_GUARD; }

// A jammer may turn or change size without changing position. Keep its fake's pose and pick volume current.
void RefreshFake(CUnit& fake, const CUnit& jammer, const std::array<float, 2>& offset) {
	const float radius = std::max(1.0f, jammer.radius), height = std::max(1.0f, jammer.height);
	if (radius != fake.radius || height != fake.height) {
		const bool resized = radius != fake.radius;
		if (resized) quadField.RemoveUnit(&fake);
		fake.SetRadiusAndHeight(radius, height);  // KT1 lint: allow direct-write the jammer's size
		if (resized) quadField.MovedUnit(&fake);
	}
	if (fake.frontdir != jammer.frontdir || fake.updir != jammer.updir) {
		fake.SetDirVectors(jammer.ComposeMatrix(jammer.pos));  // KT1 lint: allow direct-write copy the jammer's orientation
		fake.SetHeadingFromDirection();  // KT1 lint: allow direct-write derived heading
		fake.UpdateMidAndAimPos();      // KT1 lint: allow direct-write refresh after rotation
	}
	// IN2: a gun aims at the jammer's own target point, moved by the offset
	const float3 mid = jammer.relMidPos, aim = jammer.relAimPos;
	if (mid != static_cast<float3>(fake.relMidPos) || aim != static_cast<float3>(fake.relAimPos)) {
		fake.SetMidAndAimPos(mid, aim, true);  // KT1 lint: allow direct-write the jammer's own points
		quadField.VolumeChanged(&fake);
	}
	const auto [at, speed] = Core::Targeting::FalseMoves(static_cast<float3>(jammer.pos), static_cast<float3>(jammer.speed), offset);
	if (static_cast<float3>(fake.pos) != at) Doors::PlaceAt(fake, at.x, at.y, at.z);
	fake.SetVelocityAndSpeed(speed);  // KT1 lint: allow direct-write the jammer's movement
}

} // namespace

void IntelCoverage::ReadValues(const LuaTable& t) {
	const LuaTable v = t.SubTable("values");
	configValues.Read([&](const char* name, float fallback) { return v.GetFloat(std::string(name), fallback); });
	const LuaTable off = t.SubTable("jam_off");
	for (int i = 1; i <= off.GetLength(); ++i) jamOff.insert(off.GetString(i, ""));
	const LuaTable spoof = t.SubTable("spoof_of");
	for (int i = 1; i <= spoof.GetLength(); ++i) spoofOf[spoof.SubTable(i).GetString("code", "")] = spoof.SubTable(i).GetFloat("d", 0);
}

IC::Def IntelCoverage::DefOf(const UnitDef& ud) const {
	IC::Def d;
	// 12-061: a marker carries only its assigned radii. Its stealth flags do not grant neighbours a field.
	if (ud.name == "spc_vision_point") return d;
	for (const char* key : RADIUS_KEYS) {
		const float r = Number(ud, std::string("int_") + key);
		if (const size_t k = KindNamed(key); k < IC::KINDS && r > 0) d.r[k] = r;
	}
	// without the parameter the engine's distance stands in; a parameter of 0 means none
	if (Text(ud, "int_vision") == nullptr && ud.losRadius > 0) d.r[IC::VISION] = ud.losRadius / elmosPerMu;
	if (Text(ud, "int_radar") == nullptr && ud.radarRadius > 0) d.r[IC::RADAR] = static_cast<float>(ud.radarRadius) / elmosPerMu;
	if (Text(ud, "int_sonar") == nullptr && ud.sonarRadius > 0) d.r[IC::SONAR] = static_cast<float>(ud.sonarRadius) / elmosPerMu;
	d.floater = ud.floatOnWater || Yes(ud, "int_ship");
	d.hover = Yes(ud, "int_hover");
	d.canMove = ud.canmove && !ud.IsBuildingUnit();
	d.air = ud.canfly;
	d.onoff = ud.onoffable;
	// PARITY:12-057, DS-000229 seconds, the def's ReactivateTime
	d.react = Text(ud, "kt1_intel_reactivate_s") == nullptr ? Core::Intel::REACTIVATE_DEFAULT_S : std::max(0.0f, Number(ud, "kt1_intel_reactivate_s"));
	d.radarStealth = Yes(ud, "int_stealth_radar_self");   // 12-013 DESIGN: our own key names, set by the unit data
	d.sonarStealth = Yes(ud, "int_stealth_sonar_self");
	d.cloak = Yes(ud, "int_cloak");
	// StillHide writes the live int_cloak flag without a permanent cloak or player toggle.
	d.mayCloak = ud.canCloak || d.cloak || Yes(ud, "int_cloak_param") || Yes(ud, "kt1_stillhide_on");
	const std::string* code = Text(ud, "eco_code");
	int32_t fakes = static_cast<int32_t>(std::floor(Number(ud, "spc_jam_blips") + HALF));
	if (code != nullptr && jamOff.count(*code) > 0 && Text(ud, "spc_jam_enhancement") == nullptr) fakes = 0;   // an upgrade's jammer has its own gate
	const bool jams = Text(ud, "spc_jam_radius") != nullptr;
	if (jams && fakes > 0) {
		d.jamRadius = Number(ud, "spc_jam_radius");
		if (d.jamRadius > 0) {
			d.jamRadiusMin = std::clamp(Number(ud, "spc_jam_radius_min"), 0.0f, d.jamRadius);
			d.fakes = fakes;
		}
	}
	d.spoof = IC::NONE;
	if (const float spoof = Number(ud, "int_spoof"); spoof > 0) {
		d.spoofs = true;
		d.spoof = spoof;
	} else if (jams) {
		d.spoofs = d.spoofAsJammer = true;
		const auto own = code != nullptr ? spoofOf.find(*code) : spoofOf.end();
		if (own != spoofOf.end()) d.spoof = own->second;
	}
	return d;
}

void IntelCoverage::HandDefs() {
	std::vector<IC::Def> defs(unitDefHandler->NumUnitDefs() + 1);
	for (size_t id = 1; id < defs.size(); ++id)
		if (const UnitDef* ud = unitDefHandler->GetUnitDefByID(static_cast<int>(id))) defs[id] = DefOf(*ud);
	SetDefs(std::move(defs));
}

void IntelCoverage::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({PASS, LAYER, {"GameFrame", "UnitCreated", "UnitLoaded", "UnitUnloaded", "UnitDestroyed", "UnitGiven", "UnitPreDamaged",
		"AllowUnitTransportLoad", "AllowUnitTransport", "AllowCommand"}});
}

void IntelCoverage::RunPass(const std::string&, int f) {
	const ScopedTimer timer(hashString(TimerName().c_str()));
	if (!armed) {
		armed = true;   // also after a load: the engine does not save them
		// PARITY:IN2 (faf-re sim/ReconBlip.cpp:978-997): a contact stands exactly on its unit. Without the grid the engine's own
		// radar error has to go as well, or every contact would wander.
		const float error = state.values.On(IC::V::ContactSnap) ? ERROR_SIZE : 0.0f;
		for (int a = 0; a < teamHandler.ActiveAllyTeams(); ++a) losHandler->SetAllyTeamRadarErrorSize(a, error);
		if (error <= 0) losHandler->SetBaseRadarErrorSize(0);
		losHandler->SetBaseRadarErrorMult(1);
	}
	const UnitDef* blip = unitDefHandler->GetUnitDefByName(BLIP);
	const std::vector<JamAction> jam = Begin(f);
	if (blip != nullptr) {
		for (const JamAction& a : jam) {
			if (a.place) PlaceFakes(a.unit, *blip);
			else RemoveFakes(a.unit);
		}
	}
	FollowFakes();
	const std::vector<Note> list = Run(f, !jam.empty() && blip != nullptr);
	for (const Note& n : list) {
		if (n.share) {
			SupComGhosts::Share(n.from, n.army, n.unit);
			continue;
		}
		SupComGhosts::Remove(n.army, n.unit);
		VisionFogApi::GhostGone(n.army, n.unit);
	}
	if (!blipWatches.empty()) FlushBlips();
}

// ------------------------------------------------------------------ the fake units

void IntelCoverage::Hide(int32_t fake) {
	CUnit* u = unitHandler.GetUnit(fake);
	if (u == nullptr) return;
	u->engineDrawMask = 0;   // KT1 lint: allow direct-write never drawn as a model: a radar contact is an icon only. Draw state
	u->noMinimap = true;     // KT1 lint: allow direct-write the minimap's own units leave it out. Draw state
}

void IntelCoverage::PlaceFakes(int32_t jammer, const UnitDef& blip) {
	const CUnit* j = unitHandler.GetUnit(jammer);
	if (j == nullptr) return;
	const IC::Def& d = state.DefOf(j->unitDef->id);
	const float x = j->pos.x, z = j->pos.z;
	const int32_t team = j->team;
	state.blips[jammer].clear();
	for (int32_t i = 0; i < d.fakes; ++i) {
		const float uRadius = gsRNG.NextFloat();   // DESIGN: the original's order: radius, angle, magnitude
		const float uAngle = gsRNG.NextFloat();
		const float uMagnitude = gsRNG.NextFloat();
		const std::array<float, 2> offset = IC::JamOffset(d.jamRadiusMin, d.jamRadius, elmosPerMu, uRadius, uAngle, uMagnitude,
			SyncedCos, SyncedSin);
		CUnit* b = Doors::Create(&blip, x, 0, z, 0, team);
		if (b == nullptr) continue;
		FakePlaced(b->id, jammer);
		Hide(b->id);
		// neutral for the engine's own searches; the targeting step and CWeapon::TestTarget go by its jammer (IN2, BodyOf)
		b->SetNeutral(true);                                  // KT1 lint: allow direct-write a fake is picked as a real contact is
		b->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);   // KT1 lint: allow direct-write SetUnitBlocking(b, false, false, false, true)
		b->UnBlock();                                         // KT1 lint: allow direct-write a fake blocks nothing
		b->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, false);   // KT1 lint: allow direct-write a fake stops no shot
		b->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_QUADMAPRAYS, true);    // KT1 lint: allow direct-write a fake is picked as a real contact
		if (const CUnit* from = unitHandler.GetUnit(jammer)) RefreshFake(*b, *from, offset);
		state.jamOffset[b->id] = offset;
		state.blips[jammer].push_back(b->id);
	}
}

// the fakes follow their jammer at the offset drawn when they were placed (the original's Refresh)
void IntelCoverage::FollowFakes() {
	for (const int32_t jammer : state.jamming) {
		const CUnit* j = unitHandler.GetUnit(jammer);
		const auto blips = state.blips.find(jammer);
		if (j == nullptr || blips == state.blips.end()) continue;
		for (const int32_t fake : blips->second) {
			CUnit* b = Doors::Unit(fake);
			const auto offset = state.jamOffset.find(fake);
			if (b == nullptr || offset == state.jamOffset.end()) continue;
			RefreshFake(*b, *j, offset->second);
		}
	}
}

void IntelCoverage::RemoveFakes(int32_t jammer) {
	const auto it = state.blips.find(jammer);
	if (it == state.blips.end()) return;
	const std::vector<int32_t> list = std::move(it->second);
	state.blips.erase(it);
	FakesGone(jammer);
	for (const int32_t b : list) {
		CUnit* u = Doors::Unit(b);
		if (u == nullptr) continue;
		if (EcoFrame* eco = EcoFrame::Find()) eco->NoRemains(b, true);
		Doors::Kill(*u, false, true);
	}
}

void IntelCoverage::Destroyed(int32_t unit) {
	RemoveFakes(unit);
	if (const auto of = state.fakeOf.find(unit); of != state.fakeOf.end()) {
		if (const auto list = state.blips.find(of->second); list != state.blips.end()) std::erase(list->second, unit);
		state.jamOffset.erase(unit);
	}
	UnitDestroyed(unit);
}

// ------------------------------------------------------------------ orders

// a target known from elsewhere gives no aim, but for a structure seen before. An attack on a false contact is one on the contact and
// goes with it (IN2, PARITY:faf-re ai/IAiCommandDispatchImpl.cpp:388-392, 722-729), by hand too; without a contact, on its spot
bool IntelCoverage::AllowOrder(CUnit& u, int32_t team, const Command& c, bool fromSynced) const {
	if (!fromSynced && Fakes::Is(&u)) return false;
	const int32_t cmd = c.GetID();
	if (!Targeted(cmd) || c.GetNumParams() != 1 || c.GetParam(0) >= static_cast<float>(unitHandler.MaxUnits())) return true;
	const CUnit* t = Doors::Unit(static_cast<int32_t>(c.GetParam(0)));
	if (t == nullptr) return true;
	if (Fakes::Is(t)) {
		if (cmd != CMD_ATTACK && cmd != CMD_MANUALFIRE) return false;
		if (!teamHandler.Ally(t->allyteam, u.allyteam) && (fromSynced || (t->losStatus[u.allyteam] & (LOS_INLOS | LOS_INRADAR)) != 0)) return true;
		Doors::Order(u, cmd, {t->pos.x, t->pos.y, t->pos.z}, c.GetOpts());
		return false;
	}
	if (fromSynced) return true;
	const int32_t army = teamHandler.AllyTeam(team);
	// a structure seen before may be attacked where it is remembered, as the original allows on a structure's recon blip
	return t->allyteam == army || (t->losStatus[army] & (LOS_INLOS | LOS_INRADAR)) != 0
	    || (t->unitDef->IsImmobileUnit() && (t->losStatus[army] & LOS_PREVLOS) != 0);
}

bool IntelCoverage::PassGone(const std::string& name, const UnitGone& gone) {
	Destroyed(gone.unit);
	return true;
}

bool IntelCoverage::PassBlow(const std::string&, Blow& blow) {
	if (Fakes::Is(Doors::Unit(blow.unit))) blow.damage = blow.push = 0;
	return true;
}

int IntelCoverage::PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) {
	constexpr int DEF = 1, TEAM = 2, CARGO = 3, SYNCED = 8;   // DESIGN: the call-ins' arguments after the first
	const int32_t id = luaL_checkint(L, first);
	if (callin == "UnitCreated") UnitCreated(id, luaL_checkint(L, first + DEF));
	else if (callin == "UnitLoaded" || callin == "UnitUnloaded") Unsettle(id);
	else if (callin == "UnitDestroyed") Destroyed(id);
	else if (callin == "UnitGiven") {
		RemoveFakes(id);   // a new set for the new owner
		UnitGiven(id);
	} else if (callin == "UnitPreDamaged") {
		if (!Fakes::Is(Doors::Unit(id))) return 0;
		lua_pushnumber(L, 0);
		lua_pushnumber(L, 0);
		return 2;          // DESIGN: damage, impulse
	} else if (callin == "AllowUnitTransportLoad" || callin == "AllowUnitTransport") {
		lua_pushboolean(L, !Fakes::Is(Doors::Unit(luaL_checkint(L, first + CARGO))));
		return 1;
	} else if (callin == "AllowCommand") {
		CUnit* u = Doors::Unit(id);
		if (u == nullptr) return 0;
		lua_pushboolean(L, AllowOrder(*u, luaL_checkint(L, first + TEAM), PlacedAsk::ReadCommand(L, first), lua_toboolean(L, first + SYNCED) != 0));
		return 1;
	}
	return 0;
}

OrderAnswer IntelCoverage::PassAllow(const std::string&, const OrderAsk& ask) {
	CUnit* u = Doors::Unit(ask.unit);
	return u == nullptr ? OrderAnswer::Nothing : OrderSays(AllowOrder(*u, ask.team, ask.order, ask.fromSynced));
}

} // namespace KT1
