/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 SimHost core: telling a chain of native listeners about an engine call-in, inside the call. No engine include.
//
// Every listener hears it, in the chain's order, each behind the write gate (in check mode it writes nothing). A call-in
// that is hidden (about one of intel's fake units) reaches only the listeners that see fakes. Where the call-in has a
// claim to give (an explosion's effects), a live listener's claim counts; it stops nobody else from hearing.

#ifndef KT1_LISTENERS_H
#define KT1_LISTENERS_H

#include <string>

#include "Ordered.h"
#include "WriteGate.h"

namespace KT1::Core::SimHost {

template<class Fn> struct Listener {
	std::string system;
	bool check = false;       // true: its system's switch is "check"
	bool seesFakes = false;   // hears hidden call-ins too
	unsigned timer = 0;       // the host's profile timer of the system
	Fn fn;
};

template<class Fn> using ListenerChain = Ordered<Listener<Fn>>;

// call(listener) runs one and returns its claim (false where there is none). True: a live listener claimed.
// KT1 hot
template<class Fn, class Call> bool Hear(const ListenerChain<Fn>& chain, WriteGate& gate, bool hidden, Call&& call) {
	bool claimed = false;
	for (const auto& item : chain) {
		if (hidden && !item.value.seesFakes) continue;
		const WriteGate::Scope running(gate, item.value.system.c_str(), item.value.check);
		const bool claim = call(item.value);
		claimed = claimed || (claim && !item.value.check);
	}
	return claimed;
}

} // namespace KT1::Core::SimHost

#endif
