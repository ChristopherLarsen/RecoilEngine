/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <array>
#include <chrono>
#include "System/Log/ILog.h"

// Host-only wall times in microseconds. Only the main thread advances the
// checkpoint clock. Path slots have one writer per logical lane until join.
namespace KT1::StepCosts {
	using Clock = std::chrono::steady_clock;
	enum Phase { Start, Pre, GameFrame, Map, Snapshot, Switch, Avoid, Follow, Heading, Position,
		PreCollision, Collision, Events, Ground, General, Pass, Units, Weapons, AfterUnits, PathPrep,
		PathBatch, PathTail, Scripts, Los, Post, Wait, Count };
	struct alignas(64) Lane { int count=0, sum=0, longest=0; };
	inline bool trace=false;
	inline int width=1;
	inline Clock::time_point last;
	inline std::array<int,Count> costs{};
	inline std::array<Lane,8> lanes{};
	inline int Us(Clock::duration d) { return int(std::chrono::duration_cast<std::chrono::microseconds>(d).count()); }
	inline void StartStep() {
		if (!trace) return;
		costs={};
		lanes={};
		last=Clock::now();
	}
	inline void Mark(Phase slot) {
		if (!trace) return;
		const auto now=Clock::now();
		costs[slot]+=Us(now-last);
		last=now;
	}
	struct Request {
		int index;
		Clock::time_point t{};
		explicit Request(int lane):index(trace && lane>=0 && lane<int(lanes.size())?lane:-1) {
			if (index>=0) t=Clock::now();
		}
		~Request() {
			if (index<0) return;
			const int elapsed=Us(Clock::now()-t);
			auto& s=lanes[index];
			++s.count; s.sum+=elapsed;
			if (s.longest<elapsed) s.longest=elapsed;
		}
	};
	inline void Emit(int tick) {
		if (!trace) return;
		Mark(Wait);
		const auto& c=costs;
		LOG("[KT1Step] f=%d us=%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d",
			tick,c[Start],c[Pre],c[GameFrame],c[Map],c[Snapshot],c[Switch],c[Avoid],c[Follow],c[Heading],c[Position],
			c[PreCollision],c[Collision],c[Events],c[Ground],c[General],c[Pass],c[Units],c[Weapons],c[AfterUnits],
			c[PathPrep],c[PathBatch],c[PathTail],c[Scripts],c[Los],c[Post],c[Wait]);
		#define KT1_LANE(i) lanes[i].count,lanes[i].sum,lanes[i].longest
		LOG("[KT1Lanes] f=%d jobs=%d,%d,%d %d,%d,%d %d,%d,%d %d,%d,%d %d,%d,%d %d,%d,%d %d,%d,%d %d,%d,%d",
			tick,KT1_LANE(0),KT1_LANE(1),KT1_LANE(2),KT1_LANE(3),KT1_LANE(4),KT1_LANE(5),KT1_LANE(6),KT1_LANE(7));
		#undef KT1_LANE
	}
}
