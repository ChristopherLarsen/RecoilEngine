/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Relations: the rule class, shared by its files (KT1Relations.cpp says what it does).

#ifndef KT1_RULES_RELATIONS_RULE_H
#define KT1_RULES_RELATIONS_RULE_H

#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Core/Relations/Relations.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"

namespace KT1 {

class Relations : public Rule {
public:
	using State = Core::Relations::State;
	Relations();
	void Start() override;
	void PushLua(lua_State* L) override;
	void LuaPasses(std::vector<LuaPass>& out) const override;    // RelationsPasses.cpp
	void RunPass(const std::string& pass, int f) override;
	int PassCallIn(const std::string& pass, const std::string& callin, lua_State* L, int first) override;
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	void OwnValues();                                            // the game's values, after a test's
	uint32_t SaveVersion() const override { return Core::Relations::SAVE_VERSION; }
	uint32_t MinLoadVersion() const override { return Core::Relations::MIN_SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static Relations* Find();   // the running rule, else nullptr

	// mch_alliance.lua; the text: the Lua's second value; done: its first
	const char* Offer(int32_t a, int32_t b, bool& done);
	const char* Accept(int32_t a, int32_t b, bool& done);
	const char* MayAlly(int32_t a, int32_t b) const;             // nullptr: yes; both of the above ask it
	void Reject(int32_t a, int32_t b);
	void Never(int32_t a, int32_t b);
	const char* Break(int32_t a, int32_t b, bool& done);
	const char* MayOrder(int32_t issuer, int32_t owner) const;   // nullptr: yes
	const char* Focus(int32_t issuer, int32_t owner);            // nullptr: done
	const char* SetOverflow(int32_t team, bool on);              // nullptr: done
	float GiveResource(int32_t giver, int32_t receiver, size_t resource, float share);   // share < 0: the default
	const char* GiveUnits(int32_t giver, int32_t receiver, const std::vector<int32_t>& units, const std::string& mode, std::vector<int32_t>& done, std::vector<int32_t>& refused);
	bool CanGive(const CUnit& u, int32_t giver, int32_t receiver, const std::string& mode, std::vector<int32_t>* cargo = nullptr) const;
	void QueueGive(int32_t giver, int32_t receiver, const std::vector<int32_t>& units);   // each gives itself when it gets to the order
	void Arrivals(int32_t f, const std::string& giftMode);
	void Begin();                                                // the relations at the start
	void Civilians();                                            // 15-012, 15-025: civilian armies at the start
	bool Neutral(int32_t a, int32_t b) const;                    // 15-003: a neutral pair takes no aim at each other
	void Enforce();

	// mch_pings.lua
	bool Ping(int32_t team, const std::string& kind, float x, float z, int32_t frame);
	bool LaunchPing(int32_t team, float x, float z, int32_t frame);
	int32_t MarkAdd(int32_t team, float x, float z, const std::string& name);
	bool MarkMove(int32_t team, int32_t id, float x, float z);
	bool MarkRename(int32_t team, int32_t id, const std::string& name);
	bool MarkDelete(int32_t team, int32_t id);
	bool MarkRenew(int32_t team, int32_t id);
	void OwnerDefeated(int32_t team);
	void Watch();                                                // alliances changed: every marker is sent again

	// mch_defeat.lua
	void Defeated(int32_t team, int32_t f, const std::string& how);
	void Abandon(int32_t team, int32_t f, const std::string& how, const std::string& command);   // recheck 01-019
	void Handovers(int32_t f);
	void Handover(const Core::Relations::Pending& p, bool keepCommand = false, const std::string& mode = std::string(), Core::Relations::SharedArmy* temporary = nullptr);
	void CompleteShare(int32_t team, int32_t frame, const std::string& mode, bool keepCommand);
	void CheckCommanders(int32_t frame);
	void Removing(int32_t team, const std::string& mode = "keep");
	void TakeBack(int32_t team);                                 // the units it lent to others come home

	bool Message(int32_t team, const std::string& msg, const std::string& giftMode);   // a player's: true when it was one of these

	State state;
	std::vector<Doors::Note> notes, handed;                      // handed: the handovers
	std::vector<int32_t> walls;                                  // unit defs: a defeated army's walls

	static bool Allied(int32_t a, int32_t b);

private:
	void Open();
	void BreakTest();
	void FindWalls();
	bool AllowOrder(lua_State* L, int first) const;
	void Tell(const Doors::Note& n);                             // the interface's, and a test's
	bool AllianceMessage(int32_t team, const std::string& verb, const std::string& rest, const std::string& giftMode);
	void GiveMessage(int32_t team, const std::string& verb, const std::string& rest, const std::string& giftMode);
	void MarkerMessage(int32_t team, const std::string& op, const std::string& rest);
	void Marked(const char* op, int32_t team, int32_t id, float x, float z, const std::string& name);
	void Publish(int32_t a, int32_t b, bool on);
	void ClearOffers(int32_t team);
	static std::vector<int32_t> Teams();
};

} // namespace KT1

#endif
