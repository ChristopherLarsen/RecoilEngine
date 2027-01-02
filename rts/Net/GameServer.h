/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef _GAME_SERVER_H
#define _GAME_SERVER_H

// #include <asio/ip/udp.hpp>

#include <atomic>
#include <memory>
#include <string>
#include <array>
#include <deque>
#include <map>
#include <set>
#include <vector>

#include "Game/GameData.h"
// KT1 lint: allow stock-includes-kt1 the server holds the eject votes
#include "Game/KT1/Core/HudSession/Eject.h"
#include "Game/KT1/Core/MatchGuard/PathSums.h"
#include "Game/KT1/Core/MatchGuard/PauseOwner.h"
#include "Game/KT1/Core/MatchGuard/Guard.h"
#include "Game/KT1/Core/MatchGuard/SyncDiagnostics.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/TeamBase.h"
#include "System/float3.h"
#include "System/GlobalRNG.h"
#include "System/Misc/SpringTime.h"
#include "System/Threading/SpringThreading.h"

/**
 * "player" number for GameServer-generated messages
 */
#define SERVER_PLAYER 255

namespace netcode
{
	class RawPacket;
	class CConnection;
	class UDPListener;
}
namespace KT1::Core::MatchGuard { struct Seat; }
class CDemoReader;
class Action;
class CDemoRecorder;
class AutohostInterface;
class ClientSetup;
class CGameSetup;
class ChatMessage;
class GameParticipant;
class GameSkirmishAI;
namespace KT1::HostLeaves { struct Door; }

class GameTeam : public TeamBase
{
public:
	GameTeam() : active(false) {}
	GameTeam& operator=(const TeamBase& base) { TeamBase::operator=(base); return *this; }

	void SetActive(bool b) { active = b; }
	bool IsActive() const { return active; }

private:
	bool active;
};

/**
 * @brief Server class for game handling
 * This class represents a gameserver. It is responsible for receiving,
 * checking and forwarding gamedata to the clients. It keeps track of the sync,
 * cpu and other stats and informs all clients about events.
 */
class CGameServer
{
	friend class CCregLoadSaveHandler; // For initializing server state after load
	friend struct KT1::HostLeaves::Door; // KT1 hook: HostLeaves (a server that takes a running match over)
public:
	CGameServer(
		const std::shared_ptr<const ClientSetup> newClientSetup,
		const std::shared_ptr<const    GameData> newGameData,
		const std::shared_ptr<const  CGameSetup> newGameSetup
	);

	CGameServer(const CGameServer&) = delete; // no-copy
	~CGameServer();

	static void Reload(const std::shared_ptr<const CGameSetup> newGameSetup);

	void AddLocalClient(const std::string& myName, const std::string& myVersion, const std::string& myPlatform);
	void AddAutohostInterface(const std::string& autohostIP, const int autohostPort);

	void Initialize();
	/**
	 * @brief Set frame after loading
	 * WARNING! No checks are done, so be careful
	 */
	void PostLoad(int serverFrameNum);

	void CreateNewFrame(bool fromServerThread, bool fixedFrameTime);

	void SetGamePausable(const bool arg);
	void SetReloading(const bool arg) { reloadingServer = arg; }
	void KT1GiveUp() { quitServer = true; } // KT1 hook: HostLeaves: the host's game is dead (a crash dialog): its thread tells the others and ends

	bool PreSimFrame() const { return (serverFrameNum == -1); }
	bool HasStarted() const { return gameHasStarted; }
	bool HasGameID() const { return generatedGameID; }
	// Solo 3D pacing probe. The server never dereferences client or renderer state.
	void PublishLocalCompletion(int frame) { localCompletion.store(frame, std::memory_order_relaxed); }
	bool HasLocalClient() const { return (localClientNumber != -1u); }
	/// Is the server still running?
	bool HasFinished() const;

	void UpdateSpeedControl(int speedCtrl);
	static std::string SpeedControlToString(int speedCtrl);

	static bool IsServerCommand(const std::string& cmd) {
		const auto pred = [](const std::string& a, const std::string& b) { return (a < b); };
		const auto iter = std::lower_bound(commandBlacklist.begin(), commandBlacklist.end(), cmd, pred);
		return (iter != commandBlacklist.end() && *iter == cmd);
	}

	std::string GetPlayerNames(const std::vector<int>& indices) const;

	const std::shared_ptr<const ClientSetup> GetClientSetup() const { return myClientSetup; }
	const std::shared_ptr<const    GameData> GetGameData() const { return myGameData; }
	const std::shared_ptr<const  CGameSetup> GetGameSetup() const { return myGameSetup; }

	const std::unique_ptr<CDemoReader>& GetDemoReader() const { return demoReader; }
	const std::unique_ptr<CDemoRecorder>& GetDemoRecorder() const { return demoRecorder; }

private:
	/**
	 * @brief relay chat messages to players / autohost
	 */
	void GotChatMessage(const ChatMessage& msg);

	/// Execute textual messages received from clients
	void PushAction(const Action& action, bool fromAutoHost);

	void StripGameSetupText(GameData* gameData);

	/**
	 * @brief kick the specified player from the battle
	 */
	void KickPlayer(int playerNum);
	// KT1 recheck 01-019: a player who leaves while holding the pause resumes the game
	void ResumeIfPauser(int playerNum);
	/**
	 * @brief force the specified player to spectate
	 */
	void SpecPlayer(int playerNum);
	/**
	 * @brief drops chat or draw messages for given playerNum
	 */
	void MutePlayer(int playerNum, bool muteChat, bool muteDraw);
	void ResignPlayer(int playerNum);

	bool CheckPlayerPassword(const int playerNum, const std::string& pw) const;

	unsigned BindConnection(
		std::shared_ptr<netcode::CConnection> clientLink,
		std::string clientName,
		const std::string& clientPassword,
		const std::string& clientVersion,
		const std::string& clientPlatform,
		bool isLocal,
		bool reconnect = false,
		int netloss = 0
	);

	void CheckForGameStart(bool forced = false);
	void StartGame(bool forced);
	void UpdateLoop();
	void Update();
	void ProcessPacket(const unsigned playerNum, std::shared_ptr<const netcode::RawPacket> packet, KT1::Core::MatchGuard::RatePoll& rates);
	void CheckSync();
	void HandleConnectionAttempts();
	bool ValidateAICommandTeam(uint8_t aiID, int cmdID, const netcode::RawPacket& packet, const GameParticipant& player);
	void ServerReadNet();

	void LagProtection();
	void PaceFromFrameLag();
	bool PaceCountsPlayer(const GameParticipant& p) const;

	/** @brief Generate a unique game identifier and send it to all clients. */
	void GenerateAndSendGameID();

	void WriteDemoData();
	/// read data from demo and send it to clients
	bool SendDemoData(int targetFrameNum);

	void Broadcast(std::shared_ptr<const netcode::RawPacket> packet);

	/**
	 * @brief skip frames
	 *
	 * If you are watching a demo, this will push out all data until
	 * targetFrame to all clients
	 */
	void SkipTo(int targetFrameNum);

	void Message(const std::string& message, bool broadcast = true, bool internal = false);
	void PrivateMessage(int playerNum, const std::string& message);

	float GetDemoTime() const;

private:
	///////////////// internal stuff //////////////////
	void InternalSpeedChange(float newSpeed);
	void UserSpeedChange(float newSpeed, int player);

	void AddAdditionalUser( const std::string& name, const std::string& passwd, bool fromDemo = false, bool spectator = true, int team = 0, int playerNum = -1);

	uint8_t ReserveSkirmishAIId();

private:
	/////////////////// game settings ///////////////////
	std::shared_ptr<const ClientSetup> myClientSetup;
	std::shared_ptr<const    GameData> myGameData;
	std::shared_ptr<const  CGameSetup> myGameSetup;

	// nullptr if myGameData does not fit into one packet
	std::shared_ptr<const netcode::RawPacket> myGameDataPacket;


	std::vector< std::pair<bool, GameSkirmishAI> > skirmishAIs;
	std::vector<uint8_t> freeSkirmishAIs;

	std::vector<GameParticipant> players;
	std::vector<GameTeam> teams;
	std::vector<unsigned char> winningAllyTeams;

	std::array<           spring_time           , MAX_PLAYERS> netPingTimings; // throttles NETMSG_PING
	std::array< std::pair<spring_time, uint32_t>, MAX_PLAYERS> mapDrawTimings; // throttles NETMSG_MAPDRAW
	std::array< std::pair<       bool,     bool>, MAX_PLAYERS> chatMutedFlags; // blocks NETMSG_{CHAT,DRAW}
	std::array<                            bool , MAX_PLAYERS> aiControlFlags; // blocks NETMSG_AI_CREATED (aicontrol)

	// std::map<asio::ip::udp::endpoint, int> rejectedConnections;
	std::map<std::string, int> rejectedConnections;

	std::pair<std::string, std::string> refClientVersion;

	std::deque< std::shared_ptr<const netcode::RawPacket> > packetCache;

	/////////////////// sync stuff ///////////////////
#ifdef SYNCCHECK
	std::set<int> outstandingSyncFrames;
	KT1::Core::MatchGuard::SyncDiagnostics syncDiagnostics;
#endif

	/////////////////// game status variables ///////////////////
	spring_time serverStartTime = spring_gettime();
	spring_time readyTime = spring_notime;

	spring_time lastNewFrameTick = spring_notime;
	spring_time lastPlayerInfo = spring_notime;
	spring_time lastUpdate = spring_notime;
	spring_time lastBandwidthUpdate = spring_notime;

	float modGameTime = 0.0f;
	int kt1ResumeStep = -1; // KT1: the step a replay goes on from (Core/Front/ReplayClock.h); -1: from the beginning
	float gameTime = 0.0f;
	float startTime = 0.0f;
	float frameTimeLeft = 0.0f;

	float userSpeedFactor = 1.0f;
	float internalSpeed = 1.0f;

	float medianCpu = 0.0f;
	int medianPing = 0;
	int curSpeedCtrl = 0;
	float paceLagLowS = 0.25f;
	float paceHeadroom = 0.95f;
	spring_time paceLastTick = spring_notime;
	int loopSleepTime = 0;


	int serverFrameNum = -1;

	int syncErrorFrame = 0;
	int syncWarningFrame = 0;
	bool desyncHasOccurred = false;

	int linkMinPacketSize = 1;

	unsigned localClientNumber = -1u;


	/// The maximum speed users are allowed to set
	float maxUserSpeed = 1.0f;
	/// The minimum speed users are allowed to set (actual speed can be lower due to high cpu usage)
	float minUserSpeed = 1.0f;

	bool isPaused = false;
	/// KT1 recheck 01-019: the player whose pause holds
	KT1::Core::MatchGuard::PauseOwner pauseOwner;
	KT1::Core::MatchGuard::Pauses playerPauses;
	/// whether the game is pausable for others than the host
	bool gamePausable = true;

	bool cheating = false;
	bool noHelperAIs = false;
	bool canReconnect = false;
	bool allowSpecDraw = true;
	bool allowSpecJoin = false;
	int peerTimeoutSeconds = 0;
	bool whiteListAdditionalPlayers = false;

	bool logInfoMessages = false;
	bool logDebugMessages = false;


	/// If the server receives a command, it will forward it to clients if it is not in this set
	static std::array<std::string, 27> commandBlacklist;

	void KT1EjectVote(int voter, const std::string& arg);
	int KT1StalledPlayer() const;
	int KT1ReportedPing(const GameParticipant& p, float now);
	int KT1PingBefore(const GameParticipant& p, int shown) const;
	KT1::Core::MatchGuard::Seat KT1SeatOf(const GameParticipant& p) const;
	bool KT1Awaited(const GameParticipant& p) const;
	std::vector<int> KT1Voters(int target, float now) const;
	float KT1VoteDelay() const;
	void KT1VotedOut(int playerNum);
	void KT1WatchSilence();
	void KT1DropSilent(int playerNum, const char* why, int reason);
	KT1::Core::HudSession::EjectVotes kt1Eject;
	spring_time kt1SilenceTick = spring_notime;
	int kt1HeldBy = -1; // the player the match stands still for
	std::vector<int> kt1LeftBeforeStart; // dropped before the match; told again once it runs
	std::vector<KT1::Core::MatchGuard::PathSum> KT1PathSums(bool here) const;
	bool KT1PathsDiffer();
	std::map<int, std::uint32_t> kt1PathSums; // by player: the checksum of its map data
	KT1::Core::MatchGuard::PathSplit kt1PathSplit; // what the players were told last

	std::unique_ptr<netcode::UDPListener> udpListener;
	std::unique_ptr<CDemoReader> demoReader;
	std::unique_ptr<CDemoRecorder> demoRecorder;
	std::unique_ptr<AutohostInterface> hostif;

	CGlobalUnsyncedRNG rng;
	spring::thread thread;

	mutable spring::recursive_mutex gameServerMutex;

	std::atomic<int> localCompletion{-1};
	std::atomic<bool> gameHasStarted{false};
	std::atomic<bool> generatedGameID{false};
	std::atomic<bool> reloadingServer{false};
	std::atomic<bool> quitServer{false};

	union {
		unsigned char charArray[16];
		unsigned int intArray[4];
	} gameID;
};

extern CGameServer* gameServer;

#endif // _GAME_SERVER_H
