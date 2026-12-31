/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Formations: the rule class, shared by its files (KT1Formations.cpp says what it does).

#ifndef KT1_RULES_FORMATIONS_RULE_H
#define KT1_RULES_FORMATIONS_RULE_H

#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Formations/FormationState.h"
#include "Game/KT1/Core/Formations/GuardRings.h"
#include "Game/KT1/Core/Formations/StandMemory.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"

namespace KT1 {

class Formations : public Rule {
public:
	using Num = Core::Formations::Num;
	struct Layout {
		Core::Formations::LayoutValues values;
		std::vector<Core::Formations::RankPoint> ranks;
	};
	struct MoveOrder {
		Num x = 0, z = 0, fx = 0, fz = 0, kind = 0;
		bool travel = true, shift = false;
		int32_t order = 0;
		bool hasOrigin = false;          // DS-000095: the slots are laid from (originX, originZ), not from the point x, z
		Num originX = 0, originZ = 0;
		bool leg = false;                // FRM-006 R10: a patrol's point whose start is given already
	};

	Formations();
	void LoadConfig(const LuaTable& t) override;
	void Start() override;
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	bool PassGone(const std::string& name, const UnitGone& gone) override;
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	bool PassHears(const std::string& name, const OrderAsk& order) override;
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override { return Core::Formations::SAVE_VERSION; }
	uint32_t MinLoadVersion() const override { return Core::Formations::SAVE_VERSION_NO_NEXT; }   // Load reads 5 to 13
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static Formations* Find();   // the running rule, else nullptr
	bool PreviewMember(int32_t def, Core::Formations::Member& member) const;

	// GG.Frm.Move: gives the units their slots
	std::vector<Core::Formations::Slot> Move(const std::vector<int32_t>& units, const MoveOrder& o, Core::Formations::Batch* lay = nullptr);   // lay: only works the places out, into it
	void UseFixture(const std::string& name);   // "": the running data set's (tests)
	bool ShareLane(const CUnit& a, const CUnit& b) const;   // FRM-005 v1: same formation lane (dev reader)

	// FRM-006 (FormationsApi.h; KT1FormationLeader.cpp)
	bool Follows(const CUnit& u, Num x, Num z) const;
	bool KeepsLeg(const CUnit& u) const;
	bool Waits(const CUnit& u) const;
	bool OrderOver(const CUnit& u) const;
	void EndOrder(const CUnit& u);                         // its move order is over with the group's
	bool WaitsForRow(const CUnit& u) const;                 // MO2b (KT1Formations.cpp)
	void QueueReplaced(int32_t unit);                       // an order has just replaced the unit's queue (FormationsApi.h)

	Core::Formations::State state;
	Core::Formations::GuardValues guard;
	bool hasGuard = false;   // set by LoadConfig: on with the data set's guard values, else the built ones (Q-FRM)

private:
	struct Info {
		Core::Formations::Member member;
		Num turnRate = 0;
		bool mobile = false, fly = false;
		bool backs = true;                   // FRM-001 v9 R15: trailing, it makes the formed part back up
	};
	bool Allow(const Command& c, const CUnit& u, int32_t team, int32_t player);
	void Accepted(int32_t unit, const Command& c);
	void Serve(int frame, const std::vector<Core::Formations::Batch>& list);   // starts these batches
	void ServeSplit(int frame, int32_t most);               // kt1orderspread 10001 on: at most so many orders, one group's too
	void ServeHalves(int frame, size_t over);               // kt1orderspread 20001 on: half of a big order now, half in the next step
	void Lay(int frame, size_t at);                         // this batch gets its places and stays in line
	void GiveLaid(const Core::Formations::Batch& b);
	static MoveOrder OrderOf(const Core::Formations::Batch& b);
	Core::Formations::Planned Place(CUnit& u, const Core::Formations::Slot& s, int32_t group, const MoveOrder& o, Core::Formations::AssignedGrid& assigned, Core::Formations::StandMemory& ground) const;
	void GivePlace(const Core::Formations::Planned& p, const Core::Formations::MoveFacts& facts, const MoveOrder& o);
	void GiveLater(const Core::Formations::Later& order);
	bool WaitsBehind(const Command& c, const CUnit& u, int32_t player);   // kt1orderspread: the order waits behind the unit's batch
	void Lags();
	void Backup(Core::Formations::Group& g, const std::vector<std::pair<int32_t, Num>>& lags, const std::vector<Num>& owns, Num slowestSpeed, Num place);
	void RestAhead(int32_t frame);           // the frame's Rest of every held unit, those under way found on all threads
	bool OnItsWay(int32_t id, const Core::Formations::HoldRecord& m) const;   // Rest would change nothing
	void Rest(int32_t id, Core::Formations::HoldRecord& m, int32_t f);
	void Retry(CUnit& u, Core::Formations::HoldRecord& m, Num off, int32_t f);
	void Turn(CUnit& u, Core::Formations::HoldRecord& m, int32_t f);
	void GuardFrame();
	void LayForm(Core::Formations::GuardForm& form, const std::vector<int32_t>& ids, const Core::Formations::GuardedNow& at, const Core::Formations::GuardTrig& trig);
	void Replan(Core::Formations::Group& g, const std::vector<int32_t>& ids);   // 03-047
	void Give(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options = 0);
	void Give(CUnit& u, int32_t cmd, std::initializer_list<float> params, int32_t options = 0);   // a braced list: SupComGiveNoAlloc builds no vector
	std::vector<Core::Formations::Slot> PatrolGroup(const std::vector<Core::Formations::Member>& members, const MoveOrder& o);   // ORD-004 v13 R10
	bool PatrolStart(CUnit& u, bool shift);   // UI-153 v11 R25: the start of a player-given patrol
	void Uncap(int32_t unit, Core::Formations::HoldRecord& m);
	void EndHold(int32_t unit);
	void Advance(const CUnit& u);   // DS-000128: the next queued move's hold, once the running move is over
	const Info& InfoOf(const CUnit& u) const;
	// FRM-006: one leader finds the path, the others steer to places that move with it (KT1FormationLeader.cpp)
	void ReadLeaderSwitch();
	void LeadPass(int32_t frame);
	void LeadGroup(int32_t key, const Core::Formations::Group& g, Core::Formations::LeadState& lead, int32_t frame);
	struct Led {                             // a member of the group LeadGroup is at
		CUnit* unit = nullptr;               // null: not on this leg
		const Core::Formations::HoldRecord* hold = nullptr;
		Core::Formations::Follower* follower = nullptr;
		Num away = 0;                        // elmos to the leader
		int32_t still = 0;                   // frames
		bool fly = false;
		bool steers = false;                 // SteerMember has something to look at
	};
	struct LeadNow {                         // the group's leader this step
		const CUnit* leader = nullptr;
		const Core::Formations::HoldRecord* slot = nullptr;
		Core::Formations::Flat ahead;
		Num error = 0, farthest = 0;
		bool steering = false, arrived = false, pathWait = false;
		int32_t frame = 0;
	};
	void PlaceMember(Led& l, const LeadNow& now) const;   // writes only the member's follower record and its move type's aim: any thread
	bool AimMember(const Led& l, const LeadNow& now) const;
	void SteerMember(const Led& l, const LeadNow& now);
	// `counts`: a member may be one the leg counts once (an aircraft), so all are looked at
	bool LegReady(int32_t key, const Core::Formations::Group& g, Core::Formations::LeadState& lead, int32_t frame, bool counts) const;
	bool InPlace(const CUnit& u, const Core::Formations::HoldRecord& m, Num reach) const;
	static bool Engaged(const CUnit& u, const Core::Formations::HoldRecord& m);
	static bool OnOwnPath(const CUnit& u);   // a ground member that is no follower now
	void ReleaseFollower(int32_t unit);
	void NextPatrolLeg(const CUnit& u, Core::Formations::HoldRecord& m);
	std::vector<Core::Formations::Slot> PatrolInFormation(const std::vector<Core::Formations::Member>& members, const MoveOrder& o);

	std::map<std::string, Layout> layouts;   // "": the running data set's; the rest fixtures
	std::string layout;
	std::vector<Info> infos;                 // by def id
	std::vector<uint8_t> restLook;           // RestAhead's, by unit id; kept between steps for its memory only
	std::vector<int32_t> formedUp;           // LeadPass's: the members of groups that have just formed up
	std::vector<Led> led;                    // LeadGroup's, the same
	bool leaderOn = true;                    // FRM-006's switch, read by Start
	int32_t servedAt = -1;                   // DESIGN: -1 never; the frame of `servedNow`, the batches started in it: one mark each
	uint32_t servedNow = 0;
	void Heard(int32_t unit, const Command& c, int32_t player);   // an order all rules let through
	bool Chosen(int32_t unit, int32_t player) const;        // a player's order, one a rule gives in its place, or the computer player's
	Core::Formations::ChosenOrder chosen;    // kt1orderspread; not kept between calls
	int32_t giving = -1;                     // the unit GiveLater gives an order to now, -1 none; not kept between calls
	bool issuing = false;                    // inside its own orders; not kept between calls
	int giveNoAlloc = -1;                    // SupComGiveNoAlloc (mod option, default off), read once on first use
	struct {
		int32_t unit = -1, group = 0;
		Num x = 0, z = 0;
		int32_t order = 0, startRow = 0;
	} pending;                               // FRM-006: the slot order being given, its hold not made yet; not kept between calls
};

} // namespace KT1

#endif
