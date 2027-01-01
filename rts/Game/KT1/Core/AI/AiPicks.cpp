/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: see AiPicks.h.

#include "Game/KT1/Core/AI/AiPicks.h"

#include <algorithm>
#include <cstdio>

namespace KT1::Core::AI {

namespace {
bool Ratio(int a, int b, float r) { return static_cast<float>(a) < r * static_cast<float>(b); }
bool Over(int a, float b) { return static_cast<float>(a) > b; }
bool Under(int a, float b) { return static_cast<float>(a) < b; }

float ByTier(const std::map<int, float>& m, int tier) {
	const auto it = m.find(tier);
	return it != m.end() ? it->second : 0.0f;
}

std::string Plain(float v) {
	char b[40];
	std::snprintf(b, sizeof b, "%g", static_cast<double>(v));   // KT1 lint: allow double printf's argument
	return b;
}

class Jobs {
public:
	Jobs(const JobValues& values, const Offer& offer, const JobContext& context) : v(values), u(offer), c(context) {}

	std::vector<ProductionJob> Run() {
		if (u.domain == "land") LandUnit();
		else if (u.domain == "air") AirUnit();
		else if (u.domain == "naval") NavalUnit();
		return out;
	}

private:
	void Add(const std::string& name, const char* group, float priority, bool ok) {
		if (ok && priority >= 1 && (c.groups == nullptr || c.groups->count(group) != 0)) out.push_back({name, group, priority});
	}
	int N(const char* cls) const {
		const auto it = c.have.find(cls);
		return it != c.have.end() ? it->second : 0;
	}
	int N(const char* cls, int tier) const {
		const auto it = c.haveTier.find({cls, tier});
		return it != c.haveTier.end() ? it->second : 0;
	}
	bool Open(const char* key) const {
		const auto it = v.economy.find(key);
		return it != v.economy.end() && c.effMass >= it->second.mass && c.effEnergy >= it->second.energy;
	}
	bool Is(const char* cls) const { return u.cls == cls; }

	void LandUnit() {
		const int direct = N("assault");
		const int t = u.tier;
		if (t == 1) Land1(direct);
		else if (t == 2) Land2(direct);   // DESIGN: the Lua's
		else Land3(direct);
		if (Is("assault") && static_cast<float>(t) == c.landTiers && c.landThreat > 0 && Under(c.factoriesReacting, v.response.landFactories))
			Add("land reaction", "land reaction", ByTier(v.response.land, std::min(t, 3)), Open(t == 1 ? "land_t1" : t == 2 ? "land_t2" : "land_t3"));   // DESIGN: the Lua's
		if (Is("anti_air")) {
			if (c.airThreat > c.ownAaThreat) Add("anti-air response", "anti-air response", v.response.antiAir, true);
			if (t == 2 && c.airThreat > v.response.flakAirOver) Add("flak response", "anti-air response", v.response.antiAir, true);   // DESIGN: the Lua's
		}
	}

	void Land1(int direct) {
		const JobValues::Land1& L = v.land1;
		const int army = N("assault", 1) + N("artillery", 1) + N("missile", 1) + N("support", 1);
		if (Is("assault")) {
			const float p = c.thirdLand ? L.withT3 : c.secondFac ? L.withT2 : L.assault;
			Add("land assault 1", "land base", p, Open("land_t1") && Under(army, L.armyCap));
		} else if (Is("artillery") || Is("missile")) {
			Add("land artillery 1", "land base", !c.thirdLand ? L.artillery : 0.0f, Open("land_t1")
				&& Ratio(N("artillery", 1) + N("missile", 1), direct, L.artilleryRatio) && Under(army, L.armyCap));
		} else if (Is("anti_air")) {
			Add("land anti-air 1", "land anti-air", L.antiAir, Open("land_t1") && (c.landAaUnseen || c.enemyAirCount > 0 || c.airThreat > 0) && Ratio(N("anti_air", 1), direct, L.antiAirRatio));
		}
	}

	void Land2(int direct) {
		const JobValues::Land2& L = v.land2;
		const float p = c.thirdLandCount > 3 ? L.baseT3 : L.base;   // DESIGN: the Lua's
		const int army = N("assault", 2) + N("artillery", 2) + N("missile", 2) + N("support", 2);   // DESIGN: the Lua's
		const bool gate = Open("land_t2") && Under(army, L.armyCap);
		if (Is("assault")) Add("land assault 2", "land base", p, gate);
		else if (Is("artillery") || Is("missile"))
			Add("land artillery 2", "land base", L.base, gate && Ratio(N("artillery") + N("missile"), direct, L.artilleryRatio));
		else if (Is("support")) Add("land shield 2", "land base", L.base, gate && Ratio(N("support"), direct, L.shieldRatio));
		else if (Is("anti_air"))
			Add("land flak 2", "land anti-air", L.flak, gate && Ratio(N("anti_air", 2), direct, L.flakRatio) && c.airThreat > L.flakAirOver);   // DESIGN: the Lua's
	}

	void Land3(int direct) {
		const JobValues::Land3& L = v.land3;
		const bool gate = Open("land_t3");
		if (Is("assault") || Is("giant")) Add("land assault 3", "land base", L.base, gate);
		else if (Is("artillery") || Is("missile"))
			Add("land artillery 3", "land base", L.base, gate && Ratio(N("artillery") + N("missile"), direct, L.artilleryRatio)
				&& c.surfaceThreat > L.surfaceOver);
		else if (Is("support")) Add("land shield 3", "land base", L.base, gate && Ratio(N("support"), direct, L.shieldRatio));
		else if (Is("anti_air")) Add("land flak 3", "land anti-air", L.base, gate);
	}

	void AirUnit() {
		const JobValues::Air& A = v.air;
		const int t = u.tier;
		const std::string tier = std::to_string(t);
		const float base = t == 1 ? A.t1 : t == 2 ? A.t2 : A.t3;   // DESIGN: the Lua's
		const bool gate = Open("air");
		const bool fightersOnly = t == 1 && v.t1FightersOnly;
		if (Is("fighter")) {
			Add("air base " + tier, "air base", base, gate && Under(c.fighterFactories, A.fighterFactories));
			const auto cap = A.interceptorCap.find(t);
			if (cap != A.interceptorCap.end() && Under(N("fighter", t), cap->second))
				Add("interceptor " + tier, "interceptor", ByTier(A.interceptor, t), gate);
			if (t != 1) return;
			for (const EnemyAir& e : A.enemyAir)
				if (Over(c.enemyAirCount, e.over) && Under(N("fighter", 1), e.cap))
					Add("interceptor enemy air " + Plain(e.over), "interceptor", e.priority, gate);
		} else if (Is("bomber")) {
			if (u.is.Is(Ident::Domain::Air, Ident::Role::Torpedo))
				Add("torpedo bomber " + tier, "air base", base, gate && c.navalThreat > A.torpedoNavalOver);
			else if (!fightersOnly) Add("air base " + tier, "air base", base, gate);
		} else if (Is("gunship") || Is("giant")) {
			if (!fightersOnly) Add("air base " + tier, "air base", base, gate);
		}
	}

	void NavalUnit() {
		const JobValues::Naval& V = v.naval;
		const int navy = N("light_ship") + N("escort_ship") + N("cruiser") + N("capital_ship") + N("submarine") + N("anti_air") + N("carrier");
		if (u.tier == 1) {
			if (Is("submarine")) {
				if (Under(N("submarine"), V.firstSubs)) Add("naval first sub", "naval first", V.first, Open("naval_first"));
				Add("naval sub", "naval base", V.sub, Open("naval_t1") && (navy == 0 || Ratio(N("submarine"), navy, V.subRatio)));
			} else if (Is("light_ship")) {
				if (Under(N("light_ship"), V.firstFrigates)) Add("naval first frigate", "naval first", V.first, Open("naval_first"));
				Add("naval frigate", "naval base", V.baseT1, Open("naval_t1"));
			} else if (Is("anti_air")) {
				Add("naval anti-air", "naval base", V.baseT1, Open("naval_t1"));
			}
			return;
		}
		const bool g = Open("naval_t2_t3");
		if (u.tier == 2) {   // DESIGN: the Lua's
			const bool escorts = Over(N("cruiser"), V.escortCruisersOver), finders = Over(N("escort_ship"), V.finderSecondOver);
			if (Is("cruiser")) Add("naval cruiser", "naval base", V.t2, g);
			else if (Is("escort_ship")) Add("naval escort", "naval base", V.t2, g && escorts);
			else if (Is("submarine")) Add("naval finder", "naval base", V.t2, g && finders);
			else if (Is("support") || Is("sonar"))
				Add("naval support", "naval base", V.t2, g && escorts && finders && Under(c.unassignedSupport, V.supportMax));
			else Add("naval t2", "naval base", V.t2, g);
			return;
		}
		const bool capital = N("capital_ship") > 0;
		if (Is("capital_ship")) Add("naval battleship", "naval base", V.t3, g);
		else if (Is("strategic_submarine")) Add("naval strategic sub", "naval base", V.t3, g && capital && c.launchers == 0);
		else Add("naval t3", "naval base", V.t3, g && capital);
	}

	const JobValues& v;
	const Offer& u;
	const JobContext& c;
	std::vector<ProductionJob> out;
};
} // namespace

std::vector<ProductionJob> JobsFor(const JobValues& v, const Offer& u, const JobContext& c) { return Jobs(v, u, c).Run(); }

JobPick PickJob(const JobValues& v, const std::vector<Offer>& offered, const JobContext& c, const std::function<int(int)>& rnd) {
	float best = 0;
	std::map<std::string, std::vector<int>> byJob;
	for (const Offer& u : offered) {
		for (const ProductionJob& j : JobsFor(v, u, c)) {
			if (j.priority > best) {
				best = j.priority;
				byJob.clear();
			}
			if (j.priority == best) byJob[j.name].push_back(u.id);
		}
	}
	JobPick pick;
	if (best <= 0) return pick;
	pick.tied = static_cast<int>(byJob.size());
	auto it = byJob.begin();   // the jobs in name order
	std::advance(it, rnd(pick.tied) - 1);
	pick.name = it->first;
	std::vector<int> ids = it->second;
	std::sort(ids.begin(), ids.end());
	if (c.cost && ids.size() > 1) {
		pick.id = ids[0];
		float bestCost = c.cost(ids[0]);
		for (const int id : ids) {
			const float cost = c.cost(id);
			if (cost > bestCost) {
				pick.id = id;
				bestCost = cost;
			}
		}
		return pick;
	}
	pick.id = ids[static_cast<size_t>(rnd(static_cast<int>(ids.size())) - 1)];
	return pick;
}

bool TransportDue(const JobValues& v, float want, int owned, int tier) {
	if (!(want > 0)) return false;
	float most = want;
	const auto cap = v.air.transportCap.find(tier);
	if (cap != v.air.transportCap.end() && cap->second < most) most = cap->second;
	return static_cast<float>(owned) < most;
}

const char* ThreatKind(const Def& d) {
	if (!d.classed) return nullptr;
	const std::string& c = d.cls;
	if (c == "strategic_launcher" || c == "strategic_submarine") return "strategic";
	if (d.domain == "air") return (c == "fighter" || c == "bomber" || c == "gunship" || c == "giant") ? "air" : nullptr;
	if (d.domain == "naval") return c == "submarine" ? "submarine" : (c != "factory" && c != "sonar") ? "naval" : nullptr;
	if (d.domain == "structure")
		return (c == "defence" || c == "defence_air" || c == "defence_naval" || c == "tactical_launcher") ? "defence" : nullptr;
	if (c == "artillery" || c == "missile") return "artillery";
	if (c == "assault" || c == "giant" || c == "commander") return "armour";
	return nullptr;
}

RolePick PickRole(const std::vector<std::string>& offered, const std::map<std::string, int>& have,
		const std::map<std::string, int>& seen, float weight, const Mix& base, const std::map<std::string, Mix>& counter) {
	float total = 0;
	for (const auto& [kind, n] : seen) total = total + static_cast<float>(n);
	std::vector<std::string> names = offered;
	std::sort(names.begin(), names.end());
	const auto Have = [&](const std::string& r) {
		const auto it = have.find(r);
		return it != have.end() ? static_cast<float>(it->second) : 0.0f;
	};
	std::map<std::string, float> want;
	float sum = 0, own = 0;
	for (const std::string& r : names) {
		const auto b = base.find(r);
		float x = b != base.end() ? b->second : 0.02f;   // DESIGN: the Lua's
		if (total > 0) {
			for (const auto& [kind, n] : seen) {   // kinds in name order (the Lua sorts them too)
				float w = 0;
				const auto k = counter.find(kind);
				if (k != counter.end()) {
					const auto it = k->second.find(r);
					if (it != k->second.end()) w = it->second;
				}
				x = x + weight * (static_cast<float>(n) / total) * w;
			}
		}
		want[r] = x;
		sum = sum + x;
		own = own + Have(r);
	}
	RolePick best;
	float bd = 0;
	bool any = false;
	for (const std::string& r : names) {
		const float d = want[r] / sum - (own > 0 ? Have(r) / own : 0.0f);
		if (!any || d > bd + 1e-9f) {   // DESIGN: the Lua's
			best.role = r;
			bd = d;
			any = true;
		}
	}
	best.want = any ? want[best.role] : 0.0f;
	return best;
}

} // namespace KT1::Core::AI
