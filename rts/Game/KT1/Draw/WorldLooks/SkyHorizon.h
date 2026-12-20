/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 sky horizon band (audit-sky-fog-lighting SFL-02). PARITY: the original sky blends a horizon colour in over a band
// of view elevation (horizon begin and end). Ours: one colour, mixed in fully at `begin`, fading linearly to nothing at
// `end`. Elevation is the sine of the view angle above the horizon (0 at the horizon, 1 straight up). Map data: the
// map_terrain.json row object "horizon". No object, or a colour below 0, draws the sky exactly as before.

#ifndef KT1_SKY_HORIZON_H
#define KT1_SKY_HORIZON_H

#include <algorithm>

#include "Game/KT1/Data/Schema.h"

namespace KT1 {

struct SkyHorizon {
	float color[3] = {-1, -1, -1};   // below 0: off
	float begin = 0;                 // DESIGN: full horizon colour at and below the horizon
	float end = 0.25f;               // DESIGN: about 14 degrees up, where the band has faded out
	float strength = 1;              // DESIGN: 1 = the colour itself at `begin`

	void Describe(Data::Schema& s) {
		s.Field("color", color, Data::Between(-1, 4));
		s.Field("begin", begin, Data::Between(-1, 1));
		s.Field("end", end, Data::Between(-1, 1));
		s.Field("strength", strength, Data::Between(0, 1));
	}
	bool On() const { return color[0] >= 0 && color[1] >= 0 && color[2] >= 0 && end > begin && strength > 0; }
	// The horizon colour's weight at elevation `e`; 0 when off. CubeMapFS.glsl computes the same.
	float Weight(float e) const {
		if (!On()) return 0;
		const float t = std::clamp((e - begin) / (end - begin), 0.0f, 1.0f);
		return strength * (1.0f - t);
	}
};

} // namespace KT1

#endif
