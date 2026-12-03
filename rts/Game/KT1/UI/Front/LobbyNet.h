/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the lobby's connections: plain non-blocking TCP, under the rules the engine has for Lua's sockets
// (TCPAllowConnect, TCPAllowListen).

#ifndef KT1_UI_FRONT_LOBBY_NET_H
#define KT1_UI_FRONT_LOBBY_NET_H

#include "Game/KT1/Core/Front/Lobby.h"

namespace KT1::Front::LobbyNet {

// address "*": every address of this machine. none: error says why
std::unique_ptr<Core::Front::LobbyListener> Listen(const std::string& address, int port, std::string& error);
std::unique_ptr<Core::Front::LobbySocket> Connect(const std::string& host, int port, std::string& error);

} // namespace KT1::Front::LobbyNet

#endif
