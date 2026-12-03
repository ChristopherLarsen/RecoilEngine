/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "LobbyNet.h"

#include "System/Log/ILog.h"
#include "System/Net/Socket.h"
#include "lib/luasocket/src/restrictions.h"

namespace KT1::Front::LobbyNet {
namespace {

namespace F = Core::Front;
using Endpoint = asio::ip::tcp::endpoint;
using Rules = CLuaSocketRestrictions;

bool Allowed(Rules::RestrictType type, const std::string& host, int port) {
	if (luaSocketRestrictions != nullptr && luaSocketRestrictions->isAllowed(type, host.c_str(), port)) return true;
	LOG_L(L_ERROR, "Access to '%s:%d' denied", host.c_str(), port);
	return false;
}
bool Later(const asio::error_code& e) {
	return e == asio::error::would_block || e == asio::error::try_again || e == asio::error::in_progress || e == asio::error::already_started;
}

class Socket final: public F::LobbySocket {
public:
	explicit Socket(asio::ip::tcp::socket s): socket(std::move(s)) { Start(); }
	Socket(const Endpoint& t): socket(netcode::netservice), target(t) {
		asio::error_code e;
		socket.open(t.protocol(), e);
		Start();
	}
	~Socket() override {
		asio::error_code e;
		socket.close(e);
	}
	bool Begin(std::string& error) {
		asio::error_code e;
		Try(e);
		if (!e || Later(e)) return true;
		error = e.message();
		return false;
	}
	bool Connected() override {                  // the engine's own connect call would wait
		asio::error_code e;
		Try(e);
		return !e || e == asio::error::already_connected;
	}
	int Send(std::string_view bytes) override {
		asio::error_code e;
		const auto n = socket.write_some(asio::buffer(bytes.data(), bytes.size()), e);
		return e ? (Later(e) ? 0 : -1) : static_cast<int>(n);
	}
	int Receive(char* to, int most) override {
		asio::error_code e;
		const auto n = socket.read_some(asio::buffer(to, most), e);
		return e ? (Later(e) ? 0 : -1) : static_cast<int>(n);
	}

private:
	void Start() {
		asio::error_code e;
		socket.non_blocking(true, e);
	}
	void Try(asio::error_code& e) { asio::detail::socket_ops::connect(socket.native_handle(), target.data(), target.size(), e); }

	asio::ip::tcp::socket socket;
	Endpoint target;
};

class Listener final: public F::LobbyListener {
public:
	Listener(): acceptor(netcode::netservice) {}
	bool Open(const Endpoint& at, std::string& error) {
		asio::error_code e;
		acceptor.open(at.protocol(), e);
		if (!e) acceptor.set_option(asio::ip::tcp::acceptor::reuse_address(true), e);
		if (!e) acceptor.bind(at, e);
		if (!e) acceptor.listen(asio::socket_base::max_connections, e);
		if (!e) acceptor.non_blocking(true, e);
		if (e) error = e.message();
		return !e;
	}
	std::unique_ptr<F::LobbySocket> Accept() override {
		asio::error_code e;
		asio::ip::tcp::socket s(netcode::netservice);
		acceptor.accept(s, e);
		if (e) return nullptr;
		return std::make_unique<Socket>(std::move(s));
	}

private:
	asio::ip::tcp::acceptor acceptor;
};

bool Resolve(const std::string& host, int port, Endpoint& out, std::string& error) {
	asio::error_code e;
	const auto address = asio::ip::address::from_string(host, e);
	if (!e) {
		out = Endpoint(address, static_cast<unsigned short>(port));
		return true;
	}
	asio::ip::tcp::resolver resolver(netcode::netservice);
	const asio::ip::tcp::resolver::query query(asio::ip::tcp::v4(), host, std::to_string(port));
	const auto it = resolver.resolve(query, e);
	if (e || it == asio::ip::tcp::resolver::iterator()) {
		error = e ? e.message() : "host not found";
		return false;
	}
	out = *it;
	if (luaSocketRestrictions != nullptr) luaSocketRestrictions->addIP(host.c_str(), out.address().to_string().c_str());
	return true;
}
bool Port(int port, std::string& error) {
	if (port >= 0 && port <= 0xFFFF) return true;   // DESIGN: the ports there are
	error = "no such port";
	return false;
}

} // namespace

std::unique_ptr<F::LobbyListener> Listen(const std::string& address, int port, std::string& error) {
	if (!Port(port, error)) return nullptr;
	if (!Allowed(Rules::TCP_LISTEN, address, port)) {
		error = "bind denied";
		return nullptr;
	}
	const auto at = address == "*" ? asio::ip::address(asio::ip::address_v4::any()) : asio::ip::address::from_string(address);
	auto out = std::make_unique<Listener>();
	if (!out->Open(Endpoint(at, static_cast<unsigned short>(port)), error)) return nullptr;
	return out;
}
std::unique_ptr<F::LobbySocket> Connect(const std::string& host, int port, std::string& error) {
	if (!Port(port, error)) return nullptr;
	if (!Allowed(Rules::TCP_CONNECT, host, port)) {
		error = "connect denied";
		return nullptr;
	}
	Endpoint target;
	if (!Resolve(host, port, target, error)) return nullptr;
	auto out = std::make_unique<Socket>(target);
	if (!out->Begin(error)) return nullptr;
	return out;
}

} // namespace KT1::Front::LobbyNet
