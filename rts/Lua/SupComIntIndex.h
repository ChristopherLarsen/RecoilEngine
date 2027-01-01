/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// supcom: the intel coverage circle index for synced Lua (int_coverage.lua, plan option 5). It stores circles and answers "does any
// circle of these ally teams cover this point"; every rule (radii, reach, stamps, states) stays in Lua. Doubles throughout, as Lua.

#ifndef SUPCOM_INT_INDEX_H
#define SUPCOM_INT_INDEX_H

#include <iosfwd>
#include <vector>

struct lua_State;

namespace SupComIntIndex {
	void PushSyncedCtrl(lua_State* L);
	/// C++ form of SupComIntSees for the unit pass: does a circle of any of these ally teams in this kind cover (x, z)
	/// (the kind's own cell snap applies); a kind never initialised covers nothing
	/// C++ forms of SupComIntPut / SupComIntFree (SupComIntFacts.cpp)
	void PutC(const char* kind, int a, int id, double x, double z, double r2, int stamp, double ce);
	void FreeC(const char* kind, int a, int id);
	/// C++ forms of SupComIntInit and SupComIntClear(kind)
	void InitC(const char* kind, double S, double cell);
	void ClearC(const char* kind);
	bool SeesAny(const char* kind, const int* allyTeams, int n, double x, double z);
	/// KT1 (kt1ruleslight 2): SeesAny's kind and teams, looked up once for many places. Good until Gen or StructGen moves or the
	/// teams asked for change; teams without a circle are left out. Hints: the caller's own, so for one thread at a time.
	struct Look { const void* kind = nullptr; std::vector<const void*> teams; };
	struct Hints { std::vector<int> ids; };
	void Resolve(Look& look, const char* kind, const int* allyTeams, int n);
	bool SeesLook(const Look& look, Hints* hints, double x, double z);   // hints null: this thread's
	/// supcom (perf 2026-12-06, the exact skip of unchanged detection pairs in KT1Intel.cpp). Every change to a circle (put, its
	/// x, z, r2 or ce changed, moved, freed, swept) gives every bucket of its box (old and new) a new change number; a kind made,
	/// dropped, cleared or re-initialised moves StructGen. Gen: the latest change number. Latest: the highest change number among
	/// the buckets SeesAny would read at (x, z) in each of the probe's kinds (a kind not made reads nothing); false when (x, z) is
	/// outside a kind's grid (no skip then). The answers of SeesAny never depend on these numbers.
	struct Probe { const char* const* names = nullptr; int n = 0; unsigned long long sg = 0; std::vector<void*> ks; };
	unsigned long long Gen();
	unsigned long long StructGen();
	bool Latest(Probe& p, double x, double z, unsigned long long& out);
	/// save games (SaveGameFullState, CregLoadSaveHandler): every kind's bucket size, cell and circles. The saved Lua remembers
	/// which kinds it initialised (int_coverage I.kd), so a load must restore them; buckets are rebuilt from the circles (any-hit
	/// answers do not depend on the order ids sit in a bucket).
	void SaveState(std::ostream& os);
	void LoadState(std::istream& is);
}

#endif
