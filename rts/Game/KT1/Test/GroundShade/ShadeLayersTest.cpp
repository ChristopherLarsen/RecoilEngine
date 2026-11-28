/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Draw/GroundShade/ShadeLayers.h, engine-free (LUA-FREE D08).

#include "../KT1Test.h"

#include "Game/KT1/Draw/GroundShade/ShadeLayers.h"

#include <cmath>

using namespace KT1::GroundShade;

namespace {
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
}

KT1_CASE("GSHADE-LEVEL", "the frame rate guard holds level 1 and never raises a level") {
	ShadeState s;
	for (int level = 0; level <= 2; ++level) {
		s.level = level;
		s.limited = false;
		KT1_CHECK_EQ(EffectiveLevel(s), level);
		s.limited = true;
		KT1_CHECK_EQ(EffectiveLevel(s), level > 1 ? 1 : level);
	}
}

KT1_CASE("GSHADE-BIOME", "a biome's row, else the default row, else the struct's values") {
	ShadeConfig c;
	KT1_CHECK(Near(BiomeOf(c, "lunar").wet, 0.0f));
	KT1_CHECK(Near(BiomeOf(c, "desert").cell, 210.0f));
	KT1_CHECK(BiomeOf(c, "nothing").biome == "default");
	c.biomes.clear();
	KT1_CHECK(Near(BiomeOf(c, "lunar").amp, 0.08f));
}

KT1_CASE("GSHADE-BLAST", "an explosion's blob: too small leaves none, size and strength grow to their caps") {
	ShadeConfig c;
	ShadeState s;
	KT1_CHECK(!QueueBlast(s, c, 1, 2, 15.9f));
	KT1_CHECK(QueueBlast(s, c, 1, 2, 16.0f));
	KT1_CHECK(Near(s.blobs[0].radius, 14.4f));
	KT1_CHECK(Near(s.blobs[0].strength, 0.34f * (16.0f / 120.0f + 0.3f)));
	KT1_CHECK(QueueBlast(s, c, 1, 2, 1000.0f));
	KT1_CHECK(Near(s.blobs[1].radius, 220.0f));
	KT1_CHECK(Near(s.blobs[1].strength, 0.34f));
}

KT1_CASE("GSHADE-QUEUE", "blasts stop one past the queue's size; deaths and test blobs do not") {
	ShadeConfig c;
	ShadeState s;
	int queued = 0;
	for (int i = 0; i < 300; ++i) queued += QueueBlast(s, c, 0, 0, 100.0f) ? 1 : 0;
	KT1_CHECK_EQ(queued, 201);
	KT1_CHECK(QueueDeath(s, c, 0, 0, 20.0f, false));
	KT1_CHECK(AddBlob(s, c, {1, 1, 5, 0.1f}));
	KT1_CHECK_EQ(s.blobs.size(), size_t(203));
}

KT1_CASE("GSHADE-DEATH", "a dead building marks wider and darker than a unit of its radius") {
	ShadeConfig c;
	ShadeState s;
	QueueDeath(s, c, 3, 4, 20.0f, false);
	QueueDeath(s, c, 3, 4, 20.0f, true);
	QueueDeath(s, c, 3, 4, 0.0f, false);
	QueueDeath(s, c, 3, 4, 500.0f, true);
	KT1_CHECK(Near(s.blobs[0].radius, 44.0f));
	KT1_CHECK(Near(s.blobs[0].strength, 0.204f));
	KT1_CHECK(Near(s.blobs[1].radius, 56.8f));
	KT1_CHECK(Near(s.blobs[1].strength, 0.374f));
	KT1_CHECK(Near(s.blobs[2].radius, 37.6f));
	KT1_CHECK(Near(s.blobs[3].radius, 200.0f));
}

KT1_CASE("GSHADE-GLOW", "a building's ring: the longer footprint side plus the margin, in the team colour at the peak") {
	ShadeConfig c;
	const float rgb[3] = {1.0f, 0.5f, 0.0f};
	const GlowDisc g = BuildingGlow(c, 10, 20, 6, 10, rgb);
	KT1_CHECK(Near(g.radius, 110.0f));
	KT1_CHECK(Near(g.rgb[0], 0.2f));
	KT1_CHECK(Near(g.rgb[1], 0.1f));
	KT1_CHECK(Near(BuildingGlow(c, 0, 0, 0, 0, rgb).radius, 86.0f));
}

KT1_CASE("GSHADE-PERIODS", "the decay and the glow redraw are due once their periods have passed") {
	ShadeConfig c;
	ShadeState s;
	s.lastDecay = 100.0f;
	s.lastGlow = 100.0f;
	s.glowDirty = true;
	KT1_CHECK(!DecayDue(s, c, 119.9f));
	KT1_CHECK(DecayDue(s, c, 120.0f));
	KT1_CHECK(!GlowDue(s, c, 100.4f));
	KT1_CHECK(GlowDue(s, c, 100.5f));
}

KT1_CASE("GSHADE-DISC", "a disc: one strip per band, counts, positions and colours") {
	ShadeConfig c;
	std::vector<DiscVertex> v;
	const float rgb[3] = {1.0f, 0.5f, 0.25f};
	DiscVertices(c, 100, 200, 40, 0.5f, c.scorch_profile, rgb, v);
	KT1_CHECK_EQ(v.size(), size_t(3 * 2 * 17));
	KT1_CHECK(Near(v[0].x, 100.0f) && Near(v[0].z, 200.0f));        // the centre
	KT1_CHECK(Near(v[0].rgba[0], 0.5f) && Near(v[0].rgba[1], 0.25f) && Near(v[0].rgba[3], 0.5f));
	KT1_CHECK(Near(v[1].x, 114.0f) && Near(v[1].rgba[3], 0.4f));
	KT1_CHECK(Near(v[2 * 4].x, 100.0f) && Near(v[2 * 4].z, 200.0f));
	KT1_CHECK(Near(v[2 * 4 + 1].x, 100.0f) && Near(v[2 * 4 + 1].z, 214.0f));   // a quarter turn
	KT1_CHECK(Near(v.back().x, 140.0f) && Near(v.back().z, 200.0f) && Near(v.back().rgba[3], 0.0f));
	DiscVertices(c, 0, 0, 10, 1.0f, c.glow_profile, rgb, v);          // appends
	KT1_CHECK_EQ(v.size(), size_t(6 * 2 * 17));
	c.disc_segments = 0;
	DiscVertices(c, 0, 0, 10, 1.0f, c.glow_profile, rgb, v);
	KT1_CHECK_EQ(v.size(), size_t(6 * 2 * 17));
}

KT1_CASE("GSHADE-UNIFORMS", "the shader's values: the biome's, the wet band never zero, the debug overlay") {
	ShadeConfig c;
	const float eye[3] = {1, 2, 3};
	const ShadeUniforms u = UniformsOf(c, BiomeOf(c, "lunar"), 1, false, eye);
	KT1_CHECK(Near(u.level, 1.0f) && Near(u.eye[2], 3.0f));
	KT1_CHECK(Near(u.wetBand, 0.001f) && Near(u.detailAmp, 0.22f) && Near(u.detailScale, 190.0f));
	KT1_CHECK(Near(u.scorchAmp, 2.0f) && Near(u.wetTint[2], 0.016f));
	const ShadeUniforms d = UniformsOf(c, BiomeOf(c, "meadow"), 1, true, eye);
	KT1_CHECK(Near(d.level, 2.0f) && Near(d.scorchAmp, 4.0f) && Near(d.wetBand, 28.001f));
}
