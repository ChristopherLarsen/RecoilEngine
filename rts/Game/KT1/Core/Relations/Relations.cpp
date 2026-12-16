/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: Relations.h, as mch_alliance.lua, mch_pings.lua and mch_defeat.lua have it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Relations/Relations.h"

#include <algorithm>

namespace KT1::Core::Relations {

namespace {
bool Has(const std::map<int32_t, std::set<int32_t>>& m, int32_t a, int32_t b) {
	const auto it = m.find(a);
	return it != m.end() && it->second.count(b) > 0;
}
bool Control(char c) { return static_cast<unsigned char>(c) < ' ' || c == '\x7f'; }
}

bool State::Offered(int32_t a, int32_t b) const { return Has(offers, a, b); }
bool State::Refuses(int32_t a, int32_t b) const { return Has(never, a, b); }
bool State::Neutral(int32_t a, int32_t b) const { return Has(neutral, a, b); }

void State::SetNeutral(int32_t a, int32_t b, bool on) {
	if (a == b) return;
	if (on) {
		neutral[a].insert(b);
		neutral[b].insert(a);
		return;
	}
	for (const auto& [x, y] : {std::pair{a, b}, std::pair{b, a}}) {
		const auto it = neutral.find(x);
		if (it == neutral.end()) continue;
		it->second.erase(y);
		if (it->second.empty()) neutral.erase(it);
	}
}

bool CivilianKey(const std::string& value) { return value == "1" || value == "true" || value == "yes"; }   // DESIGN
bool CivilianNeutral(const std::string& option) { return option == "neutral"; }   // PARITY:15-025 the original's choices: hostile (default) or neutral

const char* State::MayOrder(int32_t issuer, int32_t owner) const {
	if (control == "common") return nullptr;
	if (control == "focus") {
		const auto it = focus.find(issuer);
		return it != focus.end() && it->second == owner ? nullptr : "not focusing that army";
	}
	if (control == "union_on_disconnect") return disconnected.count(owner) > 0 ? nullptr : "the army is connected";
	return "army control is separate";
}

bool State::HandedOver(int32_t owner) const { return control == "union_on_disconnect" && disconnected.count(owner) > 0; }   // PARITY: the original adds the allies' command sources to a disconnected army

bool State::Ping(int32_t team, int32_t frame) {
	const auto it = lastPing.find(team);
	if (it != lastPing.end() && frame - it->second < values.pingRate) return false;
	lastPing[team] = frame;
	return true;
}

bool State::LaunchPing(int32_t team, float x, float z, int32_t frame) {
	for (const Launch& l : launches) {
		const float dx = l.x - x, dz = l.z - z;
		if (l.team == team && frame - l.frame < values.launchMerge && dx * dx + dz * dz <= values.mergeElmos * values.mergeElmos) return false;
	}
	std::erase_if(launches, [&](const Launch& l) { return frame - l.frame >= values.launchMerge; });
	launches.push_back({team, frame, x, z});
	return true;
}

int32_t State::AddMarker(int32_t team, float x, float z, const std::string& name) {
	if (static_cast<int32_t>(markers[team].size()) >= values.markerCap) return 0;
	const int32_t id = ++nextMark[team];
	markers[team][id] = {x, z, Clean(name)};
	return id;
}

Marker* State::Mark(int32_t team, int32_t id) {
	const auto t = markers.find(team);
	if (t == markers.end()) return nullptr;
	const auto m = t->second.find(id);
	return m != t->second.end() ? &m->second : nullptr;
}

std::string State::Clean(const std::string& name) const {
	std::string out = name;
	for (char& c : out) if (Control(c) || c == ':') c = ' ';
	return out.substr(0, static_cast<size_t>(std::max(0, values.nameMax)));
}

// MCH-004 R6, ORD-012 R8: the same rules apply to a transport and every passenger.
bool GiftAllowed(const std::string& mode, bool builder, bool commander, bool capturing, int32_t owner, int32_t giver) {
	return owner == giver && !commander && !capturing && (mode == "all" || (mode == "no_builders" && !builder));
}

bool CurrentGift(const Arrived& arrived, int32_t cmd, int32_t receiver, int32_t giver, int32_t owner) {
	return cmd == CMD_GIVE && arrived.to == receiver && giver == owner;
}

// 09-039: the sender commits the chosen share. Only the amount that fits
// reaches the recipient and appears in the gift notification.
ResourceGift Gift(float giverStored, float share, float allyStored, float allyMax) {
	if (!(giverStored > 0 && share > 0 && share <= 1)) return {};
	const float spent = giverStored * share;
	return {spent, std::min(spent, std::max(0.0f, allyMax - allyStored))};
}

void Book(Books& b, size_t r, float stored, float wasted, float given) {
	b.stored[r] = stored;
	b.wasted[r] += wasted;
	b.delivered[r] += given;
}

} // namespace KT1::Core::Relations
