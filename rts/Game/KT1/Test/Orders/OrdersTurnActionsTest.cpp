/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders: the turn's actions (TurnActions.h). The expected removals are ord_orders.lua's.

#include <string>
#include <vector>

#include "../KT1Test.h"

#include "Game/KT1/Core/Orders/TurnActions.h"
#include "Game/KT1/Core/Orders/TurnTrace.h"

using namespace KT1::Core::Orders;
namespace Trace = KT1::Core::Trace;

namespace {
	using K = CommandKind;

	OrderView E(K kind, uint32_t tag, bool internal, int params = 1) {
		OrderView v;
		v.kind = kind;
		v.tag = tag;
		v.internal = internal;
		v.numParams = static_cast<uint8_t>(params);
		v.params[0] = 7;
		return v;
	}

	TurnUnit U(const std::vector<OrderView>& queue) {
		TurnUnit u;
		u.unit = 3;
		u.defId = 1;
		SetTurnQueue(u, queue);
		u.queueLen = static_cast<int32_t>(queue.size());
		u.queueLenAfter = u.queueLen;
		return u;
	}

	std::string Tags(const std::vector<TurnStrip>& strips) {
		std::string s;
		for (const TurnStrip& t: strips)
			s += (s.empty() ? "" : " ") + std::to_string(t.tag) + "#" + std::to_string(t.index);
		return s;
	}
}

KT1_CASE("ORD-TURN-STRIP-ENTRIES", "side work goes; an attack goes only on one unarmed unit; the own step and the order stay") {
	// side work, an attack on an armed unit, one on an unarmed unit, the own step, an attack with a point, the patrol
	TurnUnit u = U({E(K::Repair, 11, true), E(K::Attack, 12, true), E(K::Attack, 13, true), E(K::Reclaim, 14, true),
	                E(K::Attack, 15, true, 3), E(K::Patrol, 16, false)});
	u.unarmedAttacks = 1u << 2;
	u.own = {14, OwnKind::Reclaim, 7};
	std::vector<TurnStrip> out;
	StripEntries(u, 5, out);
	KT1_CHECK_EQ(Tags(out), std::string("11#0 13#1"));
	out.clear();
	StripEntries(u, 1, out);
	KT1_CHECK_EQ(Tags(out), std::string("11#0"));
	out.clear();
	StripEntries(u, 0, out);
	KT1_CHECK(out.empty());
}

KT1_CASE("ORD-TURN-STRIP-AHEAD", "an entry that is neither internal nor ahead of a fight step is a player's: it stays") {
	// the engine's repair ahead of an internal fight counts as internal; a plain reclaim before a move does not
	const TurnUnit u = U({E(K::Repair, 21, false), E(K::Fight, 22, true), E(K::Reclaim, 23, false),
	                      E(K::Move, 24, false), E(K::Patrol, 25, false)});
	std::vector<TurnStrip> out;
	StripEntries(u, 4, out);
	KT1_CHECK_EQ(Tags(out), std::string("21#0"));
}

KT1_RATE_CASE("ORD-TURN-STRIP-STEP", "the step gives a patrol's removals, and a replayed row gives the same columns") {
	TurnInput in;
	in.hasInit = true;
	in.init.stepsPerSecond = testCase.StepsPerSecond();
	in.init.maxUnits = 16;
	in.init.mapX = in.init.mapZ = 1024;
	in.init.guardCheckS = 0.5f;
	in.init.patrolCheckS = 0.6f;
	in.init.fightCheckS = 0.1f;
	in.init.safetyNetS = 0.27f;
	in.init.reachEveryS = 0.5f;
	in.init.reachWalkingEveryS = 0.1f;
	in.init.defFlags = {0, 0};
	in.now = 1;
	in.events = {{TurnEventKind::Join, 3}};
	in.units = {U({E(K::Attack, 31, true), E(K::Patrol, 32, false)})};
	in.units[0].unarmedAttacks = 1;
	Trace::Bytes bytes;
	Put(bytes, in);
	TurnInput back;
	Trace::ByteReader reader(bytes.View());
	KT1_CHECK(Get(reader, back) && back.units[0].unarmedAttacks == 1);
	State state;
	TurnParams params;
	TurnOutput out;
	RunTurnStep(state, params, back, out);
	KT1_CHECK_EQ(Tags(out.strips), std::string("31#0"));
	Trace::Outputs columns;
	GiveTurnColumns(out, columns);
	auto& rows = columns.Rows();
	KT1_CHECK_EQ(rows["strip_tag"].size(), 1u);
	KT1_CHECK(rows["strip_tag"][0].key[0] == 3 && rows["strip_tag"][0].v[0] == 31.0f);
}
