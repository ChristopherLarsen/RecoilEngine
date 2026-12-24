/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Damage, S21b: the death blast's def inputs and config keys, split from KT1Damage.cpp (the file-size
// limit). Included by KT1Damage.cpp only.

#ifndef KT1_RULES_DAMAGE_BLAST_DEFS_H
#define KT1_RULES_DAMAGE_BLAST_DEFS_H

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/Damage/BlastState.h"
#include "Game/KT1/Core/Damage/DamageConfig.h"
#include "Game/KT1/Core/Damage/DamageState.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/Rules/Veterancy/VetApi.h"
#include "Game/GameHelper.h"
#include "Game/GameSetup.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Sim/Features/Feature.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/AAirMoveType.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/ProjectileParams.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectileFactory.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/PlasmaRepulser.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/Log/ILog.h"
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include "Game/KT1/Rules/Damage/DamageWorld.h"

namespace KT1::DamageWorldImpl {

// REQ CMB-008 R4: the engine's damage sources that are removals (death_blast NO_BLAST)
inline bool Removal(int weaponDefID) {
	switch (-weaponDefID) {
		case CSolidObject::DAMAGE_RECLAIMED:
		case CSolidObject::DAMAGE_TRANSPORT_KILLED:
		case CSolidObject::DAMAGE_FACTORY_KILLED:
		case CSolidObject::DAMAGE_FACTORY_CANCEL:
		case CSolidObject::DAMAGE_CONSTRUCTION_DECAY:
		case CSolidObject::DAMAGE_TURNED_INTO_FEATURE: return true;
		default: return false;
	}
}

// the damage type a def's blast names (spc_death.lua), "" for none: only the shields need the name
inline std::string BlastTypeName(const BlastDefSource& s, const DamageConfig& c) {
	auto rest = [](const std::string& v, size_t fields, bool& ok) {   // the text after `fields` comma-separated fields
		size_t at = 0;
		for (size_t i = 0; i + 1 < fields; ++i) {
			const size_t comma = v.find(',', at);
			if (comma == std::string::npos) { ok = false; return std::string(); }
			at = comma + 1;
		}
		const size_t comma = v.find(',', at);
		ok = true;
		if (comma == std::string::npos) return std::string();
		size_t b = comma + 1;
		while (b < v.size() && (v[b] == ' ' || v[b] == '\t')) ++b;
		return v.substr(b);
	};
	const BlastDef probe = MakeBlastDef(s, c, ArmourTable{});
	if (!probe.present) return std::string();
	bool ok = false;
	if (probe.kind == BlastKind::Structure) {
		BlastDefSource only = s;                                   // spc_death Two: the custom param, when its numbers parse
		only.code.clear();
		if (!s.deathBlast2.empty() && MakeBlastDef(only, c, ArmourTable{}).present) {
			std::string r = rest(s.deathBlast2, 4, ok);   // KT1 lint: allow number-label spc_death Two: four numbers, then the type
			if (ok) return r;
		}
		for (const StructureBlast& b : c.structure_blasts) if (b.code == s.code) return b.damage_type;
		return std::string();
	}
	if (!s.deathBlast.empty()) return rest(s.deathBlast, 2, ok);   // KT1 lint: allow number-label spc_death Split: two numbers, then the type
	for (const BlastByCode& b : c.blasts) if (b.code == s.code) return b.damage_type;
	return std::string();
}

// spc_death.lua ForDef's inputs, and death_blast's isAir and fall
inline BlastDefSource BlastSource(const UnitDef& ud, const std::string* code) {
	const auto& cp = ud.customParams;
	BlastDefSource s;
	if (code != nullptr) s.code = *code;
	if (const std::string* p = Param(cp, "spc_death_blast")) s.deathBlast = p->empty() ? std::string(" ") : *p;   // "": ForDef's no blast (Split fails), not the roster's
	if (const std::string* p = Param(cp, "spc_death_blast2")) s.deathBlast2 = *p;
	const std::string* crash = Param(cp, "spc_death_crash");
	const std::string* command = Param(cp, "command_unit");
	const std::string* mode = Param(cp, "eco_mode");
	s.deathCrash = crash != nullptr && *crash == "1";
	s.command = command != nullptr && *command == "1";
	bool hasTier = false;
	const float tier = Number(cp, "eco_tier", 0, &hasTier);
	s.tier = (hasTier && tier == std::floor(tier)) ? static_cast<int32_t>(tier) : NONE;   // tonumber(...) == GIANT_TIER
	s.mobile = ud.canmove;
	s.canFly = ud.canfly;
	s.transport = ud.canfly && ud.transportCapacity > 0;
	s.builds = ud.IsBuilderUnit();
	s.aircraft = mode != nullptr && *mode == "aircraft";
	s.shield = ud.shieldWeaponDef != nullptr;
	s.fallGravity = Number(cp, "supcom_air_fall_gravity", 0);
	s.mass = ud.cost.metal;
	s.deathBeat = Number(cp, "spc_death_beat", -1);
	s.deathDelay = Number(cp, "death_delay", -1);
	s.deathForward = Number(cp, "spc_death_forward", 0);
	s.deathDrop = Number(cp, "spc_death_drop", 0);
	s.deathBuiltFrom = Number(cp, "spc_death_built_from", 1);
	return s;
}

// gamedata/kt1/damage.lua's death blast keys (LoadConfig)
inline void LoadBlastConfig(const LuaTable& t, DamageConfig& c) {
	// the death blast (death_blast.lua, spc_death.lua, cmb_values.lua, t4_values.lua)
	c.death_delay_s = t.GetFloat("death_delay_s", c.death_delay_s);
	c.land_death_to_wreck_s = t.GetFloat("land_death_to_wreck_s", c.land_death_to_wreck_s);
	c.ship_death_to_wreck_s = t.GetFloat("ship_death_to_wreck_s", c.ship_death_to_wreck_s);
	c.death_blast_beat_s = t.GetFloat("death_blast_beat_s", c.death_blast_beat_s);
	c.fall_gravity_mu_s2 = t.GetFloat("fall_gravity_mu_s2", c.fall_gravity_mu_s2);
	c.crash_bounce_retain = t.GetFloat("crash_bounce_retain", c.crash_bounce_retain);
	c.giant_tier = t.GetInt("giant_tier", c.giant_tier);
	if (t.KeyExists("armour")) {
		const LuaTable list = t.SubTable("armour");
		c.armour.clear();
		for (int i = 1; i <= list.GetLength(); ++i) {
			const LuaTable e = list.SubTable(i);
			ArmourClass a;
			a.name = e.GetString("name", "");
			const LuaTable mults = e.SubTable("mults");
			for (int j = 1; j <= mults.GetLength(); ++j) {
				const LuaTable m = mults.SubTable(j);
				ArmourMult x;
				x.type = m.GetString("type", "");
				x.mult = m.GetFloat("mult", x.mult);
				a.mults.push_back(x);
			}
			c.armour.push_back(a);
		}
	}
	if (t.KeyExists("blasts")) {
		const LuaTable list = t.SubTable("blasts");
		c.blasts.clear();
		for (int i = 1; i <= list.GetLength(); ++i) {
			const LuaTable e = list.SubTable(i);
			BlastByCode b;
			b.code = e.GetString("code", "");
			b.damage = e.GetFloat("damage", b.damage);
			b.radius_mu = e.GetFloat("radius_mu", b.radius_mu);
			b.damage_type = e.GetString("damage_type", "");
			b.friendly = e.GetBool("friendly", b.friendly);
			c.blasts.push_back(b);
		}
	}
	if (t.KeyExists("structure_blasts")) {
		const LuaTable list = t.SubTable("structure_blasts");
		c.structure_blasts.clear();
		for (int i = 1; i <= list.GetLength(); ++i) {
			const LuaTable e = list.SubTable(i);
			StructureBlast b;
			b.code = e.GetString("code", "");
			b.inner_damage = e.GetFloat("inner_damage", b.inner_damage);
			b.inner_radius_mu = e.GetFloat("inner_radius_mu", b.inner_radius_mu);
			b.outer_damage = e.GetFloat("outer_damage", b.outer_damage);
			b.outer_radius_mu = e.GetFloat("outer_radius_mu", b.outer_radius_mu);
			b.damage_type = e.GetString("damage_type", "");
			c.structure_blasts.push_back(b);
		}
	}
}

} // namespace KT1::DamageWorldImpl

#endif
