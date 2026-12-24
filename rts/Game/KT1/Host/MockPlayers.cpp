/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: see MockPlayers.h.

#include "MockPlayers.h"

#include <cstdlib>
#include <optional>

#include "ExternalAI/SkirmishAIHandler.h"
#include "Game/GameVersion.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/MatchGuard/StepQueue.h"
#include "Game/KT1/Core/MockPlayers/Outbox.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Game/SelectedUnitsHandler.h"
#include "Net/Protocol/NetProtocol.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"
#include "System/Net/Connection.h"

namespace KT1::MockPlayers {
namespace {

namespace CM = Core::MockPlayers;
constexpr int PING_TAG = 77;          // DESIGN: ours; a /netping of the player has its own
constexpr int64_t SECOND_MS = 1000, PING_EVERY_MS = 200, LINE_EVERY_MS = SECOND_MS;   // DESIGN: five pings a line
constexpr int HANG_S = 120;           // DESIGN: past the 90 s after which the shortest disconnect delay drops a silent player
constexpr unsigned QUEUE_LOOK = 4096; // DESIGN: packets looked at for the steps that wait
constexpr int STEPS_KEPT = Core::StepQueue::Kept(GAME_SPEED); // the engine's own aim for a client (NetCommands.cpp, UpdateNumQueuedSimFrames)

struct State {
	CM::Mode mode = CM::Mode::Off;
	CM::Planted planted, hang, leaves;
	int64_t hangMs = 0;
	bool metered = false, ended = false;
	int endFrame = 0;
	std::optional<int64_t> quitAfterMs;
	std::vector<CM::Order> outbox;
	CM::OrderClock clock;
	CM::CatchUp catchUp{GAME_SPEED};
	CM::Spread ping, delay, step;
	int batches = 0, orders = 0, done = 0, held = 0;    // since the last line; held: not sent while catching up
	int64_t lastPing = 0, lastLine = 0, endedAt = 0;
	netcode::CConnection::Counters net;
};
std::optional<State> state;   // empty until a match first asks

int64_t Now() { return spring_now().toMilliSecsi(); }

State& Get() {
	if (state) return *state;
	auto& s = state.emplace();
	s.mode = CM::ModeOf(MatchFacts::Option("mp_mock"));
	s.metered = s.mode != CM::Mode::Off || MatchFacts::Option("mp_meter") == "1";
	s.planted = CM::PlantedOf(MatchFacts::Option("mp_desync"));
	s.leaves = CM::PlantedOf(MatchFacts::Option("mp_leave"));
	s.hang = CM::PlantedOf(MatchFacts::Option("mp_hang"));
	const int hangS = std::atoi(MatchFacts::Option("mp_hang_s").c_str());
	s.hangMs = (hangS > 0 ? hangS : HANG_S) * SECOND_MS;
	s.endFrame = std::atoi(MatchFacts::Option("mp_frames").c_str());
	if (const auto quit = MatchFacts::Option("mp_quit"); !quit.empty()) s.quitAfterMs = std::atoi(quit.c_str()) * SECOND_MS;
	s.lastPing = s.lastLine = Now();
	return s;
}

const CPlayer* LeaderOf(int team) {
	if (!teamHandler.IsActiveTeam(team) || team == teamHandler.GaiaTeamID()) return nullptr;
	const int leader = teamHandler.Team(team)->GetLeader();
	if (!playerHandler.IsValidPlayer(leader)) return nullptr;
	const auto* p = playerHandler.Player(leader);
	return p->spectator || p->team != team ? nullptr : p;
}

// the steps that the server has sent and this process has not played
int Queued() {
	int n = 0;
	for (unsigned i = 0; i < QUEUE_LOOK; ++i) {
		const auto p = clientNet->Peek(i);
		if (p == nullptr) break;
		n += p->data[0] == NETMSG_NEWFRAME || p->data[0] == NETMSG_KEYFRAME;
	}
	return n;
}

void Send(State& s) {
	if (s.outbox.empty()) return;
	const auto batches = CM::Group(s.outbox);
	s.outbox.clear();
	if (s.catchUp.Behind()) {
		s.held += static_cast<int>(batches.size());
		return;
	}
	const int64_t now = Now();
	for (const auto& b: batches) {
		::Command c(b.order.cmd, b.order.opts);
		for (const float p: b.order.params) c.PushParam(p);
		if (!selectedUnitsHandler.SendCommandsToUnits(b.units, {c}, false)) continue;
		s.clock.Sent(b, now);
		++s.batches;
		s.orders += static_cast<int>(b.units.size());
	}
	clientNet->Update();   // a headless process sleeps before its next main loop: the orders leave first
}

void End(State& s, const char* reason, const std::string& winners) {
	if (s.ended) return;
	s.ended = true;
	s.endedAt = Now();
	LOG("[MPNET] END f=%d p=%d reason=%s winners=%s", gs->frameNum, gu->myPlayerNum, reason, winners.c_str());
}

void Line(State& s, int64_t now) {
	const float seconds = static_cast<float>(now - s.lastLine) / static_cast<float>(SECOND_MS);
	const auto* link = clientNet->GetServerConnection();
	const auto net = link == nullptr ? s.net : link->GetCounters();
	if (net.bytesReceived < s.net.bytesReceived) s.net = {};   // a new line: the host has changed
	const auto Rate = [seconds](unsigned a, unsigned b) { return static_cast<float>(a - b) / seconds; };
	const int64_t oldest = s.clock.OldestSince();
	LOG("[MPNET] f=%d p=%d team=%d spec=%d ping=%.0f/%.0f/%.0f up=%.0f down=%.0f pkup=%.0f pkdown=%.0f resent=%u dropped=%u"
		" batches=%d orders=%d done=%d wait=%d oldest=%d lost=%d held=%d delay=%.0f/%.0f behind=%d own=%u units=%u step=%.2f/%.2f steps=%d"
		" speed=%.2f want=%.2f catchup=%d paused=%d",
		gs->frameNum, gu->myPlayerNum, gu->myTeam, gu->spectating ? 1 : 0, s.ping.Low(), s.ping.Mean(), s.ping.High(),
		Rate(net.bytesSent, s.net.bytesSent), Rate(net.bytesReceived, s.net.bytesReceived),
		Rate(net.packetsSent, s.net.packetsSent), Rate(net.packetsReceived, s.net.packetsReceived), net.resent, net.dropped,
		s.batches, s.orders, s.done, s.clock.Waiting(), oldest < 0 ? 0 : static_cast<int>(now - oldest), s.clock.Lost(), s.held,
		s.delay.Mean(), s.delay.High(), Queued(), gu->spectating ? 0u : unitHandler.NumUnitsByTeam(gu->myTeam),
		static_cast<unsigned>(unitHandler.GetActiveUnits().size()), s.step.Mean(), s.step.High(), s.step.Count(),
		gs->speedFactor, gs->wantedSpeedFactor, s.catchUp.Behind() ? 1 : 0, gs->paused ? 1 : 0);
	s.net = net;
	s.lastLine = now;
	s.batches = s.orders = s.done = s.held = 0;
	s.ping.Clear();
	s.delay.Clear();
	s.step.Clear();
}

} // namespace

void Reset() { state.reset(); }

bool Plays(int team) {
	return Get().mode != CM::Mode::Off && LeaderOf(team) != nullptr && skirmishAIHandler.GetSkirmishAIsInTeam(team).empty();
}

bool Give(int unit, const ::Command& c) {
	auto& s = Get();
	if (s.mode != CM::Mode::Net) return false;
	const int team = unitHandler.GetUnit(unit)->team;
	const auto* leader = LeaderOf(team);
	if (leader == nullptr || !skirmishAIHandler.GetSkirmishAIsInTeam(team).empty()) return false;
	if (!leader->active) return MatchFacts::Given("ai_replacement") != "1";   // AI-008: then the opponent plays on without its player
	if (leader->playerNum == gu->myPlayerNum) {
		CM::Order o{unit, c.GetID(), c.GetOpts(), {}};
		for (unsigned i = 0; i < c.GetNumParams(); ++i) o.params.push_back(c.GetParam(i));
		s.outbox.push_back(std::move(o));
	}
	return true;
}

void Arrived(int player, int firstUnit, int units, const ::Command& c) {
	if (!state || state->mode != CM::Mode::Net || player != gu->myPlayerNum) return;
	const int64_t delay = state->clock.Arrived(firstUnit, units, c.GetID(), Now());
	if (delay < 0) return;
	state->delay.Add(static_cast<float>(delay));
	++state->done;
}

void StepEnd(int frame, float stepMs) {
	auto& s = Get();
	if (!s.metered) return;
	s.step.Add(stepMs);
	if (s.catchUp.Step(frame, Queued())) LOG("[MPNET] BACK f=%d p=%d", frame, gu->myPlayerNum);
	Send(s);
	if (frame == s.planted.frame && playerHandler.Player(gu->myPlayerNum)->name == s.planted.player) {
		LOG("[MPNET] PLANTED f=%d p=%d", frame, gu->myPlayerNum);
		gsRNG.NextInt();
	}
	if (frame == s.leaves.frame && playerHandler.Player(gu->myPlayerNum)->name == s.leaves.player && SpringVersion::IsHeadless()) {
		LOG("[MPNET] LEAVE f=%d p=%d", frame, gu->myPlayerNum);
		gu->globalQuit = true;
	}
	if (frame == s.hang.frame && playerHandler.Player(gu->myPlayerNum)->name == s.hang.player) {
		LOG("[MPNET] HANGS f=%d p=%d", frame, gu->myPlayerNum);
		spring_msecs(s.hangMs).sleep(true);
		LOG("[MPNET] HUNG f=%d p=%d", frame, gu->myPlayerNum);
	}
	if (s.endFrame > 0 && frame == s.endFrame) End(s, "frames", "-");
}

void Update() {
	if (!state || !state->metered) return;
	auto& s = *state;
	const int64_t now = Now();
	if (now - s.lastPing >= PING_EVERY_MS) {
		s.lastPing = now;
		clientNet->Send(CBaseNetProtocol::Get().SendPing(gu->myPlayerNum, PING_TAG, static_cast<float>(now)));
	}
	if (now - s.lastLine >= LINE_EVERY_MS) Line(s, now);
	if (s.ended && s.quitAfterMs && now - s.endedAt >= *s.quitAfterMs && SpringVersion::IsHeadless()) gu->globalQuit = true;
}

void Pong(int tag, int64_t sentMs, int64_t receivedMs) {
	if (state && tag == PING_TAG) state->ping.Add(static_cast<float>(receivedMs - sentMs));
}

void ServerFrame(int frame) {
	auto& s = Get();
	if (s.metered) s.catchUp.ServerFrame(frame, gs->frameNum);
}

// A headless process sleeps after each step, and once late it stayed late: it then played 30 steps a second and no more (measured, HARNESS.md)
bool Late() {
	return Get().metered && Queued() > STEPS_KEPT;
}

void Ended(const std::vector<unsigned char>& winners) {
	auto& s = Get();
	if (!s.metered) return;
	std::string list;
	for (const auto w: winners) list += (list.empty() ? "" : ",") + std::to_string(w);
	End(s, "won", list.empty() ? "-" : list);
}

} // namespace KT1::MockPlayers
