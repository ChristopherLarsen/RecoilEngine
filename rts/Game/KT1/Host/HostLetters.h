/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: the letters of HostLeaves.h: small datagrams straight from player to player, on the socket that the game has open anyway,
// and the mailbox that carries them between the thread that reads the socket, the client's and the server's.
// For HostLeaves.cpp only. Include it first: it brings the system's socket header, which must come before others.

#ifndef KT1_HOST_HOSTLETTERS_H
#define KT1_HOST_HOSTLETTERS_H

#include "System/Net/UDPConnection.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include <asio/buffer.hpp>
#include <asio/error.hpp>

#include "Game/KT1/Core/HostLeaves/HostLine.h"
#include "System/Net/RawPacket.h"
#include "System/Threading/SpringThreading.h"

namespace KT1::HostLeaves {

namespace HL = Core::HostLeaves;
using HL::Address;
using HL::Raw;
using Packet = std::shared_ptr<const netcode::RawPacket>;
using Endpoint = asio::ip::udp::endpoint;
using UdpSocket = asio::ip::udp::socket;
using Mail = std::vector<HL::HostLine::Out>;

constexpr std::size_t MOST_LETTERS = 256;   // DESIGN: more waiting at once are nobody's we know

inline HL::Bytes Of(const netcode::RawPacket& m) { return {m.data, m.length}; }
inline Packet PacketOf(HL::Bytes raw) { return std::make_shared<const netcode::RawPacket>(raw.data(), static_cast<uint32_t>(raw.size())); }

inline Address AddressOf(const Endpoint& e) {
	const auto ip = e.address();
	return {(ip.is_v6() ? ip.to_v6() : asio::ip::make_address_v6(asio::ip::v4_mapped, ip.to_v4())).to_bytes(), e.port()};
}
inline bool IsV6(const UdpSocket& socket) {
	asio::error_code err;
	return socket.local_endpoint(err).address().is_v6();
}
// nothing: an address of the new kind, which an old-style socket cannot reach
inline std::optional<Endpoint> EndpointOf(const Address& a, bool v6) {
	if (v6) return Endpoint(asio::ip::address_v6(a.ip), a.port);
	if (!a.Old()) return {};
	asio::ip::address_v4::bytes_type old;
	std::copy(a.ip.end() - static_cast<std::ptrdiff_t>(old.size()), a.ip.end(), old.begin());
	return Endpoint(asio::ip::address_v4(old), a.port);
}
inline void SendLetters(UdpSocket& socket, const Mail& mail) {
	const bool v6 = IsV6(socket);
	for (const auto& o : mail) {
		const auto to = EndpointOf(o.to, v6);
		asio::error_code err;   // a letter that does not go out is a lost one
		if (to) socket.send_to(asio::buffer(o.bytes), *to, 0, err);
	}
}

// ---- between the thread that reads the socket, the client's and the server's

struct Mailbox {
	spring::mutex lock;
	std::vector<std::pair<Address, Raw>> in;
	Mail out;                          // of a player who hosts: the server's thread has the socket
	bool open = false, closed = false; // closed: the system said that nobody listens at a port this player wrote to
};
inline Mailbox mailbox;

// UDPConnection::letters: every datagram, before the engine looks at it. True: it was a letter
inline bool Datagram(const Endpoint& from, const uint8_t* data, std::size_t length, const asio::error_code& err) {
	if (err == asio::error::connection_reset) {
		const std::lock_guard<spring::mutex> guard(mailbox.lock);
		mailbox.closed = true;
		return false;
	}
	if (err || !HL::IsLetter({data, length})) return false;
	const std::lock_guard<spring::mutex> guard(mailbox.lock);
	if (mailbox.open && mailbox.in.size() < MOST_LETTERS) mailbox.in.emplace_back(AddressOf(from), Raw(data, data + length));
	return true;
}
inline void OpenMailbox(bool open) {
	const std::lock_guard<spring::mutex> guard(mailbox.lock);
	mailbox.in.clear();
	mailbox.out.clear();
	mailbox.open = open;
	mailbox.closed = false;
}

} // namespace KT1::HostLeaves

#endif
