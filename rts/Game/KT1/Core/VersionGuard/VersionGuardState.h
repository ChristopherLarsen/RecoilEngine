/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the version guard's record: the first signature a player sent, and whether the game was ended over another. No engine include.

#ifndef KT1_CORE_VERSIONGUARD_STATE_H
#define KT1_CORE_VERSIONGUARD_STATE_H

#include <cstdint>
#include <string>

namespace KT1::Core::VersionGuard {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: the save's format

enum class Verdict { First, Same, Differs, Ended };

struct State {
	int32_t player = -1;               // whose signature is the reference
	std::string signature;
	bool ended = false;
	template<class A> void Walk(A& a) { a(player, signature, ended); }
	Verdict Take(int32_t from, const std::string& text) {
		if (player < 0) {
			player = from;
			signature = text;
			return Verdict::First;
		}
		if (text == signature) return Verdict::Same;
		if (ended) return Verdict::Ended;
		ended = true;
		return Verdict::Differs;
	}
};

} // namespace KT1::Core::VersionGuard

#endif
