/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: see HostLeaves.h.

#include "HostLetters.h"   // first: the system's sockets
#include "System/Net/UDPListener.h"

#include "HostLeaves.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <exception>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <new>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

#include "Game/ClientSetup.h"
#include "Game/GameData.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Core/Common/Utf8File.h"
#include "Game/KT1/Core/HostLeaves/MatchState.h"
#include "Game/KT1/Core/HudSession/Eject.h"
#include "Net/GameParticipant.h"
#include "Net/GameServer.h"
#include "Net/GameSkirmishAI.h"
#include "Net/Protocol/BaseNetProtocol.h"
#include "Net/Protocol/NetProtocol.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/GlobalConfig.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"
#include "System/Net/LocalConnection.h"
#include "System/SafeUtil.h"
#include "System/SpringFormat.h"
#include "System/Sync/SHA512.hpp"

namespace KT1::HostLeaves {
namespace {

constexpr float TABLE_S = 0.5f;               // DESIGN: how often the host looks whether the table has changed
constexpr uint8_t LOST = 0, WENT = 1, THROWN_OUT = 2;   // REQ: why a player left, as NETMSG_PLAYERLEFT has it

// ---- the player's side

struct State {
	HL::HostLine line;
	std::shared_ptr<ClientSetup> setup;
	std::string version, platform;
	spring_time since = spring_gettime();
	Packet gameData;                   // the match's setup, as the first host sent it
	unsigned received = 0;
	std::size_t dropped = 0;           // orders that waited too long, as told in the log
	int matchS = 0;                    // the match's own limit for a silent line; 0: none, or not known yet
	bool halted = false, failed = false;
	float Now() const { return (spring_gettime() - since).toSecsf(); }
};
std::unique_ptr<State> state;          // none: this player's server is its own, or there is no match

// what the server that is being made needs from the player's side
struct Taken {
	std::shared_ptr<UdpSocket> socket;
	const State* from = nullptr;
	int step = -1;                     // the last one this player has played
};
std::optional<Taken> taking;

HL::HostLine::Rules RulesOfMatch(int matchS) {
	const auto& options = gameSetup->GetModOptionsCont();
	const float vote = Core::HudSession::VoteDelay([&](const std::string& key) {
		const auto it = options.find(key);
		return it == options.end() ? std::string{} : it->second;
	});
	return HL::HostLine::Rules::Of(matchS, globalConfig.networkTimeout, globalConfig.initialNetworkTimeout, vote);
}

std::string MemoryFile(std::string name) {
	for (char& c : name) if (std::isalnum(static_cast<unsigned char>(c)) == 0) c = '_';
	return dataDirsAccess.LocateFile("kt1-match-" + name + ".txt", FileQueryFlags::WRITE);
}
std::optional<HL::Memory> Remembered(const std::string& name) {
	std::ifstream in;
	if (!Core::Utf8File::OpenRead(in, MemoryFile(name))) return {};
	const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
	auto m = HL::MemoryOf(text);
	if (m && m->name != name) m.reset();
	return m;
}
void Remember(State& s) {
	const std::string& name = s.setup->myPlayerName;
	const auto m = s.line.ToRemember(name);
	if (m && !Core::Utf8File::WriteAll(MemoryFile(name), HL::Text(*m))) LOG_L(L_WARNING, "[HOSTLEAVES] cannot write the file for coming back");
}

const char* Why(HL::Gone why) {
	switch (why) {
		case HL::Gone::LEFT: return "left";
		case HL::Gone::CLOSED: return "closed";
		case HL::Gone::SILENT: return "silent";
		case HL::Gone::VOTED: return "voted";
		default: return "none";
	}
}
// The [HOSTLEAVES] lines are read by the test harness (game-build tools/net/mp_harness.py)
void Watch(State& s) {
	if (s.halted == s.line.Halted()) return;
	s.halted = !s.halted;
	const int step = s.line.List().End().step;
	if (s.halted) {
		LOG("[HOSTLEAVES] f=%d p=%d gone why=%s", step, s.line.Me(), Why(s.line.Why()));
		LOG("The host does not answer. Looking for the others...");
	} else LOG("[HOSTLEAVES] f=%d p=%d on", step, s.line.Me());
}

void SendAgain(State& s, netcode::CConnection& line) { for (const Raw& m : s.line.Again()) line.SendData(PacketOf(m)); }

} // namespace

void Client::Start(CNetProtocol& net, const std::shared_ptr<ClientSetup>& setup, const std::string& version, const std::string& platform) {
	netcode::UDPConnection::letters = &Datagram;
	OpenMailbox(true);
	const auto& line = static_cast<const netcode::UDPConnection&>(*net.serverConnPtr);
	const auto rules = HL::HostLine::Rules::Of(0, globalConfig.networkTimeout, globalConfig.initialNetworkTimeout, HL::Limit(globalConfig.networkTimeout));
	state = std::make_unique<State>(State{HL::HostLine(version, AddressOf(line.GetEndpoint()), rules, 0), setup, version, platform});
	if (const auto m = Remembered(setup->myPlayerName)) state->line.Remembered(*m);
}

void Client::Ruled(int matchS) {
	if (state == nullptr) return;
	state->matchS = matchS;
	state->line.Setup(RulesOfMatch(matchS));
}

void Client::Stop() {
	OpenMailbox(false);
	state.reset();
}

Packet Client::Next(netcode::CConnection& line) {
	if (state == nullptr) return line.GetData();
	State& s = *state;
	while (!s.line.Halted()) {
		Packet m = line.GetData();
		if (m == nullptr || m->length == 0) return m;
		if (m->data[0] == NETMSG_GAMEDATA) s.gameData = m;
		const auto take = s.line.Read(Of(*m), s.Now());
		SendAgain(s, line);
		if (take == HL::HostLine::Take::PASS) return m;
	}
	Watch(s);
	return nullptr;
}

bool Client::Halted() { return state != nullptr && state->line.Halted(); }
bool Client::Sent(const netcode::RawPacket& message) { return state == nullptr || state->line.Sent(Of(message), state->Now()); }
float Client::Silence(int player) {
	if (clientNet == nullptr) return 0;
	const std::lock_guard<spring::spinlock> guard(clientNet->serverConnMutex);
	return state == nullptr ? 0 : state->line.Silence(player, state->Now());
}
void Client::Decided() {
	if (clientNet == nullptr) return;
	const std::lock_guard<spring::spinlock> guard(clientNet->serverConnMutex);
	if (state != nullptr) state->line.Over();
}
void Client::Served(CNetProtocol& net) {
	const std::lock_guard<spring::spinlock> guard(net.serverConnMutex);
	Update(net, false);
}

void Client::Update(CNetProtocol& net, bool main) {
	if (state == nullptr || state->failed) return;
	State& s = *state;
	const float now = s.Now();
	const bool hosted = s.line.Hosting();
	bool closed = false;
	std::vector<std::pair<Address, Raw>> in;
	{
		const std::lock_guard<spring::mutex> guard(mailbox.lock);
		in.swap(mailbox.in);
		closed = std::exchange(mailbox.closed, false);
	}
	for (const auto& [from, letter] : in) s.line.Letters(from, letter);
	if (!hosted) {
		const unsigned received = net.serverConnPtr->GetDataReceived();
		if (std::exchange(s.received, received) != received) s.line.Heard(now);
		else if (closed) s.line.Closed(now);
	}
	const auto what = s.line.Update(now, main);
	Watch(s);
	if (const std::size_t n = s.line.OrdersDropped(); n != s.dropped) {
		if (s.dropped == 0) LOG_L(L_WARNING, "[HOSTLEAVES] too many orders wait for the host's answer: a new host would not get the oldest");
		s.dropped = n;
	}
	const Mail mail = s.line.Mail();
	if (hosted) {
		const std::lock_guard<spring::mutex> guard(mailbox.lock);
		mailbox.out.insert(mailbox.out.end(), mail.begin(), mail.end());
	} else SendLetters(*static_cast<netcode::UDPConnection&>(*net.serverConnPtr).GetSocket(), mail);
	switch (what) {
		case HL::HostLine::Do::FOLLOW:
			LOG("[HOSTLEAVES] f=%d p=%d follows", s.line.List().End().step, s.line.Me());
			Reconnect(net, PacketOf(s.line.Hello()));
			break;
		case HL::HostLine::Do::REDIRECT:
			LOG("[HOSTLEAVES] the match has another host now: connecting to that one");
			Reconnect(net, CBaseNetProtocol::Get().SendAttemptConnect(net.userName, net.userPasswd, s.version, s.platform, globalConfig.networkLossFactor));
			break;
		case HL::HostLine::Do::LEAD:
			LOG("[HOSTLEAVES] f=%d p=%d leads", s.line.List().End().step, s.line.Me());
			Lead(net);
			break;
		case HL::HostLine::Do::LOST:
			LOG("The others have gone on without this player.");
			s.failed = true;
			break;
		default: break;
	}
	if (s.failed) return;
	SendAgain(s, *net.serverConnPtr);
	if (main) Remember(s);
}

// a new line on the socket of the old one, so that the others know this player by the same address
void Client::Reconnect(CNetProtocol& net, const Packet& first) {
	auto& old = static_cast<netcode::UDPConnection&>(*net.serverConnPtr);
	const auto socket = old.GetSocket();
	const auto to = EndpointOf(state->line.At(), IsV6(*socket));
	if (!to) {
		LOG_L(L_ERROR, "[HOSTLEAVES] the new host has an address that this player's network cannot reach");
		state->failed = true;
		return;
	}
	old.Mute();
	spring::SafeDestruct(net.serverConnPtr);
	auto* line = new (net.serverConnMem) netcode::UDPConnection(socket, *to);
	net.serverConnPtr = line;
	line->OwnSocket();
	line->Unmute();
	line->SetTimeout(state->matchS);
	line->SendData(first);
	line->Flush(true);
	state->received = 0;
}

void Client::Lead(CNetProtocol& net) {
	State& s = *state;
	auto& old = static_cast<netcode::UDPConnection&>(*net.serverConnPtr);
	try {
		const auto data = std::make_shared<GameData>(s.gameData);
		const auto setup = std::make_shared<CGameSetup>();
		if (!setup->Init(data->GetSetupText())) throw std::runtime_error("the setup cannot be read");
		if (s.line.Fresh()) {
			setup->LoadStartPositions();   // as CPreGame::StartServer: the server sends them when the match starts
			while (const Packet m = old.GetData()) s.line.Rest(Of(*m));
		}
		taking = Taken{old.GetSocket(), &s, gs->frameNum};
		asio::error_code err;
		const auto host = std::make_shared<ClientSetup>(*s.setup);
		host->isHost = true;
		host->hostPort = taking->socket->local_endpoint(err).port();
		old.Mute();
		spring::SafeDestruct(net.serverConnPtr);
		net.serverConnPtr = new (net.serverConnMem) netcode::CLocalConnection();   // before the server's end of it
		net.remoteServer = false;
		gameServer = new CGameServer(host, data, setup);
	} catch (const std::exception& e) {
		LOG_L(L_ERROR, "[HOSTLEAVES] cannot take the match over: %s", e.what());
		s.failed = true;
	}
	taking.reset();
	s.line.DropList();
}

bool Client::LineLost() {
	const std::lock_guard<spring::spinlock> guard(clientNet->serverConnMutex);
	const auto Timeout = [] { return clientNet->serverConnPtr->CheckTimeout(0, gs->PreSimFrame()); };
	if (state == nullptr) return Timeout();
	Update(*clientNet, true);
	return state->failed || (!state->line.Handles() && Timeout());
}

// ---- the server's side

namespace {

struct House {
	uint64_t key = 0;
	int32_t round = 1;
	std::vector<std::pair<int32_t, HL::Position>> ends;
	std::map<int, HL::Secret> secrets;       // of a match that was taken over: its setup holds no passwords
	std::map<int, Address> waiting;          // the players who have not come over yet, and where they were
	std::set<int> loaded;                    // who has been in the match, and says no second time that it has loaded
	std::optional<spring_time> since;        // when it was taken over, while someone is waited for
	std::map<int, std::weak_ptr<netcode::CConnection>> told;
	Raw table;                               // as it was sent last
	spring_time looked = spring_notime;
};
House house;                                 // of the one server of this process

HL::Secret SecretOf(uint64_t key, const std::string& name, const std::string& password) {
	HL::Secret secret{};
	if (password.empty()) return secret;
	const std::string text = std::to_string(key) + '\n' + name + '\n' + password;
	std::array<uint8_t, sha512::SHA_LEN> digest{};
	sha512::calc_digest(reinterpret_cast<const uint8_t*>(text.data()), text.size(), digest.data());
	std::copy_n(digest.begin(), secret.size(), secret.begin());
	return secret;
}

bool Here(const GameParticipant& p) {
	return p.clientLink != nullptr && (p.myState == GameParticipant::CONNECTED || p.myState == GameParticipant::INGAME);
}

HL::Table TableOf(const std::vector<GameParticipant>& players, unsigned host, uint8_t switched, const std::vector<uint8_t>& barred) {
	HL::Table t{house.key, house.round, static_cast<int32_t>(host), switched, house.ends, {}};
	for (const GameParticipant& p : players) {
		if (p.isFromDemo) continue;
		HL::Person q{p.id, !p.spectator, Here(p), {}, p.name, {}, barred[p.id]};
		if (const auto it = house.waiting.find(p.id); it != house.waiting.end()) {
			q.here = true;
			q.at = it->second;
		} else if (const auto* link = dynamic_cast<const netcode::UDPConnection*>(p.clientLink.get())) q.at = AddressOf(link->GetEndpoint());
		const auto& values = p.GetAllValues();
		if (const auto secret = house.secrets.find(p.id); secret != house.secrets.end()) q.password = secret->second;
		else if (const auto word = values.find("password"); word != values.end()) q.password = SecretOf(house.key, p.name, word->second);
		t.people.push_back(std::move(q));
	}
	return t;
}
Packet TablePacket(const Raw& table) { return PacketOf(HL::OnTheLine(HL::Line::TABLE, table)); }

// how the place that a player asks for stands, HL::MayTake
HL::Seat SeatOf(const GameParticipant& p) {
	const auto* line = dynamic_cast<const netcode::UDPConnection*>(p.clientLink.get());
	const bool taken = Here(p) && line != nullptr;
	return {house.waiting.contains(p.id), !taken, taken ? line->GetQuietSeconds() : 0, taken ? AddressOf(line->GetEndpoint()) : Address{}};
}

using Machines = std::vector<std::pair<bool, GameSkirmishAI>>;

// the match so far, as the setup and the list have it
HL::MatchState Replay(const std::vector<GameParticipant>& players, const std::vector<GameTeam>& teams, const Machines& machines, const HL::Journal& list) {
	std::vector<HL::PlayerState> people;
	std::vector<HL::TeamState> armies;
	std::map<int32_t, HL::ComputerState> computers;
	for (const GameParticipant& p : players) people.push_back({p.team, p.spectator});
	for (const GameTeam& t : teams) armies.push_back({t.GetLeader(), t.IsActive()});
	for (std::size_t i = 0; i < machines.size(); ++i)
		if (machines[i].first) computers[static_cast<int32_t>(i)] = {machines[i].second.team, machines[i].second.hostPlayer};
	HL::MatchState m(std::move(people), std::move(armies), std::move(computers), 1);
	list.After({}, [&](HL::Bytes b) { m.Read(b); });
	return m;
}

void TakePlayers(std::vector<GameParticipant>& players, const HL::MatchState& m, const HL::HostLine& line, bool ready) {
	const HL::Table& t = *line.Known();
	players.resize(m.players.size());
	for (int id = 0; id < static_cast<int>(players.size()); ++id) {
		GameParticipant& p = players[id];
		p.id = id;
		p.team = m.players[id].team;
		p.spectator = m.players[id].watches;
		p.SetReadyToStart(ready);
		p.myState = GameParticipant::DISCONNECTED;
		if (m.players[id].here) house.loaded.insert(id);
		const HL::Person* q = t.Find(id);
		if (q == nullptr) continue;
		p.name = q->name;
		house.secrets[id] = q->password;
		if (!q->here || id == line.Me()) continue;
		p.myState = GameParticipant::UNCONNECTED;
		house.waiting[id] = q->at.SeenFrom(line.At());
	}
	if (!house.waiting.empty()) house.since = spring_gettime();
}

void TakeMachines(Machines& machines, std::vector<uint8_t>& unused, std::vector<GameParticipant>& players, const HL::MatchState& m) {
	for (std::size_t i = 0; i < machines.size(); ++i) {
		auto& [used, machine] = machines[i];
		const auto id = static_cast<uint8_t>(i);
		const auto now = m.computers.find(static_cast<int32_t>(i));
		if (used && now == m.computers.end()) {
			players[machine.hostPlayer].aiClientLinks.erase(id);
			unused.push_back(id);
			used = false;
		} else if (!used && now != m.computers.end() && now->second.runBy >= 0) {
			std::erase(unused, id);
			machine.team = now->second.team;
			machine.hostPlayer = now->second.runBy;
			players[machine.hostPlayer].aiClientLinks[id] = {};
			used = true;
		}
	}
}

} // namespace

bool Door::Taking() { return taking.has_value(); }
std::unique_ptr<netcode::UDPListener> Door::Listener() { return std::make_unique<netcode::UDPListener>(taking->socket); }

void Door::Begin(CGameServer& s) {
	netcode::UDPConnection::letters = &Datagram;
	house = {};
	if (taking) return TakeOver(s);
	std::random_device random;
	constexpr int HALF = 32;   // REQ: bits of each of the two draws
	house.key = (static_cast<uint64_t>(random()) << HALF) | random();
}

// the table for the players, as it is now
HL::Raw Door::Table(const CGameServer& s) {
	std::vector<uint8_t> barred(s.players.size(), 0);
	for (std::size_t i = 0; i < std::min(barred.size(), s.chatMutedFlags.size()); ++i)
		barred[i] = (s.chatMutedFlags[i].first ? HL::Barred::CHAT : 0) | (s.chatMutedFlags[i].second ? HL::Barred::DRAW : 0) | (s.aiControlFlags[i] ? HL::Barred::COMPUTER_PLAYERS : 0);
	const uint8_t switched = (s.gamePausable ? 0 : HL::Switched::NO_PAUSE) | (s.noHelperAIs ? HL::Switched::NO_HELPERS : 0) | (s.allowSpecDraw ? 0 : HL::Switched::NO_WATCHERS_DRAW);
	return HL::Pack(TableOf(s.players, s.localClientNumber, switched, barred));
}

// what the first host had set by hand, and the pauses so far
void Door::TakeRules(CGameServer& s, const HL::Table& t, const HL::MatchState& m) {
	for (const HL::Person& p : t.people) {
		if (p.id < 0 || static_cast<std::size_t>(p.id) >= s.chatMutedFlags.size()) continue;
		s.chatMutedFlags[p.id] = {(p.barred & HL::Barred::CHAT) != 0, (p.barred & HL::Barred::DRAW) != 0};
		s.aiControlFlags[p.id] = (p.barred & HL::Barred::COMPUTER_PLAYERS) != 0;
	}
	s.gamePausable = (t.switched & HL::Switched::NO_PAUSE) == 0;
	s.noHelperAIs = (t.switched & HL::Switched::NO_HELPERS) != 0;
	s.allowSpecDraw = (t.switched & HL::Switched::NO_WATCHERS_DRAW) == 0;
	for (const auto& [player, made] : m.pauses) s.playerPauses.made[player] = made;
	s.isPaused = m.paused;
	s.pauseOwner.Set(m.pausedBy, m.paused);
	s.pauseOwner.since = spring_gettime().toSecs<double>() - taking->from->line.PausedFor(taking->from->Now());   // KT1 lint: allow double the server's clock
	if (s.minUserSpeed == s.maxUserSpeed) s.minUserSpeed = s.maxUserSpeed = m.userSpeed;   // the first host had moved both (HostControlsRate)
	s.userSpeedFactor = m.userSpeed;
	s.internalSpeed = m.innerSpeed;
	s.cheating = gs->cheatEnabled;
}

void Door::TakeOver(CGameServer& s) {
	const HL::HostLine& line = taking->from->line;
	const HL::Journal& list = line.List();
	HL::MatchState m = Replay(s.players, s.teams, s.skirmishAIs, list);
	std::vector<int> died;       // told once more: what the first host was told of them is lost
	for (int team = 0; !line.Fresh() && team < static_cast<int>(s.teams.size()); ++team)
		if (teamHandler.IsValidTeam(team) && teamHandler.Team(team)->isDead && m.Died(team)) died.push_back(team);
	const int me = line.Me(), left = line.Left();
	const bool begun = list.End().Begun();
	house.key = line.Known()->key;
	house.round = line.Known()->round;
	house.ends = line.Known()->ends;
	TakePlayers(s.players, m, line, s.myGameSetup->startPosType != CGameSetup::StartPos_ChooseInGame);
	TakeMachines(s.skirmishAIs, s.freeSkirmishAIs, s.players, m);
	for (std::size_t i = 0; i < s.teams.size(); ++i) {
		s.teams[i].SetLeader(m.teams[i].leader);
		s.teams[i].SetActive(m.teams[i].active);
	}

	s.serverFrameNum = m.at.step;
	s.gameHasStarted = begun;
	s.generatedGameID = true;
	s.canReconnect = true;       // the list is kept: whoever comes late gets it
	TakeRules(s, *line.Known(), m);
	s.refClientVersion = {s.players[me].name, taking->from->version};
	std::set<int> absent;
	list.After({}, [&](HL::Bytes b) {
		s.packetCache.push_back(PacketOf(b));
		if (b[0] == NETMSG_GAMEID && b.size() > sizeof(s.gameID)) std::memcpy(s.gameID.charArray, b.data() + 1, sizeof(s.gameID));
		// the players' map data is compared here too; who left before the match has no say
		if (b[0] == NETMSG_PLAYERLEFT && b.size() > 1) absent.insert(b[1]);
		if (b[0] == NETMSG_PLAYERNAME && b.size() > 2) absent.erase(b[2]);   // KT1 lint: allow number-label behind the type and the size
		if (b[0] == NETMSG_STARTPLAYING && std::all_of(b.begin() + 1, b.end(), [](uint8_t v) { return v == 0; }))
			for (const int player : absent) s.kt1PathSums.erase(player);
		uint32_t sum = 0;
		if (b[0] == NETMSG_PATH_CHECKSUM && b.size() > 1 + sizeof(sum) && b[1] < s.players.size()) {
			std::memcpy(&sum, &b[2], sizeof(sum));   // KT1 lint: allow number-label behind the type and the player
			s.kt1PathSums[b[1]] = sum;
		}
	});

	const auto own = std::make_shared<netcode::CLocalConnection>();
	s.localClientNumber = me;
	s.players[me].Connected(own, true);
	if (m.players[me].here) s.players[me].myState = GameParticipant::INGAME;
	s.players[me].lastFrameResponse = std::max(taking->step, 0);
	if (line.Fresh()) for (const auto& packet : s.packetCache) own->SendData(packet);

	const uint8_t reason = line.Why() == HL::Gone::LEFT ? WENT : line.Why() == HL::Gone::VOTED ? THROWN_OUT : LOST;
	if (!m.players[left].gone) s.Broadcast(CBaseNetProtocol::Get().SendPlayerLeft(static_cast<uint8_t>(left), reason));   // it may have said so itself
	for (const int team : died) s.Broadcast(CBaseNetProtocol::Get().SendTeamDied(static_cast<uint8_t>(me), static_cast<uint8_t>(team)));
	s.ResumeIfPauser(left);
	s.Message(spring::format("%s has left: %s is the host now", s.players[left].name.c_str(), s.players[me].name.c_str()));
	// as CGameServer::StartGame: armies count as left only once the match runs, so who left before that leaves again then
	if (begun && m.at.step < 1) {
		for (const GameParticipant& p : s.players)
			if (!p.isFromDemo && !p.spectator && p.myState == GameParticipant::DISCONNECTED) s.kt1LeftBeforeStart.push_back(p.id);
	}
	if (begun && s.PreSimFrame()) {   // the first host left between "start playing" and the first step
		s.lastNewFrameTick = spring_gettime() - spring_msecs(1);
		s.CreateNewFrame(true, false);
	}
}

void Door::Update(CGameServer& s) {
	if (s.udpListener == nullptr || s.demoReader != nullptr || !s.HasLocalClient()) return;
	Mail mail;
	{
		const std::lock_guard<spring::mutex> guard(mailbox.lock);
		mail.swap(mailbox.out);
	}
	if (!mail.empty()) SendLetters(*s.udpListener->GetSocket(), mail);

	const spring_time now = spring_gettime();
	if (house.since && (now - *house.since).toSecsf() >= HL::JOIN_S) {
		for (const auto& [id, _] : house.waiting) {
			s.players[id].myState = GameParticipant::DISCONNECTED;
			s.Broadcast(CBaseNetProtocol::Get().SendPlayerLeft(static_cast<uint8_t>(id), LOST));
			s.ResumeIfPauser(id);
		}
		house.waiting.clear();
		house.since.reset();
	}
	if ((now - house.looked).toSecsf() < TABLE_S) return;
	house.looked = now;
	const Raw table = Table(s);
	const bool news = table != house.table;
	house.table = table;
	Packet packet;
	for (GameParticipant& p : s.players) {
		if (p.myState == GameParticipant::INGAME) house.loaded.insert(p.id);
		else if (p.myState == GameParticipant::CONNECTED) house.loaded.erase(p.id);   // back, and loading again
		if (!Here(p) || p.isLocal || (!news && house.told[p.id].lock() == p.clientLink)) continue;
		if (packet == nullptr) packet = TablePacket(table);
		p.SendData(packet);
		house.told[p.id] = p.clientLink;
	}
}

bool Door::Join(CGameServer& s, const netcode::RawPacket& first) {
	const auto ours = HL::FromTheLine(Of(first));
	if (!ours || ours->first != HL::Line::JOIN) return false;
	const auto join = HL::JoinOf(ours->second);
	const auto link = s.udpListener->AcceptConnection();
	link->Unmute();
	HL::Rounds rounds(house.round);
	for (const auto& [round, at] : house.ends) rounds.Ended(round, at);
	std::vector<Packet> rest;
	const bool fits = join && join->key == house.key && join->version == s.refClientVersion.second && s.HasLocalClient()
		&& join->id >= 0 && join->id < static_cast<int>(s.players.size()) && !s.players[join->id].isLocal
		&& HL::MayTake(SeatOf(s.players[join->id]), AddressOf(link->GetEndpoint()))
		&& rounds.MayJoin(join->round, join->at)
		&& HL::Missing(s.packetCache, [](const Packet& p) { return Of(*p); }, join->at, [&](const Packet& p) { rest.push_back(p); });
	if (!fits) {
		LOG("[HOSTLEAVES] f=%d refuses p=%d", s.serverFrameNum, join ? join->id : -1);
		link->SendData(PacketOf(HL::OnTheLine(HL::Line::REFUSED)));
		link->Flush(true);
		return true;
	}
	GameParticipant& p = s.players[join->id];
	const bool gone = p.myState == GameParticipant::DISCONNECTED, loaded = house.loaded.contains(p.id);
	if (auto* old = dynamic_cast<netcode::UDPConnection*>(p.clientLink.get())) old->Mute();   // its last words would reach the new line
	p.Connected(link, false);
	if (loaded) p.myState = GameParticipant::INGAME;
	p.isReconn = s.gameHasStarted;
	p.lastFrameResponse = std::max(join->at.step, 0);
	house.waiting.erase(p.id);
	house.told[p.id] = p.clientLink;
	if (s.gameHasStarted) p.SendData(CBaseNetProtocol::Get().SendCurrentFrameProgress(s.serverFrameNum));
	for (const Packet& m : rest) p.SendData(m);
	p.SendData(TablePacket(Table(s)));
	s.PrivateMessage(p.id, spring::format("%s is the host now", s.players[s.localClientNumber].name.c_str()));
	if (gone && loaded) s.Broadcast(CBaseNetProtocol::Get().SendPlayerName(static_cast<uint8_t>(p.id), p.name));
	link->Flush(true);
	LOG("[HOSTLEAVES] f=%d joins p=%d from=%d", s.serverFrameNum, p.id, join->at.step);
	return true;
}

bool Door::Fits(int player, const std::string& name, const std::string& password) {
	const auto it = house.secrets.find(player);
	return it == house.secrets.end() || it->second == HL::Secret{} || it->second == SecretOf(house.key, name, password);
}

void Door::Leaving(CGameServer& s) {
	if (s.udpListener == nullptr || s.demoReader != nullptr || s.reloadingServer) return;
	const Packet packet = PacketOf(HL::OnTheLine(HL::Line::LEAVING));
	for (GameParticipant& p : s.players) {
		if (!Here(p) || p.isLocal) continue;
		p.SendData(packet);
		p.clientLink->Flush(true);   // at once: they halt until they know who is next
	}
}

} // namespace KT1::HostLeaves
