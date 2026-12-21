/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core: the saved-game chunk's parts (EconomyRulesSave.h). No engine include.

#include "EconomyRulesSave.h"

#include <cmath>
#include <utility>

#include "Game/KT1/Core/Registry/SaveLists.h"

namespace KT1::Core::EconomyRules {

using Registry::GetCount;
using Registry::GetIds;
using Registry::GetMap;
using Registry::GetOptional;
using Registry::InRange;
using Registry::PutCount;
using Registry::PutIds;
using Registry::PutMap;
using Registry::PutOptional;
using Registry::Reader;
using Registry::Writer;

// ---- unit rules

void SaveAccess::Save(const T36::Values& s, Writer& w) {
	w.F32(s.deployIdle); w.F32(s.deployPack); w.F32(s.launchDist); w.F32(s.floatBase); w.F32(s.floatStep); w.F32(s.exitMargin);
}

bool SaveAccess::Load(T36::Values& s, Reader& r) {
	s.deployIdle = r.F32(); s.deployPack = r.F32(); s.launchDist = r.F32(); s.floatBase = r.F32(); s.floatStep = r.F32();
	s.exitMargin = r.F32();
	return r.Ok();
}

void SaveAccess::Save(const T36::Scouts& s, Writer& w) {
	w.I32(s.period);
	PutMap(w, s.scouts, [&w](const T36::Scout& x) { w.F32(x.at.x); w.F32(x.at.z); w.F32(x.still); w.Bool(x.deployed); });
	PutMap(w, s.packs, [&w](int until) { w.I32(until); });
}

bool SaveAccess::Load(T36::Scouts& s, Reader& r) {
	s.period = r.I32();
	return GetMap(r, s.scouts, [&r](UnitId, T36::Scout& x) {
		x.at.x = r.F32(); x.at.z = r.F32(); x.still = r.F32(); x.deployed = r.Bool();
		return true;
	}) && GetMap(r, s.packs, [&r](UnitId, int& until) { until = r.I32(); return true; });
}

// ---- tech

void SaveAccess::Save(const Tech::Tech& s, Writer& w) {
	PutCount(w, s.domains.size());
	PutCount(w, s.primaries.size());
	for (const auto& [key, units] : s.primaries) {
		w.I32(key.first);
		w.I32(key.second);
		PutMap(w, units, [&w](float tier) { w.F32(tier); });
	}
}

bool SaveAccess::Load(Tech::Tech& s, Reader& r) {
	if (r.U32() != s.domains.size()) return false;   // other unit defs
	size_t n = 0;
	if (!GetCount(r, n)) return false;
	s.primaries.clear();
	for (size_t i = 0; i < n; ++i) {
		const int team = r.I32();
		const int domain = r.I32();
		const std::pair<int, int> key{team, domain};
		if (!InRange(domain, s.domains.size())) return false;
		if (!s.primaries.empty() && !(s.primaries.rbegin()->first < key)) return false;
		if (!GetMap(r, s.primaries[key], [&r](UnitId, float& tier) { tier = r.F32(); return true; })) return false;
	}
	return r.Ok();
}

// ---- adjacency

void SaveAccess::Save(const Adjacency::Adjacency& s, Writer& w) {
	PutMap(w, s.structures, [&w](const Adjacency::Structure& x) {
		w.I32(x.def); w.I32(x.team); w.F32(x.x); w.F32(x.z); w.F32(x.hx); w.F32(x.hz); w.Bool(x.giving);
	});
}

bool SaveAccess::Load(Adjacency::Adjacency& s, Reader& r, uint32_t version) {
	return GetMap(r, s.structures, [&](UnitId unit, Adjacency::Structure& x) {
		x.unit = unit;
		x.def = r.I32(); x.team = r.I32(); x.x = r.F32(); x.z = r.F32(); x.hx = r.F32(); x.hz = r.F32();
		x.giving = version < 3 || r.Bool();   // version 3: whether it gives
		return s.any && s.Relevant(x.def);   // only such a def is placed
	});
}

// ---- build reasons

void SaveAccess::Save(const Reasons::Reasons& s, Writer& w) {
	w.I32(s.settings.period);
	w.I32(s.settings.refresh);
	w.Str(s.settings.textRestricted);
	w.Str(s.settings.textCap);
	PutCount(w, s.settings.textTier.size());
	for (const auto& [tier, text] : s.settings.textTier) { w.F32(tier); w.Str(text); }
	PutCount(w, s.slots.size());
	for (const std::vector<UnitId>& slot : s.slots) {   // in the order the slot is looked through, not by id
		PutCount(w, slot.size());
		for (const UnitId u : slot) w.I32(u);
	}
	PutCount(w, s.caps.size());
	for (const bool c : s.caps) w.Bool(c);
	size_t n = 0;
	for (const auto& [unit, x] : s.units) n += (x.shown.empty() && x.original.empty()) ? 0 : 1;
	PutCount(w, n);
	for (const auto& [unit, x] : s.units) {
		if (x.shown.empty() && x.original.empty()) continue;
		w.I32(unit);
		PutMap(w, x.shown, [&w](Reasons::Reason reason) { w.U8(static_cast<uint8_t>(reason)); });
		PutMap(w, x.original, [&w](const std::string& text) { w.Str(text); });
	}
}

bool SaveAccess::Load(Reasons::Reasons& s, Reader& r) {
	s.settings.period = r.I32();
	s.settings.refresh = r.I32();
	s.settings.textRestricted = r.Str();
	s.settings.textCap = r.Str();
	size_t n = 0;
	if (!GetCount(r, n)) return false;
	std::map<float, std::string>& tiers = s.settings.textTier;
	tiers.clear();
	for (size_t i = 0; i < n; ++i) {
		const float tier = r.F32();
		const std::string text = r.Str();
		if (!(tier <= tier)) return false;   // not a number: no key of a map
		if (!tiers.empty() && !(tiers.rbegin()->first < tier)) return false;
		tiers[tier] = text;
	}
	if (!GetCount(r, n)) return false;
	const int period = s.settings.period;
	if (n != static_cast<size_t>(period > 0 ? period : 0) || (period > 0 && s.settings.refresh <= 0)) return false;
	s.slots.assign(n, {});
	s.slotAt.clear();
	for (size_t k = 0; k < s.slots.size(); ++k) {
		size_t m = 0;
		if (!GetCount(r, m)) return false;
		for (size_t i = 0; i < m; ++i) {
			const UnitId unit = r.I32();
			if (!r.Ok() || unit < 0 || static_cast<size_t>(unit % period) != k) return false;
			if (!s.slotAt.emplace(unit, i).second) return false;
			s.slots[k].push_back(unit);
		}
	}
	if (!GetCount(r, n, 1)) return false;
	s.caps.assign(n, false);
	for (size_t i = 0; i < n; ++i) s.caps[i] = r.Bool();
	return GetMap(r, s.units, [&r](UnitId, auto& x) {
		return GetMap(r, x.shown, [&r](int, Reasons::Reason& reason) {
			const uint8_t value = r.U8();
			reason = static_cast<Reasons::Reason>(value);
			return value <= static_cast<uint8_t>(Reasons::Reason::Cap);
		}) && GetMap(r, x.original, [&r](int, std::string& text) { text = r.Str(); return true; });
	});
}

// ---- upgrades

void SaveAccess::Save(const Upgrade::Upgrades& s, Writer& w) {
	const Upgrade::Settings& v = s.settings;
	w.I32(v.upgradeCommand); w.I32(v.enhanceCommand); w.F32(v.assistRadius); w.I32(v.assistLook); w.F32(v.stepsPerSecond);
	for (const std::string* text : {&v.upgradeName, &v.upgradeAction, &v.upgradeTip, &v.enhanceName, &v.enhanceAction, &v.enhanceTip})
		w.Str(*text);
	PutMap(w, s.tasks, [&w](const Upgrade::Task& t) {
		w.U32(t.serial); w.U8(static_cast<uint8_t>(t.kind)); w.I32(t.target); w.F32(t.work); w.F32(t.m); w.F32(t.e);
		w.F32(t.progress); w.I32(t.start); PutOptional(w, t.chainTo); PutOptional(w, t.share); w.I32(t.assistSteps);
		w.I32(t.guardSteps); w.F32(t.maxAssistDist); w.Bool(t.begun);
	});
	w.U32(s.serial);
}

bool SaveAccess::Load(Upgrade::Upgrades& s, Reader& r) {
	Upgrade::Settings& v = s.settings;
	v.upgradeCommand = r.I32(); v.enhanceCommand = r.I32(); v.assistRadius = r.F32(); v.assistLook = r.I32();
	v.stepsPerSecond = r.F32();
	for (std::string* text : {&v.upgradeName, &v.upgradeAction, &v.upgradeTip, &v.enhanceName, &v.enhanceAction, &v.enhanceTip})
		*text = r.Str();
	if (!(v.stepsPerSecond > 0)) return false;
	uint32_t highest = 0;
	const bool tasks = GetMap(r, s.tasks, [&](UnitId, Upgrade::Task& t) {
		t.serial = r.U32();
		const uint8_t kind = r.U8();
		t.kind = static_cast<Upgrade::Kind>(kind);
		t.target = r.I32(); t.work = r.F32(); t.m = r.F32(); t.e = r.F32(); t.progress = r.F32(); t.start = r.I32();
		t.chainTo = GetOptional(r); t.share = GetOptional(r); t.assistSteps = r.I32(); t.guardSteps = r.I32();
		t.maxAssistDist = r.F32(); t.begun = r.Bool();
		highest = t.serial > highest ? t.serial : highest;
		if (kind > static_cast<uint8_t>(Upgrade::Kind::Enhance)) return false;
		return t.target == NONE || InRange(t.target, s.defs.size());
	});
	s.serial = r.U32();
	return tasks && r.Ok() && highest <= s.serial;
}

// ---- cancel and decay

void SaveAccess::Save(const Cancel::Cancels& s, Writer& w) {
	const Cancel::Settings& v = s.settings;
	w.F32(v.decayPerSecond); w.F32(v.decaySteps); w.F32(v.stepsPerSecond); w.I32(v.confirmSteps); w.I32(v.takeShift);
	w.I32(v.takeCtrl);
	PutIds(w, s.builders);
	PutIds(w, s.unfinished);
	PutMap(w, s.cancelling, [&w](const auto& x) { w.I32(x.factory); w.I32(x.frame); });
	for (const std::set<UnitId>& f : s.flags) PutIds(w, f);
	PutMap(w, s.refunded, [&w](const Cancel::Refunded& x) { w.F32(x.m); w.F32(x.e); });
	w.Bool(s.seeded);
	PutMap(w, s.fastLoss, [&w](float loss) { w.F32(loss); });
}

bool SaveAccess::Load(Cancel::Cancels& s, Reader& r, uint32_t version) {
	Cancel::Settings& v = s.settings;
	v.decayPerSecond = r.F32(); v.decaySteps = r.F32(); v.stepsPerSecond = r.F32(); v.confirmSteps = r.I32();
	v.takeShift = r.I32(); v.takeCtrl = r.I32();
	if (!(v.stepsPerSecond > 0)) return false;
	const auto ids = [&r](std::set<UnitId>& set) {
		set.clear();
		return GetIds(r, [&set](UnitId id) { return set.insert(id).second; });
	};
	if (!ids(s.builders) || !ids(s.unfinished)) return false;
	if (!GetMap(r, s.cancelling, [&r](UnitId, auto& x) { x.factory = r.I32(); x.frame = r.I32(); return true; })) return false;
	for (std::set<UnitId>& f : s.flags)
		if (!ids(f)) return false;
	if (!GetMap(r, s.refunded, [&r](int, Cancel::Refunded& x) { x.m = r.F32(); x.e = r.F32(); return true; })) return false;
	s.seeded = r.Bool();
	s.fastLoss.clear();
	if (version >= 2 && !GetMap(r, s.fastLoss, [&r, &s](UnitId unit, float& loss) {
		loss = r.F32();
		return s.unfinished.count(unit) && std::isfinite(loss) && loss > 0;
	})) return false;
	return r.Ok();
}

} // namespace KT1::Core::EconomyRules
