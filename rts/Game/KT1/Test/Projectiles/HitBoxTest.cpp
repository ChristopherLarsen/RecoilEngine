/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 hit volume placement cases (HIT-BOX): a def's hit_mid moves the unit's mid and aim point; anything else keeps the
// model's. The values are the original's: its medium tank's box (SizeY 0.5 map units, no offset) stands on the unit's
// position, so the aim point is 0.25 map units (2 elmos) up; its T1 AA box (offset Y -0.6, SizeY 1.35) centres at 0.075.

#include <map>
#include <string>

#include "Game/KT1/Core/Projectiles/HitBox.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;
struct V { float x, y, z; };
using Params = std::map<std::string, std::string>;
} // namespace

KT1_CASE("HIT-BOX-MID", "HIT-BOX: hit_mid puts the mid point at the original's box centre (tank 2 elmos up, T1 AA 0.6 elmos)") {
	const V model{ 0.5f, 2.34f, 2.8f };                                       // t1_land_tank_a.s3o's own mid point
	const V t = HitMid(model, Params{ { "hit_mid", "0 2 0" } });              // PARITY:HIT-VOL UEL0201 (0, 0.25 x 8, 0)
	KT1_CHECK(t.x == 0.0f && t.y == 2.0f && t.z == 0.0f);
	const V a = HitMid(model, Params{ { "hit_mid", "0 0.6 0" } });            // PARITY:HIT-VOL UEB2104 (-0.6 + 1.35/2) x 8
	KT1_CHECK(a.y > 0.599f && a.y < 0.601f);
	const V s = HitMid(model, Params{ { "hit_mid", "0 -0.4 0.8" } });         // a sphere offset below and ahead of the origin
	KT1_CHECK(s.y < -0.399f && s.y > -0.401f && s.z > 0.799f && s.z < 0.801f);
}

KT1_CASE("HIT-BOX-KEEP", "HIT-BOX: no hit_mid, or a malformed one, keeps the model's mid point") {
	const V model{ 0.5f, 2.34f, 2.8f };
	for (const char* bad : { "", "1 2", "1 2 x", "1 2 3 4", "a b c" }) {
		const V m = HitMid(model, Params{ { "hit_mid", bad } });
		KT1_CHECK(m.x == 0.5f && m.y == 2.34f && m.z == 2.8f);
	}
	const V n = HitMid(model, Params{ { "other", "0 2 0" } });
	KT1_CHECK(n.y == 2.34f);
	const V w = HitMid(model, Params{ { "hit_mid", " 1  2\t3 " } });          // spaces and tabs between and after
	KT1_CHECK(w.x == 1.0f && w.y == 2.0f && w.z == 3.0f);
}
