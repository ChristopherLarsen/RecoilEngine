/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the development read of a native unit script's state (Spring.KT1.UnitScript.Probe). The acceptance driver
// of ANM-001 to ANM-005 (game LuaRules/Gadgets/dev_anm_accept.lua) reads it where it read the Lua scripts' probe channels
// (scripts/pm/*.lua ANM.get) before the scripts became native. Read only: nothing here changes the simulation; the probe-only
// records it reports are not saved (a loaded game starts them again).

#include "streflop_cond.h"
#include <algorithm>
#include <cmath>

#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptSim.h"
#include "Lua/LuaUtils.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"

using namespace KT1::UnitScripts;

namespace {

constexpr float PI_F = 3.14159265358979f;   // DESIGN: pi
constexpr float DEG = 180.0f / PI_F;         // DESIGN: radians to degrees

float WrapPi(float a) {
	while (a > PI_F) a -= 2.0f * PI_F;
	while (a < -PI_F) a += 2.0f * PI_F;
	return a;
}
void Num(lua_State* L, const char* key, float v) { lua_pushnumber(L, v); lua_setfield(L, -2, key); }
void Bool(lua_State* L, const char* key, bool v) { lua_pushboolean(L, v); lua_setfield(L, -2, key); }

} // namespace

void CKT1UnitScript::ProbeAim(int weapon, float pitch) {
	if (weapon < 0) return;
	if (probe.aimCalls.size() <= static_cast<size_t>(weapon)) { probe.aimCalls.resize(weapon + 1, 0); probe.aimPitch.resize(weapon + 1, 0.0f); }
	++probe.aimCalls[weapon];
	probe.aimPitch[weapon] = pitch;
}

void CKT1UnitScript::ProbeKicks(int weapon, const std::vector<int>& barrels) {
	if (weapon < 0) return;
	if (probe.kicks.size() <= static_cast<size_t>(weapon)) probe.kicks.resize(weapon + 1);
	if (probe.fired.size() <= static_cast<size_t>(weapon)) probe.fired.resize(weapon + 1, -1);
	probe.fired[weapon] = gs->GetLuaSimFrame();
	auto& k = probe.kicks[weapon];
	for (const int b : barrels) {
		if (b < 0) continue;
		if (k.size() <= static_cast<size_t>(b)) k.resize(b + 1, -1);
		k[b] = gs->GetLuaSimFrame();
	}
}

// One table of the script's state; the driver turns it into the probe names of the Lua scripts. Angles in degrees.
void CKT1UnitScript::Probe(lua_State* L) const {
	const Definition& d = *definition;
	const State& s = *state;
	const auto& U = s.unit;
	lua_newtable(L);
	Num(L, "native", 1);
	Bool(L, "animated", d.animated);
	// pm/loco.lua: the locomotion and body channels (as UnitAnim's State)
	Num(L, "phase", U.phase); Num(L, "rate", U.rate); Num(L, "cycle", U.cycle);
	Num(L, "side_l", U.sl); Num(L, "side_r", U.sr);
	Num(L, "pitch", U.pitch); Num(L, "roll", U.roll);
	Num(L, "trail", static_cast<float>(U.trailOn));
	Num(L, "wakes", static_cast<float>(U.wakes)); Num(L, "bubbles", static_cast<float>(U.bubbles));
	if (U.tilt && U.tiltDegSet) Num(L, "tilt_deg", U.tiltDeg);
	Num(L, "gear_down", U.gearDown ? 1.0f : 0.0f);
	Bool(L, "idle", U.sleeping);
	Num(L, "idle_ticks", static_cast<float>(U.idleTicks));
	lua_createtable(L, static_cast<int>(U.legOff.size()), 0);   // loco.leg[k] = (phase + offset k) % 1
	for (size_t i = 0; i < U.legOff.size(); ++i) { lua_pushnumber(L, U.legOff[i]); lua_rawseti(L, -2, static_cast<int>(i) + 1); }
	lua_setfield(L, -2, "leg_offsets");
	// pm/work.lua: build stages, functions, work, upgrade, sensor, shield piece
	Num(L, "stage", static_cast<float>(s.stage.s.probeStage)); Num(L, "hidden", static_cast<float>(s.stage.s.hidden));
	Num(L, "door", s.func.s.doorOpen); Num(L, "activate", s.func.s.actv); Num(L, "deploy", s.func.s.depl);
	Bool(L, "lights", s.func.s.lights);
	Num(L, "cargo_door", static_cast<float>(s.func.s.cargo)); Num(L, "carried_pose", static_cast<float>(s.func.s.carried));
	Num(L, "func_gear_down", static_cast<float>(s.func.s.gearDown));
	Bool(L, "has_func", d.hasFunc);
	Num(L, "work_state", static_cast<float>(s.work.w.state));   // work.lua X.state (WK_IDLE, WK_ACTIVE, WK_PAUSED)
	if (s.work.w.hasTarget) Num(L, "work_target", static_cast<float>(s.work.w.target));
	// Test the current pieces, not the requested pose. Build timing stays in the economy rule.
	const auto aligned = [&](int yaw, int pitch) {
		const auto* y = yaw >= 0 ? SafeGetPiece(yaw) : nullptr;
		const auto* p = pitch >= 0 ? SafeGetPiece(pitch) : nullptr;
		return y && KT1::Core::UnitAnim::Work::ArmAligned(WrapPi(y->GetRotation().y - probe.workYaw),
			p ? WrapPi(p->GetRotation().x - probe.workPitch) : 0.0f);
	};
	Bool(L, "work_on_target", probe.workAim && aligned(s.work.armYaw, s.work.arm)
		&& (d.secondArmYaw < 0 || aligned(d.secondArmYaw, d.secondArm)) && (d.thirdArmYaw < 0 || aligned(d.thirdArmYaw, d.thirdArm)));
	if (d.hasRoleClips && d.roleClips.Has(s.clip.role)) {   // the model's own clip: clip = { role, time, seconds, play_s, dir }
		namespace CP = KT1::Core::UnitAnim::ClipPlayer;
		const CP::Clip& clip = d.roleClips.clips[s.clip.role];
		lua_newtable(L);
		lua_pushstring(L, CP::NAMES[s.clip.role]); lua_setfield(L, -2, "role");
		Num(L, "time", s.clip.time); Num(L, "seconds", clip.seconds);
		float play = clip.seconds / CP::Pace(clip, d.roleClips.playS);
		if (s.clip.role == CP::UNPACK)   // it lasts as long as the weapon's unpack
			for (const WeaponDef& w : d.weapons) if (w.shot.unpack) play = w.shot.unpackS;
		namespace DC = KT1::Core::UnitAnim::DeathClip;
		if (s.deathFrame >= 0 && DC::Is(s.clip.role) && s.clip.role != CP::DEATH_LAND && !d.deathDraws.empty())   // it lasts as long as the death drawn
			play = PlayedDeath(DC::KilledAt(s.fall, s.deathFrame, GAME_SPEED)).seconds;
		Num(L, "play_s", play);
		Num(L, "dir", static_cast<float>(probe.clipDir));
		lua_setfield(L, -2, "clip");
	}
	if (d.hasLayers) {   // the clips beside it: layers = { Reload = { time, seconds, live } ... }, layer_hidden = bits
		namespace LC = KT1::Core::UnitAnim::LayerClips;
		lua_newtable(L);
		for (int role = 0; role < LC::N_ROLE && !s.layers.layers.empty(); ++role) {
			if (!d.layers.Has(role)) continue;
			lua_newtable(L);
			Num(L, "time", s.layers.layers[role].time); Num(L, "seconds", d.layers.clips[role].seconds);
			Bool(L, "live", s.layers.layers[role].live);
			lua_setfield(L, -2, LC::NAMES[role]);
		}
		lua_setfield(L, -2, "layers");
		Num(L, "layer_hidden", static_cast<float>(s.layers.hidden));
	}
	if (d.hatches.Active()) {   // hatches = { <piece> = clip seconds ... }
		lua_newtable(L);
		for (size_t k = 0; k < d.hatches.doors.size() && k < s.hatches.size(); ++k) Num(L, pieces[d.hatches.doors[k]]->original->name.c_str(), s.hatches[k].time);
		lua_setfield(L, -2, "hatches");
	}
	Num(L, "visible", s.work.w.visible); Num(L, "yaw", s.work.w.yawDeg);
	if (s.work.w.hasRel) Num(L, "rel_t0", s.work.w.relT0);
	if (d.upgrade) Num(L, "upgrade", StructureUpgrade(unit));
	if (d.sensor) Bool(L, "sensor", PartsRun());
	if (d.shield >= 0) Bool(L, "shield_piece", ParamIs1(unit, "shield_up"));
	if (d.shield >= 0) Bool(L, "shield_shown", pieces[d.shield]->GetScriptVisible());
	if (d.hasShield) {   // ANM-004 v2 R5: shield.visible, shield.flash, shield.opacity, shield.impact = { n, live, age, x, y, z }
		const auto& t = s.shield;
		Bool(L, "shield_visible", t.visible);
		Num(L, "shield_flash", static_cast<float>(t.flash));
		Num(L, "shield_opacity", t.op);
		lua_newtable(L);
		Num(L, "n", static_cast<float>(t.impN)); Num(L, "live", t.live ? 1.0f : 0.0f); Num(L, "age", t.age);
		if (t.hasImp) { Num(L, "x", t.ix); Num(L, "y", t.iy); Num(L, "z", t.iz); }
		lua_setfield(L, -2, "shield_impact");
	}
	// pm/aim.lua: per weapon (1-based), its mount (the weapon number of the mount's first weapon, 1-based) and the pose
	const int f = gs->GetLuaSimFrame();
	lua_createtable(L, static_cast<int>(d.weapons.size()), 0);
	for (size_t i = 0; i < d.weapons.size(); ++i) {
		const WeaponDef& w = d.weapons[i];
		lua_newtable(L);
		Num(L, "mount", static_cast<float>(w.mount + 1));
		const auto* yp = w.turret >= 0 ? SafeGetPiece(w.turret) : nullptr;   // aim.lua: mount yaw from the turret, pitch from the barrel
		const auto* pp = w.barrel >= 0 ? SafeGetPiece(w.barrel) : nullptr;
		Num(L, "yaw", yp != nullptr ? WrapPi(float(yp->GetRotation().y)) * DEG : 0.0f);
		Num(L, "pitch", pp != nullptr ? -WrapPi(float(pp->GetRotation().x)) * DEG : 0.0f);
		if (i < s.shots.size()) {
			const auto& sh = s.shots[i];
			Num(L, "deploy", sh.deploy);
			Num(L, "shots", static_cast<float>(sh.shots));
			const float span = w.shot.aimCharge;
			Num(L, "charge", (sh.cstart == KT1::Core::UnitScript::UNSET || span <= 0) ? 0.0f
				: std::min(1.0f, float(f - sh.cstart) / (span * GAME_SPEED)));
		}
		if (i < probe.aimCalls.size()) { Num(L, "aim_calls", static_cast<float>(probe.aimCalls[i])); Num(L, "aim_pitch", probe.aimPitch[i] * DEG); }
		else Num(L, "aim_calls", 0);
		if (i < probe.fired.size() && probe.fired[i] >= 0) Num(L, "fired", static_cast<float>(probe.fired[i]));
		lua_newtable(L);   // the frame each barrel (1-based) last kicked
		if (i < probe.kicks.size()) {
			for (size_t k = 0; k < probe.kicks[i].size(); ++k) {
				if (probe.kicks[i][k] < 0) continue;
				lua_pushnumber(L, probe.kicks[i][k]);
				lua_rawseti(L, -2, static_cast<int>(k) + 1);
			}
		}
		lua_setfield(L, -2, "kick");
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	lua_setfield(L, -2, "weapons");
	// pm/death.lua: the death
	Bool(L, "dead", s.dead);
	if (probe.deathT0 >= 0) { Num(L, "death_t0", static_cast<float>(probe.deathT0)); Num(L, "death_delay", probe.deathDelay); }
	if (s.deathFrame >= 0) Num(L, "death_frame", static_cast<float>(s.deathFrame));
	if (probe.deathVariant >= 0) Num(L, "death_variant", static_cast<float>(probe.deathVariant));
	Num(L, "death_variants", static_cast<float>(d.deathVariants));
	Bool(L, "death_played", probe.deathPlayed);
}
