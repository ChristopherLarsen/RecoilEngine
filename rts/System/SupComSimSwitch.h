/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

/* SupCom: a switch that changes the simulation must be the same on every client, so it is a mod option (part of the game setup every
 * client receives), never a per-machine springsetting (landings review 2026-11-24, finding 2: a client with another setting desyncs).
 * Get(name, def): the mod option <name> lowercased ("1"/"0", also "true"/"false") when the game setup has it, else the built-in default.
 * The springsetting of the same name is no longer read. Read lazily, once the game setup exists (the sim's first use).
 * Code that asks often keeps a Switch: "static constinit const SupComSimSwitch::Switch on{"SupComName", true};" reads the option once in
 * every match. A plain "static const bool" keeps the first match's value for the life of the process, and a client that has played
 * before then differs from one that has not (DESYNC-AUDIT-2026-12-23, row 3). */
#ifndef SUPCOM_SIM_SWITCH_H
#define SUPCOM_SIM_SWITCH_H

#include "Game/GameSetup.h"
#include "System/StringUtil.h"
#include "System/SupComMatch.h"

#include <atomic>
#include <string>

namespace SupComSimSwitch {
	inline bool Get(const char* name, bool def)
	{
		const auto& mo = CGameSetup::GetModOptions();
		const auto it = mo.find(StringToLower(std::string(name)));
		if (it == mo.end())
			return def;
		const std::string v = StringToLower(it->second);
		if (v == "1" || v == "true")
			return true;
		if (v == "0" || v == "false")
			return false;
		return def;
	}

	/// Get(name, def), read at the first use in each match and kept for the rest of it; any thread
	class Switch {
	public:
		constexpr Switch(const char* optionName, bool defaultValue): name(optionName), def(defaultValue) {}
		operator bool() const
		{
			const unsigned now = SupComMatch::Number() << 1;   // the match and the value in one word: threads never see half of it
			unsigned s = state.load(std::memory_order_relaxed);
			if ((s & ~1u) != now) [[unlikely]] {
				s = now | (Get(name, def) ? 1u : 0u);
				state.store(s, std::memory_order_relaxed);
			}
			return (s & 1u) != 0;
		}
	private:
		const char* name;
		bool def;
		mutable std::atomic<unsigned> state{SupComMatch::NO_MATCH};
	};
}

#endif
