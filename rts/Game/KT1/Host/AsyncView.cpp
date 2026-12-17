/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "AsyncView.h"

#if defined(_WIN32) && !defined(HEADLESS)
#include "Game/KT1/Core/DrawHost/Pan.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Game/Camera.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include <windows.h>
#include <array>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

CONFIG(int, KT1AsyncPresent).defaultValue(0).minimumValue(0).maximumValue(3).description("Experimental Windows presentation during simulation. 0 off, 1 measure normal swaps, 2 reproject camera pans and update the software cursor, 3 add sparse pixel checks.");

namespace KT1::AsyncView {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using Time = Clock::time_point;
using Vec4 = std::array<float, 4>;

struct Snapshot {
	int w = 0, h = 0, x = 0, y = 0;
	Vec4 shift{}, inverseW{};
	float left = 0, exponent = 0;
	bool zeroOne = false, cursor = false, check = false;
	std::array<unsigned char, 4 * 128> pixels = {};
	Time captured;
	GLsync ready = nullptr;
};

struct Sample { Time at; char kind; int serial; int tick; float age; float movement; };
struct State {
	HDC dc = nullptr;
	HANDLE alarm = nullptr;
	HANDLE cancel = nullptr;
	decltype(&::wglMakeCurrent) bindContext = nullptr;
	decltype(&::wglDeleteContext) deleteContext = nullptr;
	HGLRC context = nullptr;
	HWND window = nullptr;
	std::thread worker;
	std::mutex mutex;
	std::condition_variable changed;
	bool quit = false, running = false, work = false, initialized = false, ok = false;
	bool valid = false, staged = false;
	int tick = -1, serial = 0, width = 0, height = 0;
	GLuint tex[4] = {};
	GLsync released = nullptr;
	Snapshot frame;
	std::vector<Sample> samples;
	Time epoch, last;
	int fail = 0;
	int comparisons = 0, changedLines = 0, changedPixels = 0;
};
State* state = nullptr;
int mode = 0;
float3 target = {};
float remaining = 0, exponent = 0;

static constexpr char vertex[] = R"(
#version 330 core
out vec2 uv;
void main() {
	uv = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
	gl_Position = vec4(uv*2.0-1.0, 0.0, 1.0);
}
)";
static constexpr char fragment[] = R"(
#version 330 core
in vec2 uv;
out vec4 color;
uniform sampler2D worldImage, depthImage, hudImage, pointerImage;
uniform vec4 shift, inverseW;
uniform vec2 depthRange, origin, pointerDelta;
uniform bool softCursor;
bool different(vec3 a, vec3 b) {return any(greaterThan(abs(a-b),vec3(0.5/255.0)));}
void main() {
	vec2 pixels = vec2(textureSize(worldImage,0));
	vec3 world = texture(worldImage,uv).rgb;
	vec3 hud = texture(hudImage,uv).rgb;
	vec3 original = texture(pointerImage,uv).rgb;
	bool hadCursor = softCursor && all(lessThan(abs((uv-origin)*pixels),vec2(96.0)));
	// Retain screen-space overlay pixels. Do not translate labels or UI with terrain.
	vec3 fixedColor = hadCursor ? hud : original;
	color = vec4(fixedColor,1.0);
	if (!different(world, fixedColor)) {
		vec2 dst = uv*2.0-1.0, src = dst;
		// Inverse lookup. Project the requested translation at the sampled
		// depth and refine the source coordinate once across terrain slopes.
		for (int i = 0; i < 2; ++i) {
			float z = texture(depthImage,src*0.5+0.5).r * depthRange.x + depthRange.y;
			float iw = dot(inverseW, vec4(src,z,1.0));
			src = dst + (shift.xy - dst*shift.w)*iw;
		}
		vec2 p = src*0.5+0.5;
		if (all(greaterThanEqual(p,vec2(0.0))) && all(lessThanEqual(p,vec2(1.0))))
			color.rgb = texture(worldImage,p).rgb;
	}
	vec2 q = uv - pointerDelta;
	if (softCursor && all(lessThan(abs((q-origin)*pixels),vec2(96.0))) &&
	    all(greaterThanEqual(q,vec2(0.0))) && all(lessThanEqual(q,vec2(1.0)))) {
		vec3 cursor = texture(pointerImage,q).rgb;
		if (different(cursor,texture(hudImage,q).rgb)) color.rgb = cursor;
	}
}
)";

GLuint Program() {
	auto compile = [](GLenum type, const char* src) {
		GLuint sh = glCreateShader(type);
		glShaderSource(sh, 1, &src, nullptr);
		glCompileShader(sh);
		return sh;
	};
	const GLuint vs = compile(GL_VERTEX_SHADER, vertex);
	const GLuint fs = compile(GL_FRAGMENT_SHADER, fragment);
	GLuint p = glCreateProgram();
	glAttachShader(p, vs);
	glAttachShader(p, fs);
	glLinkProgram(p);
	glDeleteShader(vs);
	glDeleteShader(fs);
	GLint linked = 0;
	glGetProgramiv(p, GL_LINK_STATUS, &linked);
	if (!linked) {
		glDeleteProgram(p);
		return 0;
	}
	return p;
}

void Run(State* ptr) {
	State& s = *ptr;
	const bool bound = s.bindContext(s.dc, s.context);
	const GLuint p = bound ? Program() : 0;
	GLuint vao = 0;
	if (p) {
		glGenVertexArrays(1, &vao);
		glBindVertexArray(vao);
		glUseProgram(p);
		glUniform1i(glGetUniformLocation(p, "worldImage"), 0);
		glUniform1i(glGetUniformLocation(p, "depthImage"), 1);
		glUniform1i(glGetUniformLocation(p, "hudImage"), 2);
		glUniform1i(glGetUniformLocation(p, "pointerImage"), 3);
	}
	std::unique_lock lock(s.mutex);
	s.initialized = true;
	s.ok = (p != 0);
	s.changed.notify_all();
	int serial = -1, px = 0, py = 0;
	float fraction = 0;
	while (s.ok && !s.quit) {
		s.changed.wait(lock, [&]{ return s.quit || s.work; });
		if (s.quit) break;
		s.running = true;
		auto& f = s.frame;
		if (serial != s.serial) {
			serial = s.serial;
			px = f.x;
			py = f.y;
			fraction = 0;
		}
		while (s.work && !s.quit) {
			// Windows condition-variable timeouts may overshoot by an entire
			// scheduler tick. Keep the timer private and cancellable at step end.
			const auto deadline = s.last + 14ms;
			const auto remainingNs = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - Clock::now()).count();
			if (remainingNs > 0) {
				LARGE_INTEGER due{};
				due.QuadPart = -(remainingNs + 99) / 100;
				if (s.alarm && s.cancel && SetWaitableTimer(s.alarm, &due, 0, nullptr, nullptr, FALSE)) {
					HANDLE events[] = {s.cancel, s.alarm};
					lock.unlock();
					const DWORD wake = WaitForMultipleObjects(2, events, FALSE, 40);
					lock.lock();
					if (wake != WAIT_OBJECT_0 + 1 || !s.work || s.quit) break;
				} else if (s.changed.wait_until(lock, deadline, [&]{ return !s.work || s.quit; })) {
					break;
				}
			}
			lock.unlock();
			const auto now = Clock::now();
			const float age = std::chrono::duration<float, std::milli>(now-f.captured).count();
			const float t = Core::DrawHost::PanFraction(age, f.left, f.exponent);
			POINT cursor = {f.x, f.y};
			if (f.cursor && (!GetCursorPos(&cursor) || !ScreenToClient(s.window, &cursor)
				|| cursor.x < 0 || cursor.x >= f.w || cursor.y < 0 || cursor.y >= f.h))
				cursor = {f.x, f.y};
			const bool moved = cursor.x != px || cursor.y != py;
			const bool pan = t != fraction;
			RECT size;
			const bool visible = age < 150 && GetClientRect(s.window, &size) && size.right == f.w && size.bottom == f.h && !IsIconic(s.window);
			if (visible && (pan || moved)) {
				glWaitSync(f.ready, 0, GL_TIMEOUT_IGNORED);
				glViewport(0, 0, f.w, f.h);
				for (int i = 0; i < 4; ++i) {
					glActiveTexture(GL_TEXTURE0+i);
					glBindTexture(GL_TEXTURE_2D, s.tex[i]);
				}
				Vec4 delta = f.shift;
				for (auto& x: delta) x *= t;
				glUniform4fv(glGetUniformLocation(p, "shift"), 1, delta.data());
				glUniform4fv(glGetUniformLocation(p, "inverseW"), 1, f.inverseW.data());
				glUniform2f(glGetUniformLocation(p, "depthRange"), f.zeroOne ? 1.f : 2.f, f.zeroOne ? 0.f : -1.f);
				glUniform2f(glGetUniformLocation(p, "origin"), float(f.x)/f.w, 1.f-float(f.y)/f.h);
				glUniform2f(glGetUniformLocation(p, "pointerDelta"), float(cursor.x-f.x)/f.w, float(f.y-cursor.y)/f.h);
				glUniform1i(glGetUniformLocation(p, "softCursor"), f.cursor);
				glDrawArrays(GL_TRIANGLES, 0, 3);
				if (f.check && pan) {
					decltype(f.pixels) result{};
					glReadPixels((f.w-128)/2, f.h/2, 128, 1, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
					int changed = 0;
					for (int k = 0; k < 128*4; k += 4) {
						for (int j = 0; j < 3; ++j) {
							if (std::abs(int(result[k+j])-int(f.pixels[k+j])) > 1) { ++changed; break; }
						}
					}
					++s.comparisons;
					s.changedLines += changed > 0;
					s.changedPixels += changed;
				}
				if (s.released) glDeleteSync(s.released);
				s.released = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
				glFlush();
				const GLenum err = glGetError();
				if (err != GL_NO_ERROR || !s.released || !::SwapBuffers(s.dc)) {
					s.fail = err ? int(err) : -1;
					glFinish();
					lock.lock();
					s.ok = false;
					break;
				}
				s.last = Clock::now();
				if (s.samples.size() < 262144) s.samples.push_back({s.last, pan ? 'P' : 'C', serial, s.tick, age, t});
				fraction = t;
				px = cursor.x;
				py = cursor.y;
				lock.lock();
			} else {
				lock.lock();
				s.changed.wait_for(lock, 3ms, [&]{ return !s.work || s.quit; });
			}
		}
		s.running = false;
		s.changed.notify_all();
	}
	lock.unlock();
	if (p) {
		glDeleteVertexArrays(1, &vao);
		glDeleteProgram(p);
	}
	if (bound) s.bindContext(nullptr, nullptr);
}

void Init() {
	mode = configHandler->GetInt("KT1AsyncPresent");
	if (mode == 0) return;
	state = new State;
	State& s = *state;
	s.epoch = s.last = Clock::now();
	s.samples.reserve(32768);
	LOG("[KT1Present] mode=%d", mode);
	if (mode < 2) return;

	// Reuse the module SDL loaded for this window. Some builds supply only a dynamic GL loader.
	HMODULE gl = GetModuleHandleW(L"opengl32.dll");
	if (!gl) { s.fail = -6; return; }
	auto currentDC = reinterpret_cast<decltype(&::wglGetCurrentDC)>(GetProcAddress(gl, "wglGetCurrentDC"));
	auto currentContext = reinterpret_cast<decltype(&::wglGetCurrentContext)>(GetProcAddress(gl, "wglGetCurrentContext"));
	auto getExtension = reinterpret_cast<decltype(&::wglGetProcAddress)>(GetProcAddress(gl, "wglGetProcAddress"));
	s.bindContext = reinterpret_cast<decltype(s.bindContext)>(GetProcAddress(gl, "wglMakeCurrent"));
	s.deleteContext = reinterpret_cast<decltype(s.deleteContext)>(GetProcAddress(gl, "wglDeleteContext"));
	if (!currentDC || !currentContext || !getExtension || !s.bindContext || !s.deleteContext) { s.fail = -7; return; }
	s.dc = currentDC();
	s.window = WindowFromDC(s.dc);
	if (!s.window || !currentContext() || !glFenceSync || !glWaitSync || !glDeleteSync) { s.fail = -2; return; }
	// This is a separate context on the game window. Never migrate the simulation's
	// GL context. Only the shared, fenced snapshot textures cross the boundary.
	using Create = HGLRC (WINAPI*)(HDC, HGLRC, const int*);
	auto create = reinterpret_cast<Create>(getExtension("wglCreateContextAttribsARB"));
	const int attrs[] = {0x2091, 3, 0x2092, 3, 0x9126, 2, 0};
	if (!create || !(s.context = create(s.dc, currentContext(), attrs))) { s.fail = -3; return; }
	using CreateTimer = HANDLE (WINAPI*)(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD);
	auto createTimer = reinterpret_cast<CreateTimer>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreateWaitableTimerExW"));
	if (createTimer) s.alarm = createTimer(nullptr, nullptr, 2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_MODIFY_STATE | SYNCHRONIZE);
	s.cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	LOG("[KT1Present] precise=%d", int(s.cancel && s.alarm));
	s.worker = std::thread(Run, state);
	std::unique_lock lock(s.mutex);
	s.changed.wait(lock, [&]{ return s.initialized; });
	if (!s.ok) s.fail = -4;
	LOG("[KT1Present] shared=%d failure=%d", int(s.ok), s.fail);
}

void Copy(State& s, int i) {
	GLint saved;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &saved);
	glBindTexture(GL_TEXTURE_2D, s.tex[i]);
	glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, s.width, s.height);
	glBindTexture(GL_TEXTURE_2D, saved);
}

void Allocate(State& s, int w, int h) {
	if (s.tex[0]) glDeleteTextures(4, s.tex);
	glGenTextures(4, s.tex);
	GLint saved, unpack;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &saved);
	glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
	for (int i = 0; i < 4; ++i) {
		glBindTexture(GL_TEXTURE_2D, s.tex[i]);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, i == 0 ? GL_LINEAR : GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, i == 0 ? GL_LINEAR : GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, i == 1 ? GL_DEPTH_COMPONENT24 : GL_RGBA8, w, h, 0,
			i == 1 ? GL_DEPTH_COMPONENT : GL_RGBA, i == 1 ? GL_UNSIGNED_INT : GL_UNSIGNED_BYTE, nullptr);
	}
	glBindTexture(GL_TEXTURE_2D, saved);
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
	s.width = w;
	s.height = h;
}
} // namespace

void Target(const float3& pos, float remainingMs, float power) {
	target = pos;
	remaining = remainingMs;
	exponent = power;
}

void World(const CCamera& view, int tick) {
	if (!state && mode == 0) {
		static const int configured = configHandler->GetInt("KT1AsyncPresent");
		if (!configured) return;
		Init();
	}
	if (state) { state->tick = tick; ++state->serial; }
	if (!state || !state->ok) return;
	auto& s = *state;
	s.valid = s.staged = false;
	const int w = globalRendering->viewSizeX, h = globalRendering->viewSizeY;
	GLint src = 0, samples = 0;
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &src);
	glGetIntegerv(GL_SAMPLES, &samples);
	if (src || samples || w <= 0 || h <= 0 || globalRendering->dualScreenMode || !globalRendering->active) {
		if (!s.fail) LOG("[KT1Present] unsupported surface framebuffer=%d samples=%d", src, samples);
		s.fail = -5;
		return;
	}
	if (s.released) {
		glWaitSync(s.released, 0, GL_TIMEOUT_IGNORED);
		glDeleteSync(s.released);
		s.released = nullptr;
	}
	auto& f = s.frame;
	f.cursor = false;
	if (f.ready) { glDeleteSync(f.ready); f.ready = nullptr; }
	if (w != s.width || h != s.height) Allocate(s, w, h);
	f.w = w; f.h = h;
	f.captured = Clock::now();
	f.zeroOne = globalRendering->supportClipSpaceControl;
	const float* m = view.GetViewProjectionMatrix();
	const float* inv = view.GetViewProjectionMatrixInverse();
	const float3 delta = target - view.GetPos();
	for (int j = 0; j < 4; ++j) {
		f.shift[j] = m[j]*delta.x + m[j+4]*delta.y + m[j+8]*delta.z;
		f.inverseW[j] = inv[j*4+3];
	}
	f.left = (delta.SqLength() > 0.000001f && delta.SqLength() < 16777216.f) ? remaining : 0;
	f.exponent = exponent;
	remaining = 0;
	Copy(s, 0);
	Copy(s, 1);
	s.staged = true;
}
void Overlay(int x, int y) {
	if (!state || !state->staged) return;
	state->frame.x = x;
	state->frame.y = y;
	Copy(*state, 2);
}
void SoftwareCursor() {
	if (state && state->staged) state->frame.cursor = true;
}
void Complete() {
	if (!state || !state->staged) return;
	auto& s = *state;
	s.staged = false;
	Copy(s, 3);
	s.frame.check = mode == 3 && s.serial % 13 == 0 && s.width >= 128;
	if (s.frame.check) {
		// A small slice of the actual window, never read during timing trials.
		GLint pack, row, skipX, skipY;
		glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
		glGetIntegerv(GL_PACK_ROW_LENGTH, &row);
		glGetIntegerv(GL_PACK_SKIP_PIXELS, &skipX);
		glGetIntegerv(GL_PACK_SKIP_ROWS, &skipY);
		if (!pack && !row && !skipX && !skipY)
			glReadPixels((s.width-128)/2, s.height/2, 128, 1, GL_RGBA, GL_UNSIGNED_BYTE, s.frame.pixels.data());
		else
			s.frame.check = false;
	}
	s.frame.ready = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
	glFlush();
	s.valid = s.frame.ready != nullptr;

}

void BeginStep() {
	if (!state || !state->valid || !state->ok || !globalRendering->active) return;
	std::lock_guard lock(state->mutex);
	if (state->cancel) ResetEvent(state->cancel);
	state->work = true;
	state->changed.notify_all();
}

void EndStep() {
	if (!state || !state->valid) return;
	std::unique_lock lock(state->mutex);
	state->work = false;
	if (state->cancel) SetEvent(state->cancel);
	state->changed.notify_all();
	state->changed.wait(lock, []{ return !state->running; });
}

void Presented() {
	if (!state) return;
	state->last = Clock::now();
	if (state->samples.size() < 262144) state->samples.push_back({state->last, 'F', state->serial, state->tick, 0.f, 0.f});
}

void Shutdown() {
	if (!state) return;
	auto& s = *state;
	{
		std::lock_guard lock(s.mutex);
		s.quit = true;
		if (s.cancel) SetEvent(s.cancel);
		s.changed.notify_all();
	}
	if (s.worker.joinable()) s.worker.join();
	if (s.alarm) CloseHandle(s.alarm);
	if (s.cancel) CloseHandle(s.cancel);
	if (s.context) s.deleteContext(s.context);
	if (s.frame.ready) glDeleteSync(s.frame.ready);
	if (s.released) glDeleteSync(s.released);
	if (s.tex[0]) glDeleteTextures(4, s.tex);
	LOG("[KT1Present] swaps=%u failure=%d checked=%d changed=%d pixels=%d", unsigned(s.samples.size()), s.fail, s.comparisons, s.changedLines, s.changedPixels);
	for (const auto& row: s.samples)
		LOG("[KT1Swap] %lld %c %d %d %.3f %.7f", static_cast<long long>(std::chrono::duration_cast<std::chrono::microseconds>(row.at-s.epoch).count()), row.kind, row.serial, row.tick, row.age, row.movement);
	delete state;
	state = nullptr;
	mode = 0;
	remaining = 0;
}
}
#else
namespace KT1::AsyncView {
	void Target(const float3&, float, float) {}
	void World(const CCamera&, int) {}
	void Overlay(int, int) {}
	void SoftwareCursor() {}
	void Complete() {}
	void BeginStep() {}
	void EndStep() {}
	void Presented() {}
	void Shutdown() {}
}
#endif
