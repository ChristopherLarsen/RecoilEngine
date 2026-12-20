/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: intel memory (LUA-FREE-WORKPACKAGES S07d). What each army remembers: the structures it has seen, where it saw
// them (int_coverage's GG.Int.memory, REQ INT-006), and the last-known markers of mobile units that left all detection
// (GG.Int.lastKnown; off in play, INT-006 v2 R3: the shipped fade is 0). No engine include. Adapter:
// Rules/Intel/KT1IntelMemory.cpp; rule doc: game-build docs/engine/rules/intel-memory.md.
//
// The state is what int_coverage.lua held; every call is made from the place in its frame where the Lua did the work, so the
// order of changes is the Lua's. Sight itself (which dead record's place an army looks at) stays with the caller: the sweep
// answers candidates and the caller drops them.

#ifndef KT1_CORE_INTEL_MEMORY_CORE_H
#define KT1_CORE_INTEL_MEMORY_CORE_H

#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/SimHost/StateHash.h"

namespace KT1::Core::IntelMemory {

constexpr uint32_t SAVE_VERSION = 2;   // DESIGN: bump when what Memory::Save writes changes (v2: the build fraction)

// a pair's detection state, as Intel's event codes and int_coverage's F.NOW; NOTHING: the army had no state for the unit
enum class Seen : int8_t { Nothing = -1, None = 0, Contact = 1, Sight = 2 };   // DESIGN

// what a unit is now
struct UnitNow {
	bool exists = false, dead = false;     // dead: killed but still listed (its death runs)
	int allyTeam = -1, team = -1, def = -1;
	float x = 0.0f, z = 0.0f, health = 0.0f, maxHealth = 0.0f;
	float build = 1.0f;                    // build progress 0..1; 1: finished
};

class Units {
public:
	virtual ~Units() = default;
	virtual UnitNow Unit(int id) const = 0;
};

// a remembered structure. team and health are what the army saw last before it lost sight (absent until then).
struct Record {
	float x = 0.0f, z = 0.0f;
	int def = 0;
	bool dead = false;                     // destroyed out of the army's sight
	bool snapshot = false;                 // team, health and maxHealth are held
	int team = 0;
	float health = 0.0f, maxHealth = 0.0f;
	float build = 1.0f;                    // build fraction as last seen (the ghost's bar); 1: finished
};

struct Mark { float x = 0.0f, z = 0.0f; int frame = 0; };

enum class MarkChange : int8_t { None = 0, Set = 1, Dropped = 2 };   // DESIGN: the codes Lua reads

struct Change {
	Seen before = Seen::Nothing, now = Seen::None;
	bool track = false;                    // a mobile unit that is no fake: it leaves markers
	bool markers = false;                  // markers are on (the fade is above 0)
	float x = 0.0f, z = 0.0f;
	int frame = 0;
};

// a record the sweep looks at: sure: drop it; else drop it when the army sees (x, z)
struct Candidate { int unit = 0; bool sure = false; float x = 0.0f, z = 0.0f; };
struct Copied { int unit = 0; bool dead = false; };
struct Expired { int army = 0, unit = 0; };

class Memory {
public:
	void Clear() { armies.clear(); }

	// one state change of army a for unit u (F.OnState): the record keeps owner and health as last seen; markers
	MarkChange OnChange(int a, int u, const Change& c, const Units& units);
	// the army sees structure u or no longer does (the KT1 Intel events): Structures() keeps the watched ones' places
	void Watch(int a, int u, bool on);
	// INT-002 R2 / INT-006 R1: a contact can keep an existing snapshot, but cannot identify a structure.
	void Watch(int a, int u, Seen now, bool mobile) { Watch(a, u, now == Seen::Sight && !mobile); }
	// a structure army a sees: its record is made or, when its place or def changed or it was dead, made anew
	bool See(int a, int u, float x, float z, int def);   // true when replacing a dead ghost
	// One-time map reveal: retain a structure snapshot without continuing to watch it.
	bool Reveal(int a, int u, const Units& units);
	// every watched structure of army a that is not its group's and not dying is seen; a unit that is gone is no longer watched
	// replaced: dead ghosts displaced by a newly identified structure with the same id.
	void Structures(int a, std::span<const int> group, const Units& units, std::vector<int>* replaced = nullptr);
	// the records of army a to look at: destroyed ones and those whose unit is gone or now its group's. mod > 0: only units
	// with id % mod == rem. dropDead: a destroyed record goes as soon as its unit is gone.
	void Sweep(int a, std::span<const int> group, int mod, int rem, bool dropDead, const Units& units, std::vector<Candidate>& out) const;
	void Drop(int a, int u);
	void Suppress(int a, int u);   // Never: remove the current occupant's record and mobile marker
	// unit u was destroyed; sees: army a saw it then (its record goes), else its record is marked dead
	void Died(int a, int u, bool sees);
	void Unwatch(int u);                   // given: no army watches it until it is seen again
	// army a takes army b's records it lacks (allies), in unit id order
	void Union(int a, int b, std::vector<Copied>& out);
	// the markers older than fade steps go, armies and units ascending
	void Expire(int frame, float fade, std::vector<Expired>& out);

	const std::map<int, Record>* Records(int a) const;
	const std::map<int, Mark>* Marks(int a) const;
	uint32_t RecordVersion(int a) const;   // changes whenever what Records(a) answers changes
	uint32_t MarkVersion(int a) const;
	// the whole state into the sync checksum: armies and unit ids ascending
	void Hash(SimHost::StateHash& h) const;

	// LUA-FREE H06 part 2: the whole state, armies and unit ids ascending, the versions as they are (int_coverage's saved
	// readers hold tables made at a version: a loaded game must answer the same version for the same records)
	void Save(Registry::Writer& out) const;
	// false, and the state left as it was, for a chunk that is cut short or repeats an army or unit
	bool Load(Registry::Reader& in);

private:
	struct Army {
		std::map<int, Record> records;
		std::map<int, Mark> marks;
		std::set<int> watched;
		uint32_t recordVersion = 0, markVersion = 0;
	};

	const Army* Find(int a) const;

	std::map<int, Army> armies;            // ascending army and unit id: every walk is in one order on every machine
};

} // namespace KT1::Core::IntelMemory

#endif
