/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StillHide core (port leaf 12-007): a unit that hides while it stands still. No engine include.
//
// A unit whose def allows it, fully built and with its toggle on, waits wait_s after it last moved or fired; then it
// hides (cloak and own radar stealth, weapons held, vision and radar scaled by radius_scale). Moving, firing, the
// toggle going off or being carried ends the hiding at once and restarts the wait.

#ifndef KT1_CORE_STILL_HIDE_H
#define KT1_CORE_STILL_HIDE_H

#include <cstdint>
#include <map>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::StillHide {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: bump when what State::Save writes changes

struct Config {
	float wait_s = 1.6f;          // PLACEHOLDER near parity: still time before hiding
	float radius_scale = 0.8f;    // PARITY: units.nx2 XSL0101_script.lua:60-83, vision and radar while hidden
	float stealth_mu = 1.0f;      // DESIGN: own radar stealth field (decision 2026-12-11-self-stealth-field)
	template<class S> void Describe(S& s) {
		s.Field("wait_s", wait_s);
		s.Field("radius_scale", radius_scale);
		s.Field("stealth_mu", stealth_mu);
	}
};

// what the sim says about a unit this step
struct Input { bool ready; bool busy; };   // ready: built, toggle on, not carried; busy: moving or firing
enum class Action : uint8_t { None, Hide, Show };

// PARITY:DS-000211 a unit with a cloak switch hides only while that switch is on; one without uses the engine's activation.
constexpr bool SwitchOn(bool hasCloakSwitch, bool working, bool activated) { return hasCloakSwitch ? working : activated; }

// PARITY:DS-000212 the radar stealth a hiding unit's def names, and its upkeep, run only while it is hidden; any other
// unit's follow its own switch.
constexpr bool FollowsHiding(bool hides, bool hidden, bool other) { return hides ? hidden : other; }

struct Unit {
	int32_t stillSince = -1;       // frame it last became still (-1: not still)
	bool hidden = false;
	float vision = 0, radar = 0;   // radii before hiding (map units)
	int32_t fireState = 0;         // fire state before hiding
	int32_t los = 0;               // engine sight radius before hiding (elmos)
	bool ownStealth = false;       // its def has its own radar stealth: hiding leaves it
};

struct State {
	std::map<int32_t, Unit> units;   // ordered: determinism

	// one step for one unit; waitFrames from wait_s
	Action Step(int32_t unit, const Input& in, int32_t frame, int32_t waitFrames);
	void Gone(int32_t unit) { units.erase(unit); }

	void Save(Registry::Writer& out) const;
	bool Load(Registry::Reader& in);
};

} // namespace KT1::Core::StillHide

#endif
