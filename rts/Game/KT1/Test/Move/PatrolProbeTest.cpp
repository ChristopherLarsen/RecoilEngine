/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Orders/QueuePrefix.h"
#include "Game/KT1/Core/Orders/TurnStep.h"
#include "Game/KT1/Core/IntelCoverage/SensorFlags.h"
#include <array>
#include <deque>
#include <vector>

KT1_CASE("PATHPROBE-ORDERS", "direct prefix matches the full order conversion including unused entries and long tails") {
	using namespace KT1::Core::Orders;
	TurnUnit ref, out;
	for (int n : {0,1,7,8,9,64,257,1024,4,0}) {
		std::deque<OrderView> commands;
		for (int i=0; i<n; ++i) {
			OrderView v;
			v.id = i+3;
			v.kind = i%2 ? CommandKind::Attack : CommandKind::Other;
			v.options = uint8_t(i);
			v.tag = unsigned(17*i);
			v.shift = i%2;
			v.internal = i%3;
			v.numParams = uint8_t(i*19);
			v.params.fill(float(i+4));
			commands.push_back(v);
		}
		std::vector<OrderView> full(commands.begin(),commands.end());
		SetTurnQueue(ref,full);
		int reads = 0;
		ReadPrefix(out,commands,[&](const OrderView& v) {++reads; return v;});
		KT1_CHECK(out.queueLen == n && reads == ref.numQueue && out.numQueue == ref.numQueue);
		for (size_t k=0; k<out.queue.size(); ++k) {
			const auto& a=ref.queue[k];
			const auto& b=out.queue[k];
			KT1_CHECK(a.id==b.id && a.kind==b.kind && a.tag==b.tag && a.options==b.options);
			KT1_CHECK(a.internal==b.internal && a.shift==b.shift && a.numParams==b.numParams && a.params==b.params);
		}
	}
}

KT1_CASE("PATHPROBE-INTEL", "derived sensor flag handles negative lookups, source replacement, id reuse and reload") {
	KT1::Core::IntelCoverage::SensorFlags flags;
	std::array<unsigned, 257> masks{};
	flags.Reset(masks.size());
	unsigned seed=71;
	for (int i=0; i<100000; ++i) {
		seed=seed*1664525u+1013904223u;
		const int id=int((seed>>7)%masks.size());
		if (i%7==0) {
			masks[id]=seed&15u;
			flags.Forget(id);
		}
		if (i%29==0) {
			masks[id]=0;
			flags.Forget(id);
		}
		if (i%997==0) {
			flags.Reset(masks.size());
			masks.fill(i&1);
		}
		int calls=0;
		auto read=[&]{ ++calls; return masks[id]!=0; };
		KT1_CHECK(flags.NeedsAnswers(id,read)==(masks[id]!=0));
		KT1_CHECK(flags.NeedsAnswers(id,read)==(masks[id]!=0) && calls<=1);
	}
	for (int id : {-1,257,1024}) {
		flags.Forget(id);
		KT1_CHECK(flags.NeedsAnswers(id,[]{return true;}));
		KT1_CHECK(!flags.NeedsAnswers(id,[]{return false;}));
	}
}
