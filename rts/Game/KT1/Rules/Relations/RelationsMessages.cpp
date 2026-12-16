/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Relations: pings, markers and the players' messages (mch:, png:, mrk:).
#pragma GCC optimize("fp-contract=off")

#include <cctype>
#include <cmath>
#include <cstdlib>

#include "Game/KT1/Rules/Relations/RelationsRule.h"
#include "Game/KT1/Rules/Relations/RelationsText.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"

namespace KT1 {

namespace RL = Core::Relations;

namespace {

std::vector<std::string> Split(const std::string& s, char by, size_t most) {   // at most so many parts; the last holds the rest
	std::vector<std::string> out;
	size_t from = 0;
	while (out.size() + 1 < most) {
		const size_t at = s.find(by, from);
		if (at == std::string::npos) break;
		out.push_back(s.substr(from, at - from));
		from = at + 1;
	}
	out.push_back(s.substr(from));
	return out;
}
bool Only(const std::string& s, const char* chars) { return !s.empty() && s.find_first_not_of(chars) == std::string::npos; }
bool Whole(const std::string& s, int32_t& out) {
	if (!Only(s, "0123456789-") || s.size() > 9) return false;   // DESIGN: fits an int
	char* end = nullptr;
	out = static_cast<int32_t>(std::strtol(s.c_str(), &end, 10));   // DESIGN: parts of a message
	return *end == '\0';
}
bool Number(const std::string& s, float& out) {
	if (!Only(s, "0123456789.-")) return false;
	char* end = nullptr;
	out = std::strtof(s.c_str(), &end);
	return *end == '\0';
}
std::string Join(const std::string& op, const std::string& name) { return op + ":" + name; }

} // namespace

bool Relations::Ping(int32_t team, const std::string& kind, float x, float z, int32_t frame) {
	if (kind != "alert" && kind != "move" && kind != "attack") return false;
	const float t = static_cast<float>(team);
	if (!state.Ping(team, frame)) {
		Tell({"refused", {t}, "one ping per second"});
		return false;
	}
	Tell({"ping", {t, x, z}, kind});
	return true;
}

bool Relations::LaunchPing(int32_t team, float x, float z, int32_t frame) {
	if (!state.LaunchPing(team, x, z, frame)) return false;
	Tell({"ping", {static_cast<float>(team), x, z}, "launch"});
	return true;
}

void Relations::Marked(const char* op, int32_t team, int32_t id, float x, float z, const std::string& name) {
	Tell({"marker", {static_cast<float>(team), static_cast<float>(id), x, z}, Join(op, name)});
}

int32_t Relations::MarkAdd(int32_t team, float x, float z, const std::string& name) {
	const int32_t id = state.AddMarker(team, x, z, name, gs->GetLuaSimFrame());
	if (id < 0) {
		Tell({"refused", {static_cast<float>(team)}, "one ping per second"});
		return 0;
	}
	if (id == 0) Tell({"refused", {static_cast<float>(team)}, "at most " + std::to_string(state.values.markerCap) + " markers"});
	else Marked("add", team, id, x, z, state.Mark(team, id)->name);
	return id;
}

bool Relations::MarkMove(int32_t team, int32_t id, float x, float z) {
	RL::Marker* m = state.Mark(team, id);
	if (m == nullptr) return false;
	m->x = x;
	m->z = z;
	Marked("move", team, id, x, z, m->name);
	return true;
}

bool Relations::MarkRename(int32_t team, int32_t id, const std::string& name) {
	RL::Marker* m = state.Mark(team, id);
	if (m == nullptr) return false;
	m->name = state.Clean(name);
	Marked("rename", team, id, m->x, m->z, m->name);
	return true;
}

bool Relations::MarkDelete(int32_t team, int32_t id) {
	if (state.Mark(team, id) == nullptr) return false;
	state.markers[team].erase(id);
	Marked("del", team, id, 0, 0, "");
	return true;
}

bool Relations::MarkRenew(int32_t team, int32_t id) {
	const RL::Marker* m = state.Mark(team, id);
	if (m == nullptr) return false;
	Marked("renew", team, id, m->x, m->z, m->name);
	return true;
}

void Relations::OwnerDefeated(int32_t team) {
	const auto it = state.markers.find(team);
	if (it == state.markers.end()) return;
	std::vector<int32_t> ids;
	for (const auto& [id, m] : it->second) ids.push_back(id);
	for (const int32_t id : ids) MarkDelete(team, id);
}

void Relations::Watch() {
	std::string now;
	for (int a = 0; a < teamHandler.ActiveTeams(); ++a)
		for (int b = 0; b < teamHandler.ActiveTeams(); ++b) now += teamHandler.AlliedTeams(a, b) ? '1' : '0';
	if (!state.signature.empty() && now != state.signature) {
		for (const auto& [team, marks] : state.markers)
			for (const auto& [id, m] : marks) MarkRenew(team, id);
	}
	state.signature = now;
}

// ------------------------------------------------------------------ messages
void Relations::GiveMessage(int32_t team, const std::string& verb, const std::string& rest, const std::string& giftMode) {
	const std::vector<std::string> p = Split(rest, ':', 3);   // DESIGN: army, resource or units, share
	int32_t to = 0;
	if (p.size() < 2 || !Whole(p[0], to) || to < 0 || !teamHandler.IsValidTeam(to)) return;   // DESIGN: parts of a message
	if (verb == "giveres") {
		if (p[1] != "metal" && p[1] != "energy") return;
		float share = -1;                                   // DESIGN: the default share
		if (p.size() > 2 && !p[2].empty() && (!Number(p[2], share) || share < 0 || share > 1)) return;
		const float n = GiveResource(team, to, p[1] == "metal" ? 0 : 1, share);
		if (n > 0) LOG("[MCH] %s sent %d %s to %s #gift:%d", ArmyName(team).c_str(), static_cast<int>(std::floor(n)), p[1] == "metal" ? "Material" : "Power", ArmyName(to).c_str(), team);
		return;
	}
	if (p.size() > 2 || !Only(p[1], "0123456789,")) return;   // DESIGN: parts of a message
	std::vector<int32_t> units, done, refused;
	for (const std::string& s : Split(p[1], ',', p[1].size() + 1)) {
		int32_t u = 0;
		if (Whole(s, u)) units.push_back(u);
	}
	if (verb == "givequeued") {
		QueueGive(team, to, units);
		return;
	}
	GiveUnits(team, to, units, giftMode, done, refused);
	const std::string no = refused.empty() ? "" : " (" + std::to_string(refused.size()) + " refused)";
	std::string at;                                        // port 18-182: where the first gifted unit is, for the chat's camera link
	if (const CUnit* u = done.empty() ? nullptr : unitHandler.GetUnit(done.front()))
		at = ":" + std::to_string(static_cast<int>(u->pos.x)) + ":" + std::to_string(static_cast<int>(u->pos.z));
	LOG("[MCH] %s gave %d unit(s) to %s%s #gift:%d%s", ArmyName(team).c_str(), static_cast<int>(done.size()), ArmyName(to).c_str(), no.c_str(), team, at.c_str());
}

bool Relations::AllianceMessage(int32_t team, const std::string& verb, const std::string& rest, const std::string& giftMode) {
	if (verb == "overflow") {
		SetOverflow(team, rest == "1");
		return true;
	}
	if (verb == "giveres" || verb == "giveunits" || verb == "givequeued") {
		GiveMessage(team, verb, rest, giftMode);
		return true;
	}
	int32_t to = 0;
	const bool known = Whole(rest, to);
	bool done = false;
	if (verb == "focus") {
		Focus(team, known ? to : -1);                       // DESIGN: -1 no army
		return true;
	}
	if (verb != "offer" && verb != "accept" && verb != "never" && verb != "reject" && verb != "break") return false;   // game_end's messages pass on
	if (!known || to < 0 || !teamHandler.IsValidTeam(to)) return true;
	if (verb == "offer") Offer(team, to, done);
	else if (verb == "accept") Accept(team, to, done);
	else if (verb == "never") Never(team, to);
	else if (verb == "reject") Reject(team, to);
	else Break(team, to, done);
	return true;
}

void Relations::MarkerMessage(int32_t team, const std::string& op, const std::string& rest) {
	const std::vector<std::string> p = Split(rest, ':', 3);   // DESIGN: at most three fields
	int32_t id = 0;
	float x = 0, z = 0;
	if (op == "add") {
		if (p.size() != 3 || !Number(p[0], x) || !Number(p[1], z)) return;
		MarkAdd(team, x, z, p[2]);
	} else if (op == "move") {
		if (p.size() == 3 && Whole(p[0], id) && Number(p[1], x) && Number(p[2], z)) MarkMove(team, id, x, z);   // DESIGN: id, x, z
	} else if (op == "rename") {
		const std::vector<std::string> q = Split(rest, ':', 2);   // DESIGN: parts of a message
		if (q.size() == 2 && Whole(q[0], id)) MarkRename(team, id, q[1]);   // DESIGN: parts of a message
	} else if (op == "del") {
		if (Whole(rest, id)) MarkDelete(team, id);
	} else if (op == "renew") {
		if (Whole(rest, id)) MarkRenew(team, id);
	}
}

bool Relations::Message(int32_t team, const std::string& msg, const std::string& giftMode) {
	constexpr size_t HEAD = 4;                              // DESIGN: the prefix's length
	const std::string head = msg.substr(0, HEAD), body = msg.size() > HEAD ? msg.substr(HEAD) : "";
	const std::vector<std::string> p = Split(body, ':', 2);   // DESIGN: parts of a message
	const std::string rest = p.size() > 1 ? p[1] : "";
	if (head == "mch:") return AllianceMessage(team, p[0], rest, giftMode);
	if (head == "mrk:") {
		if (p.size() > 1) MarkerMessage(team, p[0], rest);
		return true;
	}
	if (head != "png:") return false;
	const std::vector<std::string> q = Split(rest, ':', 3);   // DESIGN: x, z and nothing more
	float x = 0, z = 0;
	if (q.size() == 2 && Number(q[0], x) && Number(q[1], z)) Ping(team, p[0], x, z, gs->GetLuaSimFrame());   // DESIGN: parts of a message
	return true;
}

} // namespace KT1
