/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// The effect log's formatting (FxLog.h).
#include "Game/KT1/Draw/FxCommon/FxLog.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace KT1::FxDraw {

void LogLine(const char* format, ...) {
	char line[1024];
	va_list args;
	va_start(args, format);
	std::vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	LogSink(line);
}

namespace {
void Widen(float (&range)[2], float v, bool first) {
	range[0] = first ? v : std::min(range[0], v);
	range[1] = first ? v : std::max(range[1], v);
}
} // namespace

void LogLayer::Add(const ParticleAdd& p, const Vec3& anchor, float now) {
	const bool first = n == 0;
	Widen(size0, p.size0, first);
	Widen(size1, p.size1, first);
	Widen(life, p.life, first);
	Widen(birth, p.birth - now, first);
	off[0] += p.pos.x - anchor.x;
	off[1] += p.pos.y - anchor.y;
	off[2] += p.pos.z - anchor.z;
	rgba[0] = p.color.r;
	rgba[1] = p.color.g;
	rgba[2] = p.color.b;
	rgba[3] = p.color.a;
	++n;
}

void LogLayer::Write(const char* sys, const char* look, const char* stage, const char* layer, const std::string& texture,
	const char* blend, float cutoff, const Vec3& anchor, float now, int blendCode) const {
	if (n == 0) return;
	const float k = 1.0f / static_cast<float>(n);
	LogLine("[FXLOG] sys=%s look=%s stage=%s layer=%s n=%d size0=%.3f,%.3f size1=%.3f,%.3f life=%.3f,%.3f birth=%.3f,%.3f"
		" off=%.1f,%.1f,%.1f at=%.1f,%.1f,%.1f t=%.3f blend=%s cutoff=%.1f rgba=%.3f,%.3f,%.3f,%.3f code=%d tex=%s",
		sys, *look ? look : "-", *stage ? stage : "-", *layer ? layer : "-", n, size0[0], size0[1], size1[0], size1[1],
		life[0], life[1], birth[0], birth[1], off[0] * k, off[1] * k, off[2] * k, anchor.x, anchor.y, anchor.z, now, blend,
		cutoff, rgba[0], rgba[1], rgba[2], rgba[3], blendCode, texture.empty() ? "-" : texture.c_str());
}

} // namespace KT1::FxDraw
