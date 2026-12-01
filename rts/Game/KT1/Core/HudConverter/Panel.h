/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_CORE_HUD_CONVERTER_PANEL_H
#define KT1_CORE_HUD_CONVERTER_PANEL_H

#include <algorithm>
#include <optional>
#include <set>
#include <string_view>

namespace KT1::Core::HudConverter {

inline bool IsConverter(std::string_view flag, std::string_view ecoCode) {
	return flag == "1" || ecoCode.find("-MFAB-") != std::string_view::npos
		|| (ecoCode.size() >= 5 && ecoCode.substr(ecoCode.size() - 5) == "-MFAB");
}

struct Sample {
	float buildProgress = 1.0f;
	bool active = true;
	float nominalUpkeep = 0.0f;
	float customUpkeep = 0.0f;
	float used = 0.0f;
	float made = 0.0f;
};

struct Readout {
	int active = 0;
	int inactive = 0;
	float need = 0.0f;
	float used = 0.0f;
	float made = 0.0f;

	bool Any() const { return active != 0 || inactive != 0; }
	bool Visible(bool collapsed, bool spectating) const { return Any() && !collapsed && !spectating; }
};

class Tracker {
public:
	bool BeginTeam(int team) {
		if (team == team_) return false;
		units.clear();
		team_ = team;
		return true;
	}

	bool TracksTeam(int team) const { return team_ == team; }

	void Add(int id, int team, bool converter) {
		if (TracksTeam(team) && converter) units.insert(id);
	}

	void Forget(int id) { units.erase(id); }

	void Taken(int id, int newTeam) {
		if (!TracksTeam(newTeam)) Forget(id);
	}

	template<class ReadUnit>
	Readout Read(ReadUnit readUnit) const {
		Readout out;
		// Lua sorts unit IDs before summing its single-precision numbers.
		for (const int id: units) {
			const std::optional<Sample> sample = readUnit(id);
			if (!sample || !(sample->buildProgress >= 1.0f)) continue;
			if (sample->active) ++out.active;
			else ++out.inactive;
			out.need += std::max({sample->nominalUpkeep, sample->customUpkeep, sample->used});
			out.used += sample->used;
			out.made += sample->made;
		}
		return out;
	}

private:
	std::optional<int> team_;
	std::set<int> units;
};

} // namespace KT1::Core::HudConverter

#endif
