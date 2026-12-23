/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host, engine-free: a wreck or prop taken away where the viewer has no vision stays drawn until their vision covers
// the spot. PARITY:faf-re sim/CWldSession.cpp:8650-8654, 8822-8826; entity/UserEntity.cpp:871-890. One of the layer Seabed or Sub
// goes at once (:881-883); a prop gets its layer once, when it is made (entity/Prop.cpp:448-449; Entity.cpp:2305-2352).
// Drawing only: the feature itself is gone for everybody, nothing synced reads this.

#ifndef KT1_CORE_DRAWHOST_GONEFEATURES_H
#define KT1_CORE_DRAWHOST_GONEFEATURES_H

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "../Common/Rate.h"

namespace KT1::Core::DrawHost {

// a feature's layer goes by the ground under it, not by its own height: a wreck afloat is of the sea bed, one in a dry pit is not
constexpr bool OnSeaBed(float ground, float water) { return water > ground; }

// a feature at the step it is taken away, for the local viewer
struct FeatureGoing {
	bool shown = false;        // it had a model that was drawn, whatever the camera's distance
	bool seen = false;         // the viewer's vision covers its spot, or they have a full view
	bool madeOnSeaBed = false;
	int32_t step = 0;
};

// DESIGN: what goes in a match's first second is the map being set up (the option for fewer props), not play
constexpr float SETUP_SECONDS = 1.0f;

inline bool Lingers(const FeatureGoing& f) {
	return f.shown && !f.seen && !f.madeOnSeaBed && f.step > Rate::Steps(SETUP_SECONDS);
}

// What is still drawn of gone features. Picture has an int `texture`; those of one texture are kept together.
template<typename Picture>
class GoneFeatures {
public:
	void Keep(Picture&& p) {
		const auto at = std::upper_bound(list.begin(), list.end(), p.texture, [](int t, const Picture& o) { return t < o.texture; });
		list.insert(at, std::move(p));
	}

	// seen(picture): the viewer sees its spot now. Those are handed to drop and forgotten
	template<typename Seen, typename Drop>
	void Sweep(Seen&& seen, Drop&& drop) {
		std::erase_if(list, [&](Picture& p) {
			if (!seen(p)) return false;
			drop(p);
			return true;
		});
	}

	// add(picture) returns whether it is drawn in this pass; flush(texture) follows the last of each texture with one drawn
	template<typename Add, typename Flush>
	void Batches(Add&& add, Flush&& flush) const {
		for (size_t i = 0; i < list.size();) {
			const int texture = list[i].texture;
			bool any = false;
			for (; i < list.size() && list[i].texture == texture; ++i) any |= add(list[i]);
			if (any) flush(texture);
		}
	}

	bool Empty() const { return list.empty(); }
	std::vector<Picture>& All() { return list; }

private:
	std::vector<Picture> list;
};

} // namespace KT1::Core::DrawHost

#endif
