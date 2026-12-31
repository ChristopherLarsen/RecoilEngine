/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <array>
#include <chrono>
#include <cstdio>
#include <string>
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
	// Serial-only nested slices, separate from the exclusive phase clock.
	// Sample one of 13 residues so the eight-tick structure scan rotates
	// through all of them. Costs here are nanoseconds, not microseconds.
	// Listeners is eventHandler.GameFrame: the rules' own passes (Passes, the part of it in PassHost.cpp) and whoever else listens.
	// A player's match has no Lua there; in a development run Listeners less Passes is mostly the Lua test gadgets.
	enum Part { Collect, Changes, Target, Rules, FrameStart, Listeners, Effects, Gap, Waypoints, Structures, Crossing, Yield, CrossQuery, Passes,
		// Ground split, same sample and x13 as Gap..CrossQuery: the whole Update, the base update, its parts, the moved event
		GUpdate, GBase, GBSync, GBMove, GBKeep, GBWater, GBOwner, GMoved,
		// Formations::Move, every call (not sampled): the whole move, member build, layout, slot loop, CanStand, fallback spiral, Give
		MMove, MMembers, MPlan, MLoop, MCan, MFall, MGive,
		// Sub-passes of Orders (serial, nested: OPre holds OReclaim..OFerry, OWalk holds OSafety..OCaps), of the intel coverage
		// pass and of the Intel detection run (IDDecide is the serial loop or the parallel compute phase), every call, timing only
		OPre, OInsert, OAMove, OWalk, ORepeat, OAssist, OReclaim, OSelfD, OTrack, OFerry, OSafety, OTurns, OCaps,
		ICFacts, ICLists, ICDetect, ICFake, ICMemory, ICSnap,
		IDPrep, IDWarm, IDDecide, IDCommit,
		// Inside OAMove (many calls a step): the seen list, a fight's reach without and with the line of fire, a pick's test of one
		// enemy, a new move goal, a builder's search. Inside OTrack: the movers' list, their facts, the walk, its fills and what stands ahead
		AMSeen, AMReach, AMLine, AMPick, AMGoal, AMWork, TRMovers, TRFacts, TRWalk, TRFill, TRAhead,
		// The formations' pass: orders served, the leaders, the members' lag, each member's hold
		FOServe, FOLead, FOLags, FORest,
		// Shots against what they may hit, once a shot (calls: shots): who is near, ground and water, shields, units, wrecks and trees, the strike
		PHGather, PHGround, PHShields, PHUnits, PHWrecks, PHStrike,
		// An order given to one unit (calls: orders): the rules asked whether it may, all who are told, the queue with the unit's
		// first look at it; inside that a new move goal, its path request and its sound.
		// Inside GVAsk: our own rules (AllowChain), and the Lua test gadgets that no player's match has. A rule that gives an order
		// itself is asked again inside its own time, so GVRules counts that order twice
		GVAsk, GVTell, GVQueue, GVGoal, GVPath, GVSound, GVRules, GVLua,
		// the interface told of an order given or ended (calls: one each): in GVTell and in GVQueue, and wherever else an order ends
		GVHud,
		// The phase Scripts taken apart ([KT1Split], SPLIT_NAMES in this order). Shots: tested against what they may hit (all that a hit sets
		// off is in it), moved, effects; the pieces of building; wrecks; our unit scripts, their piece animation on all threads and its serial end;
		// feet and passengers after it; wind
		SPHits, SPMove, SPEffects, SPNano, SPWrecks, SPScripts, SPAnim, SPAnimEnd, SPStance, SPWind,
		// Inside those, but also counted when another phase causes them: explosions, unit deaths, the listeners of a new and of an ended shot.
		// One inside another of its kind counts once
		SPBlast, SPDeath, SPShotNew, SPShotEnd,
		// Inside SPScripts, one unit in 13 (times 13 for the whole): the script itself, its look at the charges
		SPNative, SPCharges,
		// The phase Units taken apart: sight states, the slow update, the serial update, state and weapon vectors on all threads, their events
		SPSight, SPSlow, SPUpdate, SPVectors, SPEvents,
		// From the phase Pre: units and wrecks. From the end of the step: the sync hash
		SPPreUnits, SPPreWrecks, SPHash, Parts };
	inline constexpr int SplitFirst = SPHits;
	inline constexpr std::array<const char*, Parts - SplitFirst> SPLIT_NAMES = {"shots_hit", "shots_move", "effects", "nano", "wrecks", "scripts", "anim",
		"anim_end", "stance", "wind", "blast", "death", "shot_new", "shot_end", "script13", "charges13", "sight", "slow", "update", "vectors", "events",
		"pre_units", "pre_wrecks", "hash"};
	inline constexpr int SubFirst = OPre;
	inline constexpr int SliceParts = Passes + 1;
	inline std::array<long long, Parts> times{};
	inline std::array<int, Parts> calls{};
	inline Clock::time_point previous, current;
	inline int draws=0, drawUs=0;
	inline bool Sample(int frame, int id) { return trace && (frame + 3*id) % 13 == 0; }
	struct Slice {
		Part part;
		bool enabled;
		Clock::time_point at;
		explicit Slice(Part p, bool on=true):part(p),enabled(trace && on) {
			if (enabled) at=Clock::now();
		}
		~Slice() {
			if (!enabled) return;
			times[part]+=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-at).count();
			++calls[part];
		}
	};
	// as Slice, for what may set off another of its kind: only the outermost counts. Main thread only
	inline std::array<int, Parts> inside{};
	struct Outer {
		Part part;
		bool on;
		Slice slice;
		explicit Outer(Part p):part(p),on(trace),slice(p, inside[p]==0) { if (on) ++inside[part]; }
		~Outer() { if (on) --inside[part]; }
	};
	struct Draw {
		Clock::time_point at;
		Draw() { if (trace) at=Clock::now(); }
		~Draw() {
			if (!trace) return;
			drawUs+=Us(Clock::now()-at);
			++draws;
		}
	};
	inline void StartStep() {
		if (!trace) return;
		times={}; calls={};
		previous=current;
		current=Clock::now();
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
	// a profile line: to the frame benchmark's file while that is on, else to the log
	inline void (*sink)(const char*) = nullptr;
	template<typename... T> void Say(const char* format, T... values) {
		char text[4096];
		std::snprintf(text, sizeof(text), format, values...);
		if (sink != nullptr) sink(text);
		else LOG("%s", text);
	}
	inline void Emit(int tick, float speed, float wanted) {
		if (!trace) return;
		Mark(Wait);
		const auto& c=costs;
		Say("[KT1Step] f=%d us=%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d",
			tick,c[Start],c[Pre],c[GameFrame],c[Map],c[Snapshot],c[Switch],c[Avoid],c[Follow],c[Heading],c[Position],
			c[PreCollision],c[Collision],c[Events],c[Ground],c[General],c[Pass],c[Units],c[Weapons],c[AfterUnits],
			c[PathPrep],c[PathBatch],c[PathTail],c[Scripts],c[Los],c[Post],c[Wait]);
		#define KT1_LANE(i) lanes[i].count,lanes[i].sum,lanes[i].longest
		Say("[KT1Lanes] f=%d jobs=%d,%d,%d %d,%d,%d %d,%d,%d %d,%d,%d %d,%d,%d %d,%d,%d %d,%d,%d %d,%d,%d",
			tick,KT1_LANE(0),KT1_LANE(1),KT1_LANE(2),KT1_LANE(3),KT1_LANE(4),KT1_LANE(5),KT1_LANE(6),KT1_LANE(7));
		#undef KT1_LANE
		const int interval=previous==Clock::time_point{} ? 0 : Us(current-previous);
		Say("[KT1Pace] f=%d us=%d draw=%d count=%d speed=%.6f wanted=%.6f", tick,interval,drawUs,draws,speed,wanted);
		drawUs=draws=0;
		#define KT1_NS(i) calls[i],times[i]
		Say("[KT1Slice] f=%d ns=%d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld",
			tick,KT1_NS(Collect),KT1_NS(Changes),KT1_NS(Target),KT1_NS(Rules),KT1_NS(FrameStart),KT1_NS(Listeners),
			KT1_NS(Effects),KT1_NS(Gap),KT1_NS(Waypoints),KT1_NS(Structures),KT1_NS(Crossing),KT1_NS(Yield),KT1_NS(CrossQuery),KT1_NS(Passes));
		#undef KT1_NS
		#define KT1_NS(i) calls[i],times[i]
		Say("[KT1Ground] f=%d ns=%d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld",
			tick,KT1_NS(GUpdate),KT1_NS(GBase),KT1_NS(GBSync),KT1_NS(GBMove),KT1_NS(GBKeep),KT1_NS(GBWater),KT1_NS(GBOwner),KT1_NS(GMoved));
		#undef KT1_NS
		{   // only a step where one of the sub-passes ran: one pair per part, calls then ns, in the enum's order from OPre
			bool any = false;
			for (int i = SubFirst; i < SplitFirst; ++i) any = any || calls[i] > 0;
			if (any) {
				std::string line;
				for (int i = SubFirst; i < SplitFirst; ++i) {
					line += ' ';
					line += std::to_string(calls[i]);
					line += ',';
					line += std::to_string(times[i]);
				}
				Say("[KT1Sub] f=%d ns=%s", tick, line.c_str() + 1);
			}
		}
		{   // every step: name=calls,ns
			std::string line;
			for (int i = SplitFirst; i < Parts; ++i)
				line += ' ' + std::string(SPLIT_NAMES[i - SplitFirst]) + '=' + std::to_string(calls[i]) + ',' + std::to_string(times[i]);
			Say("[KT1Split] f=%d%s", tick, line.c_str());
		}
		if (calls[MMove] > 0) {   // only a step that ordered a formation; calls[MCan] = slots placed, calls[MGive] = orders given
			#define KT1_NS(i) calls[i],times[i]
			Say("[KT1Move] f=%d ns=%d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld %d,%lld",
				tick,KT1_NS(MMove),KT1_NS(MMembers),KT1_NS(MPlan),KT1_NS(MLoop),KT1_NS(MCan),KT1_NS(MFall),KT1_NS(MGive));
			#undef KT1_NS
		}
	}
}
