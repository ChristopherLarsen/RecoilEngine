/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_FX_LOG_H
#define KT1_FX_LOG_H
// The effect log (mod option kt1_fxlog=1, off by default): one "[FXLOG]" line for every effect layer a draw system spawns,
// with what was spawned (count, size and life ranges, place), so a headless run can be checked against the effect packs.
// Unsynced; it reads only what the draw side already made.
#include <string>

#include "Game/KT1/Draw/FxCommon/FxParticles.h"

namespace KT1::FxDraw {

bool LogOn();                          // FxLogEngine.cpp (the tests: Test/FxLog)
void LogSink(const char* line);        // FxLogEngine.cpp: one line to the engine log
__attribute__((format(printf, 1, 2))) void LogLine(const char* format, ...);

// the particles of one layer spawned at one anchor (the muzzle or the impact point); sizes and places in elmos
struct LogLayer {
	int n = 0;
	float size0[2] = {0.0f, 0.0f}, size1[2] = {0.0f, 0.0f}, life[2] = {0.0f, 0.0f}, birth[2] = {0.0f, 0.0f};
	float off[3] = {0.0f, 0.0f, 0.0f};   // summed: the mean is written
	float rgba[4] = {0.0f, 0.0f, 0.0f, 0.0f};
	void Add(const ParticleAdd& p, const Vec3& anchor, float now);
	void Write(const char* sys, const char* look, const char* stage, const char* layer, const std::string& texture,
		const char* blend, float cutoff, const Vec3& anchor, float now, int blendCode = -1) const;
};

} // namespace KT1::FxDraw
#endif
