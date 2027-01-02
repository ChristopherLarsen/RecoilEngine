/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule IntelCoverage: the rule class, shared by its files (KT1IntelCoverage.cpp says what it does).

#ifndef KT1_RULES_INTEL_COVERAGE_RULE_H
#define KT1_RULES_INTEL_COVERAGE_RULE_H

#include <map>
#include <set>
#include <string>
#include <vector>

#include "Game/KT1/Core/IntelCoverage/CoverageState.h"
#include "Game/KT1/Core/IntelCoverage/PointSight.h"
#include "Game/KT1/Core/IntelCoverage/SensorFlags.h"
#include "Game/KT1/Core/IntelCoverage/SourceLists.h"
#include "Game/KT1/Core/IntelCoverage/ExploredMap.h"
#include "Game/KT1/Core/Targeting/FalseContact.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Intel/IntelFactsApi.h"

class CUnit;
struct Command;
struct UnitDef;

namespace KT1 {

struct SimContext;

class IntelCoverage : public Rule, public Core::IntelCoverage::UnitList {
public:
	IntelCoverage();
	void LoadConfig(const LuaTable& cfg) override;
	void ConfigValues(Data::Values& v) const override;
	void Start() override;
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	bool PassBlow(const std::string& name, Blow& blow) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	bool PassGone(const std::string& name, const UnitGone& gone) override;
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	void PushLua(lua_State* L) override;
	uint32_t MinLoadVersion() const override { return Core::IntelCoverage::OLD_SAVE_VERSION; } // v3 has no exploration, v4 has it, v5 has no waits (IN5)
	uint32_t SaveVersion() const override { return Core::IntelCoverage::SAVE_VERSION + Core::IntelCoverage::EXPLORED_SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;

	static IntelCoverage* Find();   // the running rule, else nullptr

	// Core::IntelCoverage::UnitList
	void All(std::vector<int32_t>& out) override;
	bool Exists(int32_t unit) override;
	void SlotIs(int32_t slot, int32_t unit) override;

	struct JamAction { int32_t unit; bool place; };
	struct Note { bool share; int32_t army, unit, from; };   // share: army takes from's dead ghost of unit; else army's is dropped

	void SetValues(const Core::IntelCoverage::Values& v);
	void SetDefs(std::vector<Core::IntelCoverage::Def> defs);
	void UnitCreated(int32_t unit, int32_t def);
	void UnitDestroyed(int32_t unit);
	void UnitGiven(int32_t unit);
	void Unsettle(int32_t unit);
	void FakePlaced(int32_t fake, int32_t jammer);
	void FakesGone(int32_t jammer);
	void SetRadius(int32_t unit, Core::IntelCoverage::Kind kind, float r);
	const std::vector<JamAction>& Begin(int32_t f);          // the unit list and the jammers' decisions
	const std::vector<Note>& Run(int32_t f, bool changed);   // the pass; changed: fakes were made or removed since Begin
	bool SonarWorks(int32_t unit) const;                     // 12-053: it has a sonar and that sonar is on, built, carried by none, not stunned
	void Sonars(std::vector<int32_t>& out) const { sourceLists.SonarNow(state.sources, out); }
	bool InCloakField(int32_t unit) const;                   // 12-006: same field index as the detection pass
	Core::Targeting::FalseContact FalseContactOf(int32_t army, int32_t fake) const;   // IN2
	bool OrderHoldsOn(int32_t fake) const;   // IN2: an ordered attack on it lasts
	int ReconAt(int army, float x, float z) const;
	Core::IntelCoverage::WaterSight WaterSightAt(int army, float x, float z) const;
	Core::IntelCoverage::Sight VisionAt(int army, float x, float z) const;
	Core::IntelCoverage::Sight RadarAt(int army, float x, float z) const;

	Core::IntelCoverage::State state;

	// One-shot registrations belong to the current synced LuaRules VM, never to a save.
	Core::IntelCoverage::BlipWatches blipWatches;
	void FlushBlips();
	bool Grows(int32_t def) const;   // its sight grows while its upkeep is paid (IN8b)
	bool ViewerStarved(const SimContext& c, const CUnit& u) const;   // a remote viewer of an army whose store ran empty (IN8a)
	std::array<float, 2> ContactPosition(int32_t unit, float x, float z) const;

private:
	void BlipSourceGone(int unit);
	using Group = std::vector<int>;
	void ReadValues(const LuaTable& t);
	Core::IntelCoverage::Def DefOf(const UnitDef& ud) const;
	void HandDefs();
	void PlaceFakes(int32_t jammer, const UnitDef& blip);
	void FollowFakes();
	void RemoveFakes(int32_t jammer);
	static void Hide(int32_t fake);
	void Destroyed(int32_t unit);
	bool AllowOrder(CUnit& u, int32_t team, const Command& c, bool fromSynced) const;
	void Push(int32_t unit);
	void SyncIndex(bool& made);
	void InitFacts();
	void FactsDefData(IntelFactsCore::Cfg& c, size_t n) const;   // 12-015, 12-057, 12-066, 12-067
	void FirstPass();
	void FreeFields(Core::IntelCoverage::Source& s, int32_t unit);
	void FreeAllFields(int32_t keepStamp);
	void Facts(int32_t f, bool all0);
	void FactEvent(const IntelFactsApi::Event& e);
	void ApplySight(CUnit& u, float elmos);
	void Finish(int32_t f, int32_t slot, int32_t flags);
	void DrawField(int32_t f, int32_t unit, size_t k, Core::IntelCoverage::Field& field, int32_t army, float x, float z);
	bool IsCloaked(const CUnit& u, const Core::IntelCoverage::Def& d) const;
	int32_t TurnArmy(int32_t f);
	void Lists(int32_t f, int32_t turn);
	bool Groups();
	void AllyTakes(int32_t army, int32_t from, int32_t unit, bool dead);
	void Detect(int32_t f, int32_t turn, bool refreshSight);
	void RevealCivilians();
	void OnState(int32_t army, int32_t unit, const IntelFactsCore::Row& row, Core::IntelCoverage::Seen now, int32_t f, bool byEvent);
	void FakeContacts(int32_t f, int32_t army, const std::vector<int32_t>& list);
	bool FakeShown(int32_t army, int32_t fake, const IntelFactsCore::Row& row);
	const IntelFactsCore::Row* JammerRow(int32_t jammer) const;
	bool JammerFound(int32_t army, const Core::IntelCoverage::Army& viewer, int32_t jammer, const IntelFactsCore::Row* at) const;
	void Memory(int32_t f, int32_t army);
	void SpoofAndSnap(int32_t slot);
	bool InGroup(int32_t army, int32_t ally) const;
	bool Sees(const char* kind, int32_t army, float x, float z) const;

	float elmosPerMu = 0;
	Core::IntelCoverage::Values configValues;
	std::set<std::string> jamOff;                // codes whose jamming is left out
	std::map<std::string, float> spoofOf;        // by code, map units
	bool armed = false;                          // the armies' radar error is set (each run)
	int32_t stepsPerSecond = 1;
	bool needInit = true, refusedSaid = false;   // needInit: the facts pass is told the rules again
	int32_t gaia = -1, armyCount = 0;            // read at each pass
	std::vector<Group> groups;                   // by army, this step's
	Core::IntelCoverage::ExploredMap explored;    // own vision only, allies merged at read time
	std::vector<uint8_t> globalSight;             // last observer-independent LOS flags, by army
	std::vector<int32_t> turns;                  // the armies' rotation (made once: teams never change)
	IntelFactsApi::Out out;                      // scratch from here
	Core::IntelCoverage::SensorFlags sensorFlags;
	std::vector<int32_t> cand, slice, turnList, freshList;
	std::vector<JamAction> actions;
	Core::IntelCoverage::SourceLists sourceLists;           // Push marks them old: every change of state.sources goes through it
	bool hasCloakSource = false;                            // no field lookups for rosters without cloak fields
	std::vector<Note> notes;
};

} // namespace KT1

#endif
