/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: the pings and markers the rule Relations tells the interface of (mch_pings.lua's SendToUnsynced): written in the step,
// taken by the panel HudPings at its next update. Display only: nothing of the sim reads it.

#ifndef KT1_HOST_PINGINBOX_H
#define KT1_HOST_PINGINBOX_H

#include <cstdint>
#include <string>
#include <vector>

namespace KT1::PingInbox {

struct Note {
	enum class What : uint8_t { Ping, Marker, Refused };
	What what = What::Ping;
	int32_t recipient = -1;          // 15-102 a queued gift alerts its receiver only
	int32_t team = 0, id = 0;        // id: a marker's
	float x = 0, z = 0;
	std::string kind, text;          // kind: a ping's kind or a marker's change; text: a marker's name, a refusal's reason
};

void Put(Note note);
std::vector<Note> Take();
void Clear();                        // a new match

} // namespace KT1::PingInbox

#endif
