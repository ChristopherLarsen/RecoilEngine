/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: what a factory builds next: the production jobs (gamedata/ai_jobs.lua, AI-015 v4 R6 to R12) and the role mix
// (gamedata/ai_roles.lua). Pure functions. No engine include.

#ifndef KT1_CORE_AI_PICKS_H
#define KT1_CORE_AI_PICKS_H

#include <functional>

#include "Game/KT1/Core/AI/AiTypes.h"
#include "Game/KT1/Core/Ident/UnitIdent.h"

namespace KT1::Core::AI {

struct Offer { int id = NONE; std::string cls; int tier = 0; std::string domain; Ident::Unit is; };

struct JobContext {
	std::map<std::string, int> have;                            // by class
	std::map<std::pair<std::string, int>, int> haveTier;        // by class and tier
	const std::set<std::string>* groups = nullptr;              // nullptr: every group
	float effMass = 9, effEnergy = 9;                           // DESIGN: the Lua's "no measure"
	float landTiers = 1;
	bool secondFac = false, thirdLand = false;
	int thirdLandCount = 0;
	bool landAaUnseen = true;                                   // ai_values land_aa_unseen: land anti-air with no enemy air seen
	float landThreat = 0, airThreat = 0, navalThreat = 0, surfaceThreat = 0, ownAaThreat = 0;
	int enemyAirCount = 0, fighterFactories = 0, factoriesReacting = 0, unassignedSupport = 0, launchers = 0;
	std::function<float(int)> cost;                             // of one job's several units the dearest
};

struct ProductionJob { std::string name, group; float priority = 0; };
struct JobPick { int id = NONE; std::string name; int tied = 0; };

std::vector<ProductionJob> JobsFor(const JobValues& v, const Offer& u, const JobContext& c);
// rnd(n): 1 to n
JobPick PickJob(const JobValues& v, const std::vector<Offer>& offered, const JobContext& c, const std::function<int(int)>& rnd);
bool TransportDue(const JobValues& v, float want, int owned, int tier);

const char* ThreatKind(const Def& d);                           // nullptr: no threat
struct RolePick { std::string role; float want = 0; };
RolePick PickRole(const std::vector<std::string>& offered, const std::map<std::string, int>& have,
	const std::map<std::string, int>& seen, float weight, const Mix& base, const std::map<std::string, Mix>& counter);

} // namespace KT1::Core::AI

#endif
