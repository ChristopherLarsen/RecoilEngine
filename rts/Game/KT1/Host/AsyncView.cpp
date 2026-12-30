/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "AsyncView.h"

#if defined(_WIN32) && !defined(HEADLESS)
#include "Game/KT1/Prof/KT1FrameBench.h" // KT1 hook: FrameBench
#include "Game/KT1/Prof/KT1GpuClock.h"
#include "Game/KT1/Core/DrawHost/Pan.h"
#include "Game/KT1/Core/DrawHost/PictureTurn.h"
#include "Game/KT1/Prof/KT1ScopeTimer.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/UniformConstants.h"
#include "Game/Camera.h"
#include "Game/GameSetup.h"
#include "Net/GameServer.h"
#include "ViewerRules.h"
#include "Rendering/Models/VertexData.hpp"
#include "Game/KT1/Core/DrawHost/MeshRefresh.h"
#include "Game/KT1/Core/DrawHost/CameraCourse.h"
#include <map>
#include <string>
#include <cstring>
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/UnitHandler.h"
#include "Rendering/Models/ModelsMemStorage.h"
#include "Game/KT1/Core/IconLexicon/IconState.h"
#include "Game/KT1/Draw/StrategicIcons/IconShaderText.h"
#include <utility>
#include <memory>
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include <windows.h>
#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <vector>

CONFIG(int, KT1LocalMotion).defaultValue(1).minimumValue(0).maximumValue(1).description("Draw extra terrain and model frames on this Windows client during live matches.");
CONFIG(int, KT1SplitEffects).defaultValue(1).minimumValue(0).maximumValue(1).description("Separate world effects from fixed HUD paint during local 3D camera pans.");
CONFIG(int, KT1LocalMotionOnDemand).defaultValue(0).minimumValue(0).maximumValue(1).description("Copy the picture for KT1LocalMotion only while recent simulation steps were long enough to show one in between.");
CONFIG(int, KT1LocalMotionSamples).defaultValue(-2).minimumValue(-2).maximumValue(8).description("In a window with anti-aliasing: samples of the extra pictures KT1LocalMotion draws. -1 as the window, 0 none, -2 no extra pictures there.");
CONFIG(int, KT1LocalMotionCamera).defaultValue(0).minimumValue(0).maximumValue(1).description("The extra pictures of KT1LocalMotion move the camera on while a pan key or the screen edge is held and while the zoom glides.");
CONFIG(int, KT1StepsPerPicture).defaultValue(0).minimumValue(0).maximumValue(3).description("Most simulation steps between two full pictures, on this machine, while KT1LocalMotion can draw pictures during a step. 0 sets no limit.");
CONFIG(int, KT1SmoothCamera).defaultValue(0).minimumValue(0).maximumValue(3).description("KT1LocalMotion with the window's own anti-aliasing, moving the camera too, and at most this many simulation steps between two full pictures. 0: as KT1LocalMotionSamples, KT1LocalMotionCamera and KT1StepsPerPicture say. Can be changed in a match.");
CONFIG(int, KT1AsyncPresent).defaultValue(0).minimumValue(0).maximumValue(9).description("Experimental Windows presentation during simulation. 0 off, 1 measure normal swaps, 2 reproject camera pans and update the software cursor, 3 add sparse pixel checks, 4 redraw the native strategic layer, 5 add pixel checks to 4, 6 replay opaque terrain and models at fixed camera, 7 add geometry diagnostics, 8 translate camera for mesh redraws, 9 add camera diagnostics.");

namespace KT1::AsyncView {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using Time = Clock::time_point;
using Vec4 = std::array<float, 4>;

#include "WindowCopy.inl"

using Icon = Core::IconLexicon::IconInstance;
struct Pose {
	Icon icon;
	Vec4 end;
};
static_assert(sizeof(Pose) == 96);

#include "SceneStream.inl"

struct Snapshot {
	Core::DrawHost::PoseClock clock;
	Time completed{};
	bool strategic = false;
	int moving = 0;
	float base = 1;
	std::vector<Pose> poses;
	int w = 0, h = 0, x = 0, y = 0;
	int samples = 0;   // of the window
	Vec4 shift{}, inverseW{};
	Core::DrawHost::CameraView at;      // the recorded view; its reproject is not used
	Core::DrawHost::PanStep glide{};    // what is left of a requested glide
	Core::DrawHost::CameraCourse course;
	bool translation = false;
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
	Core::DrawHost::PictureTurn turn;
	bool initialized = false;
	std::atomic<bool> ok = false;   // the display thread clears it when a swap fails, also while the main thread runs
	bool valid = false, staged = false;
	int tick = -1, serial = 0, width = 0, height = 0;
	GLuint tex[10] = {};             // 9: with the effects, without the interface (KT1LocalMotionCamera)
	float shownAhead = 0;            // ms along the course; the display thread's until AwaitRead
	WindowCopy::Resolver resolver;   // main context
	int multi = 0;                   // the window's samples
	bool following = false;          // whether tex 9 has its storage
	bool readable = true;            // false: no copy of the window's depth works
	Scene::Frame scene;
	bool record = false;
	int rendered=0, meshTests=0, motionTests=0;
	long long replayDelta=0, replayError=0, motionDelta=0;
	std::vector<unsigned char> reference, composite;
	std::vector<Icon> primary;
	Core::DrawHost::StepNeed need;
	Time presented;          // the main thread's last swap
	bool resting = false;    // this frame makes no copies (KT1LocalMotionOnDemand)
	bool geometry = false;   // whether the last recorded scene could be drawn again (HasGeometry)
	std::string vs, fs;
	unsigned pipeline = 0;
	int audits = 0, different = 0, changedArea = 0;
	int nativeDraws = 0, movingDraws = 0, maxMoving = 0, poseSkips = 0;
	int liveViewer = -1;
	bool liveFull = false;
	GLsync released = nullptr;
	Snapshot frame;
	std::vector<Sample> samples;
	Time epoch, last;
	int fail = 0;
	int comparisons = 0, changedLines = 0, changedPixels = 0;
};
State* state = nullptr;
int mode = 0;
int extraSamples = -2;
int stepsWanted = 0;
bool followCamera = false;
bool coming = false;                 // the course of the view about to be drawn is set
Core::DrawHost::CameraCourse course;
std::unique_ptr<CCamera> ahead;     // the view at its end
bool initialized = false;
bool measure = false;
bool separateEffects = false;
bool onDemand = false;
float3 target = {};
bool translating = false;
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
uniform bool softCursor, moveEffects, travelling, freshDrawn, strategic;
uniform mat4 reproject;
uniform int layer;
uniform sampler2D beforeIcons, afterIcons, opaqueImage, freshScene, effectsImage;
bool different(vec3 a, vec3 b) {return any(greaterThan(abs(a-b),vec3(0.5/255.0)));}
// where the recorded picture holds what is at dst now: the depth there is refined from pixel to pixel
vec2 recorded(vec2 dst) {
	vec2 src = dst;
	for (int i=0;i<3;++i) {
		float z = texture(depthImage,src*0.5+0.5).r*depthRange.x+depthRange.y;
		vec4 clip = reproject*vec4(src,z,1.0);
		src += dst-clip.xy/max(clip.w,1e-6);
	}
	return src;
}
vec3 worldPaint(vec2 p) {return strategic ? texture(beforeIcons,p).rgb : texture(worldImage,p).rgb;}
// what the screen effects added to the world, icons included
vec3 screenPaint(vec2 p) {return texture(effectsImage,p).rgb-(strategic ? texture(afterIcons,p).rgb : texture(worldImage,p).rgb);}
// The camera on its course: everything but the interface moves.
vec3 travelled(vec3 fixedColor) {
	if (different(texture(effectsImage,uv).rgb,fixedColor)) return fixedColor;
	vec2 src = recorded(uv*2.0-1.0);
	bool inside = all(lessThan(abs(src),vec2(1.0)));
	vec2 p = clamp(src*0.5+0.5,vec2(0.0),vec2(1.0));
	if (!freshDrawn) return clamp(worldPaint(p)+screenPaint(p),0.0,1.0);
	vec3 c = texture(freshScene,uv).rgb;
	if (!inside) return c;
	p = (floor(p*vec2(textureSize(worldImage,0)))+0.5)/vec2(textureSize(worldImage,0));
	vec3 painted = worldPaint(p);
	if (different(painted,texture(opaqueImage,p).rgb)) c = painted;
	return clamp(c+screenPaint(p),0.0,1.0);
}
void main() {
	if (layer == 5) {
		// Reapply only the pixels painted between terrain and models. This
		// preserves ground marks under moving units without baking them in.
		ivec2 pixel = ivec2(uv*vec2(textureSize(opaqueImage,0)));   // not gl_FragCoord: this pass may be upside down
		// Only the intervening effect layer uses the previous depth image.
		// Both the ground below and meshes above get new camera transforms.
		if (travelling) {
			vec2 src=recorded(uv*2.0-1.0);
			if (any(greaterThanEqual(abs(src),vec2(1.0)))) discard;
			pixel=ivec2((0.5*src+0.5)*vec2(textureSize(opaqueImage,0)));
		} else if (any(notEqual(shift,vec4(0.0)))) {
			vec2 dst=uv*2.0-1.0, src=dst;
			for (int i=0;i<2;++i) {
				float z=texture(depthImage,src*0.5+0.5).r*depthRange.x+depthRange.y;
				src=dst+(shift.xy-dst*shift.w)*dot(inverseW,vec4(src,z,1.0));
			}
			if (any(greaterThanEqual(abs(src),vec2(1.0)))) discard;
			pixel=ivec2((0.5*src+0.5)*vec2(textureSize(opaqueImage,0)));
		}
		vec3 ground = texelFetch(opaqueImage,pixel,0).rgb;
		vec3 marks = texelFetch(freshScene,pixel,0).rgb;
		if (!different(ground,marks)) discard;
		color = vec4(marks,1.0);
		return;
	}
	vec2 pixels = vec2(textureSize(worldImage,0));
	vec3 world = texture(worldImage,uv).rgb;
	vec3 hud = texture(hudImage,uv).rgb;
	vec3 original = texture(pointerImage,uv).rgb;
	bool hadCursor = softCursor && all(lessThan(abs((uv-origin)*pixels),vec2(96.0)));
	// Retain screen-space overlay pixels. Do not translate labels or UI with terrain.
	vec3 fixedColor = hadCursor ? hud : original;
	color = vec4(fixedColor,1.0);
	if (travelling && layer != 2) {
		color.rgb = travelled(fixedColor);
		vec2 q = uv - pointerDelta;
		if (!strategic && softCursor && all(lessThan(abs((q-origin)*pixels),vec2(96.0))) &&
		    all(greaterThanEqual(q,vec2(0.0))) && all(lessThanEqual(q,vec2(1.0)))) {
			vec3 c = texture(pointerImage,q).rgb;
			if (different(c,texture(hudImage,q).rgb)) color.rgb = c;
		}
		return;
	}
	if (layer == 3 || layer == 4) {
		vec3 overlay = layer == 3 ? texture(beforeIcons,uv).rgb : fixedColor;
		vec3 opaque = texture(opaqueImage,uv).rgb;
		color.rgb = different(opaque,overlay) ? overlay : texture(freshScene,uv).rgb;
		if (moveEffects) {
			// World was captured after particles, before the screen passes.
			// Preserve HUD, screen effects and labels in screen coordinates.
			// Sample only world paint from the previous camera. Uncovered pixels
			// keep the new terrain and mesh rendering.
			if (!different(world,overlay)) {
				color.rgb = texture(freshScene,uv).rgb;
				vec2 dst=uv*2.0-1.0, src=dst;
				for (int i=0;i<2;++i) {
					float z=texture(depthImage,src*0.5+0.5).r*depthRange.x+depthRange.y;
					src=dst+(shift.xy-dst*shift.w)*dot(inverseW,vec4(src,z,1.0));
				}
				if (all(lessThan(abs(src),vec2(1.0)))) {
					ivec2 pixel=ivec2((0.5*src+0.5)*pixels);
					vec3 effects=texelFetch(worldImage,pixel,0).rgb;
					if (different(effects,texelFetch(opaqueImage,pixel,0).rgb)) color.rgb=effects;
				}
			} else {
				color.rgb = overlay;
			}
		}
		if (layer == 4) {
			vec2 q = uv - pointerDelta;
			if (softCursor && all(lessThan(abs((q-origin)*pixels),vec2(96.0))) &&
			    all(greaterThanEqual(q,vec2(0.0))) && all(lessThanEqual(q,vec2(1.0)))) {
				vec3 c = texture(pointerImage,q).rgb;
				if (different(c,texture(hudImage,q).rgb)) color.rgb = c;
			}
		}
		return;
	}
	if (layer == 2) {
		// Preserve every pixel painted after the strategic pass. The
		// original icon pixels are replaced by geometry, never translated.
		bool paint = different(travelling ? texture(effectsImage,uv).rgb : texture(afterIcons,uv).rgb, fixedColor);
		vec2 q = uv - pointerDelta;
		if (softCursor && all(lessThan(abs((q-origin)*pixels),vec2(96.0))) &&
		    all(greaterThanEqual(q,vec2(0.0))) && all(lessThanEqual(q,vec2(1.0)))) {
			vec3 c = texture(pointerImage,q).rgb;
			if (different(c,texture(hudImage,q).rgb)) { color.rgb = c; paint = true; }
		}
		if (!paint) discard;
		return;
	}
	if (layer == 1) color.rgb = texture(beforeIcons,uv).rgb;
	if (!different(world, color.rgb)) {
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
	if (layer == 1) return;
	vec2 q = uv - pointerDelta;
	if (softCursor && all(lessThan(abs((q-origin)*pixels),vec2(96.0))) &&
	    all(greaterThanEqual(q,vec2(0.0))) && all(lessThanEqual(q,vec2(1.0)))) {
		vec3 cursor = texture(pointerImage,q).rgb;
		if (different(cursor,texture(hudImage,q).rgb)) color.rgb = cursor;
	}
}
)";

GLuint Program(const char* vertex, const char* fragment) {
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
	const GLuint p = bound ? Program(vertex, fragment) : 0;
	GLuint icons = 0, mesh = 0, buffers[2] = {};
	unsigned pipeline = 0;
	std::vector<unsigned char> still, advanced;
	Scene::Renderer scene;
	std::vector<unsigned char> initialMesh, nextMesh;
	WindowCopy::PixelReader reader;
	if (p && mode >= 4) {
		constexpr float quad[] = {-1,-1, 1,-1, 1,1, -1,-1, 1,1, -1,1};
		glGenVertexArrays(1, &mesh);
		glBindVertexArray(mesh);
		glGenBuffers(2, buffers);
		glBindBuffer(GL_ARRAY_BUFFER, buffers[0]);
		glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,nullptr);
		glBindBuffer(GL_ARRAY_BUFFER, buffers[1]);
		for (unsigned i=1; i<=6; ++i) {
			glEnableVertexAttribArray(i);
			glVertexAttribDivisor(i,1);
			glVertexAttribPointer(i,4,GL_FLOAT,GL_FALSE,sizeof(Pose),reinterpret_cast<void*>(size_t(i-1)*16));
		}
	}
	GLuint vao = 0;
	if (p) {
		glGenVertexArrays(1, &vao);
		glBindVertexArray(vao);
		glUseProgram(p);
		glUniform1i(glGetUniformLocation(p, "worldImage"), 0);
		glUniform1i(glGetUniformLocation(p, "depthImage"), 1);
		glUniform1i(glGetUniformLocation(p, "hudImage"), 2);
		glUniform1i(glGetUniformLocation(p, "pointerImage"), 3);
		glUniform1i(glGetUniformLocation(p, "beforeIcons"), 4);
		glUniform1i(glGetUniformLocation(p, "afterIcons"), 5);
		glUniform1i(glGetUniformLocation(p, "opaqueImage"), 6);
		glUniform1i(glGetUniformLocation(p, "freshScene"), 7);
		glUniform1i(glGetUniformLocation(p, "effectsImage"), 8);
	}
	std::unique_lock lock(s.turn.mutex);
	s.initialized = true;
	s.ok = (p != 0);
	s.turn.changed.notify_all();
	int serial = -1, px = 0, py = 0;
	float fraction = 0, previous = 1;
	while (s.ok && !s.turn.Quitting()) {
		s.turn.changed.wait(lock, [&]{ return s.turn.Quitting() || s.turn.MayStart(); });
		if (s.turn.Quitting()) break;
		auto& f = s.frame;
		if (serial != s.serial) {
			serial = s.serial;
			px = f.x;
			py = f.y;
			fraction = 0;
			previous = f.base;
			if (f.strategic) {
				if (pipeline != s.pipeline) {
					if (icons) glDeleteProgram(icons);
					icons = Program(s.vs.c_str(), s.fs.c_str());
					pipeline = s.pipeline;
				}
				if (!icons) { s.fail = -9; s.ok = false; break; }
				glBindBuffer(GL_ARRAY_BUFFER, buffers[1]);
				glBufferData(GL_ARRAY_BUFFER, f.poses.size()*sizeof(Pose), f.poses.data(), GL_STREAM_DRAW);
			}
		}
		while (s.turn.MayStart()) {
			// Windows condition-variable timeouts may overshoot by an entire
			// scheduler tick. Keep the timer private and cancellable at step end.
			const auto deadline = s.last + (mode>=6 ? 10ms : (mode >= 4 ? 12ms : 14ms));
			const auto remainingNs = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - Clock::now()).count();
			if (remainingNs > 0) {
				LARGE_INTEGER due{};
				due.QuadPart = -(remainingNs + 99) / 100;
				if (s.alarm && s.cancel && SetWaitableTimer(s.alarm, &due, 0, nullptr, nullptr, FALSE)) {
					HANDLE events[] = {s.cancel, s.alarm};
					lock.unlock();
					const DWORD wake = WaitForMultipleObjects(2, events, FALSE, 40);
					lock.lock();
					if (wake != WAIT_OBJECT_0 + 1 || !s.turn.MayStart()) break;
				} else if (s.turn.changed.wait_until(lock, deadline, [&]{ return !s.turn.MayStart(); })) {
					break;
				}
			}
			s.turn.Start(lock);
			const auto now = Clock::now();
			const float age = std::chrono::duration<float, std::milli>(now-f.captured).count();
			const bool rides = f.course.on;
			const float t = rides ? std::clamp(age, 0.f, f.course.LENGTH_MS) : Core::DrawHost::PanFraction(age, f.left, f.exponent);
			POINT cursor = {f.x, f.y};
			if (f.cursor && (!GetCursorPos(&cursor) || !ScreenToClient(s.window, &cursor)
				|| cursor.x < 0 || cursor.x >= f.w || cursor.y < 0 || cursor.y >= f.h))
				cursor = {f.x, f.y};
			const bool moved = cursor.x != px || cursor.y != py;
			const bool pan = t != fraction;
			const float pose = (f.strategic || (mode>=6 && s.scene.sealed)) ? f.clock.Sample(std::chrono::duration<float,std::milli>(now-f.completed).count()) : 1.f;
			Core::DrawHost::CameraView next;
			auto glide=f.glide;
			for (auto& x:glide) x*=t;
			const auto bytes=s.scene.ubo[0].size;
			const bool movable = bytes>=GLint64(sizeof(UniformMatricesBuffer)) && bytes<=1048576;
			const bool travel = movable && pan && (rides || (f.translation && Core::DrawHost::SafePan(glide)));
			if (rides) next = Core::DrawHost::MoveView(f.at,f.course.at[0],f.course.At(t));
			else if (travel) {
				next = f.at;
				for (int k=0;k<3;++k) next.eye[k]+=glide[k];
				next.view=Core::DrawHost::ShiftView(f.at.view,glide);
				next.vp=Core::DrawHost::ShiftView(f.at.vp,glide);
				next.viewInv=Core::DrawHost::ShiftInverse(f.at.viewInv,glide);
				next.vpInv=Core::DrawHost::ShiftInverse(f.at.vpInv,glide);
			}
			const bool geometry = mode>=6 && Core::DrawHost::MeshRefresh(!s.scene.patches.empty(),s.scene.unitCount,
				s.scene.sealed && f.clock.smooth,rides ? movable : (f.left<=0 || travel),previous,pose,rides);
			const bool animate = geometry || (f.strategic && f.moving && pose > previous);
			RECT size;
			const bool visible = age < (rides ? f.course.LENGTH_MS : 150.f) && GetClientRect(s.window, &size) && size.right == f.w && size.bottom == f.h && !IsIconic(s.window);
			if (visible && (pan || moved || animate)) {
				glWaitSync(f.ready, 0, GL_TIMEOUT_IGNORED);
				const bool timed = FrameBench::Wants(FrameBench::Gpu);
				if (timed) GpuClock::Begin("Extra picture");
				glViewport(0, 0, f.w, f.h);
				for (int i = 0; i < (f.strategic ? 6 : 4); ++i) {
					glActiveTexture(GL_TEXTURE0+i);
					glBindTexture(GL_TEXTURE_2D, s.tex[i]);
				}
				if (rides) {
					s.shownAhead = t;
					glActiveTexture(GL_TEXTURE8);
					glBindTexture(GL_TEXTURE_2D, s.tex[9]);
					glUniformMatrix4fv(glGetUniformLocation(p, "reproject"), 1, GL_FALSE, next.reproject.data());
				}
				glUniform1i(glGetUniformLocation(p, "strategic"), f.strategic);
				Vec4 delta = f.shift;
				for (auto& x: delta) x *= rides ? 0.f : t;
				glUniform4fv(glGetUniformLocation(p, "shift"), 1, delta.data());
				glUniform4fv(glGetUniformLocation(p, "inverseW"), 1, f.inverseW.data());
				glUniform2f(glGetUniformLocation(p, "depthRange"), f.zeroOne ? 1.f : 2.f, f.zeroOne ? 0.f : -1.f);
				glUniform2f(glGetUniformLocation(p, "origin"), float(f.x)/f.w, 1.f-float(f.y)/f.h);
				glUniform2f(glGetUniformLocation(p, "pointerDelta"), float(cursor.x-f.x)/f.w, float(f.y-cursor.y)/f.h);
				glUniform1i(glGetUniformLocation(p, "softCursor"), f.cursor);
				const bool compareMesh = geometry && f.check && (mode==7 || mode==9) && !s.reference.empty() && previous==f.base;
				bool drawn = false;
				const auto render = [&](float at,bool advance,bool diagnostics=false,bool standing=false) {
					const Vec4 zero{};
					glUniform1i(glGetUniformLocation(p,"travelling"),rides && (advance || standing));
					if (geometry && travel)
						glUniform4fv(glGetUniformLocation(p,"shift"),1,(advance ? delta : zero).data());
					if (geometry) {
						drawn = scene.Draw(s.scene,f.w,f.h,extraSamples<0 ? f.samples : std::min(extraSamples,f.samples),at,f.zeroOne,(advance && travel ? &next : nullptr),[&] {
							glDisable(GL_DEPTH_TEST);
							glDisable(GL_CULL_FACE);
							glBindVertexArray(vao);
							glUseProgram(p);
							glActiveTexture(GL_TEXTURE1);
							glBindSampler(1,0);
							glBindTexture(GL_TEXTURE_2D,s.tex[1]);
							for (int i=6; i<8; ++i) {
								glActiveTexture(GL_TEXTURE0+i);
								glBindSampler(i,0);
								glBindTexture(GL_TEXTURE_2D,s.tex[i+1]);
							}
							glUniform1i(glGetUniformLocation(p,"layer"),5);
							glDrawArrays(GL_TRIANGLES,0,3);
							glEnable(GL_DEPTH_TEST);
						});
						if (compareMesh && drawn && !diagnostics) {
							auto& pixels = at==f.base ? initialMesh : nextMesh;
							pixels.resize(1024*512*4);
							glBindFramebuffer(GL_READ_FRAMEBUFFER,scene.target);
							glReadPixels((f.w-1024)/2,(f.h-512)/2,1024,512,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
							glBindFramebuffer(GL_READ_FRAMEBUFFER,0);
						}
						glBindFramebuffer(GL_FRAMEBUFFER,0);
						glUseProgram(p);
						glBindVertexArray(vao);
						for (int i=0;i<8;++i) {
							glActiveTexture(GL_TEXTURE0+i);
							glBindTexture(GL_TEXTURE_2D,i==7 ? scene.color : s.tex[i]);
						}
						if (rides) {
							glActiveTexture(GL_TEXTURE8);
							glBindSampler(8,0);
							glBindTexture(GL_TEXTURE_2D,s.tex[9]);
						}
					}
					glUniform1i(glGetUniformLocation(p, "freshDrawn"), drawn);
					glUniform1i(glGetUniformLocation(p, "moveEffects"), separateEffects && drawn && travel && advance && !f.strategic);
					glUniform1i(glGetUniformLocation(p, "layer"), drawn ? (f.strategic ? 3 : 4) : (f.strategic ? 1 : 0));
					glDrawArrays(GL_TRIANGLES, 0, 3);
					if (f.strategic) {
						glBindVertexArray(mesh);
						glUseProgram(icons);
						glUniformMatrix4fv(glGetUniformLocation(icons,"camView"),1,GL_FALSE,(rides && advance ? next.view : f.at.view).data());
						glUniformMatrix4fv(glGetUniformLocation(icons,"camProj"),1,GL_FALSE,(rides && advance ? next.proj : f.at.proj).data());
						glUniform2f(glGetUniformLocation(icons,"viewSize"),float(f.w),float(f.h));
						glUniform4fv(glGetUniformLocation(icons,"panClip"),1,(advance || !geometry ? delta : zero).data());
						glUniform1f(glGetUniformLocation(icons,"phase"),at);
						glEnable(GL_BLEND);
						glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
						glDrawArraysInstanced(GL_TRIANGLES,0,6,GLsizei(f.poses.size()));
						glDisable(GL_BLEND);
						glBindVertexArray(vao);
						glUseProgram(p);
						glUniform1i(glGetUniformLocation(p,"layer"),2);
						glDrawArrays(GL_TRIANGLES,0,3);
					}
				};
				// Diagnostic only. Hold camera, cursor and all textures fixed, and
				// compare the same pass at the previous and current pose. Neither
				// the reference draw nor its pixels leave this context.
				const bool audit = f.check && animate && mode == 5 && f.w >= 1024 && f.h >= 512;
				auto sample = [&](std::vector<unsigned char>& pixels) {
					pixels.resize(1024*512*4);
					reader.Read((f.w-1024)/2,(f.h-512)/2,1024,512,f.samples,pixels.data());
				};
				if (audit || compareMesh) {
					render(previous,false);
					sample(still);
				}
				if (compareMesh && rides && s.composite.size()==still.size()) {
					// The course's own pass with the camera where it was: the recorded picture again, effects and interface included.
					constexpr std::array<float,16> same{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
					glUniformMatrix4fv(glGetUniformLocation(p,"reproject"),1,GL_FALSE,same.data());
					render(previous,false,true,true);
					sample(advanced);
					glUniformMatrix4fv(glGetUniformLocation(p,"reproject"),1,GL_FALSE,next.reproject.data());
					int apart=0, severe=0, pinned=0;
					for (size_t i=0; i<advanced.size(); i+=4) {
						int d=0;
						for (int c=0;c<3;++c) d=std::max(d,std::abs(int(advanced[i+c])-int(s.composite[i+c])));
						apart+=d>2; severe+=d>16;
					}
					render(pose,true,true);
					sample(advanced);
					for (size_t i=0; i<advanced.size(); i+=4) pinned+=std::equal(advanced.begin()+i,advanced.begin()+i+3,s.composite.begin()+i);
					LOG("[KT1Course] tick=%d ahead=%.1f diff=%d severe=%d unmoved=%d",s.tick,t,apart,severe,pinned);
				}
				if (compareMesh && travel) {
					// Isolate displacement with the model phase held fixed.
					render(previous,true,true);
					sample(advanced);
					int shifted=0;
					for (size_t i=0; i<still.size(); i+=4) {
						for (int c=0;c<3;++c) {
							if (std::abs(int(still[i+c])-int(advanced[i+c]))>2) { ++shifted; break; }
						}
					}
					LOG("[KT1Travel] tick=%d dx=%.5f dy=%.5f dz=%.5f changed=%d",s.tick,next.eye[0]-f.at.eye[0],next.eye[1]-f.at.eye[1],next.eye[2]-f.at.eye[2],shifted);
				}
				render(pose,true);
				if (drawn) {
					++s.rendered;
					previous=pose;
					if (compareMesh && initialMesh.size()==nextMesh.size() && initialMesh.size()==s.reference.size()) {
						int delta=0, motion=0;
						long long error=0;
						for (size_t i=0;i<initialMesh.size();i+=4) {
							int d=0,m=0;
							for (int c=0;c<3;++c) {
								const int e=std::abs(int(initialMesh[i+c])-int(s.reference[i+c]));
								d=std::max(d,e); error+=e;
								m=std::max(m,std::abs(int(initialMesh[i+c])-int(nextMesh[i+c])));
							}
							delta+=d>2; motion+=m>2;
						}
						++s.meshTests; s.motionTests+=motion>0;
						s.replayDelta+=delta; s.replayError+=error; s.motionDelta+=motion;
						if (s.composite.size()==still.size()) {
							sample(advanced);
							long long absolute=0;
							int different=0, severe=0, worst=0, moved=0;
							for (size_t i=0; i<still.size(); i+=4) {
								int d=0,m=0;
								for (int c=0;c<3;++c) {
									const int e=std::abs(int(still[i+c])-int(s.composite[i+c]));
									d=std::max(d,e); absolute+=e;
									m=std::max(m,std::abs(int(still[i+c])-int(advanced[i+c])));
								}
								different+=d>2; severe+=d>16; moved+=m>2; worst=std::max(worst,d);
							}
							LOG("[KT1Image] tick=%d diff=%d abs=%lld severe=%d max=%d moved=%d opaque=%d",s.tick,different,absolute,severe,worst,moved,delta);
						}
					}
				}
				if (audit) {
					sample(advanced);
					int changes = 0;
					for (size_t i=0; i<still.size(); i+=4) {
						for (size_t c=0; c<3; ++c) {
							if (std::abs(int(still[i+c])-int(advanced[i+c]))>1) { ++changes; break; }
						}
					}
					++s.audits;
					s.different += changes > 0;
					s.changedArea += changes;
				}
				if (f.strategic) {
					++s.nativeDraws;
					s.movingDraws += animate;
					s.maxMoving = std::max(s.maxMoving, f.moving);
					previous = pose;
				}
				if (f.check && (pan || animate)) {
					decltype(f.pixels) result{};
					reader.Read((f.w-128)/2,f.h/2,128,1,f.samples,result.data());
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
				if (timed) GpuClock::End();
				if (s.released) glDeleteSync(s.released);
				s.released = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
				glFlush();
				const GLenum err = glGetError();
				const bool fenced = Core::DrawHost::HandOver(s.turn, s.released);   // the swap may take milliseconds and reads only the window
				if (err != GL_NO_ERROR || !fenced || !::SwapBuffers(s.dc)) {
					s.fail = err ? int(err) : -1;
					glFinish();
					s.turn.Shown(lock);
					s.ok = false;
					break;
				}
				s.last = Clock::now();
				const char kind = drawn ? (travel ? 'H' : 'G') : (animate ? (pan ? 'B' : 'I') : (pan ? 'P' : 'C'));
				FrameBench::Extra(kind, s.tick, now, s.last, age);
				if (rides) FrameBench::Camera('x', s.last, next.eye[0], next.eye[1], next.eye[2], f.course.At(t).fov);
				if (timed) GpuClock::PictureEnd('x', FrameBench::Us(s.last));
				if (measure && s.samples.size() < 262144) s.samples.push_back({s.last, kind, serial, s.tick, age, animate ? pose : t});
				fraction = t;
				px = cursor.x;
				py = cursor.y;
				s.turn.Shown(lock);
			} else {
				s.turn.Shown(lock);
				s.turn.changed.wait_for(lock, 3ms, [&]{ return !s.turn.MayStart(); });
			}
		}
	}
	lock.unlock();
	if (p) {
		scene.Destroy();
		reader.Destroy();
		if (mesh) {
			glDeleteVertexArrays(1, &mesh);
			glDeleteBuffers(2, buffers);
		}
		if (icons) glDeleteProgram(icons);
		glDeleteVertexArrays(1, &vao);
		glDeleteProgram(p);
	}
	if (bound) GpuClock::Free();
	if (bound) s.bindContext(nullptr, nullptr);
}

// Not while the display thread reads a scene.
void ReadSettings() {
	const bool smooth = configHandler->GetInt("KT1SmoothCamera") != 0;
	extraSamples = smooth ? -1 : configHandler->GetInt("KT1LocalMotionSamples");
	followCamera = mode >= 8 && (smooth || configHandler->GetInt("KT1LocalMotionCamera") != 0);
}

void Init() {
	initialized = true;
	const int probe = configHandler->GetInt("KT1AsyncPresent");
	const bool enabled = configHandler->GetInt("KT1LocalMotion") != 0;
	const bool replay = (gameSetup && (gameSetup->hostDemo || gameSetup->numDemoPlayers > 0)) ||
		(gameServer && gameServer->GetDemoReader());
	mode = Core::DrawHost::Presentation(probe, enabled, replay);
	measure = probe != 0;
	separateEffects = configHandler->GetInt("KT1SplitEffects") != 0;
	ReadSettings();
	onDemand = probe == 0 && configHandler->GetInt("KT1LocalMotionOnDemand") != 0;
	LOG("[KT1Motion] option=%d layers=%d effective=%d ondemand=%d camera=%d", int(enabled), int(separateEffects), mode, int(onDemand), int(followCamera));
	if (mode == 0) return;
	state = new State;
	State& s = *state;
	s.epoch = s.last = s.presented = Clock::now();
	if (measure) s.samples.reserve(32768);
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
	const int attrs[] = {0x2091, mode >= 4 ? 4 : 3, 0x2092, 3, 0x9126, 2, 0};
	if (!create || !(s.context = create(s.dc, currentContext(), attrs))) { s.fail = -3; return; }
	using CreateTimer = HANDLE (WINAPI*)(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD);
	auto createTimer = reinterpret_cast<CreateTimer>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreateWaitableTimerExW"));
	if (createTimer) s.alarm = createTimer(nullptr, nullptr, 2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_MODIFY_STATE | SYNCHRONIZE);
	s.cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	LOG("[KT1Present] precise=%d", int(s.cancel && s.alarm));
	s.worker = std::thread(Run, state);
	std::unique_lock lock(s.turn.mutex);
	s.turn.changed.wait(lock, [&]{ return s.initialized; });
	if (!s.ok) s.fail = -4;
	LOG("[KT1Present] shared=%d failure=%d", int(s.ok), s.fail);
}

void Copy(State& s, int i) {
	if (s.multi > 0) { s.resolver.Copy(s.tex[i], i == 1, s.width, s.height); return; }
	GLint saved;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &saved);
	glBindTexture(GL_TEXTURE_2D, s.tex[i]);
	glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, s.width, s.height);
	glBindTexture(GL_TEXTURE_2D, saved);
}

void Allocate(State& s, int w, int h) {
	if (s.tex[0]) glDeleteTextures(10, s.tex);
	glGenTextures(10, s.tex);
	GLint saved, unpack;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &saved);
	glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
	for (int i = 0; i < (mode >= 6 ? (followCamera ? 10 : 9) : (mode >= 4 ? 6 : 4)); ++i) {
		glBindTexture(GL_TEXTURE_2D, s.tex[i]);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, i == 0 ? GL_LINEAR : GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, i == 0 ? GL_LINEAR : GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, i == 1 ? GL_DEPTH_COMPONENT24 : GL_RGBA8, w, h, 0,
			i == 1 ? GL_DEPTH_COMPONENT : GL_RGBA, i == 1 ? GL_UNSIGNED_INT : GL_UNSIGNED_BYTE, nullptr);
	}
	s.readable = s.multi == 0 || s.resolver.FitDepth(s.tex[1], w, h);
	glBindTexture(GL_TEXTURE_2D, saved);
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
	s.width = w;
	s.height = h;
}
} // namespace

void Target(const float3& pos, float remainingMs, float power,bool translation) {
	translating = translation;
	target = pos;
	remaining = remainingMs;
	exponent = power;
}

void World(const CCamera& view, int tick) {
	if (!initialized) Init();
	if (state) { state->tick = tick; ++state->serial; }
	if (!state || !state->ok) return;
	Prof::ScopeTimer timer("KT1::AsyncView::World");
	auto& s = *state;
	s.valid = s.staged = false;
	const int w = globalRendering->viewSizeX, h = globalRendering->viewSizeY;
	GLint src = 0, samples = 0;
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &src);
	glGetIntegerv(GL_SAMPLES, &samples);
	if (src || (samples && extraSamples < -1) || w <= 0 || h <= 0 || globalRendering->dualScreenMode || !globalRendering->active) {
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
	if (w != s.width || h != s.height || samples != s.multi || followCamera != s.following) {
		s.following = followCamera;
		s.multi = samples;
		Allocate(s, w, h);
		LOG("[KT1Present] surface %dx%d samples=%d extra=%d depth=%x readable=%d", w, h, samples, extraSamples, s.resolver.depthFormat, int(s.readable));
	}
	if (!s.readable) return;
	f.w = w; f.h = h; f.samples = samples;
	f.captured = Clock::now();
	f.strategic = false;
	if (mode >= 4) {
		if (f.clock.tick != tick) {
			const float elapsed = std::chrono::duration<float,std::milli>(f.captured - f.completed).count();
			f.clock.Next(tick, elapsed, !gs->paused && s.liveViewer == gu->myAllyTeam && s.liveFull == gu->spectatingFullView, stepsWanted);
			f.completed = f.captured;
		}
		if (gs->paused || s.liveViewer != gu->myAllyTeam || s.liveFull != gu->spectatingFullView) f.clock.smooth = false;
		s.liveViewer = gu->myAllyTeam;
		s.liveFull = gu->spectatingFullView;
		std::copy_n(view.GetViewMatrix().m,16,f.at.view.begin());
		std::copy_n(view.GetProjectionMatrix().m,16,f.at.proj.begin());
	}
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
	f.translation = mode>=8 && translating && f.left>0;
	// the course is of this view: nothing moved the camera since, and no glide is under way
	f.course = course;
	f.course.on = coming && f.left<=0 && !gs->paused && (float3(course.at[0].eye.data())-view.GetPos()).SqLength()<1e-4f;
	s.shownAhead = 0;
	if (f.translation || f.course.on) {
		f.at.eye={view.GetPos().x,view.GetPos().y,view.GetPos().z};
		f.glide={delta.x,delta.y,delta.z};
		std::copy_n(m,16,f.at.vp.begin());
		std::copy_n(view.GetViewMatrixInverse().m,16,f.at.viewInv.begin());
		std::copy_n(view.GetProjectionMatrixInverse().m,16,f.at.projInv.begin());
		std::copy_n(inv,16,f.at.vpInv.begin());
	}
	remaining = 0;
	if (s.resting) return;   // not staged: no icon poses, no pointer and no fence either
	if (f.left > 0 || f.course.on) {
		// Only a camera on the move looks up the world paint and its depth: with no shift the shader's lookup ends at the
		// pixel it started from, whatever these two hold.
		Copy(s, 0);
		Copy(s, 1);
	}
	s.staged = true;
}

float TakeShown() {
	coming = false;
	if (!state || !followCamera) return 0;
	return std::exchange(state->shownAhead, 0.f);   // SceneOpen has waited for the display thread's last picture
}
bool WantsCourse() { return followCamera && state && state->ok && !gs->paused; }
void Course(const Core::DrawHost::CameraCourse& next, const CCamera& view) {
	course = next;
	coming = next.on;
	if (!coming) return;
	if (!ahead) ahead = std::make_unique<CCamera>(CCamera::CAMTYPE_VISCUL, CCamera::PROJTYPE_PERSP);   // this type tells no other camera
	const auto& end = next.at.back();
	ahead->CopyState(&view);
	ahead->SetPos(float3(end.eye.data()));
	ahead->SetRot(float3(end.pitch, end.heading, 0.f));
	ahead->SetVFOV(end.fov);
	ahead->UpdateFrustum();
}
bool ComesIntoView(const float3& middle, float radius) { return coming && ahead->InView(middle, radius); }
bool ComesIntoView(const AABB& box) { return coming && ahead->InView(box); }
const CCamera* Ahead() { return coming ? ahead.get() : nullptr; }
void Effects() {
	if (!state || !state->staged || !state->frame.course.on) return;
	Copy(*state, 9);
}
// Producer side. Only value types cross the step boundary. Never dereference a
// unit or use mutable simulation-owned OpenGL buffers on the display thread.

// All entry points below run on the engine thread between presentations.
float ModelPhase(int tick,float normal) {
	if (mode < 6 || !state || !state->ok || !globalRendering->active) return normal;
	auto& s=*state;
	auto& f=s.frame;
	const auto now=Clock::now();
	if (f.clock.tick!=tick) {
		const float ms=std::chrono::duration<float,std::milli>(now-f.completed).count();
		f.clock.Next(tick,ms,!gs->paused && s.liveViewer==gu->myAllyTeam && s.liveFull==gu->spectatingFullView,stepsWanted);
		f.completed=now;
	}
	f.base=f.clock.Sample(std::chrono::duration<float,std::milli>(now-f.completed).count());
	return f.clock.smooth && !gs->paused ? f.base : normal;
}

void SceneStart() {
	if (mode < 6 || !state || !state->ok) return;
	auto& s=*state;
	auto& f=s.scene;
	f.Reset();
	s.record = false;
	s.resting = onDemand && s.geometry && !s.need.Needed();
	if (s.resting) return;
	// Terrain and models are drawn again only between two consecutive ticks (MeshRefresh). ModelPhase has set this frame's
	// clock, and from here on it can only stop being smooth. HasGeometry paces the steps, and its answer may be what makes the
	// ticks consecutive again: until it has been yes, every scene is recorded.
	const auto& clock = s.frame.clock;
	if (s.geometry && clock.tick == gs->frameNum && !clock.smooth) return;
	s.geometry = false;
	GLint src=0, samples=0;
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&src);
	glGetIntegerv(GL_SAMPLES,&samples);
	f.failed = src || samples != s.multi || !s.readable || (samples && extraSamples < -1) || !s.tex[0] || globalRendering->dualScreenMode ||
		!globalRendering->active || s.width!=globalRendering->viewSizeX || s.height!=globalRendering->viewSizeY;
	if (!f.failed && s.released) {
		glWaitSync(s.released,0,GL_TIMEOUT_IGNORED);
		glDeleteSync(s.released);
		s.released=nullptr;
	}
	s.record = !f.failed;
}
void Terrain(int count) {
	if (mode < 6 || !state || !state->record || count<=0) return;
	Prof::ScopeTimer timer("KT1::AsyncView::Terrain");
	auto& f=state->scene;
	if (f.failed || f.opaque) return;
	GLint source=0, dst=0;
	glGetIntegerv(GL_CURRENT_PROGRAM,&source);
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&dst);
	if (!source) return;
	if (dst && glGetFragDataLocation(source,"fragData[5]")!=5) return;
	if (f.patches.empty()) {
		if (!f.Capture(f.ground,source)) return;
		glGetFloatv(GL_PROJECTION_MATRIX,f.proj.data());
		glGetFloatv(GL_MODELVIEW_MATRIX,f.view.data());
		glGetFloatv(GL_FOG_COLOR,f.fog.data());
		glGetFloatv(GL_COLOR_CLEAR_VALUE,f.clear.data());
		glGetFloatv(GL_FOG_START,&f.fogStart);
		glGetFloatv(GL_FOG_END,&f.fogEnd);
		glGetFloatv(GL_FOG_DENSITY,&f.density);
	}
	Scene::Patch p{};
	glGetVertexAttribiv(0,GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING,&p.vertices);
	glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING,&p.indices);
	GLint active=0;
	glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
	glActiveTexture(GL_TEXTURE0);
	glGetIntegerv(GL_TEXTURE_BINDING_2D,&p.texture);
	glActiveTexture(active);
	const GLint square=glGetUniformLocation(source,"texSquare");
	if (square>=0) glGetUniformiv(source,square,p.square);
	p.count=count;
	if (p.vertices && p.indices) f.patches.push_back(p);
	else f.failed=true;
}
void AfterGround() {
	if (mode < 6 || !state || !state->record || state->scene.failed || state->scene.patches.empty()) return;
	GLint fb=0;
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&fb);
	if (fb) return;
	Copy(*state,7);
	state->scene.marks=true;
}
void Opaque(bool active) {
	if (mode < 6 || !state || !state->record) return;
	Prof::ScopeTimer timer("KT1::AsyncView::Opaque");
	auto& s=*state;
	auto& f=s.scene;
	f.opaque=active;
	if (active) {
		if (f.marks) {
			GLint fb=0;
			glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&fb);
			if (!fb) Copy(s,8);
			else f.marks=false;
		}
		return;
	}
	s.record=false;
	GLint fb=0;
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&fb);
	if (!f.failed && !fb && f.used && !f.patches.empty()) {
		Copy(s,6);
		s.reference.clear();
		if ((mode==7 || mode==9) && (s.serial+1)%37==0 && s.width>=1024 && s.height>=512) {
			GLint pack=0,row=0,x=0,y=0;
			glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&pack);
			glGetIntegerv(GL_PACK_ROW_LENGTH,&row);
			glGetIntegerv(GL_PACK_SKIP_PIXELS,&x);
			glGetIntegerv(GL_PACK_SKIP_ROWS,&y);
			if (!pack && !row && !x && !y) {
				s.reference.resize(1024*512*4);
				s.resolver.reader.Read((s.width-1024)/2,(s.height-512)/2,1024,512,s.multi,s.reference.data());
			}
		}
		f.sealed=true;
		s.geometry = f.unitCount > 0;
	}
	if ((mode==7 || mode==9) && (s.serial%180)==0)
		LOG("[KT1Geometry] tick=%d patches=%u batches=%u instances=%d params=%lld failed=%d sealed=%d",
			s.tick,unsigned(f.patches.size()),unsigned(f.used),f.unitCount,(long long)f.ubo[1].size,int(f.failed),int(f.sealed));
}
void Models(const SDrawElementsIndirectCommand* draws, unsigned nd, const SInstanceData* instances, unsigned ni) {
	if (mode < 6 || !state || !state->record || nd==0 || ni==0) return;
	auto& f=state->scene;
	if (!f.opaque || f.failed) return;
	Prof::ScopeTimer timer("KT1::AsyncView::Models");
	GLint src=0, dst=0;
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&dst);
	glGetIntegerv(GL_CURRENT_PROGRAM,&src);
	if (dst || !src) return;
	if (!f.used) {
		for (int i=0; i<2; ++i) {
			f.ubo[i].Read(GL_UNIFORM_BUFFER,i);
			f.ssbo[i].Read(GL_SHADER_STORAGE_BUFFER,i);
		}
		glGetVertexAttribiv(0,GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING,&f.vertices);
		glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING,&f.indices);
		for (auto& range:f.ubo) if (range.id && !range.size) {
			GLint prev=0;
			glGetIntegerv(GL_COPY_READ_BUFFER_BINDING,&prev);
			glBindBuffer(GL_COPY_READ_BUFFER,range.id);
			glGetBufferParameteri64v(GL_COPY_READ_BUFFER,GL_BUFFER_SIZE,&range.size);
			glBindBuffer(GL_COPY_READ_BUFFER,prev);
		}
		if (!f.vertices || !f.indices || !f.ubo[0].id || !f.ubo[1].id || !f.ssbo[0].id || !f.ssbo[1].id ||
			f.ubo[1].size<32 || f.ubo[1].size>1048576) { f.failed=true; return; }
	}
	if (f.models.size()==f.used) f.models.emplace_back();
	auto& b=f.models[f.used];
	if (!f.Capture(b.material,src)) return;
	b.draws.assign(draws,draws+nd);
	b.instances.assign(instances,instances+ni);
	if (!Core::DrawHost::ValidInstances(b.draws,b.instances.size())) { f.failed=true; return; }
	++f.used;
	f.unitCount+=int(ni);
}


void InvalidateIcons() {
	if (!state) return;
	std::lock_guard lock(state->turn.mutex);   // the display thread compiles from it under the same lock
	state->vs.clear();
}
const Icon* BeginIcons(const Core::IconLexicon::IconState& data, const Core::IconLexicon::IconConfig& config) {
	if (mode < 4 || !state || !state->staged || data.instances.empty() || data.instances.size() != data.order.size()) return nullptr;
	auto& s = *state;
	auto& f = s.frame;
	if (!f.clock.smooth || f.strategic) return nullptr;
	GLint src = 0;
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &src);
	if (src != 0) { ++s.poseSkips; return nullptr; }
	if (s.vs.empty()) {
		const auto block = Icons::UnitBlock();
		auto shader = Icons::VertexSource(config);
		const std::string anchor = "wpos.w > 0.5 ? wpos.xyz : uni[uint(rect.y + 0.5)].drawPos.xyz";
		if (block.empty() || shader.find(block) == std::string::npos || shader.find(anchor) == std::string::npos) return nullptr;
		Icons::Replace(shader,block,"layout(location=6) in vec4 endpoint; uniform float phase; uniform vec4 panClip;");
		Icons::Replace(shader,anchor,"mix(wpos.xyz,endpoint.xyz,phase)");
		Icons::Replace(shader,"if (cp.w <=", "cp -= panClip; if (cp.w <=");
		s.vs = std::move(shader);
		s.fs = Icons::FragmentSource(config,"","");
		++s.pipeline;
	}
	f.poses.resize(data.instances.size());
	s.primary.resize(data.instances.size());
	f.moving = 0;
	if (mode < 6) f.base = f.clock.Sample(std::chrono::duration<float,std::milli>(f.captured-f.completed).count());
	for (size_t i=0; i<data.instances.size(); ++i) {
		auto& pose = f.poses[i];
		auto& icon = pose.icon;
		icon = data.instances[i];
		if (icon.world[3] > 0.5f || icon.width <= 0 || icon.height <= 0) {
			// Radar contacts already carry the authorized, error-shifted
			// position. Do not resolve an id or infer a velocity for them.
			pose.end = {icon.world[0],icon.world[1],icon.world[2],1};
			s.primary[i] = icon;
			continue;
		}
		const CUnit* u = unitHandler.GetUnit(data.order[i]);
		if (!u || !ViewerRules::InSight(*u) || float(std::as_const(modelUniformsStorage).GetObjOffset(u)) != icon.unitSlot) {
			++s.poseSkips;
			return nullptr;
		}
		// No interpolation through fog or transport changes. Enemy icons
		// use only the position currently available to the native painter.
		float3 from = u->drawPos, to = from;
		if (ViewerRules::ReadsAsAlly(*u) && !u->GetTransporter()) {
			from = u->GetDrawPos(0.f);
			to = u->GetDrawPos(1.f);
			if ((to-from).SqLength() > 4096.f) from = to; // presentation guard against teleport streaks
		}
		icon.world[0] = from.x; icon.world[1] = from.y; icon.world[2] = from.z; icon.world[3] = 1;
		pose.end = {to.x,to.y,to.z,1};
		s.primary[i] = icon;
		for (int k=0; k<3; ++k) s.primary[i].world[k] = icon.world[k]*(1-f.base) + pose.end[k]*f.base;
		f.moving += icon.fade < 1 && (to-from).SqLength() > 0.000001f;
	}
	Copy(s,4);
	return s.primary.data();
}
void EndIcons() {
	Copy(*state,5);
	state->frame.strategic = true;
}

void Overlay(int x, int y) {
	if (!state || !state->staged) return;
	Prof::ScopeTimer timer("KT1::AsyncView::Overlay");
	state->frame.x = x;
	state->frame.y = y;
}
// called right before the pointer is painted: the picture without it is needed only then
void SoftwareCursor() {
	if (!state || !state->staged) return;
	Copy(*state, 2);
	state->frame.cursor = true;
}
void Complete() {
	if (!state || !state->staged) return;
	Prof::ScopeTimer timer("KT1::AsyncView::Complete");
	auto& s = *state;
	s.staged = false;
	Copy(s, 3);
	s.frame.check = (mode == 3 || mode == 5 || (mode==7 || mode==9)) && s.serial % (mode >= 5 ? 37 : 13) == 0 && s.width >= 128;
	if (s.frame.check) {
		// A small slice of the actual window, never read during timing trials.
		GLint pack, row, skipX, skipY;
		glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
		glGetIntegerv(GL_PACK_ROW_LENGTH, &row);
		glGetIntegerv(GL_PACK_SKIP_PIXELS, &skipX);
		glGetIntegerv(GL_PACK_SKIP_ROWS, &skipY);
		if (!pack && !row && !skipX && !skipY)
			s.resolver.reader.Read((s.width-128)/2, s.height/2, 128, 1, s.multi, s.frame.pixels.data());
		else
			s.frame.check = false;
	}
	if ((mode==7 || mode==9) && s.frame.check && s.scene.sealed && !s.reference.empty()) {
		s.composite.resize(s.reference.size());
		s.resolver.reader.Read((s.width-1024)/2,(s.height-512)/2,1024,512,s.multi,s.composite.data());
	}
	s.frame.ready = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
	glFlush();
	s.valid = s.frame.ready != nullptr;

}

// Main thread only, also while a picture is on its way: apart from ok, only the main thread writes what it reads.
bool HasGeometry() {
	return mode >= 6 && state && state->ok && (state->valid || state->resting) && globalRendering->active
		&& state->geometry;
}
// Read once a turn of the main loop, so it can be changed in a match. The pose clock goes by the same number.
int StepsWanted() {
	stepsWanted = configHandler->GetInt("KT1SmoothCamera");
	if (stepsWanted == 0) stepsWanted = configHandler->GetInt("KT1StepsPerPicture");
	return stepsWanted;
}

void BeginStep() {
	if (!state || !state->valid || !state->ok || !globalRendering->active) return;
	if (state->cancel) ResetEvent(state->cancel);
	state->turn.Begin();
}

// The display thread starts no further picture. One on its way finishes beside whatever the main thread does next: SceneOpen
// and WindowOpen wait for it. A step that follows without a drawn frame changes neither.
void EndStep() {
	if (!state) return;
	if (onDemand) state->need.Ended(std::chrono::duration<float,std::milli>(Clock::now()-state->presented).count());
	if (!state->valid) return;
	state->turn.End();
	if (state->cancel) SetEvent(state->cancel);
}

// before a drawn frame changes the buffers and textures the last scene used
void SceneOpen() {
	if (!state || !state->worker.joinable()) return;
	Prof::ScopeTimer timer("KT1::AsyncView::SceneOpen");   // the wait for the display thread's reads
	state->turn.AwaitRead();
	ReadSettings();
	if (state->released) {
		// on the graphics card too: this frame's uploads come after the picture's draws
		glWaitSync(state->released, 0, GL_TIMEOUT_IGNORED);
		glDeleteSync(state->released);
		state->released = nullptr;
	}
}
// before a drawn frame touches the window, whose back buffer both contexts share
void WindowOpen() {
	if (!state || !state->worker.joinable()) return;
	Prof::ScopeTimer timer("KT1::AsyncView::WindowOpen");   // the wait for the display thread's swap
	state->turn.AwaitShown();
}

void Presented() {
	if (!state) return;
	state->last = state->presented = Clock::now();
	if (camera) FrameBench::Camera('m', state->last, camera->GetPos().x, camera->GetPos().y, camera->GetPos().z, camera->GetVFOV());
	if (measure && state->samples.size() < 262144) state->samples.push_back({state->last, 'F', state->serial, state->tick, 0.f, 0.f});
}

void Shutdown() {
	initialized = false;
	if (!state) return;
	auto& s = *state;
	s.turn.Quit();
	if (s.cancel) SetEvent(s.cancel);
	if (s.worker.joinable()) s.worker.join();
	if (s.alarm) CloseHandle(s.alarm);
	if (s.cancel) CloseHandle(s.cancel);
	if (s.context) s.deleteContext(s.context);
	if (s.frame.ready) glDeleteSync(s.frame.ready);
	if (s.released) glDeleteSync(s.released);
	if (s.tex[0]) glDeleteTextures(10, s.tex);
	s.scene.Clear();
	s.resolver.Destroy();
	LOG("[KT1Mesh] draws=%d invalid=%d tests=%d moving=%d diff=%lld abs=%lld motion=%lld",s.rendered,s.scene.invalid,s.meshTests,s.motionTests,s.replayDelta,s.replayError,s.motionDelta);
	LOG("[KT1PoseCheck] sampled=%d different=%d changed=%d", s.audits, s.different, s.changedArea);
	LOG("[KT1Layer] native=%d moving=%d peak=%d skipped=%d", s.nativeDraws, s.movingDraws, s.maxMoving, s.poseSkips);
	LOG("[KT1Present] swaps=%u failure=%d checked=%d changed=%d pixels=%d", unsigned(s.samples.size()), s.fail, s.comparisons, s.changedLines, s.changedPixels);
	for (const auto& row: s.samples)
		LOG("[KT1Swap] %lld %c %d %d %.3f %.7f", static_cast<long long>(std::chrono::duration_cast<std::chrono::microseconds>(row.at-s.epoch).count()), row.kind, row.serial, row.tick, row.age, row.movement);
	delete state;
	state = nullptr;
	mode = 0;
	remaining = 0;
	coming = followCamera = false;
	ahead.reset();
}
}
#else
namespace KT1::AsyncView {
	void InvalidateIcons() {}
	const Core::IconLexicon::IconInstance* BeginIcons(const Core::IconLexicon::IconState&, const Core::IconLexicon::IconConfig&) { return nullptr; }
	void EndIcons() {}
	float ModelPhase(int,float t) {return t;}
	void SceneStart() {}
	void Terrain(int) {}
	void AfterGround() {}
	void Opaque(bool) {}
	void Models(const SDrawElementsIndirectCommand*,unsigned,const SInstanceData*,unsigned) {}
	void Target(const float3&, float, float, bool) {}
	void World(const CCamera&, int) {}
	float TakeShown() { return 0; }
	bool WantsCourse() { return false; }
	void Course(const Core::DrawHost::CameraCourse&, const CCamera&) {}
	bool ComesIntoView(const float3&, float) { return false; }
	bool ComesIntoView(const AABB&) { return false; }
	const CCamera* Ahead() { return nullptr; }
	void Effects() {}
	void Overlay(int, int) {}
	void SoftwareCursor() {}
	void Complete() {}
	bool HasGeometry() { return false; }
	int StepsWanted() { return 0; }
	void BeginStep() {}
	void EndStep() {}
	void SceneOpen() {}
	void WindowOpen() {}
	void Presented() {}
	void Shutdown() {}
}
#endif
