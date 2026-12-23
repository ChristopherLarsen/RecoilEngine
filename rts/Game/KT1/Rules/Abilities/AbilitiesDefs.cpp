/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Abilities: its config and its defs from the unit defs.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

#include "Game/KT1/Data/Check.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Toggles/ToggleCaps.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Rules/Abilities/AbilitiesRule.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Lua/LuaParser.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Log/ILog.h"

namespace KT1 {

namespace AB = Core::Abilities;

namespace {
std::string Lower(std::string s) {
	for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return s;
}
std::string Trim(const std::string& s) {
	size_t b = 0, e = s.size();
	while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
	while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
	return s.substr(b, e - b);
}
std::optional<AB::Kind> KindAt(const LuaTable& t, const char* key) {
	const LuaTable k = t.SubTable(key);
	if (!k.IsValid()) return std::nullopt;
	return AB::Kind{k.GetFloat("work", 0), k.GetFloat("mass", 0), k.GetFloat("energy", 0)};
}
std::optional<float> Maybe(const LuaTable& t, const char* key) {
	return t.KeyExists(key) ? std::optional<float>(t.GetFloat(key, 0)) : std::nullopt;
}
int32_t DefId(const std::string& name) {
	const UnitDef* ud = name.empty() ? nullptr : unitDefHandler->GetUnitDefByName(name);
	return ud != nullptr ? ud->id : 0;
}
Abilities::CarrierConfig CarrierAt(const LuaTable& t) {
	Abilities::CarrierConfig c;
	c.command = t.GetBool("command", false);
	c.reach = Maybe(t, "reach");
	c.kind = KindAt(t, "kind");
	c.toggle = t.GetBool("toggle", false);
	c.removeUpgrade = t.GetBool("remove_upgrade", false);
	c.fixedTime = t.GetBool("fixed_time", false);
	c.fixed = t.GetFloat("fixed", 0);
	c.retask = t.GetFloat("retask", 0);
	c.count = static_cast<int32_t>(t.GetFloat("count", -1.0f));   // DESIGN: -1 no count
	c.unit = t.GetString("unit", "");
	return c;
}
AB::Upgrade UpgradeAt(const LuaTable& t) {
	AB::Upgrade u;
	u.name = t.GetInt("name", 0);
	u.slot = t.GetInt("slot", 0);
	u.drone = t.GetBool("drone", false);
	u.work = t.GetFloat("work", 0);
	u.mass = t.GetFloat("mass", 0);
	u.energy = t.GetFloat("energy", 0);
	u.healthAdd = t.GetFloat("health_add", 0);
	u.regenAdd = t.GetFloat("regen_add", 0);
	u.damageAdd = t.GetFloat("damage_add", 0);
	u.massAdd = t.GetFloat("mass_add", 0);
	u.energyAdd = t.GetFloat("energy_add", 0);
	u.upkeep = t.GetFloat("upkeep", 0);
	u.rate = Maybe(t, "rate");
	u.rangeUp = Maybe(t, "range_up");
	u.removeWork = Maybe(t, "remove_work");
	u.keepBuffs = t.GetBool("keep_buffs", false);
	u.requires_ = t.GetInt("requires", 0);
	const LuaTable removes = t.SubTable("removes");
	const int n = removes.IsValid() ? removes.GetLength() : 0;
	for (int i = 1; i <= n; ++i) u.removes.push_back(removes.GetInt(i, 0));
	const auto strings = [&t](const char* key, std::vector<std::string>& into) {
		const LuaTable list = t.SubTable(key);
		const int len = list.IsValid() ? list.GetLength() : 0;
		for (int i = 1; i <= len; ++i) into.push_back(list.GetString(i, ""));
	};
	strings("show_bones", u.showBones);
	strings("hide_bones", u.hideBones);
	return u;
}
} // namespace

void Abilities::LoadConfig(const LuaTable& t) {
	MU = t.GetFloat("elmos_per_mu", 8.0f);   // DESIGN: 1 map unit = 8 elmos
	FPS = static_cast<float>(Core::Rate::StepsPerSecond());
	const auto n = [&t](const char* key) { return t.GetFloat(key, 0); };
	AB::Values v;
	v.regen = n("regen"); v.gunDamage = n("gun_damage"); v.gunRange = n("gun_range"); v.shotRange = n("shot_range"); v.torpedoRange = n("torpedo_range");   // 11-130: elmos, as gun_range
	v.buildRate = n("build_rate");
	v.removeWork = n("remove_work"); v.removeMass = n("remove_mass"); v.removeEnergy = n("remove_energy");
	v.flat = n("flat"); v.kE = n("k_e"); v.exponent = n("exponent"); v.capE = n("cap_e");
	v.delay = n("delay"); v.kT = n("k_t"); v.capT = n("cap_t");
	v.arrivalRadius = n("arrival_radius"); v.arrivalDamage = n("arrival_damage");
	const LuaTable roles = t.SubTable("roles"), names = t.SubTable("names"), sets = t.SubTable("sets"), codes = t.SubTable("set_codes"), carriers = t.SubTable("carriers");
	for (size_t i = 0; i < v.roles.size(); ++i) v.roles[i] = roles.GetInt(static_cast<int>(i) + 1, 0);
	v.drone = KindAt(t, "drone");
	state.values = v;
	for (size_t i = 0; i < state.extraRoles.size(); ++i) state.extraRoles[i] = roles.GetInt(static_cast<int>(AB::ROLES + i) + 1, 0);   // save 6: after TORP
	state.names.clear();
	state.sets.clear();
	tips.clear();
	buffs.clear();
	toggleCaps.clear();
	toggleLocks.clear();
	stunUps.clear();
	for (int i = 1; i <= names.GetLength(); ++i) state.names.push_back(names.GetString(i, ""));
	for (int i = 1; i <= sets.GetLength(); ++i) {
		const LuaTable set = sets.SubTable(i);
		state.sets.emplace_back();
		tips.emplace_back();
		buffs.emplace_back();
		toggleCaps.emplace_back();
		toggleLocks.emplace_back();
		stunUps.emplace_back();
		for (int k = 1; k <= set.GetLength(); ++k) {
			const LuaTable row = set.SubTable(k);
			const AB::Upgrade u = UpgradeAt(row);
			state.sets.back()[u.name] = u;
			tips.back()[u.name] = row.GetString("tip", "");
			// 11-115: optional toggles = "shield, stealth": caps the upgrade grants while installed (as the original's enhancements add toggle caps)
			if (const uint32_t caps = Core::Toggles::MaskFromKinds(row.GetString("toggles", "")); caps != 0) toggleCaps.back()[u.name] = caps;
			// V19: optional locks = "stealth": switches the player loses while it is installed (Core/Toggles Offered)
			if (const uint32_t taken = Core::Toggles::MaskFromKinds(row.GetString("locks", "")); taken != 0) toggleLocks.back()[u.name] = taken;
			if (row.GetBool("stun", false)) stunUps.back().insert(u.name);   // optional stun = true: the EMP charge
			// 13-008: optional buffs = {{affect = "vision", add = 0, mult = 1}, ...}; kinds in Core/Buffs/BuffLayer.h
			const LuaTable list = row.SubTable("buffs");
			for (int b = 1; list.IsValid() && b <= list.GetLength(); ++b) {
				const LuaTable e = list.SubTable(b);
				Core::Buffs::Buff buff;
				buff.affect = Core::Buffs::AffectNamed(e.GetString("affect", ""));
				if (buff.affect == Core::Buffs::Affect::Count) continue;
				buff.add = e.GetFloat("add", 0.0f);     // DESIGN: no add
				buff.mult = e.GetFloat("mult", 1.0f);   // DESIGN: no mult
				buff.weapon = e.GetInt("weapon", 0);   // from 1: that weapon alone (a deputy's main gun)
				buffs.back()[u.name].push_back(buff);
			}
		}
	}
	setCodes.clear();
	for (int i = 1; i <= codes.GetLength(); ++i) setCodes.push_back(codes.GetString(i, ""));
	std::vector<std::string> keys;
	if (carriers.IsValid()) carriers.GetKeys(keys);
	carrierConfigs.clear();
	for (const std::string& k : keys) carrierConfigs[k] = CarrierAt(carriers.SubTable(k));
	commandCarrier.reset();
	if (const LuaTable c = t.SubTable("command_carrier"); c.IsValid()) commandCarrier = CarrierAt(c);
}
void Abilities::ConfigValues(Data::Values& v) const { v.Add("elmos_per_mu", MU); }

AB::Def Abilities::DefOf(const UnitDef& ud) const {
	using namespace DefParams;
	AB::Def o;
	const std::string code = Text(ud, "eco_code");
	const bool command = Is(ud, "command_unit", "1");
	const auto it = carrierConfigs.find(Lower(code));
	const CarrierConfig* c = it != carrierConfigs.end() ? &it->second : nullptr;
	o.shareM = Num(ud, "spc_sacrifice_mass_share");
	o.shareE = Num(ud, "spc_sacrifice_energy_share");
	if (Has(ud, "spc_drones") && ud.IsBuilderUnit()) {
		o.exact = c != nullptr && c->reach.has_value();
		o.reach = o.exact ? *c->reach : ud.buildDistance;
		std::optional<AB::Kind> droneKind;   // SPC-016: no configured kind: the drone def's work and costs
		const UnitDef* drone = state.droneDef != 0 ? unitDefHandler->GetUnitDefByID(state.droneDef) : nullptr;
		if (drone != nullptr && drone->buildTime > 0)
			droneKind = AB::Kind{drone->buildTime, drone->cost.metal, drone->cost.energy};
		const std::optional<AB::Kind> configured = c != nullptr ? c->kind : std::nullopt;
		o.kind = AB::StationKind(configured, droneKind);
		o.drones = std::max(0, static_cast<int32_t>(std::floor(Num(ud, "spc_drones").value_or(0.0f))));
	}
	const CarrierConfig* own = c != nullptr && c->command ? c : command && commandCarrier ? &*commandCarrier : nullptr;
	if (own != nullptr) {
		if (!o.kind) o.kind = own->kind;
		o.carrier = true;
		o.toggle = own->toggle;
		o.removeUpgrade = own->removeUpgrade;
		o.fixedTime = own->fixedTime;
		o.fixed = own->fixed;
		o.count = own->count;
		o.unit = DefId(own->unit);
		o.retask = own->retask;
	}
	o.command = command;
	if (command) o.upgrades = 1;
	const std::string setCode = command ? Text(ud, "parity_code") : code;
	const auto set = std::find(setCodes.begin(), setCodes.end(), setCode);
	if (set != setCodes.end()) o.upgrades = static_cast<int32_t>(set - setCodes.begin()) + 2;   // DESIGN: 1 is the default Commander set
	const std::string presetText = Text(ud, "cmd_preset");   // CMD-007 v3: Name1,Name2, in apply order
	if (!presetText.empty()) {
		std::vector<int32_t> preset;
		bool bad = false;
		size_t at = 0;
		while (!bad && at <= presetText.size()) {
			const size_t comma = presetText.find(',', at);
			const std::string name = Trim(presetText.substr(at, comma == std::string::npos ? std::string::npos : comma - at));
			if (!name.empty()) {
				const std::string lowered = Lower(name);
				int32_t place = 0;
				for (size_t i = 0; i < state.names.size(); ++i)
					if (state.names[i] == name || Lower(state.names[i]) == lowered) { place = static_cast<int32_t>(i) + 1; break; }
				if (place == 0) {
					LOG_L(L_WARNING, "[M1] cmd_preset on %s names unknown upgrade %s: the preset is dropped", ud.name.c_str(), name.c_str());
					bad = true;
				} else preset.push_back(place);
			}
			if (comma == std::string::npos) break;
			at = comma + 1;
		}
		if (!bad) o.preset = preset;
	}
	return o;
}

void Abilities::BuildDefs() {
	state.droneDef = DefId("spc_eng_drone");
	state.defs.assign(static_cast<size_t>(unitDefHandler->NumUnitDefs()) + 1, {});
	for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec())
		if (ud.id > 0 && static_cast<size_t>(ud.id) < state.defs.size()) state.defs[static_cast<size_t>(ud.id)] = DefOf(ud);
}

} // namespace KT1
