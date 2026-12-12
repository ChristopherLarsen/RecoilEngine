/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the splash screens and intro movies shown before the menu (port leaf 26-059), skippable by option or a
// key press. No engine include.

#ifndef KT1_CORE_FRONT_SPLASH_H
#define KT1_CORE_FRONT_SPLASH_H

#include <string>
#include <vector>

namespace KT1::Core::Front {

struct SplashItem {
	std::string name;
	float seconds = 0.0f;
	bool movie = false;            // an intro movie: left out when intros are skipped
	bool skippable = true;
};

// DESIGN: a static splash cannot be skipped in its first half second
inline constexpr float SPLASH_HOLD = 0.5f;

// the screens to show: with skipIntro the movies go and the static splashes stay
inline std::vector<SplashItem> SplashPlan(const std::vector<SplashItem>& items, bool skipIntro) {
	std::vector<SplashItem> out;
	for (const auto& item: items) if (!(skipIntro && item.movie)) out.push_back(item);
	return out;
}

class SplashPlayer {
public:
	explicit SplashPlayer(std::vector<SplashItem> plan): plan(std::move(plan)) {}
	bool Done() const { return at >= plan.size(); }
	const SplashItem* Current() const { return Done() ? nullptr : &plan[at]; }
	void Step(float dt) {
		if (Done()) return;
		shown += dt;
		if (shown >= plan[at].seconds) Next();
	}
	// any key or click: ends the current screen if it may be skipped; true if it did
	bool Skip() {
		if (Done()) return false;
		const auto& item = plan[at];
		if (!item.skippable || (!item.movie && shown < SPLASH_HOLD)) return false;
		Next();
		return true;
	}

private:
	void Next() {
		++at;
		shown = 0.0f;
	}
	std::vector<SplashItem> plan;
	size_t at = 0;
	float shown = 0.0f;
};

} // namespace KT1::Core::Front

#endif
