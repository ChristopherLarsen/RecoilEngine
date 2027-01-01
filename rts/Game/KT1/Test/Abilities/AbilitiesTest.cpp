/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core cases (LUA-FREE S15): spc_abilities.lua's and unit_cmd_upgrades.lua's sums, by hand from the Lua.

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <utility>

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Core/Abilities/PodPay.h"
#include "Game/KT1/Core/Abilities/TeleportPay.h"
#include "Game/KT1/Core/Registry/SaveBlock.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::WalkIn;
using KT1::Core::Registry::WalkOut;
using KT1::Core::Registry::Writer;

State Set() {
	State s;
	s.names = {"ENG2", "ENG3", "POD"};
	s.sets.resize(1);
	Upgrade a, b;
	a.name = 1; a.slot = 0; a.healthAdd = 100; a.rate = 20.0f;
	b.name = 2; b.slot = 0; b.healthAdd = 300; b.rate = 40.0f; b.requires_ = 1; b.removes = {1, 2};
	s.sets[0] = {{1, a}, {2, b}};
	s.values.roles[ENG2] = 1;
	s.values.roles[ENG3] = 2;
	s.values.regen = 5;
	return s;
}
}

KT1_CASE("ABILITIES-UPGRADES", "an extending suite needs the one below, replaces it, and both go together (CMD-007 R2, CMD-008 R1)") {
	const State s = Set();
	Upgraded u;
	u.baseRate = 10;
	KT1_CHECK(s.CanInstall(u, 1) && !s.CanInstall(u, 2) && !s.CanInstall(u, 3));
	s.Install(u, *s.Find(u, 1));
	KT1_CHECK(!s.CanInstall(u, 1) && s.CanInstall(u, 2) && EffectsOf(s, u).healthAdd == 100.0f);
	s.Install(u, *s.Find(u, 2));
	KT1_CHECK(EffectsOf(s, u).healthAdd == 300.0f && EffectsOf(s, u).rate == 40.0f && EffectsOf(s, u).regen == 5.0f);
	s.Empty(u, *s.Find(u, 2));
	KT1_CHECK(u.installed.empty() && EffectsOf(s, u).rate == 10.0f);
}

KT1_CASE("ABILITIES-AURA-SELF", "a regen aura gives its own unit health and regeneration; the advanced one replaces the first (DS-000136)") {
	State s = Set();
	s.names = {"ENG2", "ENG3", "POD", "AURA", "AURA_ADV"};
	Upgrade a, b;
	a.name = 4; a.slot = 1; a.healthAdd = 500; a.regenAdd = 10;
	b.name = 5; b.slot = 1; b.healthAdd = 1500; b.regenAdd = 20; b.requires_ = 4; b.removes = {4, 5};
	s.sets[0].emplace(4, a);
	s.sets[0].emplace(5, b);
	s.extraRoles[AURA] = 4;
	s.extraRoles[AURA_ADV] = 5;
	Upgraded u;
	u.baseRate = 10;
	s.Install(u, *s.Find(u, 1));
	s.Install(u, *s.Find(u, 4));
	KT1_CHECK(EffectsOf(s, u).healthAdd == 600.0f && EffectsOf(s, u).regen == 15.0f);
	s.Install(u, *s.Find(u, 5));
	KT1_CHECK(EffectsOf(s, u).healthAdd == 1600.0f && EffectsOf(s, u).regen == 25.0f);
	s.Empty(u, *s.Find(u, 5));
	KT1_CHECK(EffectsOf(s, u).healthAdd == 100.0f && EffectsOf(s, u).regen == 5.0f);
}

KT1_CASE("ABILITIES-POD-LOSS", "rebuild off removes one pod and restores the previous slot, explicit removal still clears both") {
	State s = Set();
	Upgrade a, b;
	a.name = 3; a.drone = true; a.slot = BACK;
	b.name = 4; b.drone = true; b.slot = BACK; b.requires_ = 3; b.removes = {3, 4};
	s.sets[0][3] = a;
	s.sets[0][4] = b;
	s.values.roles[DRONE1] = 3;
	s.values.roles[DRONE2] = 4;
	Upgraded u;
	s.Install(u, *s.Find(u, 1));
	s.Install(u, a);
	s.Install(u, b);
	u.presetDone = {3, 4};
	Upgraded manual = u;
	s.Project(manual, Task::Remove, BACK);
	KT1_CHECK(s.DroneUpgrades(manual) == 0 && manual.presetDone.empty());
	KT1_CHECK(s.DropDroneUpgrade(u));
	KT1_CHECK(u.slots[BACK] == 3 && s.CanInstall(u, 4));
	KT1_CHECK(s.DroneUpgrades(u) == 1 && EffectsOf(s, u).drones == 1);
	KT1_CHECK(u.presetDone.count(3) == 1 && u.presetDone.count(4) == 0);
	KT1_CHECK(s.DropDroneUpgrade(u));
	KT1_CHECK(u.slots[BACK] == 0 && u.presetDone.empty() && EffectsOf(s, u).drones == 0);
	KT1_CHECK(!s.DropDroneUpgrade(u) && u.slots[0] == 1);
}

KT1_CASE("ABILITIES-LOCKED", "an upgrade that needs another one is locked until that one is installed; queued is not enough") {
	State s = Set();
	Upgraded now, queued;
	KT1_CHECK(s.Unlocked(now, 1) && !s.Unlocked(now, 2));
	s.Project(queued, Task::Install, 1);
	KT1_CHECK(s.CanStart(queued, Task::Install, 2) && !s.Unlocked(now, 2));
	KT1_CHECK(s.Unlocked(queued, 2));   // once it is done
}

KT1_CASE("ABILITIES-QUEUE", "queued prerequisites, removals and teleport are checked in order against their actual slot") {
	State s = Set();
	s.values.roles[TELE] = 1;
	Upgraded actual;
	Upgraded queued = actual;
	KT1_CHECK(!s.CanStart(queued, Task::Remove, 0) && !s.CanStart(queued, Task::Teleport, 0));
	s.Project(queued, Task::Install, 2);   // missing its prerequisite
	KT1_CHECK(queued.installed.empty());
	s.Project(queued, Task::Install, 1);
	KT1_CHECK(s.CanStart(queued, Task::Install, 2) && s.CanStart(queued, Task::Teleport, 0));
	KT1_CHECK(!s.CanStart(actual, Task::Install, 2));   // replacing loses the pending prerequisite
	s.Project(queued, Task::Install, 2);
	KT1_CHECK(!s.CanStart(queued, Task::Install, 2) && s.CanStart(queued, Task::Remove, 0));
	s.Project(queued, Task::Remove, 0);
	KT1_CHECK(s.CanStart(queued, Task::Install, 1) && !s.CanStart(queued, Task::Install, 2));
	KT1_CHECK(!s.CanStart(queued, Task::Remove, 0) && !s.CanStart(queued, Task::Teleport, 0));
}

KT1_CASE("ABILITIES-CAPTURE", "a successor keeps paid and preset enhancements without restarting its old task or preset") {
	const State s = Set();
	Def base;
	base.preset = {1};
	Upgraded original;
	original.team = 1;
	KT1_CHECK(s.InstallPreset(original, base) == 1);
	s.Install(original, *s.Find(original, 2));   // manual extension, counted towards unit value
	original.task.emplace();
	original.task->progress = 0.5f;
	const CarriedUpgrades carried(original);
	Upgraded successor;
	successor.team = 2;
	successor.baseRate = 10;
	successor.presetPending = base.preset;
	carried.Restore(successor);
	KT1_CHECK(successor.team == 2 && !successor.task && successor.presetPending.empty());
	KT1_CHECK(successor.slots[0] == 2 && successor.installed.size() == 2 && successor.presetDone.size() == 1);
	KT1_CHECK(successor.presetDone.count(1) && !successor.presetDone.count(2));
	KT1_CHECK(EffectsOf(s, successor).rate == 40 && EffectsOf(s, successor).healthAdd == 300);
	s.Project(original, Task::Remove, 0);
	successor.presetPending = base.preset;
	CarriedUpgrades(original).Restore(successor);
	KT1_CHECK(successor.presetPending.empty() && successor.installed.empty() && successor.presetDone.empty());
	KT1_CHECK(successor.slots[0] == 0 && EffectsOf(s, successor).rate == 10);
	original.presetPending = base.preset;   // captured between UnitFinished and the preset's first frame
	CarriedUpgrades(original).Restore(successor);
	KT1_CHECK(successor.presetPending == base.preset);
}

KT1_CASE("ABILITIES-PRESET-ONCE", "recompleting a partially reclaimed unit does not restore removed upgrades") {
	Upgraded u;
	Def d;
	d.preset = {1, 2};
	KT1_CHECK(u.QueuePreset(d, false) && u.presetPending == d.preset);
	u.presetPending.clear();
	u.presetDone.insert(1);   // earlier save without a marker
	KT1_CHECK(u.QueuePreset(d, false) && u.presetPending.empty());
	u.presetDone.clear();
	KT1_CHECK(!u.QueuePreset(d, true) && u.presetPending.empty());
}

KT1_CASE("ABILITIES-PRESET", "a gate preset installs its upgrades free at completion, prerequisites included, all or nothing (CMD-007 v3)") {
	State s = Set();
	Def d1;
	d1.preset = {1};
	Upgraded u;
	u.baseRate = 10;
	KT1_CHECK(InstallPreset(s, u, d1) == 1);
	Upgraded manual;
	manual.baseRate = 10;
	s.Install(manual, *s.Find(manual, 1));
	KT1_CHECK(EffectsOf(s, u).healthAdd == EffectsOf(s, manual).healthAdd && EffectsOf(s, u).rate == EffectsOf(s, manual).rate);
	KT1_CHECK(u.slots[0] == 1 && u.presetDone.count(1) == 1);
	s.Empty(u, *s.Find(u, 1));   // removed: no longer its preset's, so a hand-made reinstall counts toward its value again
	KT1_CHECK(u.installed.empty() && u.presetDone.empty());
	s.Install(u, *s.Find(u, 1));
	KT1_CHECK(u.installed.count(1) == 1 && u.presetDone.empty());

	Def d2;
	d2.preset = {2};   // ENG3 needs ENG2: both go in, the slot ends holding ENG3
	Upgraded v;
	v.baseRate = 10;
	KT1_CHECK(s.InstallPreset(v, d2) == 2);
	KT1_CHECK(v.slots[0] == 2 && v.installed.count(1) == 1 && v.installed.count(2) == 1 && v.presetDone.count(1) == 1 && v.presetDone.count(2) == 1);
	KT1_CHECK(s.InstallPreset(v, d2) == 0 && v.slots[0] == 2 && v.installed.count(1) == 1 && v.installed.count(2) == 1);
	s.Empty(v, *s.Find(v, 2));   // ENG3's removes take ENG2 with it, presetDone included
	KT1_CHECK(v.installed.empty() && v.presetDone.empty());

	Def bad;
	bad.preset = {3};   // POD: a name place, but not in this unit's upgrade set
	Upgraded w;
	w.baseRate = 10;
	KT1_CHECK(InstallPreset(s, w, bad) == 0);
	KT1_CHECK(w.installed.empty() && w.presetDone.empty() && w.slots[0] == 0);
	Def mixed;
	mixed.preset = {1, 3};
	KT1_CHECK(InstallPreset(s, w, mixed) == 0 && w.installed.empty() && w.presetDone.empty() && w.slots[0] == 0);

	State savedState = Set();
	savedState.defs.resize(2);
	savedState.defs[1].preset = {1};
	Upgraded saved;
	saved.baseRate = 10;
	KT1_CHECK(InstallPreset(savedState, saved, savedState.defs[1]) == 1);
	saved.presetPending = {2};
	savedState.units[8] = saved;
	Writer sw;
	WalkOut sa(sw);
	sa(savedState);
	Reader sr(sw.Bytes());
	State t;
	WalkIn sin(sr);
	sin(t);
	KT1_CHECK(sin.Ok() && sr.AtEnd());
	Writer again;
	WalkOut sb(again);
	sb(t);
	KT1_CHECK(again.Bytes() == sw.Bytes());
	KT1_CHECK(t.defs[1].preset.size() == 1 && t.defs[1].preset[0] == 1 && t.units.at(8).presetDone.count(1) == 1 && t.units.at(8).presetPending.size() == 1 && t.units.at(8).presetPending[0] == 2);
}

KT1_CASE("ABILITIES-SACRIFICE", "the smaller of the two shares, never past 1 (SPC-007 R2, R3)") {
	KT1_CHECK(Sacrificed(0.25f, 100, 1000, 0.5f, 0.5f, 100, 1000) == 0.75f);
	KT1_CHECK(Sacrificed(0.25f, 100, 1000, 0.5f, 0.5f, 100, 2000) == 0.5f);
	KT1_CHECK(Sacrificed(0.75f, 100, 0, 1, 1, 100, 0) == 1.0f);
	KT1_CHECK(Sacrificed(0.25f, 100, 0, 1, 1, 0, 0) == 0.25f);
}

KT1_CASE("ABILITIES-WANT", "one drone an upgrade, never more than the carrier's count (SPC-016 R1)") {
	State s;
	s.defs.resize(2);
	s.defs[1].count = 2;
	Carrier c;
	c.def = 1;
	c.upgrades = 3;
	KT1_CHECK(s.Want(c) == 2);
	c.def = 0;
	KT1_CHECK(s.Want(c) == 3);
}

KT1_CASE("ABILITIES-SAVE", "a save that reads back to the same bytes; a cut one is refused") {
	State s = Set();
	s.defs.resize(2);
	s.defs[1].kind = Kind{1, 2, 3};
	s.stations[4].job = 0.5f;
	s.stations[4].given[7] = {40, 9};   // 10-004: a tasked drone's work
	s.stations[4].docked[12] = 2;       // V19: a docked drone's dock
	s.carriers[5].given[6] = {40, 7};
	s.units[8].task = TaskNow{};
	s.handing = Station{};
	s.handing->drones = {9};
	s.handing->given[9] = {40, 11};
	s.asks[1] = {2, 3, 4, 5, 0.5f};
	Writer w;
	WalkOut a(w);
	a(s);
	Reader r(w.Bytes());
	State t;
	WalkIn in(r);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	Writer again;
	WalkOut b(again);
	b(t);
	KT1_CHECK(again.Bytes() == w.Bytes());
	KT1_CHECK(t.stations.at(4).given.at(7) == (Work{40, 9}));
	KT1_CHECK(t.stations.at(4).docked.at(12) == 2);
	const std::string half = w.Bytes().substr(0, w.Bytes().size() / 2);
	Reader cut(half);
	State u;
	WalkIn broken(cut);
	broken(u);
	KT1_CHECK(!broken.Ok());
}

KT1_CASE("ABIL-SAVE-COMMAND", "a definition's command unit mark comes back, so a unit made after a load is still no deputy") {
	State s = Set(), t;
	s.defs.assign(2, Def());
	s.defs[0].command = true;
	for (Def& d : s.defs) d.upgrades = 1;
	s.defs[0].preset = {3, 5};
	s.defs[1].preset = {4};
	Writer w;
	WalkOut out(w);
	out(s);
	Reader r(w.Bytes());
	WalkIn in(r);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd() && t.defs.size() == 2);
	KT1_CHECK(t.defs[0].command && !t.defs[1].command);
	KT1_CHECK(t.defs[0].upgrades == 1 && t.defs[0].preset == s.defs[0].preset && t.defs[1].preset == s.defs[1].preset);
}

KT1_CASE("ABIL-SAVE-VERSION", "batch 4's upkeep fields come back, and a save from before them is refused unread") {
	State s = Set(), t;
	s.sets[0][1].upkeep = 25.0f;
	s.units[8].upkeep = 25.0f;
	Writer w;
	WalkOut out(w);
	out(s);
	int reads = 0;
	const auto read = [&](Reader& r, uint32_t) {
		++reads;
		WalkIn in(r);
		in(t);
		return in.Ok();
	};
	using KT1::Core::Registry::RestoreChunk;
	KT1_CHECK(RestoreChunk({{"Abilities", 6, w.Bytes()}}, "Abilities", MIN_SAVE_VERSION, SAVE_VERSION, read) == "Abilities: save version 6, this engine reads 8 through 14");
	KT1_CHECK(RestoreChunk({{"Abilities", 7, w.Bytes()}}, "Abilities", MIN_SAVE_VERSION, SAVE_VERSION, read) == "Abilities: save version 7, this engine reads 8 through 14");
	KT1_CHECK(reads == 0 && t.sets.empty() && t.units.empty());
	KT1_CHECK(RestoreChunk({{"Abilities", SAVE_VERSION, w.Bytes()}}, "Abilities", MIN_SAVE_VERSION, SAVE_VERSION, read).empty());
	KT1_CHECK(reads == 1 && t.sets.size() == 1 && t.sets[0][1].upkeep == 25.0f && t.sets[0][2].healthAdd == 300 && t.units[8].upkeep == 25.0f);
}

KT1_CASE("ABIL-SAVE-TELEPORT-8", "a save of version 8, the 1228 release's, has no running tick of a teleport: it reads, and the tick starts whole") {
	TaskNow was, now;
	was.kind = static_cast<int32_t>(Task::Teleport);
	was.progress = 0.5f; was.z = 7; was.rest = 0.25f;
	Writer w;
	WalkOut out(w);
	out(was);
	const std::string newest = w.Bytes();
	Reader r9(newest);
	WalkIn in9(r9, SAVE_VERSION);
	in9(now);
	KT1_CHECK(in9.Ok() && r9.AtEnd() && now.rest == 0.25f);
	const std::string old = newest.substr(0, newest.size() - sizeof(float) - 1);   // DESIGN: `rest`, then the byte `placed` (11), are the last fields
	Reader r8(old);
	WalkIn in8(r8, MIN_SAVE_VERSION);
	TaskNow past;
	in8(past);
	KT1_CHECK(in8.Ok() && r8.AtEnd() && past.rest == 0 && past.progress == 0.5f && past.z == 7);
}

KT1_CASE("ABIL-SAVE-TELEPORT-10", "a teleport's chosen place comes back as chosen; a save of version 10 holds the asked spot, so it is still to be searched") {
	TaskNow was, now, past;
	was.kind = static_cast<int32_t>(Task::Teleport);
	was.x = 5; was.z = 7; was.rest = 0.25f; was.placed = true;
	Writer w;
	WalkOut out(w);
	out(was);
	const std::string newest = w.Bytes();
	Reader r11(newest);
	WalkIn in11(r11, SAVE_VERSION);
	in11(now);
	KT1_CHECK(in11.Ok() && r11.AtEnd() && now.placed && now.x == 5 && now.z == 7);
	const std::string old = newest.substr(0, newest.size() - 1);
	Reader r10(old);
	WalkIn in10(r10, 10);
	in10(past);
	KT1_CHECK(in10.Ok() && r10.AtEnd() && !past.placed && past.rest == 0.25f && past.x == 5 && past.z == 7);
}

// PARITY: URL0001_unit.bp:276 (cloak 1), 367, 403, 484 (laser, torpedo, stealth 10), 335 (every other 0.1), 207 (build rate 10);
// EnhanceTask.lua:73-77: the work over the build rate, so the cloak takes 0.1 s, the three 1 s
KT1_CASE("ABIL-REMOVE-WORK", "a slot is emptied at the work of its installed upgrade's own removal, else the shared one, at the build rate; the work outlives a save") {
	constexpr float RATE = 10, STEPS = 30;
	State s, t;
	s.names = {"STEALTH", "REPAIR", "CLOAK", "TORP"};
	s.values.removeWork = 0.1f;
	Upgrade stealth, repair, cloak, torp;
	stealth.name = 1; stealth.slot = BACK; stealth.removeWork = 10.0f;
	repair.name = 2; repair.slot = BACK; repair.requires_ = 1; repair.removes = {1, 2};
	cloak.name = 3; cloak.slot = BACK; cloak.requires_ = 2; cloak.removes = {1, 2, 3}; cloak.removeWork = 1.0f;
	torp.name = 4; torp.slot = 1; torp.removeWork = 10.0f;
	s.sets.push_back({{1, stealth}, {2, repair}, {3, cloak}, {4, torp}});
	const auto Steps = [](float work) {
		int n = 0;
		for (float done = 0; done < 1 - DONE; ++n) done = std::min(1.0f, done + std::min(WorkStep(RATE, work, STEPS), 1 - done));
		return n;
	};
	Upgraded u;
	KT1_CHECK_EQ(s.RemovalWork(u, BACK), 0.1f);                                   // an empty slot, and none at all
	KT1_CHECK_EQ(s.RemovalWork(u, SLOTS), 0.1f);
	s.Install(u, torp);
	s.Install(u, stealth);
	KT1_CHECK_EQ(s.RemovalWork(u, 1), 10.0f);
	KT1_CHECK_EQ(s.RemovalWork(u, BACK), 10.0f);
	s.Install(u, repair);
	KT1_CHECK_EQ(s.RemovalWork(u, BACK), 0.1f);                                   // the chain's last upgrade counts, not the stealth under it
	s.Install(u, cloak);
	KT1_CHECK_EQ(s.RemovalWork(u, BACK), 1.0f);
	KT1_CHECK_EQ(Steps(0.1f), 1);                                                 // CMD-007 R7: at once
	KT1_CHECK(Steps(1.0f) >= 3 && Steps(1.0f) <= 4);                              // 0.1 s
	KT1_CHECK(Steps(10.0f) >= 30 && Steps(10.0f) <= 31);                          // 1 s

	// saved half way through the torpedo's removal
	TaskNow half;
	half.kind = static_cast<int32_t>(Task::Remove);
	half.slot = 1; half.work = s.RemovalWork(u, 1); half.progress = 0.5f;
	u.task = half;
	s.units[8] = u;
	Writer w;
	WalkOut out(w);
	out(s);
	Reader r(w.Bytes());
	WalkIn in(r, SAVE_VERSION);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	KT1_CHECK(t.units.at(8).task && t.units.at(8).task->work == 10.0f && t.units.at(8).task->progress == 0.5f);
	KT1_CHECK_EQ(t.RemovalWork(t.units.at(8), BACK), 1.0f);
	KT1_CHECK_EQ(t.RemovalWork(t.units.at(8), 1), 10.0f);
	KT1_CHECK(!t.sets[0].at(2).removeWork);
}

KT1_CASE("CMD-007-L", "a removal of work 40 at rate 8 gains 1/50 a tick and is done after 5 s; the shared work beside it is done in one step (R7)") {
	constexpr float RATE = 8, STEPS = 30;   // SF-007
	State s;
	s.values.removeWork = 0.1f;
	Upgrade x, w;
	x.name = 1; x.slot = 0;
	w.name = 2; w.slot = 1; w.removeWork = 40.0f;
	s.sets.push_back({{1, x}, {2, w}});
	Upgraded u;
	s.Install(u, x);
	s.Install(u, w);
	const float step = WorkStep(RATE, s.RemovalWork(u, 1), STEPS);
	KT1_CHECK(std::abs(step * 3 - 1.0f / 50) < 1e-6f);                            // DESIGN: 3 steps a tick
	KT1_CHECK(std::abs(1 / step - 5 * STEPS) < 1e-3f);
	KT1_CHECK(WorkStep(RATE, s.RemovalWork(u, 0), STEPS) >= 1);
}

KT1_CASE("ABIL-SAVE-REMOVE-9", "a save of version 8 or 9 has no removal work of an upgrade: it reads, and the shared work stands") {
	Upgrade was;
	was.name = 4; was.work = 1500; was.hideBones = {"Tube"};
	Writer w;
	WalkOut out(w);
	out(was);
	const std::string old = w.Bytes().substr(0, w.Bytes().size() - 2);   // DESIGN: an empty `removeWork`, then `keepBuffs` (12), are the last bytes
	for (const uint32_t version : {8u, 9u}) {
		Reader r(old);
		WalkIn in(r, version);
		Upgrade now;
		in(now);
		KT1_CHECK(in.Ok() && r.AtEnd() && now.name == 4 && now.work == 1500 && now.hideBones == was.hideBones && !now.removeWork);
	}
}

KT1_CASE("ABIL-KEPT-BUFFS", "a keepBuffs upgrade's buffs outlast its removal, a reinstall adds its splash again but not its range, and both save") {
	using KT1::Core::Buffs::Affect;
	using KT1::Core::Buffs::Buff;
	State s, t;
	s.names = {"SUPPRESSANT"};
	Upgrade up;
	up.name = 1; up.slot = 1; up.keepBuffs = true;
	s.sets.push_back({{1, up}});
	const std::map<int32_t, std::vector<Buff>> set{{1, {{Affect::Splash, 28.0f, 1.0f, 1}, {Affect::Range, 80.0f, 1.0f, 1}}}};
	Upgraded u;
	std::vector<Buff> on;
	const auto Count = [&](Affect a) {
		UpgradeBuffs(set, u, on);
		return static_cast<int>(std::count_if(on.begin(), on.end(), [&](const Buff& b) { return b.affect == a; }));
	};
	s.Install(u, up);
	KT1_CHECK_EQ(Count(Affect::Splash), 1);
	s.Empty(u, up);
	KT1_CHECK(u.installed.empty());
	KT1_CHECK_EQ(Count(Affect::Splash), 1);
	KT1_CHECK_EQ(Count(Affect::Range), 1);
	s.Install(u, up);
	KT1_CHECK_EQ(Count(Affect::Splash), 2);
	KT1_CHECK_EQ(Count(Affect::Range), 1);
	s.Empty(u, up);
	KT1_CHECK_EQ(Count(Affect::Splash), 2);
	s.units[4] = u;
	Writer w;
	WalkOut out(w);
	out(s);
	Reader r(w.Bytes());
	WalkIn in(r);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd() && t.sets[0][1].keepBuffs && t.units[4].kept == u.kept && u.kept[1] == 2);
}

KT1_CASE("ABIL-HOLDS-STILL", "MO3a: a commander at an upgrade or its removal stands fast, any unit at a teleport does, a support commander at an upgrade does not") {
	KT1_CHECK(HoldsStill(Task::Install, true) && HoldsStill(Task::Remove, true) && HoldsStill(Task::Teleport, true));
	KT1_CHECK(!HoldsStill(Task::Install, false) && !HoldsStill(Task::Remove, false));
	KT1_CHECK(HoldsStill(Task::Teleport, false));
}

namespace {
// settles until a teleport of `seconds` is paid at a constant `share` of each ask: `fps` steps a second, ten settles. -1: never
int TeleportSettles(float seconds, int fps, float share, float& paid, float& progress) {
	TaskNow t;
	t.time = seconds;
	paid = 0;
	for (int n = 1; n <= 40000; ++n) {
		float asked[3] = {};
		for (int k = 0; k < fps / 10; ++k) {
			asked[k] = TeleportAsk(t, static_cast<float>(fps));
			if (asked[k] > LEAST) t.pend += asked[k];
		}
		for (const float dp : asked) {
			if (!(dp > LEAST)) continue;
			const float counted = TeleportGrant(t, dp, share);
			paid += dp * share;
			t.progress = std::min(1.0f, t.progress + counted);
		}
		progress = t.progress;
		if (t.progress >= 1 - DONE) return n;
	}
	return -1;
}
}

KT1_CASE("ABIL-TELEPORT-PAY", "a teleport is paid in int(time x 10) ticks: one settle each at full supply, 13 at 75 % and 25 at 50 %, none without supply") {
	// PARITY:lua sim/Unit.lua:4835 with faf-re CEconomyEvent.cpp:635, 648-653, 714-727, CEconomy.cpp:236-242, 458-459
	for (const auto [seconds, ticks] : {std::pair{8.37f, 83}, std::pair{30.0f, 300}, std::pair{130.0f, 1300}}) {
		for (const int fps : {30, 10}) {
			float paid = 0, progress = 0;
			for (const auto [share, per] : {std::pair{1.0f, 1}, std::pair{0.75f, 13}, std::pair{0.5f, 25}}) {
				KT1_CHECK_EQ(TeleportSettles(seconds, fps, share, paid, progress), ticks * per);
				KT1_CHECK(std::abs(paid - 1) < 1e-3f);
				KT1_CHECK_EQ(progress, 1.0f);
			}
			KT1_CHECK_EQ(TeleportSettles(seconds, fps, 0, paid, progress), -1);
			KT1_CHECK_EQ(paid, 0.0f);
		}
	}
}

KT1_CASE("ABIL-POD-PAY", "a pod is rebuilt in int(seconds x 10) ticks of the time set when it starts: 200 / 10 s 200, 200 / 42 s 47, 10 s 100; 13 settles a tick at 75 %") {
	struct Row { float seconds; int32_t ticks; };
	for (const Row row : {Row{200.0f / 10.0f, 200}, Row{200.0f / 42.0f, 47}, Row{10.0f, 100}}) {
		for (const int32_t fps : {30, 10}) {
			for (const auto& [share, settles] : {std::pair{1.0f, row.ticks}, std::pair{0.75f, row.ticks * 13}, std::pair{0.5f, row.ticks * 25}}) {
				Job j;
				PodStart(j, row.seconds);
				PodStart(j, 1.0f);                        // a later rate changes nothing
				float drawn = 0;
				int32_t n = 0;
				std::optional<int> job = 0;
				while (!DeliverDrone(job, j.progress, [] { return true; }) && n < 100000) {   // a settle: a tenth of a second of asks
					float asked[3] = {};
					for (int k = 0; k < fps / 10; ++k) asked[k] = PodAsk(j, static_cast<float>(fps));
					for (const float dp : asked)
						if (dp > LEAST) { drawn += dp * share; PodGrant(j, dp, share); }
					++n;
				}
				KT1_CHECK(j.time == row.seconds && n == settles && j.progress == 1.0f && drawn > 0.999f && drawn < 1.001f);
			}
			Job dry;
			PodStart(dry, row.seconds);
			for (int32_t n = 0; n < 1000; ++n) PodGrant(dry, PodAsk(dry, static_cast<float>(fps)), 0);
			KT1_CHECK(dry.progress == 0);
		}
	}
}

KT1_CASE("ABIL-STATION-REBUILD", "a station builds no drone while it is full, held, paused or upgrading itself") {
	using KT1::Core::Abilities::StationRebuilds;
	KT1_CHECK(StationRebuilds(true, false, false, false));
	KT1_CHECK(!StationRebuilds(false, false, false, false) && !StationRebuilds(true, true, false, false));
	KT1_CHECK(!StationRebuilds(true, false, true, false) && !StationRebuilds(true, false, false, true));
}

KT1_CASE("ABIL-PAUSED-JOIN", "a guard that starts during a pause does not join an install; one helping before, or repairing, does") {
	using KT1::Core::Abilities::HelpJoins;
	KT1_CHECK(HelpJoins(false, true, false) && HelpJoins(true, true, true) && HelpJoins(true, false, false));
	KT1_CHECK(!HelpJoins(true, true, false));
}
