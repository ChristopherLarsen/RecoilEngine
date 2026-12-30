/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx Core tests: teleport, sacrifice, remnant, falling aircraft, charge glows and damage over time ticks
// (LUA-FREE D03).

#include <algorithm>
#include <string_view>

#include "Game/KT1/Draw/FxCommon/CommanderFx.h"
#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;

namespace {

Fx::Teleport Jump(Fx::TeleportKind kind, float value) {
	Fx::Teleport m;
	m.kind = kind;
	m.unit = 7;
	m.from = {100, 5, 100};
	m.to = {900, 5, 100};
	m.value = value;
	m.seenFrom = 1;     // the local ally team (0) sees the source only
	return m;
}

UnitNow At(float x, float y, float z, Faction faction = Faction::Human) {
	UnitNow u;
	u.pos = {x, y, z};
	u.faction = faction;
	u.height = 40;
	u.dist = 100;
	u.visible = true;
	return u;
}

} // namespace

KT1_RATE_CASE("UFXA-COMMANDER-TELE", "both visible charges, jump ends and allied line take only the TELE palette") {
	struct Row { std::string_view name; float r, g, b; };
	constexpr Row rows[] = {
		{"hum_cmd_01", 0.5f, 0.83f, 1}, {"ara_cmd_01", 0.62f, 0.95f, 0.2f},
		{"y_cmd_01", 0.55f, 0.5f, 1}, {"z_cmd_01", 0.31f, 0.816f, 0.961f}
	};
	for (const auto& row : rows) {
		const int rate = testCase.StepsPerSecond();
		Rig rig(testCase, rate);
		// The small rig's Hadean main differs from the shipped palette.
		auto& had = rig.roster.factions.at(static_cast<size_t>(Faction::Hadean));
		had.main[0] = 0.31f;
		had.main[1] = 0.816f;
		had.main[2] = 0.961f;
		Fx::UnitDefFx def;
		def.flags = Fx::UnitDefFlag::Command;
		std::copy(row.name.begin(), row.name.end(), def.name);
		auto& u = rig.scene.units[7];
		u = At(100, 5, 100);
		u.commander = KT1::FxDraw::CommanderFaction(def);
		const Env e = rig.Ask();
		OnTeleport(rig.s, rig.At(0), e, Jump(Fx::TeleportKind::Start, 10), u.TeleportFaction(), true);
		EmitTeleports(rig.s, rig.At(5 * rate), e);
		KT1_CHECK_EQ(rig.Added(Pool::Glow), 12u);
		OnTeleport(rig.s, rig.At(6 * rate), e, Jump(Fx::TeleportKind::Jump, 120), u.TeleportFaction(), true);
		KT1_CHECK(rig.s.teleports.empty() && u.faction == Faction::Human);
		KT1_CHECK_EQ(rig.Added(Pool::Glow), 12u + 45u + 49u + 18u);
		KT1_CHECK_EQ(rig.Added(Pool::Spark), 20u);
		for (const Pool pool : {Pool::Glow, Pool::Spark})
			for (uint32_t i = 0; i < rig.Added(pool); ++i)
				KT1_CHECK(Coloured(rig.P(pool).slots[i], row.r, row.g, row.b));
	}
}

KT1_RATE_CASE("UFXA-COMMANDER-FOG", "an enemy destination alone never gains a hidden commander colour") {
	const int rate = testCase.StepsPerSecond();
	Rig rig(testCase, rate);
	const Env e = rig.Ask();
	auto& u = rig.scene.units[7];
	u = At(100, 5, 100);
	u.commander = Faction::Grey;
	auto m = Jump(Fx::TeleportKind::Start, 10);
	m.seenTo = 1;
	OnTeleport(rig.s, rig.At(0), e, m, u.TeleportFaction(), false);
	u.visible = false;
	EmitTeleports(rig.s, rig.At(5 * rate), e);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 6u);
	m.kind = Fx::TeleportKind::Jump;
	m.seenFrom = 0;
	m.value = 120;
	OnTeleport(rig.s, rig.At(6 * rate), e, m, u.TeleportFaction(), false);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 6u + 49u);
	KT1_CHECK_EQ(rig.counters.lines + rig.counters.departs, 0u);
	for (uint32_t i = 0; i < rig.Added(Pool::Glow); ++i)
		KT1_CHECK(Coloured(rig.P(Pool::Glow).slots[i], 0.5f, 0.83f, 1.0f));
	u.visible = true;
	u.faction = Faction::Hadean;
	KT1_CHECK(u.TeleportFaction() == Faction::Hadean);
}

KT1_CASE("UFXA-JUMP-VIEWS", "an enemy sees the end it sees: the departure only, 36 motes and a column of 9") {
	Rig rig(testCase, 30);
	OnTeleport(rig.s, rig.At(10), rig.Ask(), Jump(Fx::TeleportKind::Jump, 120), Faction::Human, false);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 36u + 9u);
	KT1_CHECK_EQ(rig.Added(Pool::Spark), 0u);
	KT1_CHECK(Coloured(rig.P(Pool::Glow).slots[0], 0.5f, 0.83f, 1.0f));     // Human energy reads cyan
	const auto& column = rig.P(Pool::Glow).slots[36 + 8];
	KT1_CHECK(Near(column.posBirth[0], 100) && Near(column.posBirth[1], 5 + 110) && Near(column.velLife[1], 40));
	KT1_CHECK_EQ(rig.counters.departs, 1u);
	KT1_CHECK_EQ(rig.counters.arrivals + rig.counters.lines, 0u);
}

KT1_CASE("UFXA-JUMP-OWN", "the owner's side sees both ends and the line; the ring is as wide as the reach") {
	Rig rig(testCase, 30);
	OnTeleport(rig.s, rig.At(10), rig.Ask(), Jump(Fx::TeleportKind::Jump, 120), Faction::Human, true);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 45u + 40u + 9u + 18u);
	KT1_CHECK_EQ(rig.Added(Pool::Spark), 20u);
	const auto& ring = rig.P(Pool::Glow).slots[45];
	KT1_CHECK(Near(std::hypot(ring.velLife[0], ring.velLife[2]), 120.0f / 0.6f, 0.01f));
	KT1_CHECK(Near(ring.posBirth[0], 900) && Near(ring.posBirth[1], 8));
	const auto& end = rig.P(Pool::Glow).slots[45 + 49 + 17];
	KT1_CHECK(Near(end.posBirth[0], 900) && Near(end.posBirth[1], 25) && Near(end.color[3], 0.5f));
}

KT1_RATE_CASE("UFXA-CHARGE-DEST", "the destination's charge begins at 0.4 of the teleport time, the source's at once") {
	Rig rig(testCase, testCase.StepsPerSecond());
	rig.scene.units[7] = At(100, 5, 100);
	const Env e = rig.Ask();
	OnTeleport(rig.s, rig.At(0), e, Jump(Fx::TeleportKind::Start, 10.0f), Faction::Human, true);   // the owner sees both ends
	KT1_CHECK_EQ(rig.s.teleports.size(), size_t(1));
	KT1_CHECK(rig.s.teleports[0].seeTo);
	EmitTeleports(rig.s, rig.At(KT1::Core::Rate::Steps(3.9f)), e);
	const uint32_t early = rig.Added(Pool::Glow);
	KT1_CHECK(early > 0u);                                    // the source pulsed
	EmitTeleports(rig.s, rig.At(KT1::Core::Rate::Steps(4.05f)), e);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), early * 3u);          // the source pulsed again and the destination began
}
KT1_RATE_CASE("UFXA-CHARGE-PORTAL", "a portal charge pulses every 0.1 s with motes on a tightening ring, until the order ends") {
	Rig rig(testCase, testCase.StepsPerSecond());
	rig.scene.units[7] = At(100, 5, 100);
	const Env e = rig.Ask();
	OnTeleport(rig.s, rig.At(0), e, Jump(Fx::TeleportKind::Start, 1.0f), Faction::Human, false);
	KT1_CHECK_EQ(rig.s.teleports.size(), size_t(1));
	const int32_t every = KT1::Core::Rate::Every(0.1f);
	for (int32_t step = 0; step < every * 3; step++) EmitTeleports(rig.s, rig.At(step), e);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 3u * 6u);
	KT1_CHECK_EQ(rig.counters.chargeMotes, 15u);
	const auto& mote = rig.P(Pool::Glow).slots[0];
	KT1_CHECK(Near(std::hypot(mote.posBirth[0] - 100, mote.posBirth[2] - 100), 50.0f, 0.01f));
	KT1_CHECK(Near(mote.color[3], 0.85f * 0.3f));
	EmitTeleports(rig.s, rig.At(KT1::Core::Rate::Steps(2.1f)), e);     // a second past its end
	KT1_CHECK_EQ(rig.s.teleports.size(), size_t(0));
	OnTeleport(rig.s, rig.At(0), e, Jump(Fx::TeleportKind::Start, 1.0f), Faction::Human, false);
	OnTeleport(rig.s, rig.At(0), e, Jump(Fx::TeleportKind::Cancel, 0), Faction::Human, false);
	KT1_CHECK_EQ(rig.s.teleports.size(), size_t(0));
}

KT1_CASE("UFXA-PORTAL-CAP", "at most eight portals charge at once") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	for (int i = 0; i < 10; i++) {
		Fx::Teleport m = Jump(Fx::TeleportKind::Start, 1);
		m.unit = i;
		OnTeleport(rig.s, rig.At(0), e, m, Faction::Human, true);
	}
	KT1_CHECK_EQ(rig.s.teleports.size(), size_t(8));
	KT1_CHECK_EQ(rig.counters.skipped[size_t(Skip::Cap)], 2u);
	OnTeleport(rig.s, rig.At(1), e, Jump(Fx::TeleportKind::Start, 4), Faction::Human, true);
	KT1_CHECK_EQ(rig.s.teleports.size(), size_t(8));
	KT1_CHECK_EQ(rig.counters.skipped[size_t(Skip::Cap)], 2u);
	KT1_CHECK(Near(rig.s.teleports.back().seconds, 4.0f));
}

KT1_CASE("UFXA-PORTAL-LOSS", "a charge stops revealing a hidden unit and always ends when the jump completes") {
	Rig rig(testCase, 30);
	Env e = rig.Ask();
	rig.scene.units[7] = At(100, 5, 100);
	OnTeleport(rig.s, rig.At(0), e, Jump(Fx::TeleportKind::Start, 2), Faction::Human, false);
	rig.scene.units[7].visible = false;
	EmitTeleports(rig.s, rig.At(3), e);
	KT1_CHECK_EQ(rig.Total(), 0u);
	rig.scene.units[7].visible = true;
	EmitTeleports(rig.s, rig.At(6), e);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 6u);
	e.gates.why[size_t(Gate::Abilities)] = Why::Switch;
	OnTeleport(rig.s, rig.At(9), e, Jump(Fx::TeleportKind::Jump, 120), Faction::Human, false);
	KT1_CHECK(rig.s.teleports.empty());
}

KT1_RATE_CASE("UFXA-DEST-GATE", "both ends pause under each ability gate and expire even while disabled") {
	Rig rig(testCase, testCase.StepsPerSecond());
	rig.scene.units[7] = At(100, 5, 100);
	rig.scene.sees = false;   // the owner's ally team keeps the destination outside sight
	Env e = rig.Ask();
	auto& gate = e.gates.why[size_t(Gate::Abilities)];
	OnTeleport(rig.s, rig.At(0), e, Jump(Fx::TeleportKind::Start, 10.0f), Faction::Human, true);
	int seconds = 5;
	for (const Why why : {Why::Switch, Why::Guard, Why::EffectsOff}) {
		gate = why;
		EmitTeleports(rig.s, rig.At(seconds++ * testCase.StepsPerSecond()), e);
		KT1_CHECK_EQ(rig.Total(), 0u);
	}
	gate = Why::Open;
	EmitTeleports(rig.s, rig.At(8 * testCase.StepsPerSecond()), e);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 12u);
	gate = Why::Switch;
	EmitTeleports(rig.s, rig.At(12 * testCase.StepsPerSecond()), e);
	KT1_CHECK(rig.s.teleports.empty());
}

KT1_RATE_CASE("UFXA-DEST-SIGHT", "destination charge needs initial permission and live sight independent of source visibility") {
	Rig rig(testCase, testCase.StepsPerSecond());
	rig.scene.units[7] = At(100, 5, 100);
	const Env e = rig.Ask();
	const int rate = testCase.StepsPerSecond();
	auto m = Jump(Fx::TeleportKind::Start, 10.0f);
	m.seenTo = 1;
	OnTeleport(rig.s, rig.At(0), e, m, Faction::Human, false);
	rig.scene.sees = false;
	EmitTeleports(rig.s, rig.At(5 * rate), e);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 6u);   // source only
	rig.scene.units[7].visible = false;
	rig.scene.sees = true;
	EmitTeleports(rig.s, rig.At(6 * rate), e);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 12u);  // destination only
	KT1_CHECK(Near(rig.P(Pool::Glow).slots[11].posBirth[0], 900));
	rig.scene.sees = false;
	EmitTeleports(rig.s, rig.At(7 * rate), e);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 12u);
	rig.scene.sees = true;
	m.seenTo = 0;
	OnTeleport(rig.s, rig.At(8 * rate), e, m, Faction::Human, false);
	EmitTeleports(rig.s, rig.At(13 * rate), e);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 12u);
}

KT1_RATE_CASE("UFXA-DEST-ONLY", "a visible destination warns without acquiring an unseen origin") {
	const int rate = testCase.StepsPerSecond();
	Rig rig(testCase, rate);
	Env e = rig.Ask();
	e.world.unit = [](void* ctx, int32_t, UnitNow&) { ++static_cast<Scene*>(ctx)->asked; return false; };
	e.world.seen = [](void* ctx, const Vec3& at) { return at.x == 900 && static_cast<Scene*>(ctx)->sees; };
	auto m = Jump(Fx::TeleportKind::Start, 10);
	m.seenFrom = 0;
	OnTeleport(rig.s, rig.At(0), e, m, Faction::Grey, false);
	KT1_CHECK(rig.s.teleports.empty());
	m.seenTo = 1;
	OnTeleport(rig.s, rig.At(0), e, m, Faction::Grey, false);
	KT1_CHECK_EQ(rig.s.teleports.size(), size_t(1));
	if (rig.s.teleports.empty()) return;
	const auto& t = rig.s.teleports.front();
	KT1_CHECK(t.destinationOnly && t.from.x == 0 && t.from.y == 0 && t.from.z == 0);
	EmitTeleports(rig.s, rig.At(4 * rate - 1), e);
	KT1_CHECK_EQ(rig.Total(), 0u);
	KT1_CHECK_EQ(rig.counters.charges, 0u);
	EmitTeleports(rig.s, rig.At(4 * rate), e);
	KT1_CHECK_EQ(rig.counters.charges, 1u);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 6u);
	for (uint32_t i = 0; i < rig.Added(Pool::Glow); ++i) {
		const auto& mote = rig.P(Pool::Glow).slots[i];
		KT1_CHECK(mote.posBirth[0] > 800 && Coloured(mote, 0.5f, 0.83f, 1.0f));
	}
	rig.scene.sees = false;
	EmitTeleports(rig.s, rig.At(5 * rate), e);
	rig.scene.sees = true;
	e.gates.why[size_t(Gate::Abilities)] = Why::Switch;
	EmitTeleports(rig.s, rig.At(6 * rate), e);
	KT1_CHECK_EQ(rig.Total(), 6u);
	e.gates.why[size_t(Gate::Abilities)] = Why::Open;
	EmitTeleports(rig.s, rig.At(7 * rate), e);
	KT1_CHECK_EQ(rig.Total(), 12u);
	KT1_CHECK_EQ(rig.counters.charges, 1u);
	KT1_CHECK_EQ(rig.scene.asked, 0);
	m.kind = Fx::TeleportKind::Cancel;
	OnTeleport(rig.s, rig.At(8 * rate), e, m, Faction::Grey, false);
	KT1_CHECK(rig.s.teleports.empty());
	m.kind = Fx::TeleportKind::Start;
	OnTeleport(rig.s, rig.At(9 * rate), e, m, Faction::Grey, false);
	UnitGone(rig.s, m.unit);
	KT1_CHECK(rig.s.teleports.empty());
	OnTeleport(rig.s, rig.At(10 * rate), e, m, Faction::Grey, false);
	m.kind = Fx::TeleportKind::Jump;
	OnTeleport(rig.s, rig.At(20 * rate), e, m, Faction::Human, false);
	KT1_CHECK(rig.s.teleports.empty());
	KT1_CHECK_EQ(rig.counters.arrivals, 1u);
	KT1_CHECK_EQ(rig.counters.lines + rig.counters.departs, 0u);
	KT1_CHECK_EQ(rig.counters.charges, 1u);
	// Same visible arrival, different hidden traveller. The spark velocities must match.
	m.unit = 12;
	m.from.x += 300;
	OnTeleport(rig.s, rig.At(20 * rate), e, m, Faction::Human, false);
	KT1_CHECK_EQ(rig.Added(Pool::Spark), 40u);
	if (rig.Added(Pool::Spark) != 40u) return;
	const auto& sparks = rig.P(Pool::Spark).slots;
	for (int i = 0; i < 20; ++i)
		for (int k = 0; k < 3; ++k)
			KT1_CHECK_EQ(sparks[i].velLife[k], sparks[i + 20].velLife[k]);
}

KT1_RATE_CASE("UFXA-DEST-PRIVATE", "unannounced charges stay private and yield to ordinary charges") {
	const int rate = testCase.StepsPerSecond();
	Rig rig(testCase, rate);
	Env e = rig.Ask();
	auto m = Jump(Fx::TeleportKind::Start, 10);
	m.seenFrom = 0;
	m.seenTo = 1;
	OnTeleport(rig.s, rig.At(0), e, m, Faction::Human, false);
	rig.scene.sees = false;
	EmitTeleports(rig.s, rig.At(4 * rate), e);
	rig.scene.sees = true;
	e.gates.why[size_t(Gate::Abilities)] = Why::Switch;
	EmitTeleports(rig.s, rig.At(5 * rate), e);
	e.gates.why[size_t(Gate::Abilities)] = Why::Open;
	m.kind = Fx::TeleportKind::Cancel;
	OnTeleport(rig.s, rig.At(6 * rate), e, m, Faction::Human, false);
	KT1_CHECK(rig.s.teleports.empty());
	KT1_CHECK_EQ(rig.counters.charges + rig.counters.chargeMotes, 0u);
	KT1_CHECK_EQ(rig.Total(), 0u);
	m.kind = Fx::TeleportKind::Start;
	for (int id = 0; id < 9; ++id) {
		m.unit = id;
		OnTeleport(rig.s, rig.At(7 * rate), e, m, Faction::Human, false);
	}
	KT1_CHECK_EQ(rig.s.teleports.size(), size_t(8));
	KT1_CHECK_EQ(rig.counters.charges, 0u);
	for (int id = 10; id < 18; ++id) {
		m.unit = id;
		OnTeleport(rig.s, rig.At(7 * rate), e, m, Faction::Human, true);
	}
	KT1_CHECK_EQ(rig.s.teleports.size(), size_t(8));
	for (const auto& t : rig.s.teleports) KT1_CHECK(t.allied && !t.destinationOnly);
	KT1_CHECK_EQ(rig.counters.charges, 8u);
	KT1_CHECK_EQ(rig.counters.skipped[size_t(Skip::Cap)], 0u);
}

KT1_CASE("UFXA-FOG-BUDGET", "a hidden unit on visible ground consumes no flash budget") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	rig.scene.units[2] = At(50, 0, 50);
	rig.scene.units[2].visible = false;
	for (int i = 0; i < 30; i++) OnDotTick(rig.s, rig.At(1), e, {2, {0, 0, 0}, 0}, {50, 0, 50});
	KT1_CHECK_EQ(rig.Total(), 0u);
	rig.scene.units[2].visible = true;
	OnDotTick(rig.s, rig.At(1), e, {2, {0, 0, 0}, 0}, {50, 0, 50});
	KT1_CHECK_EQ(rig.counters.dotTicks, 1u);
}

KT1_CASE("UFXA-SACRIFICE", "56 motes flow into the site, a ring of 32 and a flash at the new height") {
	Rig rig(testCase, 30);
	Fx::Sacrifice m;
	m.engineer = 1;
	m.pos = {0, 0, 0};
	m.sitePos = {200, 0, 0};
	m.after = 0.5f;
	m.siteRadius = 40;
	m.siteHeight = 60;
	OnSacrifice(rig.s, rig.At(3), rig.Ask(), m, true);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 56u + 32u + 1u);     // no flash sprite in this config: the glow pool
	const auto& mote = rig.P(Pool::Glow).slots[0];
	const float life = mote.velLife[3];
	KT1_CHECK(Near(mote.posBirth[1] + mote.velLife[1] * life, 60 * 0.5f * 0.8f, 0.01f));
	KT1_CHECK(Coloured(mote, 0.45f, 1.0f, 0.7f));
	const auto& flash = rig.P(Pool::Glow).slots[88];
	KT1_CHECK(Near(flash.posBirth[1], 30) && Near(flash.shape[0], 40) && Near(flash.posBirth[3], 0.1f + 0.9f * 0.7f));
	OnSacrifice(rig.s, rig.At(3), rig.Ask(), m, false);
	KT1_CHECK_EQ(rig.counters.skipped[size_t(Skip::Los)], 1u);
}

KT1_CASE("UFXA-REMNANT", "40 rising motes and a ring of 24, only where the point was seen") {
	Rig rig(testCase, 30);
	Fx::Remnant m;
	m.pos = {10, 0, 10};
	OnRemnant(rig.s, rig.At(0), rig.Ask(), m);
	KT1_CHECK_EQ(rig.Total(), 0u);
	m.seen = 1;
	OnRemnant(rig.s, rig.At(0), rig.Ask(), m);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 64u);
	KT1_CHECK(Coloured(rig.P(Pool::Glow).slots[0], 0.55f, 0.85f, 1.0f));
	KT1_CHECK(Near(rig.P(Pool::Glow).slots[40].posBirth[0], 10 + 18 * std::cos(Shape::TAU / 24), 0.01f));
}

KT1_RATE_CASE("UFXA-FALLING", "a falling aircraft trails fire, black smoke and sparks until it is gone") {
	Rig rig(testCase, testCase.StepsPerSecond());
	rig.scene.units[4] = At(0, 300, 0);
	const Env e = rig.Ask();
	Fx::Crash m;
	m.unit = 4;
	OnCrash(rig.s, rig.At(100), e, m);
	const int32_t steps = KT1::Core::Rate::Steps(1.0f);
	for (int32_t t = 0; t < steps; t++) EmitFalling(rig.s, rig.At(100 + t), e);
	const int32_t fire = KT1::Core::Rate::Every(0.06666667f), spark = KT1::Core::Rate::Every(0.2f);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), uint32_t((steps - 1) / fire + 1));
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), uint32_t((steps - 1) / fire + 1));
	KT1_CHECK_EQ(rig.Added(Pool::Spark), uint32_t((steps - 1) / spark + 1));
	rig.scene.units.clear();
	EmitFalling(rig.s, rig.At(200), e);
	KT1_CHECK(rig.s.falling.empty());
}

KT1_CASE("UFXA-WEAPON-CHARGE", "the glow grows with the charge, fades when it stalls and collapses at the shot") {
	Rig rig(testCase, 30);
	rig.scene.units[9] = At(0, 0, 0);
	Env e = rig.Ask();
	e.world.weaponTier = [](void*, int32_t, int32_t) { return Fx::Tier::L; };
	OnCharge(rig.s, rig.At(0), {9, 1, 0.5f}, {5, 30, 5});
	EmitCharges(rig.s, rig.At(0), e);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 1u);
	const auto& p = rig.P(Pool::Glow).slots[0];
	KT1_CHECK(Near(p.shape[0], 24 * 1.9f * (0.15f + 0.85f * 0.5f)) && Near(p.posBirth[1], 30) && Near(p.color[3], 0.9f));
	KT1_CHECK(Near(p.velLife[3], 2.0f / 30, 1e-5f));
	EmitCharges(rig.s, rig.At(15 + 6), e);     // 0.2 s past the stall: two thirds of the fade gone
	KT1_CHECK(Near(rig.P(Pool::Glow).slots[1].color[3], 0.9f * (1.0f - 0.2f / 0.3f), 0.01f));
	EmitCharges(rig.s, rig.At(30), e);
	KT1_CHECK(rig.s.charging.empty());
	OnCharge(rig.s, rig.At(40), {9, 1, 1.0f}, {5, 30, 5});
	OnChargeFired(rig.s, rig.At(41), e, {9, 1});
	const auto& end = rig.P(Pool::Glow).slots[rig.Added(Pool::Glow) - 1];
	KT1_CHECK(Near(end.velLife[3], 0.12f) && Near(end.shape[1], 24 * 1.9f * 0.2f, 0.01f));
	KT1_CHECK_EQ(rig.counters.chargeFires, 1u);
	KT1_CHECK(rig.s.charging.empty());
}

KT1_CASE("UFXA-WEAPON-CHARGE-OWN", "a weapon's own charge glow: its size and colour, motes drawn inwards; none for a weapon without one") {
	Rig rig(testCase, 30);
	rig.scene.units[9] = At(0, 0, 0);
	Env e = rig.Ask();
	e.world.charge = [](void*, int32_t, int32_t weapon, ChargeLook& out) {
		out = {10.0f, {0.2f, 0.4f, 0.8f}};
		return weapon == 1;
	};
	OnCharge(rig.s, rig.At(0), {9, 2, 0.5f}, {5, 30, 5});
	EmitCharges(rig.s, rig.At(0), e);
	OnChargeFired(rig.s, rig.At(1), e, {9, 2});
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 0u);
	OnCharge(rig.s, rig.At(2), {9, 1, 0.5f}, {5, 30, 5});
	EmitCharges(rig.s, rig.At(2), e);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 2u);
	const auto& glow = rig.P(Pool::Glow).slots[0];
	const auto& mote = rig.P(Pool::Glow).slots[1];
	KT1_CHECK(Near(glow.shape[0], 10 * (0.15f + 0.85f * 0.5f)) && Coloured(glow, 0.2f, 0.4f, 0.8f));
	const float x = mote.posBirth[0] - 5, y = mote.posBirth[1] - 30, z = mote.posBirth[2] - 5;
	KT1_CHECK(Near(std::sqrt(x * x + y * y + z * z), 16, 0.01f));
	const float life = mote.velLife[3];
	KT1_CHECK(Near(x + mote.velLife[0] * life, 0, 0.01f) && Near(y + mote.velLife[1] * life, 0, 0.01f) && Near(z + mote.velLife[2] * life, 0, 0.01f));
	OnCharge(rig.s, rig.At(3), {9, 1, 1.0f}, {5, 30, 5});
	EmitCharges(rig.s, rig.At(3), e);          // full: the glow alone
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 3u);
	OnChargeFired(rig.s, rig.At(4), e, {9, 1});
	KT1_CHECK(Near(rig.P(Pool::Glow).slots[3].shape[0], 10) && Near(rig.P(Pool::Glow).slots[3].shape[1], 2, 0.01f));
}

KT1_CASE("UFXA-DOT", "a tick flares on the unit at half its height, three points for an area, 24 ticks a step") {
	Rig rig(testCase, 30);
	rig.scene.units[2] = At(50, 0, 50, Faction::Grey);
	const Env e = rig.Ask();
	OnDotTick(rig.s, rig.At(1), e, {2, {0, 0, 0}, 0}, {50, 0, 50});
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 1u);
	KT1_CHECK_EQ(rig.Added(Pool::Spark), 3u);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 1u);
	KT1_CHECK(Near(rig.P(Pool::Glow).slots[0].posBirth[1], 20));
	KT1_CHECK(Coloured(rig.P(Pool::Glow).slots[0], 0.55f, 0.5f, 1.0f));
	OnDotTick(rig.s, rig.At(2), e, {-1, {0, 0, 0}, 80}, {0, 0, 0});
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 4u);
	KT1_CHECK(std::hypot(rig.P(Pool::Glow).slots[1].posBirth[0], rig.P(Pool::Glow).slots[1].posBirth[2]) <= 48.01f);
	KT1_CHECK(Near(rig.P(Pool::Glow).slots[1].posBirth[1], 4));
	for (int i = 0; i < 40; i++) OnDotTick(rig.s, rig.At(3), e, {2, {0, 0, 0}, 0}, {50, 0, 50});
	KT1_CHECK_EQ(rig.counters.dotTicks, 2u + 24u);
}
