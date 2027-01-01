/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "PictureClock.h"

#include <algorithm>
#include <array>

#include "Game/KT1/Host/AsyncView.h"
#include "Game/KT1/Prof/FrameLog.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "System/Misc/SpringTime.h"

namespace KT1::PictureClock {
namespace {

constexpr size_t UNDER_WAY = 8;      // DESIGN: pictures the card may be behind; more are left untimed
constexpr double NS_OF_MS = 1.0e6;   // DESIGN: nanoseconds   // KT1 lint: allow double a timer

struct Slot { GLuint from = 0, to = 0; bool out = false; float idle = 0.0f; };   // idle: a cap's wait between the two, no work
std::array<Slot, UNDER_WAY> slots;
size_t write = 0, read = 0;
unsigned watching = 0;   // who, as bits of User
bool made = false, open = false;
float steps = 0.0f, idle = 0.0f, card = -1.0f;
spring_time last = spring_notime;

// the card works in order: stop at the first picture that is not ready, never wait
void ReadCard() {
	while (made && slots[read].out) {
		Slot& s = slots[read];
		GLint there = 0;
		glGetQueryObjectiv(s.to, GL_QUERY_RESULT_AVAILABLE, &there);
		if (there == 0) return;
		GLuint64 from = 0, to = 0;
		glGetQueryObjectui64v(s.from, GL_QUERY_RESULT, &from);
		glGetQueryObjectui64v(s.to, GL_QUERY_RESULT, &to);
		const float ms = to > from ? static_cast<float>(static_cast<double>(to - from) / NS_OF_MS) : 0.0f;   // KT1 lint: allow double a timer
		card = std::max(0.0f, ms - s.idle);
		s.out = false;
		read = (read + 1) % UNDER_WAY;
	}
}

} // namespace

void Watch(bool on, User user) {
	if (on == ((watching & user) != 0)) return;
	watching ^= user;
	if (user == GUARD) {
		steps = idle = 0.0f;
		last = spring_notime;
	}
	if (watching != 0) return;
	card = -1.0f;
	if (!made) return;
	for (Slot& s : slots) {
		glDeleteQueries(1, &s.from);
		glDeleteQueries(1, &s.to);
		s = {};
	}
	write = read = 0;
	made = open = false;
}

void Step(float ms) {
	steps += ms;
	FrameLog::Step(ms);
}
void Idle(float ms) {
	idle += ms;
	FrameLog::Idle(ms);
	if (open) slots[write].idle += ms;
}

void CardBegin() {
	open = false;
	if (watching == 0 || !GLTimerQueriesSupported()) return;
	if (!made) {
		for (Slot& s : slots) {
			glGenQueries(1, &s.from);
			glGenQueries(1, &s.to);
		}
		made = true;
	}
	if (slots[write].out) return;
	slots[write].idle = 0.0f;
	glQueryCounter(slots[write].from, GL_TIMESTAMP);
	open = true;
}

void CardEnd() {
	if (!open) return;
	open = false;
	glQueryCounter(slots[write].to, GL_TIMESTAMP);
	slots[write].out = true;
	write = (write + 1) % UNDER_WAY;
}

Core::AutoCut::Picture Take() {
	ReadCard();
	const spring_time now = spring_gettime();
	Core::AutoCut::Picture p;
	if (last.isTime()) p.wall = (now - last).toMilliSecsf();
	p.sim = steps;
	p.idle = idle + (globalRendering->lastSwapBuffersDuration.isTime() ? globalRendering->lastSwapBuffersDuration.toMilliSecsf() : 0.0f);
	p.gpu = card;
	p.extra = AsyncView::HasGeometry();
	last = now;
	steps = idle = 0.0f;
	return p;
}

float Card() {
	ReadCard();
	return card;
}

} // namespace KT1::PictureClock
