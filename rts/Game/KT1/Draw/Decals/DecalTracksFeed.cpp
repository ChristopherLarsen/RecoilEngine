/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxDecals: the units the tracks follow, their state at a step, the engine's tread tracks and the footfall dust
// (LUA-FREE D16; the engine half of LuaRules/Gadgets/gfx_tracks.lua; DecalSystem.h).

#include "Game/KT1/Draw/Decals/DecalSystem.h"

#include <algorithm>

#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/FxBuild/FxBuildApi.h"
#include "Game/KT1/Draw/UnitFx/UnitFxApi.h"
#include "Game/KT1/KT1Registry.h"

namespace KT1::FxDecals {

namespace {
constexpr size_t FEET_KEPT = 512;     // DESIGN: contacts kept for Lua between two of its updates; the oldest go first

// the engine's unit effects take the footfall dust only while they are on
bool UnitEffectsOn() {
	const Rule* rule = Registry::Get().Find("UnitFx");
	return rule != nullptr && rule->Enabled() && rule->SwitchMode() == Rule::Mode::On;
}
} // namespace

void System::KeepFeetForLua() {
	feetForLua.reserve(FEET_KEPT);
	const size_t taken = std::min(contacts.size(), FEET_KEPT);
	if (feetForLua.size() + taken > FEET_KEPT)
		feetForLua.erase(feetForLua.begin(), feetForLua.begin() + static_cast<std::ptrdiff_t>(feetForLua.size() + taken - FEET_KEPT));
	feetForLua.insert(feetForLua.end(), contacts.end() - static_cast<std::ptrdiff_t>(taken), contacts.end());
}

void System::DropUnits() {
	for (const int32_t id : followedIds)
		if (followed[id] >= 0) Engine::SetTreads(id, true);     // a unit the switch had turned off starts with tracks on
	followedIds.clear();
	followed.clear();
}

// UnitCreated and UnitDestroyed of the gadget, from the units the draw view holds
void System::FeedUnits(const DrawContext& ctx) {
	size_t kept = 0;
	UnitView u;
	for (const int32_t id : followedIds) {
		if (ctx.view.Unit(id, u) && u.defId == followed[id]) {
			followedIds[kept++] = id;
			continue;
		}
		RemoveUnit(tracks, id);
		followed[id] = -1;
	}
	followedIds.resize(kept);
	bool added = false;
	for (const int id : ctx.view.UnitIds()) {
		if (id >= static_cast<int>(followed.size()) || followed[id] >= 0 || !ctx.view.Unit(id, u)) continue;
		if (u.defId < 0 || u.defId >= static_cast<int>(unitDefs.size()) || KindOf(unitDefs[u.defId]) == TrackKind::None) continue;
		AddUnit(tracks, config.tracks, id, u.defId, unitDefs[u.defId], u.drawPos.x, u.drawPos.z);
		followed[id] = u.defId;
		followedIds.push_back(id);
		added = true;
	}
	if (added) std::sort(followedIds.begin(), followedIds.end());
}

void System::Tint(size_t from) {
	const BiomeTint* tint = config.tracks.tints.empty() ? nullptr : &config.tracks.tints.front();
	for (const BiomeTint& t : config.tracks.tints)
		if (t.biome == biome) tint = &t;
	if (tint == nullptr) return;
	for (size_t i = from; i < out.requests.size(); ++i) {
		DecalRequest& r = out.requests[i];
		if (r.op != DecalOp::Create) continue;
		for (int c = 0; c < 3; ++c) r.tint[c] = tint->rgb[c];     // DESIGN: red, green, blue
		r.tint[3] = config.tracks.tint_alpha;
	}
}

namespace {
constexpr float STOP_TAIL_SHARE = 0.25f;     // the original: a quarter of the footfall shake ...
constexpr float STOP_TAIL_TIME_S = 1.0f;     // ... for one second
}

// KT1 hot
void System::FeedTracks(const DrawContext& ctx, int32_t from, int32_t to) {
	const auto* samples = ctx.view.Snapshots<Core::Fx::UnitFxSample>();
	const auto* legs = ctx.view.Snapshots<Core::Fx::TrackSample>();
	walkers.clear();
	feet.clear();
	feet.reserve(followedIds.size());     // the walkers point into it
	UnitView u;
	for (const int32_t id : followedIds) {
		const Core::Fx::UnitFxSample* s = samples->Current(id);
		if (s == nullptr || !ctx.view.Unit(id, u)) continue;
		// a unit's place at the step's start, as drawn and as the gadget read it in GameFrame: the sample is the step's end
		WalkerIn w;
		w.unit = id;
		w.x = s->pos.x - s->vel.x;
		w.y = s->pos.y - s->vel.y;
		w.z = s->pos.z - s->vel.z;
		w.frontX = s->front.x;
		w.frontZ = s->front.z;
		w.groundY = ctx.view.GroundHeight(w.x, w.z);
		// a unit carried in sight (on a transport's piece) is not hidden, but leaves nothing
		w.showable = u.inLos && !icons.allIcons && !u.icon && !u.hidden && (s->flags & Core::Fx::UnitFlag::Carried) == 0
			&& Engine::InView(w.x, w.y, w.z, config.tracks.view_margin);
		w.takesTracks = Engine::TakesTracks(w.x, w.z);
		w.def = &unitDefs[followed[id]];
		const Core::Fx::TrackSample* t = legs != nullptr ? legs->Current(id) : nullptr;
		if (t != nullptr) {
			feet.push_back(*t);
			Core::Fx::TrackSample& f = feet.back();
			for (int k = 0; k < f.feet && k < Core::Fx::TRACK_FEET; ++k) {
				f.footX[k] -= s->vel.x;
				f.footZ[k] -= s->vel.z;
			}
			w.feet = &f;
		}
		walkers.push_back(w);
	}
	contacts.clear();
	const size_t first = out.requests.size();
	tracks.printAt = &Engine::TakesTracks;
	StepTracksOver(tracks, config.tracks, walkers, from, to, contacts, out);
	Tint(first);
	const bool native = UnitEffectsOn();
	if (!native) KeepFeetForLua();           // footfall dust: ours, else the Lua unit effects ask for it
	else
		for (const Contact& c : contacts)
			KT1::UnitFx::Foot(c.unit, c.x, c.y, c.z, static_cast<Core::Fx::SizeBucket>(c.size), c.legs, c.step);
	// the step's camera shake, when the def asks for one (no sight gate: the shake's falloff does it); not routed
	// by the native branch above: it fires whether or not the unit effects took the footfall dust
	for (const Contact& c : contacts) {
		const int32_t defId = (c.unit >= 0 && c.unit < static_cast<int32_t>(followed.size())) ? followed[c.unit] : -1;
		if (defId >= 0 && defId < static_cast<int32_t>(unitDefs.size())) {
			const Core::Fx::UnitDefFx& def = unitDefs[defId];
			if (def.footShakeReachMu > 0.0f) {
				KT1::FxBuild::FootShake(c.x, c.y, c.z, def.footShakeReachMu, def.footShakeMax, def.footShakeTimeS, def.footShakeMin);
				steppers[c.unit] = {c.x, c.y, c.z};
			}
		}
	}
	// the stop tail: a walker that shook the camera and now stands still gives one more shake at a quarter of the step's, for a
	// second (the original's stop animation, audit-camera-shake-screen-fx)
	for (auto it = steppers.begin(); it != steppers.end();) {
		const Core::Fx::UnitFxSample* s = samples->Current(it->first);
		const int32_t defId = (it->first >= 0 && it->first < static_cast<int32_t>(followed.size())) ? followed[it->first] : -1;
		if (s == nullptr || defId < 0 || defId >= static_cast<int32_t>(unitDefs.size())) { it = steppers.erase(it); continue; }
		const bool still = s->vel.x * s->vel.x + s->vel.z * s->vel.z < 1e-4f;
		const bool fresh = std::any_of(contacts.begin(), contacts.end(), [&](const Contact& c) { return c.unit == it->first; });
		if (!still || fresh) { ++it; continue; }
		const Core::Fx::UnitDefFx& def = unitDefs[defId];
		KT1::FxBuild::FootShake(it->second.x, it->second.y, it->second.z, def.footShakeReachMu, def.footShakeMax * STOP_TAIL_SHARE,
			STOP_TAIL_TIME_S, def.footShakeMin * STOP_TAIL_SHARE);
		it = steppers.erase(it);
	}
}

// the engine's tread tracks: units not drawn as icons, below the all scale the nearest the view's centre
void System::SwitchEngineTracks(const DrawContext& ctx) {
	const CameraFacts& camera = ctx.facts.Camera();
	const RayHit hit = ctx.view.Trace(camera.viewW / 2, camera.viewH / 2);     // DESIGN: the view's centre
	const float cx = hit.hasGround ? hit.ground.x : camera.pos.x;
	const float cz = hit.hasGround ? hit.ground.z : camera.pos.z;
	treaders.clear();
	UnitView u;
	for (const int32_t id : followedIds) {
		if (icons.allIcons || KindOf(unitDefs[followed[id]]) != TrackKind::Treads || !ctx.view.Unit(id, u) || u.icon) continue;
		const float dx = u.drawPos.x - cx, dz = u.drawPos.z - cz;
		treaders.push_back({id, dx * dx + dz * dz});
	}
	SwitchTreads(tracks, treaders, decalsOn);
	for (const int32_t id : tracks.switchOn) Engine::SetTreads(id, true);
	for (const int32_t id : tracks.switchOff) Engine::SetTreads(id, false);
}

int32_t System::Walkers(TrackKind kind) const {
	int32_t count = 0;
	for (const int32_t id : followedIds)
		if (KindOf(unitDefs[followed[id]]) == kind) ++count;
	return count;
}

} // namespace KT1::FxDecals
