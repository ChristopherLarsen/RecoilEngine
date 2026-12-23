/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: a unit script's part of a saved game. The animation records go as the rule UnitAnim saves them
// (Core/UnitAnim/UnitAnimSave.h) with this unit as the only one; the rest follows. The definition is read again.

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimSave.h"
#include "Game/KT1/Core/UnitScript/SaveTail.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "System/Log/ILog.h"
#include "System/creg/ISerializer.h"

namespace UA = KT1::Core::UnitAnim;
namespace US = KT1::Core::UnitScript;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

namespace {
constexpr uint32_t VERSION = 11;       // DESIGN: bump when what Pack writes changes (2: the scroller track, ANM-001 v4; 3: the UnitAnim record carries plantHip/kneeAng, 03-051; 4: UnitAnim's transform pose fields, its save v10, MOV-009; 5: the special shot's charge, DS-000234; 6: the third arm's fold; 7: the model's own clip, its role and time; 8: the walk clips' gait, and the own clip's stop and the pose it took over; 9: a sinking hull's way down; 10: the clips beside the main one; 11: the cargo's Fold and Unfold)
constexpr size_t SHOT_BYTES = 41, HOME_BYTES = 16, AIM_BYTES = 16;   // DESIGN: the bytes of one saved record

template <typename A> void Walk(A& a, US::ShotState& s) {
	a.I(s.chargeTarget); a.I(s.readyAt); a.B(s.windSent); a.I(s.pulseTarget); a.I(s.cycle); a.I(s.waitUntil);
	a.I(s.cstart); a.I(s.ctarget); a.I(s.cseen); a.F(s.deploy); a.I(s.shots);
}
struct Out {
	Writer& w;
	void I(int32_t v) { w.I32(v); }
	void F(float v) { w.F32(v); }
	void B(bool v) { w.Bool(v); }
};
struct In {
	Reader& r;
	void I(int32_t& v) { v = r.I32(); }
	void F(float& v) { v = r.F32(); }
	void B(bool& v) { v = r.Bool(); }
};
} // namespace

std::string CKT1UnitScript::Pack() const {
	State& s = *state;
	UA::Saved saved;
	saved.ids = {0}; saved.units = {s.unit};
	saved.ramIds = {0}; saved.rams = {s.ram};
	saved.radarIds = {0}; saved.radars = {s.radar};
	saved.linkIds = {0}; saved.links = {s.link};
	saved.stageIds = {0}; saved.stages = {s.stage};
	saved.funcIds = {0}; saved.funcs = {s.func};
	saved.workIds = {0}; saved.works = {s.work};
	Writer w;
	w.U32(VERSION);
	UA::Save(saved, w);
	w.U32(static_cast<uint32_t>(s.shots.size()));
	Out out{w};
	for (US::ShotState& shot : s.shots) Walk(out, shot);
	w.U32(static_cast<uint32_t>(s.homes.size()));
	for (const Home& h : s.homes) { w.I32(h.piece); w.I32(h.frame); w.F32(h.speed); w.F32(h.side); }
	w.U32(static_cast<uint32_t>(s.aims.size()));
	for (const AimWait& a : s.aims) { w.I32(a.weapon); w.I32(a.frame); w.F32(a.heading); w.F32(a.pitch); }
	w.I32(s.spinState); w.I32(s.workState); w.I32(s.workTarget); w.I32(s.deathFrame);
	w.Bool(s.building); w.Bool(s.dead); w.Bool(s.lockMotion); w.Bool(s.started);
	const US::ScrollerTrack& tr = s.scroller;   // ANM-001 v4: appended at VERSION 2; `sent` is draw state, not saved
	w.F32(tr.start[0]); w.F32(tr.start[1]); w.F32(tr.end[0]); w.F32(tr.end[1]); w.F32(tr.count[0]); w.F32(tr.count[1]);
	w.Bool(tr.dir[0]); w.Bool(tr.dir[1]);
	w.F32(tr.prevX); w.F32(tr.prevZ); w.F32(tr.prevHeading); w.I32(tr.lastFrame); w.Bool(tr.seeded);
	UA::AraCommander::Walk(out, s.special);
	UA::DeathClip::Fall fall = s.fall;
	US::SaveTail::Walk(out, VERSION, s.foldArm, s.clip, s.gait, fall, s.layers);
	return w.Bytes();
}

bool CKT1UnitScript::Unpack(const std::string& bytes) {
	Reader r(bytes);
	const uint32_t version = r.U32();
	if (version < US::SaveTail::MIN_VERSION || version > VERSION) return false;
	UA::Saved saved;
	if (!UA::Load(saved, r, 1) || saved.units.size() != 1 || saved.rams.size() != 1 || saved.radars.size() != 1 || saved.links.size() != 1
		|| saved.stages.size() != 1 || saved.funcs.size() != 1 || saved.works.size() != 1) return false;
	State s = *state;                  // a refused save leaves the script as it was
	s.unit = saved.units[0]; s.ram = saved.rams[0]; s.radar = saved.radars[0]; s.link = saved.links[0];
	s.stage = saved.stages[0]; s.func = saved.funcs[0]; s.work = saved.works[0];
	uint32_t n = r.U32();
	if (!r.Fits(n, SHOT_BYTES)) return false;
	s.shots.resize(n);
	In in{r};
	for (US::ShotState& shot : s.shots) Walk(in, shot);
	n = r.U32();
	if (!r.Fits(n, HOME_BYTES)) return false;
	s.homes.resize(n);
	for (Home& h : s.homes) { h.piece = r.I32(); h.frame = r.I32(); h.speed = r.F32(); h.side = r.F32(); }
	n = r.U32();
	if (!r.Fits(n, AIM_BYTES)) return false;
	s.aims.resize(n);
	for (AimWait& a : s.aims) { a.weapon = r.I32(); a.frame = r.I32(); a.heading = r.F32(); a.pitch = r.F32(); }
	s.spinState = r.I32(); s.workState = r.I32(); s.workTarget = r.I32(); s.deathFrame = r.I32();
	s.building = r.Bool(); s.dead = r.Bool(); s.lockMotion = r.Bool(); s.started = r.Bool();
	US::ScrollerTrack& tr = s.scroller;
	tr.start[0] = r.F32(); tr.start[1] = r.F32(); tr.end[0] = r.F32(); tr.end[1] = r.F32(); tr.count[0] = r.F32(); tr.count[1] = r.F32();
	tr.dir[0] = r.Bool(); tr.dir[1] = r.Bool();
	tr.prevX = r.F32(); tr.prevZ = r.F32(); tr.prevHeading = r.F32(); tr.lastFrame = r.I32(); tr.seeded = r.Bool();
	UA::AraCommander::Walk(in, s.special);
	US::SaveTail::Walk(in, version, s.foldArm, s.clip, s.gait, s.fall, s.layers);
	tr.sent = false;   // the draw lane is rewritten on the next frame
	if (!r.Ok() || !r.AtEnd() || s.unit.W.size() != (s.unit.W.empty() ? 0 : s.shots.size())) return false;
	*state = std::move(s);
	return true;
}

void CKT1UnitScript::Serialize(creg::ISerializer* s) {
	std::string bytes;
	int32_t size = 0;
	if (s->IsWriting()) { bytes = Pack(); size = static_cast<int32_t>(bytes.size()); }
	s->SerializeInt(&size, sizeof(size));
	bytes.resize(size);
	s->Serialize(bytes.data(), size);
	if (!s->IsWriting() && !Unpack(bytes)) LOG_L(L_FATAL, "[KT1] UnitScript: a saved unit script does not load");
}
