/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "KT1FrameBench.h"
#include "KT1GpuClock.h"
#include "KT1PictureRates.h"
#include "KT1StackSampler.h"
#include "KT1WorkerBusy.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#include <zlib.h>

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/Game.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Host/StepCosts.h"
#include "Net/Protocol/NetProtocol.h"
#include "Rendering/GlobalRendering.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Scripts/UnitScript.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "System/Config/ConfigHandler.h"
#include "System/FileSystem/DataDirLocater.h"
#include "System/Log/ILog.h"
#include "System/Net/RawPacket.h"
#include "System/SupComProfiler.h"
#include "System/Threading/ThreadPool.h"
#include "System/TimeProfiler.h"

CONFIG(int, KT1FrameBench).defaultValue(0).minimumValue(0).maximumValue(31).description("KT1 frame benchmark, trial engines only. A sum: 1 frame report, 2 frame ledger, 4 GPU clock, 8 waste count, 16 stack samples. Rows go to kt1-frames.txt.gz in the write folder.");

namespace KT1::FrameBench {
namespace {

// the main thread's timers a ledger row holds, in the row's order; frame_report.py knows which lies in which
constexpr const char* TIMERS[] = {
	"Misc::InputHandler::PushEvents", "Update", "Update::EventHandler", "Update::WorldDrawer", "Update::RmlUi", "Update::ReadMap::UHM",
	"CUnitDrawerBase::Update", "CFeatureDrawerBase::Update", "TransformsUploader::Update", "ModelUniformsUploader::Update",
	"Draw", "Draw::DrawGenesis", "Draw::World", "Draw::World::CreateShadows", "Draw::World::Terrain", "Draw::World::Models::Opaque",
	"Draw::World::Models::Alpha", "Draw::World::Models::Projectiles", "Draw::World::Water", "Draw::World::Particles", "Draw::World::Decals",
	"Draw::World::Foliage", "Draw::World::Icons", "Draw::World::Misc", "Draw::World::UpdateReflTex", "Draw::World::UpdateSkyTex",
	"Draw::World::UpdateSpecTex", "Draw::World::UpdateShadingTex", "Draw::Water::DrawReflections", "Draw::Water::DrawRefractions",
	"Draw::Screen", "Draw::Screen::DrawScreen", "Draw::Screen::RmlUi", "Draw::Screen::Icons", "Draw::Screen::Minimap", "Draw::Screen::Post",
	"Draw::Screen::Effects", "Draw::Screen::InputReceivers", "Misc::SwapBuffers", "KT1::AsyncView::SceneOpen", "KT1::AsyncView::WindowOpen",
	"KT1::AsyncView::World", "KT1::AsyncView::Overlay", "KT1::AsyncView::Complete", "KT1::AsyncView::Terrain", "KT1::AsyncView::Models",
	"KT1::AsyncView::Opaque", "KT1::FarView", "KT1::FxBuild", "KT1::UnitFx", "KT1::UnitMaterial", "KT1::GroundShade", "KT1::VisionFog",
	"KT1::MinimapModels", "KT1::MinimapUnits", "KT1::ShotFollower", "KT1::Icons::Rebuild", "Lua::Callins::Unsynced", "Lua::Callins::Synced",
	"Lua::CollectGarbage::Unsynced", "Sim",
	// a panel's drawing in the world; the rings: in InputView's, the outline in their drawing
	"HUD::native_HudBuildSites::DrawWorld", "HUD::native_HudConnection::DrawWorld", "HUD::native_HudRally::DrawWorld",
	"HUD::native_UnitMarks::DrawWorld", "HUD::native_HudOrderLines::DrawWorld", "HUD::native_HudPings::DrawWorld",
	"HUD::native_HudPlacement::DrawWorld", "HUD::native_HudTutorial::DrawWorld", "HUD::native_InputFormation::DrawWorld",
	"HUD::native_InputQueue::DrawWorld", "HUD::native_InputView::DrawWorld", "HUD::native_HudTerrain::DrawWorldPreUnit",
	"HUD::native_MassPoints::DrawWorldPreUnit", "HUD::native_UnitMarks::DrawWorldPreUnit", "HUD::native_InputCursor::DrawWorldPreUnit",
	"HUD::native_InputReticle::DrawWorldPreUnit", "KT1::Rings::Draw", "KT1::Rings::Outline",
};
constexpr size_t TIMER_COUNT = std::size(TIMERS);
constexpr int COUNT_EVERY = 30;                // DESIGN: the plan's: every 30th picture is counted
constexpr int COUNT_STEP_EVERY = 31;           // DESIGN: a step in this many; no divisor of the unit updates' turns
constexpr int64_t RATE_EVERY = 10000000;      // DESIGN: microseconds between two [KT1Rate] lines
constexpr float STIRRED = 0.05f;              // DESIGN: elmos in one step; a unit pushed less than this stands
constexpr float TINY_PX = 4.0f;                // DESIGN: the plan's: under 4 pixels nobody sees it
constexpr int QUEUE_LOOK = 512;                // DESIGN: packets looked through for steps that wait
constexpr auto WRITE_EVERY = std::chrono::milliseconds(500);   // DESIGN: a run that is killed loses no more

struct Writer {
	std::mutex mutex;
	std::condition_variable wake;
	std::string pending;
	std::thread thread;
	gzFile file = nullptr;
	bool quit = false, failed = false;

	void Run() {
		std::string out;
		std::unique_lock lock(mutex);
		while (true) {
			wake.wait_for(lock, WRITE_EVERY, [&] { return quit; });
			const bool last = quit;
			out.clear();
			out.swap(pending);
			lock.unlock();
			if (!out.empty()) {
				const int written = gzwrite(file, out.data(), static_cast<unsigned>(out.size()));
				if (written <= 0 || static_cast<size_t>(written) != out.size() || gzflush(file, Z_SYNC_FLUSH) != Z_OK)
					failed = true;
			}
			if (last) break;
			lock.lock();
		}
		if (gzclose(file) != Z_OK) failed = true;
	}
};

struct Look { float3 pos, dir; float health, built, xp; size_t orders; int order; int reload; bool operator==(const Look&) const = default; };
struct Painted { uint64_t hash = 14695981039346656037ull; int calls = 0; bool cached = false; };

struct Picture {
	int64_t input = 0, net = 0, netFrom = 0, sim = 0, simFrom = 0, busySim = 0, busyFrom = 0, busyAt = 0, shown = 0;
	int steps = 0;
	char why = '-';
	float limit = 0;
};

const Clock::time_point epoch = Clock::now();
Writer* writer = nullptr;
bool started = false;
Picture now;
int serial = 0;
std::array<int64_t, TIMER_COUNT> last{};
std::map<int, Look> looks;
std::map<std::string, Painted> painted, paintedBefore;
struct Sent { size_t total = 0, same = 0; std::vector<unsigned char> copy; };
std::map<std::string, Sent> uploads;

// two threads show pictures
struct Rates {
	std::mutex mutex;
	PictureRates pictures;
	int64_t from = 0;
	int steps = 0;
} rates;
std::atomic<float> fullFov{0};
struct Place { float3 pos; int step = -2; };
std::vector<Place> places;                     // by unit, after the last step

void Say(const char* text) { Row(text); }

void Start() {
	started = true;
	wants = configHandler->GetInt("KT1FrameBench");
	if (wants == 0) return;
	wants |= Report;
	// a network client starts in the front end and its match is a second game: each gets a file of its own
	static int files = 0;
	const std::string path = dataDirLocater.GetWriteDirPath() + (files == 0 ? "kt1-frames.txt.gz" : "kt1-frames-" + std::to_string(files + 1) + ".txt.gz");
	++files;
	const gzFile file = gzopen(path.c_str(), "wb1");
	if (file == nullptr) {
		LOG_L(L_ERROR, "[KT1Bench] cannot write %s", path.c_str());
		wants = 0;
		return;
	}
	writer = new Writer;
	writer->file = file;
	writer->thread = std::thread([] { writer->Run(); });
	Row("H P serial shown input end f steps behind speed units why limit_ms net_us sim_us workers_sim_us workers_us paused");
	Row("H X kind tick sampled shown age_ms");
	Row("H V frame us moving mobile");
	std::string names = "H L serial";
	for (size_t i = 0; i < TIMER_COUNT; ++i) {
		names += ' ';
		names += TIMERS[i];
	}
	Row(names);
	Row("H workers " + std::to_string(ThreadPool::GetNumThreads() - 1));
	Row("H steps_a_second " + std::to_string(GAME_SPEED));
	if (Wants(Ledger)) {
		SupComProfiler::state = 1;             // the profiler records; timers do not touch the simulation
		StepCosts::sink = Say;
		WorkerBusy::on = true;
	}
	if (Wants(Stacks)) StackSampler::Start();
	LOG("[KT1Bench] on=%d file=%s", wants, path.c_str());
	LOG("[KT1Bench] clock=%lld", static_cast<long long>(Now()));
}

int Behind() {
	int steps = 0;
	if (clientNet == nullptr) return 0;
	for (int i = 0; i < QUEUE_LOOK; ++i) {
		const auto packet = clientNet->Peek(i);
		if (packet == nullptr) break;
		steps += packet->data[0] == NETMSG_NEWFRAME || packet->data[0] == NETMSG_KEYFRAME;
	}
	return steps;
}

void LedgerRow() {
	std::string row = "L " + std::to_string(serial);
	auto& profiler = CTimeProfiler::GetInstance();
	std::array<int64_t, TIMER_COUNT> totals;
	profiler.ToggleLock(true);
	for (size_t i = 0; i < TIMER_COUNT; ++i)
		totals[i] = profiler.GetTimeRecordRaw(TIMERS[i]).total.toNanoSecsi() / 1000;
	profiler.ToggleLock(false);
	for (size_t i = 0; i < TIMER_COUNT; ++i) {
		const int64_t total = totals[i];
		row += ' ';
		row += std::to_string(total - last[i]);
		last[i] = total;
	}
	Row(row);
}

// how wide an object is in the picture
float Pixels(const CCamera& cam, const float3& at, float radius) {
	const float away = std::max(1.0f, cam.ProjectedDistance(at));
	return radius * static_cast<float>(globalRendering->viewSizeY) / (away * cam.GetTanHalfFov());
}

void WasteRow() {
	const CCamera& cam = *CCameraHandler::GetCamera(CCamera::CAMTYPE_PLAYER);
	int units = 0, icons = 0, models = 0, tiny = 0, shadows = 0, shadowsUnseen = 0, shadowsTiny = 0, moving = 0, movingUnseen = 0, movingTiny = 0, fog = 0, movingFog = 0;
	for (const CUnit* u : unitHandler.GetActiveUnits()) {
		const bool sight = gu->spectatingFullView || (u->losStatus[gu->myAllyTeam] & LOS_INLOS) != 0;
		const bool model = u->HasDrawFlag(DrawFlags::SO_OPAQUE_FLAG) || u->HasDrawFlag(DrawFlags::SO_ALPHAF_FLAG);
		const bool shadow = u->HasDrawFlag(DrawFlags::SO_SHOPAQ_FLAG) || u->HasDrawFlag(DrawFlags::SO_SHTRAN_FLAG);
		const bool small = Pixels(cam, u->drawMidPos, u->GetDrawRadius()) < TINY_PX;
		const bool turning = u->script != nullptr && u->script->HaveAnimations();
		++units;
		icons += u->GetIsIcon();
		models += model;
		tiny += model && small;
		shadows += shadow;
		shadowsUnseen += shadow && !model;
		shadowsTiny += shadow && small;
		moving += turning;
		movingUnseen += turning && !model && !shadow;
		movingTiny += turning && model && small;
		fog += !sight;
		movingFog += turning && !sight;
	}
	int features = 0, featuresDrawn = 0, featuresTiny = 0, featureShadows = 0;
	for (const int id : featureHandler.GetActiveFeatureIDs()) {
		const CFeature* f = featureHandler.GetFeature(id);
		if (f == nullptr) continue;
		const bool model = f->HasDrawFlag(DrawFlags::SO_OPAQUE_FLAG) || f->HasDrawFlag(DrawFlags::SO_ALPHAF_FLAG);
		++features;
		featuresDrawn += model;
		featuresTiny += model && Pixels(cam, f->drawMidPos, f->GetDrawRadius()) < TINY_PX;
		featureShadows += f->HasDrawFlag(DrawFlags::SO_SHOPAQ_FLAG) || f->HasDrawFlag(DrawFlags::SO_SHTRAN_FLAG);
	}
	int shots = 0, shotsDrawn = 0, shotsTiny = 0, shotsHidden = 0;
	for (const bool synced : {true, false}) {
		for (const CProjectile* p : projectileHandler.GetActiveProjectiles(synced)) {
			const bool drawn = p->HasDrawFlag(DrawFlags::SO_OPAQUE_FLAG) || p->HasDrawFlag(DrawFlags::SO_ALPHAF_FLAG);
			++shots;
			shotsDrawn += drawn;
			shotsTiny += drawn && Pixels(cam, p->drawPos, p->GetDrawRadius()) < TINY_PX;
			shotsHidden += !drawn && !p->HasDrawFlag(DrawFlags::SO_DRICON_FLAG);   // the drawer's own mark for "this side sees it"
		}
	}
	char text[768];
	std::snprintf(text, sizeof(text), "W %d units=%d icons=%d models=%d models_tiny=%d shadows=%d shadows_offscreen=%d shadows_tiny=%d animated=%d animated_unseen=%d"
		" animated_tiny=%d fogged=%d animated_fogged=%d features=%d features_drawn=%d features_tiny=%d feature_shadows=%d effects=%d effects_drawn=%d effects_tiny=%d effects_fogged=%d",
		serial, units, icons, models, tiny, shadows, shadowsUnseen, shadowsTiny, moving, movingUnseen, movingTiny, fog, movingFog,
		features, featuresDrawn, featuresTiny, featureShadows, shots, shotsDrawn, shotsTiny, shotsHidden);
	std::string row = text;
	for (const auto& [name, u] : uploads)
		row += " up:" + name + "=" + std::to_string(u.total) + "," + std::to_string(u.same);
	for (const auto& [name, p] : painted) {
		const auto before = paintedBefore.find(name);
		row += " panel:" + name + "=" + std::to_string(p.calls) + "," + std::to_string(int(before != paintedBefore.end() && before->second.hash == p.hash)) + "," + std::to_string(int(p.cached));
	}
	Row(row);
}

// how many units that can move did so in this step: an order's units set off when this number rises
void MovingRow(int frame) {
	places.resize(unitHandler.MaxUnits());
	int moving = 0, mobile = 0;
	for (const CUnit* u : unitHandler.GetActiveUnits()) {
		if (u->unitDef->IsImmobileUnit()) continue;
		Place& was = places[u->id];
		++mobile;
		moving += was.step == frame - 1 && was.pos.SqDistance(u->pos) > STIRRED * STIRRED;
		was = {u->pos, frame};
	}
	char text[96];
	std::snprintf(text, sizeof(text), "V %d %lld %d %d", frame, static_cast<long long>(Now()), moving, mobile);
	Row(text);
}

// the match's pictures so far into the log, each kind apart: average/slowest 5%
void RateLine(int64_t at) {
	const std::lock_guard lock(rates.mutex);
	if (rates.from == 0) {
		rates.from = at;
		rates.steps = 0;
		rates.pictures.Next();
		return;
	}
	if (at - rates.from < RATE_EVERY) return;
	const PictureRates& p = rates.pictures;
	const double secs = static_cast<double>(at - rates.from) / 1e6;
	LOG("[KT1Rate] f=%d secs=%.1f all=%.1f/%.1f full=%.1f/%.1f extra=%.1f/%.1f camera=%.1f/%.1f speed=%.0f%% freeze_ms=%.0f full_freeze_ms=%.0f", gs->frameNum, secs,
		p.all.Rate(), p.all.Slowest(), p.full.Rate(), p.full.Slowest(), static_cast<double>(p.extra.ms.size()) / secs, p.extra.Slowest(),
		p.moved.Rate(), p.moved.Slowest(), 100.0 * rates.steps / GAME_SPEED / secs, p.all.Longest(), p.full.Longest());
	rates.pictures.Next();
	rates.from = at;
	rates.steps = 0;
}

// a step whose turn it is, against the one before it: which units came out of it exactly as they went in
void StepWaste(int frame) {
	const int turn = frame % COUNT_STEP_EVERY;
	if (turn > 1) return;
	int units = 0, same = 0, noOrder = 0;
	std::map<int, Look> next;
	for (const CUnit* u : unitHandler.GetActiveUnits()) {
		const auto& queue = u->commandAI->commandQue;
		int reload = 0;
		for (const CWeapon* w : u->weapons) reload += w->reloadStatus + (w->HaveTarget() ? 1 : 0);
		const Look look = {u->pos, u->frontdir, u->health, u->buildProgress, u->experience, queue.size(), queue.empty() ? 0 : queue.front().GetID(), reload};
		if (turn == 0) { next.emplace(u->id, look); continue; }
		const auto before = looks.find(u->id);
		if (before == looks.end()) continue;
		++units;
		if (!(before->second == look)) continue;
		++same;
		noOrder += queue.empty();
	}
	looks.swap(next);
	if (turn == 1) Row("U " + std::to_string(frame) + " units=" + std::to_string(units) + " unchanged=" + std::to_string(same) + " unchanged_idle=" + std::to_string(noOrder));
}

} // namespace

int64_t Us(Clock::time_point t) { return std::chrono::duration_cast<std::chrono::microseconds>(t - epoch).count(); }

void Row(const std::string& row) {
	if (writer == nullptr) return;
	const std::lock_guard lock(writer->mutex);
	writer->pending += row;
	writer->pending += '\n';
}

void LoopStart() {
	if (!started) Start();
	if (wants == 0) return;
	now = {};
	now.input = Now();
	now.busyFrom = WorkerBusy::Sum();
}

void NetBegin() { if (wants != 0) now.netFrom = Now(); }
void NetEnd() { if (wants != 0) now.net += Now() - now.netFrom; }
void ReadEnds(char why, float limitMs) { now.why = why; now.limit = limitMs; }

void StepBegin() {
	if (wants == 0) return;
	now.simFrom = Now();
	now.busyAt = WorkerBusy::Sum();
}
void StepEnd(int frame) {
	if (wants == 0) return;
	now.sim += Now() - now.simFrom;
	now.busySim += WorkerBusy::Sum() - now.busyAt;
	++now.steps;
	MovingRow(frame);                          // both outside the step's time
	if (Wants(Waste)) StepWaste(frame);
}

void Shown() {
	if (wants == 0) return;
	const auto at = Clock::now();
	now.shown = Us(at);
	{
		const std::lock_guard lock(rates.mutex);
		rates.pictures.Full(now.shown);
	}
	if (camera == nullptr) return;
	const float3 pos = camera->GetPos();
	fullFov = camera->GetVFOV();
	Camera('m', at, pos.x, pos.y, pos.z, fullFov);
}

void PictureEnd() {
	if (wants == 0) return;
	const bool playing = game != nullptr && gs != nullptr && gs->frameNum > 0 && now.shown != 0;
	++serial;
	if (Wants(Gpu)) GpuClock::PictureEnd('m', serial);
	if (!playing) return;
	{
		const std::lock_guard lock(rates.mutex);
		rates.steps += now.steps;
	}
	RateLine(now.shown);
	char text[256];
	std::snprintf(text, sizeof(text), "P %d %lld %lld %lld %d %d %d %.3f %d %c %.1f %lld %lld %lld %lld %d", serial, static_cast<long long>(now.shown),
		static_cast<long long>(now.input), static_cast<long long>(Now()), gs->frameNum, now.steps, Behind(), gs->speedFactor,
		static_cast<int>(unitHandler.GetActiveUnits().size()), now.why, now.limit, static_cast<long long>(now.net), static_cast<long long>(now.sim),
		static_cast<long long>(now.busySim / 1000), static_cast<long long>((WorkerBusy::Sum() - now.busyFrom) / 1000), int(gs->paused));
	Row(text);
	if (Wants(Ledger)) LedgerRow();
	if (Wants(Waste)) {
		if (serial % COUNT_EVERY == 0) WasteRow();
		if (serial % COUNT_EVERY == COUNT_EVERY - 1) paintedBefore.swap(painted);
		painted.clear();
		for (auto& [name, u] : uploads) u.total = u.same = 0;
	}
}

void Extra(char kind, int tick, Clock::time_point sampled, Clock::time_point shown, float ageMs) {
	if (wants == 0) return;
	char text[128];
	std::snprintf(text, sizeof(text), "X %c %d %lld %lld %.2f", kind, tick, static_cast<long long>(Us(sampled)), static_cast<long long>(Us(shown)), ageMs);
	Row(text);
	const std::lock_guard lock(rates.mutex);
	rates.pictures.Extra(Us(shown));
}

void Camera(char who, Clock::time_point shown, float x, float y, float z, float fov) {
	if (wants == 0) return;
	if (fov <= 0) fov = fullFov;
	char text[128];
	std::snprintf(text, sizeof(text), "C %c %lld %.3f %.3f %.3f %.4f", who, static_cast<long long>(Us(shown)), x, y, z, fov);
	Row(text);
	const std::lock_guard lock(rates.mutex);
	rates.pictures.Camera(who == 'm', Us(shown), {x, y, z, fov});
}

void OrderSent() { if (wants != 0) Row("O sent " + std::to_string(Now())); }
void OrderSeen(const uint8_t* packet, size_t length) {
	if (wants == 0 || length < 4) return;
	const uint8_t kind = packet[0];
	if (kind != NETMSG_COMMAND && kind != NETMSG_AICOMMAND && kind != NETMSG_AICOMMANDS && kind != NETMSG_AICOMMAND_TRACKED) return;
	if (packet[3] != gu->myPlayerNum) return;  // after the kind and the two bytes of its size
	Row("O seen " + std::to_string(Now()) + " " + std::to_string(gs->frameNum));
}

// the picture that is counted next is number serial + 1
bool Counting() { return Wants(Waste) && ((serial + 1) % COUNT_EVERY == 0 || (serial + 2) % COUNT_EVERY == 0); }

void Upload(const char* what, const void* data, size_t offset, size_t count, size_t size, size_t total) {
	if (!Counting()) return;
	Sent& s = uploads[what];
	const auto* bytes = static_cast<const unsigned char*>(data);
	if (count == 0) {                           // asked once, before the picture's parts: the picture before keeps what the card is given
		if ((serial + 1) % COUNT_EVERY != 0) s.copy.assign(bytes, bytes + total * size);
		return;
	}
	if ((serial + 1) % COUNT_EVERY != 0) return;
	s.total += count;
	for (size_t i = offset; i < offset + count; ++i)
		s.same += (i + 1) * size <= s.copy.size() && std::memcmp(bytes + i * size, s.copy.data() + i * size, size) == 0;
}

void PanelReuse(bool reused) {
	if (!reused || !Counting()) return;
	for (auto& [name, panel] : painted)
		if (name.compare(0, 4, "rml:") == 0) panel.cached = true;
}

void PaintCall(const char* panel) { ++painted[panel].calls; }

void Paint(const char* panel, const void* data, size_t bytes) {
	Painted& p = painted[panel];
	const auto* b = static_cast<const unsigned char*>(data);
	for (size_t i = 0; i < bytes; ++i) p.hash = (p.hash ^ b[i]) * 1099511628211ull;   // FNV-1a
}

void Stop() {
	if (writer == nullptr) return;
	StackSampler::Stop();
	LOG("[KT1Bench] clock=%lld", static_cast<long long>(Now()));
	wants = 0;
	StepCosts::sink = nullptr;
	WorkerBusy::on = false;
	{
		const std::lock_guard lock(writer->mutex);
		writer->quit = true;
	}
	writer->wake.notify_all();
	writer->thread.join();
	if (writer->failed) LOG_L(L_ERROR, "[KT1Bench] incomplete ledger (gzip write failed)");
	delete writer;
	writer = nullptr;
	{
		const std::lock_guard lock(rates.mutex);
		rates.pictures = {};
		rates.from = 0;
	}
	places.clear();
	started = false;                           // the next game opens the next file
}

} // namespace KT1::FrameBench
