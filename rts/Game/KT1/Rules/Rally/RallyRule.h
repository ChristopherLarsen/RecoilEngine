/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Rally: the rule class, shared by its files (KT1Rally.cpp says what it does).

#ifndef KT1_RULES_RALLY_RULE_H
#define KT1_RULES_RALLY_RULE_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Rally/RallyCore.h"
#include "Game/KT1/Core/Rally/RallyState.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"

namespace KT1 {

// while it lives, the orders given are Rally's own, to a unit it sends off (PickupApi::ExitOrders)
struct SendingOff {
	SendingOff();
	~SendingOff();
};

class Rally : public Rule {
public:
	using Kept = Core::Rally::KeptOrder;
	Rally();
	void LoadConfig(const LuaTable& t) override;
	void Start() override;
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	bool PassGone(const std::string& name, const UnitGone& gone) override;
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	bool PlayerMessage(const std::string& msg, int player) override;   // rally_set, rally_clear
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override { return Core::Rally::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static Rally* Find();   // the running rule, else nullptr
	static bool Factory(const CUnit& u);
	static bool Mobile(const CUnit& u);   // SP5a: a mobile factory: its own moves drive it, CUSTOM_FACTORY_RALLY moves its rally
	static bool HasRally(const CUnit& u) { return Factory(u) || Mobile(u); }
	bool AllowMobile(const CUnit& u, bool patrol, const std::vector<float>& params, bool shift);
	bool GiveRally(CUnit& u, int32_t fac, bool queued);
	static Core::Rally::Kind KindOf(int32_t cmd);

	bool Allow(int32_t fac, int32_t cmd, const std::vector<float>& params, bool shift, bool fromLua);   // false: kept as rally
	void Set(int32_t fac, int32_t cmd, const std::vector<float>& params, bool add);
	void SetByScript(int32_t fac, int32_t cmd, const std::vector<float>& params, bool add);   // FAC-002 v9 R8e: a rally set by script
	void Clear(int32_t fac);
	void MovePoint(int32_t fac, int32_t i, float x, float y, float z);   // audit-waypoint-editing W2: a dragged rally node
	void RemovePoint(int32_t fac, int32_t i);                             // W3: a rally node dropped off the map
	void FromFactory(int32_t unit, int32_t fac);
	void GiveKept(CUnit& u, const std::vector<Kept>& orders);
	void Frame(int32_t f);
	void Destroyed(int32_t unit);
	void Given(int32_t unit);

	bool GuardAllow(int32_t fac, int32_t cmd, const std::vector<float>& params, bool fromLua);   // false: refused
	void AssistFrame(int32_t f);
	int32_t Of(int32_t fac) const;   // the factory it assists, NO_UNIT: none

	// where `leaving` leaves the factory: over the ramps of our model where the data lists them (a unit on the ground), else the original's
	std::vector<Core::Rally::ExitPoint> ExitPoints(const CUnit& fac, const CUnit& leaving) const;

	Core::Rally::State state;

	void TargetUpgraded(const Core::Rally::State::TargetCarry& carry, int32_t old, int32_t made);   // after the old one is gone

private:
	void Publish(int32_t fac);
	void GroundExit(CUnit& u, const CUnit& fac, int32_t rest, const std::vector<Kept>* list);
	void Hold(CUnit& u);
	bool Drive(CUnit& u, const CUnit& fac, const std::vector<Kept>* rally);   // RallyDrive.cpp: FAC-002 v8/v9 driven exit
	bool EngineOnly(const CUnit& u, const CUnit& fac) const;    // the queue holds only the engine's factory steps
	bool ScriptRally(int32_t fac) const;                          // FAC-002 v9 R8e: the factory's rally was set by script
	void RallyAfter(CUnit& u, int32_t fac, size_t first, bool queued);       // R8e: the rally's later orders after the drive
	void ShortRest(const CUnit& u, Core::Rally::DriveFacts& f) const;   // FAC-002 U: stops short of a unit on its rest point
	bool RoundStander(const CUnit& u, float x, float z, float& wx, float& wz) const;   // FAC-002 U: a point beside a unit that stands on the way
	bool FreeSpot(const CUnit& u, float& x, float& z, float laneX, float laneZ) const;      // FAC-002 U: a rest point no other unit stands on
	bool Clear(const CUnit& u, const Core::Rally::DrivePlan& p, int32_t n, bool* fixed = nullptr) const;
	void EndDrive(CUnit& u, bool toRest);
	void DriveFrame(int32_t f);
	void LaunchFrame();
	bool Rebuild(CUnit& u, Core::Rally::Leaving& p);
	void Look(int32_t id, int32_t f);
	void AssistLook(int32_t a, int32_t f, std::vector<int32_t>& gone);
	const std::vector<Core::Rally::ExitPoint>* Ramps(const CUnit& fac, const CUnit& leaving) const;   // nullptr: none listed for it
	static std::string CodeOf(const CUnit& u);
	void Created(CUnit& u, bool guardOnly);
	void Spin(const CUnit& u, CUnit& fac);                        // DS-000171: fac starts u: its turn on the build point
	static Core::Rally::RallyOrder CoreOf(const Kept& k);
	Core::Rally::Values config;
	std::map<std::string, std::vector<Core::Rally::Point>> configPoints;   // by factory code
	std::map<std::string, std::vector<Core::Rally::Num>> configSpins;      // by factory code, one per point, degrees
	std::map<std::string, std::vector<Core::Rally::ExitPoint>> configRamps;   // by factory code: our model's ramps (playtest bug 32)
	std::map<std::string, std::vector<Core::Rally::Num>> configRampSpins;
	std::map<std::string, Core::Rally::Num> productSpins;                  // by product code: its own turn, degrees
	void Order(CUnit& u, const Kept& k, int32_t options);
};

} // namespace KT1

#endif
