/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Silo: the rule class, shared by its files (KT1Silo.cpp says what it does).

#ifndef KT1_RULES_SILO_RULE_H
#define KT1_RULES_SILO_RULE_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Silo/MissilePath.h"
#include "Game/KT1/Core/Silo/SiloState.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "System/float3.h"

class CUnit;
struct UnitDef;

namespace KT1 {

class Silo : public Rule {
public:
	using Def = Core::Silo::Def;
	using Missile = Core::Silo::Missile;
	struct Redirected { int32_t unit, missile; float x, z, fromX, fromZ, toX, toZ; };
	struct Ended { int32_t kind, dead, owner; };
	struct Launched { bool done = false; bool ping = false; float x = 0, y = 0, z = 0; int32_t team = 0; };   // the order's mark, and the launch ping

	Silo();
	void LoadConfig(const LuaTable& cfg) override;
	void ConfigValues(Data::Values& v) const override;
	void Start() override;
	// spc_silo.lua's place among the gadgets
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	bool PassGone(const std::string& name, const UnitGone& gone) override;
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	static void Ping(const Launched& o);        // a strategic launch's ping to its army's allies
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override { return Core::Silo::SAVE_VERSION; }
	uint32_t MinLoadVersion() const override { return Core::Silo::MIN_SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static Silo* Find();   // the running rule, else nullptr

	// KT1Silo.cpp
	bool Created(int32_t u, int32_t def);       // true: a silo
	void Destroyed(int32_t u);
	void Upgraded(int32_t u);                   // its upgrade weapons changed: the silo they bring comes, changes or goes
	void Publish(int32_t u);
	void ShowSwitch(int32_t id) const;
	bool Order(int32_t u, int32_t cmd, const std::vector<float>& params, Launched& out);   // false: refused (launch_range)
	bool Launch(int32_t u, float x, float y, float z, int32_t target, Launched& out);
	// the queued launch at the front: remove; refuse 1 launch, 2 launch_range; out.done: carried out
	void Fallback(int32_t u, int32_t cmd, const std::vector<float>& params, int32_t tag, bool& remove, int32_t& refuse, Launched& out);
	// 0 yes, 1 no, 2 refuse launch, 3 refuse launch_range, 4 refuse silobuild, 5 stopped (allowed), 6 the build switch was set
	int32_t Allow(int32_t u, int32_t def, int32_t cmd, const std::vector<float>& params, bool shift, Launched& out);
	void Frame(int32_t f);

	Core::Silo::State state;
	std::vector<Redirected> redirected;         // of this step
	std::vector<Ended> ended;

private:
	// SiloDefs.cpp
	std::map<std::string, float> firePeriods, buildTimes;   // seconds, by unit code in lower case
	float tmdShotSpeed = 0;                                 // map units per second
	void BuildDefs();
	void SiloDef(const UnitDef& ud, Def& d) const;
	// the silos that upgrade weapons bring (weapon customParams silo_kind), appended to state.defs behind the unit defs,
	// by (unit def, weapon def); rebuilt from the defs at Start, not saved
	std::map<std::pair<int32_t, int32_t>, int32_t> upgradeSilos;
	int32_t firstUpgradeDef = 0;
	static void Buttons(CUnit& u, const Def& d);
	static void DropButtons(CUnit& u);
	static void Refused(int32_t unit, int32_t answer);

	void Build(int32_t f);
	bool Target(const std::vector<float>& params, float& x, float& z) const;
	Core::Silo::FireAt Plan(int32_t u, const std::vector<float>& params, bool& inBand) const;
	static void Granted(void* self, const SimContext& context, int unit, uint32_t tag, float share);

	// SiloFlight.cpp
	static Core::Silo::Trig EngTrig();          // the engine's own, for a missile's path
	void AimPoint(const CUnit& t, const Core::Silo::Def& missile, float rx, float rz, float& x, float& y, float& z) const;
	float3 Tube(const CUnit& u, int32_t weaponDef, int32_t tube, float3* way = nullptr) const;   // where a missile of that weapon leaves it; way: and along what
	void LeaveTubes(int32_t f);
	void PickAim(int32_t f);
	void Engage(int32_t f);
	void Defend(int32_t f, int32_t unit, int32_t after);
	float InterceptorDamage(const CUnit& u) const;   // what its interceptor takes off a missile
	void Fly(int32_t f);
	bool FlyOne(int32_t f, int32_t id, Core::Silo::Icpt& i);
	void KillAircraft(int32_t by, int32_t ally, float ax, float az, float bx, float bz);   // along an interceptor's step
	void Flares(int32_t f);
	void Missiles(int32_t f);
	void Redirect(int32_t id, Missile& m, int32_t f);
	void ShotStep(Missile& m, int32_t f) const;
	void Defences(int32_t f);
	void Hit(const Missile& m);
	void Deliver(const Core::Silo::Wave& w, const Core::Silo::Band& b);
	bool Pulse(Core::Silo::Wave& w, int32_t f);
	void Waves(int32_t f);
	void Report(const Missile& m, const Def& d, const float (&pos)[3], float radius);   // DS-000217: the impact, to the explosion's listeners
	void DamageFeatures(int32_t owner, const Def& d, const float (&pos)[3], float lo, float hi, float damage);   // DS-000221
	void Damage(int32_t owner, int32_t ally, bool friendly, int32_t unit, float damage);

	float MU = 1, FPS = 1;
	bool anyRedirect = false, anyAbm = false, defsRead = false;
	Economy::ConsumerId consumer = 0;

public:
	void DefsRead();   // after the defs are set
	bool Launching(int32_t unit, float holdS, int32_t born = 0) const;   // Core/Silo/Hatch.h
	bool TubeOpen(int32_t unit, int32_t weaponDef, int32_t tube, int32_t tubes, float holdS, int32_t born) const;
	bool Paused(const CUnit& u) const;
	// where an interceptor of this unit is drawn to start; its flight is reckoned from the unit's middle. False: no such unit
	bool InterceptorTube(int32_t unit, float3& out, float3& way, float3& front) const;   // for the look only: where, along what, and the launcher's front
};

} // namespace KT1

#endif
