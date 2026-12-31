/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "KT1GpuClock.h"
#include "KT1FrameBench.h"

#include <cstddef>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

#include "Rendering/GL/myGL.h"

namespace KT1::GpuClock {
namespace {

constexpr size_t UNDER_WAY = 12;              // DESIGN: pictures whose results may still be out
constexpr size_t PASSES = 512;                // DESIGN: passes timed in one picture
constexpr int64_t TIE_EVERY = 30000000;       // DESIGN: microseconds between two looks at both clocks
constexpr int BLOCK = 64;                     // DESIGN: queries made at once

struct Pass { int name, depth; GLuint from, to; };
struct Picture { int64_t id = 0; std::vector<Pass> passes; GLuint last = 0; };

struct Lane {
	std::deque<Picture> out;
	Picture open;
	std::vector<int> stack;                   // the open passes' places in open.passes, -1 not timed
	std::vector<GLuint> spare;
	std::unordered_map<std::string, int> names;
	std::vector<std::string> fresh;           // names not written yet
	int64_t tied = -TIE_EVERY;
	int lost = 0;
	bool able = true, asked = false, capped = false;

	GLuint Query() {
		if (spare.empty()) {
			spare.resize(BLOCK);
			glGenQueries(BLOCK, spare.data());
		}
		const GLuint q = spare.back();
		spare.pop_back();
		return q;
	}
	void Drop(const Picture& p) {
		for (const Pass& pass : p.passes) {
			spare.push_back(pass.from);
			spare.push_back(pass.to);
		}
	}
};
thread_local Lane lane;

std::string Tag(const char* kind, char who) { return std::string(kind) + " " + who + " "; }

void Read(char who) {
	while (!lane.out.empty()) {
		Picture& p = lane.out.front();
		GLint there = 0;
		glGetQueryObjectiv(p.last, GL_QUERY_RESULT_AVAILABLE, &there);
		if (there == 0) return;               // the card works in order: the rest is not there either
		std::string row = Tag("G", who) + std::to_string(p.id);
		for (const Pass& pass : p.passes) {
			GLuint64 from = 0, to = 0;
			glGetQueryObjectui64v(pass.from, GL_QUERY_RESULT, &from);
			glGetQueryObjectui64v(pass.to, GL_QUERY_RESULT, &to);
			row += " " + std::to_string(pass.name) + "," + std::to_string(from / 1000) + "," + std::to_string(to > from ? (to - from) / 1000 : 0) + "," + std::to_string(pass.depth);
		}
		FrameBench::Row(row);
		lane.Drop(p);
		lane.out.pop_front();
	}
}

} // namespace

void Begin(const char* pass) {
	if (!lane.asked) {
		lane.asked = true;
		lane.able = GLTimerQueriesSupported();
	}
	if (lane.open.passes.size() >= PASSES) lane.capped = true;
	if (!lane.able || lane.capped || lane.out.size() >= UNDER_WAY) {
		lane.stack.push_back(-1);
		return;
	}
	const auto [name, isNew] = lane.names.try_emplace(pass, static_cast<int>(lane.names.size()));
	if (isNew) lane.fresh.push_back(std::to_string(name->second) + " " + pass);
	const Pass p = {name->second, static_cast<int>(lane.stack.size()), lane.Query(), lane.Query()};
	lane.stack.push_back(static_cast<int>(lane.open.passes.size()));
	lane.open.passes.push_back(p);
	glQueryCounter(p.from, GL_TIMESTAMP);
}

void End() {
	if (lane.stack.empty()) return;
	const int at = lane.stack.back();
	lane.stack.pop_back();
	if (at < 0) return;
	const Pass& p = lane.open.passes[at];
	glQueryCounter(p.to, GL_TIMESTAMP);
	lane.open.last = p.to;
}

void PictureEnd(char who, int64_t picture) {
	if (!lane.asked || !lane.able) return;
	for (const std::string& name : lane.fresh) FrameBench::Row(Tag("N", who) + name);
	lane.fresh.clear();
	while (!lane.stack.empty()) End();
	if (lane.capped) {
		lane.Drop(lane.open);
		lane.capped = false;
		FrameBench::Row(Tag("GL", who) + std::to_string(++lane.lost));
	} else if (!lane.open.passes.empty()) {
		lane.open.id = picture;
		lane.out.push_back(std::move(lane.open));
	} else if (lane.out.size() >= UNDER_WAY) {
		FrameBench::Row(Tag("GL", who) + std::to_string(++lane.lost));
	}
	lane.open = {};
	Read(who);
	const int64_t now = FrameBench::Now();
	if (now - lane.tied >= TIE_EVERY) {
		GLint64 card = 0;
		glGetInteger64v(GL_TIMESTAMP, &card);
		const int64_t after = FrameBench::Now();
		FrameBench::Row(Tag("K", who) + std::to_string((now + after) / 2) + " " + std::to_string(card / 1000));
		lane.tied = after;
	}
}

void Free() {
	for (const Picture& p : lane.out) lane.Drop(p);
	lane.Drop(lane.open);
	if (!lane.spare.empty()) glDeleteQueries(static_cast<GLsizei>(lane.spare.size()), lane.spare.data());
	lane = {};
}

} // namespace KT1::GpuClock
