/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: the match goes on when its host leaves, quits or crashes (rr-host-leaves). One of the players who are left becomes the
// host: it starts a server on its own socket, from the list of messages it has played, and the others join it there. What to do and
// when is decided by the engine-free part (Core/HostLeaves/HostLine.h); here its bytes are carried and its decisions carried out.
// Design, and where it differs from the original on purpose: game-build docs/net/HOST-LEAVES.md.
//
// Threads: the client's functions run under CNetProtocol's lock (the main thread, and the one that keeps the line up while the match
// loads). The Door's run in the server's thread under the server's lock, and in the main one while the server is made. What passes
// between the two goes through a small mailbox with a lock of its own.

#ifndef KT1_HOST_HOSTLEAVES_H
#define KT1_HOST_HOSTLEAVES_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class CGameServer;
class CNetProtocol;
class ClientSetup;
namespace netcode {
	class CConnection;
	class RawPacket;
	class UDPListener;
}

namespace KT1::Core::HostLeaves {
	class MatchState;
	struct Table;
}

namespace KT1::HostLeaves {

using Packet = std::shared_ptr<const netcode::RawPacket>;

#ifndef DEDICATED

// A player's side. Called by Net/Protocol/NetProtocol.cpp, all but the last three.
struct Client {
	static void Start(CNetProtocol& net, const std::shared_ptr<ClientSetup>& setup, const std::string& version, const std::string& platform);
	static void Ruled(int matchS);                       // the match's setup is known, before its loading: the time it gives a silent line, 0 for none
	static void Stop();                                  // the client of a local server, or the end
	static Packet Next(netcode::CConnection& line);      // the next message for the game
	static bool Halted();                                // the match stands still: nothing may be read ahead either
	static bool Sent(const netcode::RawPacket& message); // false: it does not go on the line now
	static void Served(CNetProtocol& net);               // the game has served its line. Not told while the game hangs and a thread keeps the line
	static bool LineLost();                              // the main loop asks this: is the match over for this player?
	static void Decided();                               // the match has been decided: a host that leaves now changes nothing
	static float Silence(int player);                    // seconds without a word from the host, 0 for anyone else; for the connection window

private:
	static void Update(CNetProtocol& net, bool main);    // with the line's lock. main: from the main loop, with the match loaded
	static void Reconnect(CNetProtocol& net, const Packet& first);
	static void Lead(CNetProtocol& net);
};

// The server's side. Called by Net/GameServer.cpp.
struct Door {
	static bool Taking();                                // this server takes a running match over
	static std::unique_ptr<netcode::UDPListener> Listener();
	static void Begin(CGameServer& s);                   // everything is set up, the thread has not started
	static void Update(CGameServer& s);
	static bool Join(CGameServer& s, const netcode::RawPacket& first);   // true: a player of the match that comes over, dealt with
	static bool Fits(int player, const std::string& name, const std::string& password);
	static void Leaving(CGameServer& s);

private:
	static void TakeOver(CGameServer& s);
	static void TakeRules(CGameServer& s, const Core::HostLeaves::Table& t, const Core::HostLeaves::MatchState& m);
	static std::vector<uint8_t> Table(const CGameServer& s);
};

#else   // the dedicated server links no KT1 source; its players have no list to go on from, and lose the match with it as before

struct Door {
	static bool Taking() { return false; }
	static std::unique_ptr<netcode::UDPListener> Listener() { return nullptr; }
	static void Begin(CGameServer&) {}
	static void Update(CGameServer&) {}
	static bool Join(CGameServer&, const netcode::RawPacket&) { return false; }
	static bool Fits(int, const std::string&, const std::string&) { return true; }
	static void Leaving(CGameServer&) {}
};

#endif

} // namespace KT1::HostLeaves

#endif
