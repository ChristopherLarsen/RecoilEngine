/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: one connection of the lobby (code/LuaUI/frontend/lobby/backend_direct.lua, its line-oriented connection).
// The sockets are the caller's. No engine include.

#ifndef KT1_CORE_FRONT_LOBBY_LINK_H
#define KT1_CORE_FRONT_LOBBY_LINK_H

#include "Wire.h"

#include <memory>

namespace KT1::Core::Front {

class LobbySocket {
public:
	virtual ~LobbySocket() = default;                 // closes
	virtual bool Connected() = 0;
	virtual bool Failed(std::string&) { return false; }   // true: it will never connect, and why
	virtual int Send(std::string_view bytes) = 0;     // how many went; -1: closed
	virtual int Receive(char* to, int most) = 0;      // how many came; 0: none now, -1: closed
};
class LobbyListener {
public:
	virtual ~LobbyListener() = default;
	virtual std::unique_ptr<LobbySocket> Accept() = 0;   // none: nobody new
};

struct LobbyNet {
	std::unique_ptr<LobbySocket> socket;
	std::string in, out;
	bool closed = false;
	void Put(const Value& m) { out += Wire::Encode(m) + "\n"; }
	void Flush() {
		if (closed || out.empty() || socket == nullptr) return;
		const int n = socket->Send(out);
		if (n < 0) closed = true;
		else out.erase(0, n);
	}
	std::vector<Value> Read() {
		constexpr int READS = 8, BLOCK = 4096;        // DESIGN: at most this much a frame
		constexpr size_t BUFFER = 70000;              // DESIGN: no line is longer
		std::vector<Value> got;
		if (closed || socket == nullptr) return got;
		char block[BLOCK];
		for (int i = 0; i < READS; ++i) {
			const int n = socket->Receive(block, BLOCK);
			if (n > 0) in.append(block, n);
			else if (n < 0) closed = true;
			if (n <= 0) break;
		}
		for (size_t end = in.find('\n'); end != std::string::npos; end = in.find('\n')) {
			if (auto m = Wire::Decode(std::string_view(in).substr(0, end)); m && m->IsTable()) got.push_back(std::move(*m));
			in.erase(0, end + 1);
		}
		if (in.size() > BUFFER) closed = true;
		return got;
	}
};

} // namespace KT1::Core::Front

#endif
