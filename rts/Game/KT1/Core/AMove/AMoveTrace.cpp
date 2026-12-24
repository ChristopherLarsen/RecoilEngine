/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove core: the trace's rows, the recording and replaying Ports and the compared columns (AMoveTrace.h).

#include "AMoveTrace.h"

#include <algorithm>
#include <bit>
#include <functional>

#include "Game/KT1/Core/Trace/TraceColumns.h"

namespace KT1::Core::AMove {

namespace {
	using Trace::ByteReader;
	using Trace::Bytes;

	enum class Q : uint8_t {
		Valid, Position, Facts, AllyOf, HoldsFire, Front, OwnStepOf, ScanSteps, Engage, Engage2, BestKey, Seen, SightOf,
		Friends, Wrecks, Path, SetMaxSpeed, PickArea, Height
	};
	Question Ask(Q q, int32_t a, int32_t b = 0, int32_t c = 0) { return {static_cast<uint8_t>(q), a, b, c}; }
	int32_t Bits(float v) { return std::bit_cast<int32_t>(v); }

	// small numbers in few bytes: seven bits a byte, the sign in the lowest
	void PutInt(Bytes& b, int32_t v) {
		uint32_t u = (static_cast<uint32_t>(v) << 1) ^ static_cast<uint32_t>(v >> 31);   // DESIGN: the trace's byte format
		while (u >= 0x80) {   // DESIGN: the varint's continuation bit
			b.Put(static_cast<uint8_t>(u | 0x80));   // DESIGN: the trace's byte format
			u >>= 7;          // DESIGN: seven bits a byte
		}
		b.Put(static_cast<uint8_t>(u));
	}
	int32_t GetInt(ByteReader& r) {
		uint32_t u = 0;
		for (int shift = 0; shift < 35; shift += 7) {   // DESIGN: five bytes hold 32 bits
			const uint8_t byte = r.Get<uint8_t>();
			u |= static_cast<uint32_t>(byte & 0x7F) << shift;   // DESIGN: the trace's byte format
			if ((byte & 0x80) == 0) break;   // DESIGN: the trace's byte format
		}
		return static_cast<int32_t>(u >> 1) ^ -static_cast<int32_t>(u & 1);
	}
	void PutBool(Bytes& b, bool v) { b.Put(static_cast<uint8_t>(v)); }
	bool GetBool(ByteReader& r) { return r.Get<uint8_t>() != 0; }

	// a count that the bytes left can hold, each entry at least one byte; else 0 and the reader fails
	size_t GetCount(ByteReader& r) {
		const int32_t n = GetInt(r);
		if (n >= 0 && static_cast<size_t>(n) <= r.Left()) return static_cast<size_t>(n);
		r.Take(r.Left() + 1);   // DESIGN: past the end marks the reader failed
		return 0;
	}

	void PutEngaged(Bytes& b, const Engaged& e) {
		PutBool(b, e.can);
		b.Put(e.reach);
		PutInt(b, e.rank);
	}
	Engaged GetEngaged(ByteReader& r) {
		Engaged e;
		e.can = GetBool(r);
		e.reach = r.Get<float>();
		e.rank = GetInt(r);
		return e;
	}

	// every field of the structs a trace holds, once, for both directions
	template<class P, class F> void Fields(P& p, F&& f) {
		f(p.tick); f(p.seenReuse); f(p.backStall); f(p.headway); f(p.arrive); f(p.airArrive); f(p.groupNear);
		f(p.stopShare); f(p.holdGoal); f(p.backGoal); f(p.guardFactor); f(p.seenCell); f(p.seenSlack);
		f(p.circleSpacing); f(p.circleRadius); f(p.directPerCircle);
	}
	template<class D, class F> void DefFields(D& d, F&& f) {
		f(d.reach); f(d.escortHalt); f(d.primaryRange); f(d.vision); f(d.speed); f(d.scanPeriodS); f(d.flags);
	}

	void PutIds(Bytes& b, const std::vector<UnitId>& ids) {
		PutInt(b, static_cast<int32_t>(ids.size()));
		for (const UnitId id : ids) PutInt(b, id);
	}
	void GetIds(ByteReader& r, std::vector<UnitId>& ids) {
		ids.resize(GetCount(r));
		for (UnitId& id : ids) id = GetInt(r);
	}

	// reads past one answer; false: unknown question or short bytes
	bool Skip(Q q, ByteReader& r) {
		switch (q) {
			case Q::Valid: case Q::HoldsFire: case Q::SightOf: case Q::SetMaxSpeed: GetBool(r); break;
			case Q::Position: GetBool(r); r.Get<float>(); r.Get<float>(); break;
			case Q::Height: r.Get<float>(); break;
			case Q::PickArea: r.Get<float>(); r.Get<float>(); r.Get<float>(); break;
			case Q::Facts: case Q::AllyOf: case Q::ScanSteps: GetInt(r); break;
			case Q::Front: case Q::OwnStepOf: r.Get<uint8_t>(); GetInt(r); break;
			case Q::Engage: GetEngaged(r); break;
			case Q::Engage2: GetEngaged(r); GetEngaged(r); break;
			case Q::BestKey: GetBool(r); GetInt(r); GetInt(r); break;
			case Q::Seen:
				for (size_t n = GetCount(r); n > 0; --n) { GetInt(r); r.Get<float>(); r.Get<float>(); }
				break;
			case Q::Friends: case Q::Wrecks:
				for (size_t n = GetCount(r); n > 0; --n) {
					GetInt(r);
					for (int i = 0; i < (q == Q::Friends ? 4 : 3); ++i) r.Get<float>();   // DESIGN: the floats of an entry
				}
				break;
			case Q::Path:
				for (size_t n = GetCount(r); n > 0; --n) { r.Get<float>(); r.Get<float>(); }
				break;
			default: return false;
		}
		return !r.Failed();
	}
}

void Put(Trace::Bytes& b, const TraceInit& in) {
	Fields(in.params, [&](const auto& v) { b.Put(v); });
	b.Put(in.patrol.repair_threshold);
	b.Put(in.maxUnits);
	b.Put(in.allyTeams);
	b.Put(static_cast<uint32_t>(in.defs.size()));
	for (const Orders::DefFacts& d : in.defs) DefFields(d, [&](const auto& v) { b.Put(v); });
}

bool Get(Trace::ByteReader& r, TraceInit& in) {
	Fields(in.params, [&](auto& v) { v = r.Get<std::remove_reference_t<decltype(v)>>(); });
	in.patrol.repair_threshold = r.Get<float>();
	in.maxUnits = r.Get<int32_t>();
	in.allyTeams = r.Get<int32_t>();
	const uint32_t n = r.Get<uint32_t>();
	if (n > r.Left()) return false;
	in.defs.assign(n, {});
	for (Orders::DefFacts& d : in.defs) DefFields(d, [&](auto& v) { v = r.Get<std::remove_reference_t<decltype(v)>>(); });
	return !r.Failed() && in.maxUnits > 0 && in.allyTeams > 0 && in.params.tick > 0;
}

void Put(Trace::Bytes& b, const Call& c) {
	b.Put(static_cast<uint8_t>(c.kind));
	PutInt(b, c.now);
	PutInt(b, c.unit);
	PutInt(b, static_cast<int32_t>(c.tag));
	b.Put(c.goal.x);
	b.Put(c.goal.y);
	b.Put(c.goal.z);
	PutIds(b, c.changed);
	PutIds(b, c.own);
}

bool Get(Trace::ByteReader& r, Call& c) {
	const uint8_t kind = r.Get<uint8_t>();
	if (kind >= static_cast<uint8_t>(CallKind::Count)) return false;
	c.kind = static_cast<CallKind>(kind);
	c.now = GetInt(r);
	c.unit = GetInt(r);
	c.tag = static_cast<uint32_t>(GetInt(r));
	c.goal.x = r.Get<float>();
	c.goal.y = r.Get<float>();
	c.goal.z = r.Get<float>();
	GetIds(r, c.changed);
	GetIds(r, c.own);
	return !r.Failed();
}

void RunCall(Walker& w, const Call& c) {
	switch (c.kind) {
		case CallKind::Walk:
			for (const UnitId unit : c.changed) w.state.MarkFrontChanged(unit);
			RunWalk(w, c.own);
			break;
		case CallKind::Start: StartTask(w, c.unit, c.tag, c.goal); break;
		case CallKind::Cap: CapGroups(w); break;
		case CallKind::Died: UnitDestroyed(w, c.unit); break;
		default: break;
	}
}

// ---- recording -----------------------------------------------------------------------------------------------------

void RecordPort::Begin(Trace::Bytes& to) {
	row = &to;
	asked.clear();
}

bool RecordPort::New(const Question& q) {
	if (row == nullptr || !asked.insert(q).second) return false;
	row->Put(std::get<0>(q));
	PutInt(*row, std::get<1>(q));
	PutInt(*row, std::get<2>(q));   // DESIGN: the question's places
	PutInt(*row, std::get<3>(q));   // DESIGN: the question's places
	return true;
}

bool RecordPort::Valid(UnitId unit) {
	const bool v = inner.Valid(unit);
	if (New(Ask(Q::Valid, unit))) PutBool(*row, v);
	return v;
}

bool RecordPort::Position(UnitId unit, float& x, float& z) {
	const bool ok = inner.Position(unit, x, z);
	if (New(Ask(Q::Position, unit))) {
		PutBool(*row, ok);
		row->Put(x);   // a dying unit's place too; of a unit that is gone, what the caller passed (0)
		row->Put(z);
	}
	return ok;
}

float RecordPort::Height(UnitId unit) {
	const float y = inner.Height(unit);
	if (New(Ask(Q::Height, unit))) row->Put(y);
	return y;
}

const Orders::DefFacts& RecordPort::Facts(UnitId unit) {
	const Orders::DefFacts& f = inner.Facts(unit);
	if (New(Ask(Q::Facts, unit))) {
		const std::less<const Orders::DefFacts*> before;
		const bool in = !defs.empty() && !before(&f, defs.data()) && before(&f, defs.data() + defs.size());
		PutInt(*row, in ? static_cast<int32_t>(&f - defs.data()) : -1);
	}
	return f;
}

int32_t RecordPort::AllyOf(UnitId unit) {
	const int32_t v = inner.AllyOf(unit);
	if (New(Ask(Q::AllyOf, unit))) PutInt(*row, v);
	return v;
}

bool RecordPort::HoldsFire(UnitId unit) {
	const bool v = inner.HoldsFire(unit);
	if (New(Ask(Q::HoldsFire, unit))) PutBool(*row, v);
	return v;
}

FrontOrder RecordPort::Front(UnitId unit) {
	const FrontOrder v = inner.Front(unit);
	if (New(Ask(Q::Front, unit))) {
		PutBool(*row, v.amove);
		PutInt(*row, static_cast<int32_t>(v.tag));
	}
	return v;
}

StepOrder RecordPort::OwnStepOf(UnitId unit) {
	const StepOrder v = inner.OwnStepOf(unit);
	if (New(Ask(Q::OwnStepOf, unit))) {
		row->Put(static_cast<uint8_t>(v.kind));
		PutInt(*row, static_cast<int32_t>(v.tag));
	}
	return v;
}

MatchStart::NoRush RecordPort::PickArea(UnitId unit) {
	const MatchStart::NoRush v = inner.PickArea(unit);
	if (New(Ask(Q::PickArea, unit))) {
		row->Put(v.x);
		row->Put(v.z);
		row->Put(v.radius);
	}
	return v;
}

int32_t RecordPort::ScanSteps(UnitId unit) {
	const int32_t v = inner.ScanSteps(unit);
	if (New(Ask(Q::ScanSteps, unit))) PutInt(*row, v);
	return v;
}

Engaged RecordPort::Engage(UnitId unit, UnitId target, bool noLine, int32_t only) {
	const Engaged v = inner.Engage(unit, target, noLine, only);
	if (New(Ask(Q::Engage, unit, target, only * 2 + (noLine ? 1 : 0)))) PutEngaged(*row, v);   // DESIGN: the flag in the low bit
	return v;
}

EngagedPair RecordPort::Engage2(UnitId unit, UnitId target) {
	const EngagedPair v = inner.Engage2(unit, target);
	if (New(Ask(Q::Engage2, unit, target))) {
		PutEngaged(*row, v.primary);
		PutEngaged(*row, v.any);
	}
	return v;
}

bool RecordPort::BestKey(UnitId unit, UnitId target, int32_t& group, int32_t& rank) {
	const bool ok = inner.BestKey(unit, target, group, rank);
	if (New(Ask(Q::BestKey, unit, target))) {
		PutBool(*row, ok);
		PutInt(*row, ok ? group : 0);
		PutInt(*row, ok ? rank : 0);
	}
	return ok;
}

void RecordPort::Seen(int32_t ally, std::vector<SeenUnit>& out) {
	const size_t from = out.size();
	inner.Seen(ally, out);
	if (!New(Ask(Q::Seen, ally))) return;
	PutInt(*row, static_cast<int32_t>(out.size() - from));
	for (size_t i = from; i < out.size(); ++i) {
		PutInt(*row, out[i].id);
		row->Put(out[i].x);
		row->Put(out[i].z);
	}
}

Sight RecordPort::SightOf(int32_t ally, UnitId enemy) {
	const Sight v = inner.SightOf(ally, enemy);
	if (New(Ask(Q::SightOf, ally, enemy))) row->Put(static_cast<uint8_t>(v));
	return v;
}

void RecordPort::Friends(UnitId builder, float x, float z, float radius, std::vector<Friend>& out) {
	const size_t from = out.size();
	inner.Friends(builder, x, z, radius, out);
	if (!New(Ask(Q::Friends, builder, Bits(x), Bits(z)))) return;
	PutInt(*row, static_cast<int32_t>(out.size() - from));
	for (size_t i = from; i < out.size(); ++i) {
		PutInt(*row, out[i].id);
		row->Put(out[i].x);
		row->Put(out[i].z);
		row->Put(out[i].health);
		row->Put(out[i].maxHealth);
	}
}

void RecordPort::Wrecks(float x, float z, float radius, std::vector<Wreck>& out) {
	const size_t from = out.size();
	inner.Wrecks(x, z, radius, out);
	if (!New(Ask(Q::Wrecks, Bits(x), Bits(z), Bits(radius)))) return;
	PutInt(*row, static_cast<int32_t>(out.size() - from));
	for (size_t i = from; i < out.size(); ++i) {
		PutInt(*row, out[i].id);
		row->Put(out[i].x);
		row->Put(out[i].z);
		row->Put(out[i].metal);
	}
}

void RecordPort::Path(UnitId unit, const Goal& goal, std::vector<Point>& out) {
	const size_t from = out.size();
	inner.Path(unit, goal, out);
	if (!New(Ask(Q::Path, unit))) return;
	PutInt(*row, static_cast<int32_t>(out.size() - from));
	for (size_t i = from; i < out.size(); ++i) {
		row->Put(out[i].x);
		row->Put(out[i].z);
	}
}

bool RecordPort::SetMaxSpeed(UnitId unit, float speed) {   // KT1 lint: allow direct-write a Port that records the inner Port's answer
	const bool v = inner.SetMaxSpeed(unit, speed);
	if (New(Ask(Q::SetMaxSpeed, unit, Bits(speed)))) PutBool(*row, v);
	return v;
}

// ---- replay --------------------------------------------------------------------------------------------------------

bool ReplayPort::Load(std::span<const uint8_t> answers) {
	data.assign(answers.begin(), answers.end());
	at.clear();
	missing = 0;
	ByteReader r(data);
	while (r.Left() > 0) {
		const uint8_t q = r.Get<uint8_t>();
		const int32_t a = GetInt(r);
		const int32_t b = GetInt(r);
		const int32_t c = GetInt(r);
		const size_t start = data.size() - r.Left();
		if (r.Failed() || !Skip(static_cast<Q>(q), r)) return false;
		at.emplace(Question{q, a, b, c}, start);
	}
	return true;
}

ByteReader ReplayPort::Find(const Question& q, bool& found) {
	const auto it = at.find(q);
	found = it != at.end();
	if (!found) {
		if (missing++ == 0) firstMissing = q;
		return ByteReader();
	}
	return ByteReader(std::span<const uint8_t>(data).subspan(it->second));
}

bool ReplayPort::Valid(UnitId unit) {
	bool found = false;
	ByteReader r = Find(Ask(Q::Valid, unit), found);
	return found && GetBool(r);
}

bool ReplayPort::Position(UnitId unit, float& x, float& z) {
	bool found = false;
	ByteReader r = Find(Ask(Q::Position, unit), found);
	if (!found) return false;
	const bool alive = GetBool(r);
	x = r.Get<float>();
	z = r.Get<float>();
	return alive;
}

float ReplayPort::Height(UnitId unit) {
	bool found = false;
	ByteReader r = Find(Ask(Q::Height, unit), found);
	return found ? r.Get<float>() : 0;
}

const Orders::DefFacts& ReplayPort::Facts(UnitId unit) {
	bool found = false;
	ByteReader r = Find(Ask(Q::Facts, unit), found);
	const int32_t index = found ? GetInt(r) : -1;
	return (index >= 0 && static_cast<size_t>(index) < defs.size()) ? defs[static_cast<size_t>(index)] : none;
}

int32_t ReplayPort::AllyOf(UnitId unit) {
	bool found = false;
	ByteReader r = Find(Ask(Q::AllyOf, unit), found);
	return found ? GetInt(r) : -1;
}

bool ReplayPort::HoldsFire(UnitId unit) {
	bool found = false;
	ByteReader r = Find(Ask(Q::HoldsFire, unit), found);
	return found && GetBool(r);
}

FrontOrder ReplayPort::Front(UnitId unit) {
	bool found = false;
	ByteReader r = Find(Ask(Q::Front, unit), found);
	FrontOrder v;
	if (!found) return v;
	v.amove = GetBool(r);
	v.tag = static_cast<uint32_t>(GetInt(r));
	return v;
}

StepOrder ReplayPort::OwnStepOf(UnitId unit) {
	bool found = false;
	ByteReader r = Find(Ask(Q::OwnStepOf, unit), found);
	StepOrder v;
	if (!found) return v;
	v.kind = static_cast<Orders::OwnKind>(r.Get<uint8_t>());
	v.tag = static_cast<uint32_t>(GetInt(r));
	return v;
}

MatchStart::NoRush ReplayPort::PickArea(UnitId unit) {
	bool found = false;
	ByteReader r = Find(Ask(Q::PickArea, unit), found);
	MatchStart::NoRush v;
	if (!found) return v;
	v.x = r.Get<float>();
	v.z = r.Get<float>();
	v.radius = r.Get<float>();
	return v;
}

int32_t ReplayPort::ScanSteps(UnitId unit) {
	bool found = false;
	ByteReader r = Find(Ask(Q::ScanSteps, unit), found);
	return found ? GetInt(r) : 0;
}

Engaged ReplayPort::Engage(UnitId unit, UnitId target, bool noLine, int32_t only) {
	bool found = false;
	ByteReader r = Find(Ask(Q::Engage, unit, target, only * 2 + (noLine ? 1 : 0)), found);   // DESIGN: as RecordPort
	return found ? GetEngaged(r) : Engaged{};
}

EngagedPair ReplayPort::Engage2(UnitId unit, UnitId target) {
	bool found = false;
	ByteReader r = Find(Ask(Q::Engage2, unit, target), found);
	EngagedPair v;
	if (!found) return v;
	v.primary = GetEngaged(r);
	v.any = GetEngaged(r);
	return v;
}

bool ReplayPort::BestKey(UnitId unit, UnitId target, int32_t& group, int32_t& rank) {
	bool found = false;
	ByteReader r = Find(Ask(Q::BestKey, unit, target), found);
	if (!found || !GetBool(r)) return false;
	group = GetInt(r);
	rank = GetInt(r);
	return true;
}

void ReplayPort::Seen(int32_t ally, std::vector<SeenUnit>& out) {
	bool found = false;
	ByteReader r = Find(Ask(Q::Seen, ally), found);
	if (!found) return;
	for (size_t n = GetCount(r); n > 0; --n) {
		SeenUnit u;
		u.id = GetInt(r);
		u.x = r.Get<float>();
		u.z = r.Get<float>();
		out.push_back(u);
	}
}

Sight ReplayPort::SightOf(int32_t ally, UnitId enemy) {
	bool found = false;
	ByteReader r = Find(Ask(Q::SightOf, ally, enemy), found);
	const uint8_t v = found ? r.Get<uint8_t>() : 0;
	return v <= static_cast<uint8_t>(Sight::Blip) ? static_cast<Sight>(v) : Sight::None;
}

void ReplayPort::Friends(UnitId builder, float x, float z, float, std::vector<Friend>& out) {
	bool found = false;
	ByteReader r = Find(Ask(Q::Friends, builder, Bits(x), Bits(z)), found);
	if (!found) return;
	for (size_t n = GetCount(r); n > 0; --n) {
		Friend f;
		f.id = GetInt(r);
		f.x = r.Get<float>();
		f.z = r.Get<float>();
		f.health = r.Get<float>();
		f.maxHealth = r.Get<float>();
		out.push_back(f);
	}
}

void ReplayPort::Wrecks(float x, float z, float radius, std::vector<Wreck>& out) {
	bool found = false;
	ByteReader r = Find(Ask(Q::Wrecks, Bits(x), Bits(z), Bits(radius)), found);
	if (!found) return;
	for (size_t n = GetCount(r); n > 0; --n) {
		Wreck w;
		w.id = GetInt(r);
		w.x = r.Get<float>();
		w.z = r.Get<float>();
		w.metal = r.Get<float>();
		out.push_back(w);
	}
}

void ReplayPort::Path(UnitId unit, const Goal&, std::vector<Point>& out) {
	bool found = false;
	ByteReader r = Find(Ask(Q::Path, unit), found);
	if (!found) return;
	for (size_t n = GetCount(r); n > 0; --n) {
		Point p;
		p.x = r.Get<float>();
		p.z = r.Get<float>();
		out.push_back(p);
	}
}

bool ReplayPort::SetMaxSpeed(UnitId unit, float speed) {   // KT1 lint: allow direct-write a Port that answers from the trace
	bool found = false;
	ByteReader r = Find(Ask(Q::SetMaxSpeed, unit, Bits(speed)), found);
	return found && GetBool(r);
}

void ReplayPort::ShowMode(UnitId unit, Mode mode, UnitId target) {
	const auto own = at.find(Ask(Q::Position, unit));   // a dying unit keeps no focus: targeting has dropped it
	const bool dying = own != at.end() && data[own->second] == 0;
	focus[unit] = (mode == Mode::Fight && !dying) ? target : Orders::NO_UNIT;
}

UnitId ReplayPort::FocusOf(UnitId unit) const {
	const auto it = focus.find(unit);
	return it == focus.end() ? Orders::NO_UNIT : it->second;
}

// ---- the compared rows ---------------------------------------------------------------------------------------------

void RowBook::Fill(const State& state, UnitId unit, Columns::AMoveRow& row) {
	const DenseIndex::Slot slot = state.SlotOf(unit);
	row.state = static_cast<uint8_t>(ModeParam(static_cast<Mode>(state.mode[slot])));
	row.goal = {state.goal[slot].x, state.goal[slot].y, state.goal[slot].z};
	row.target = state.target[slot];
	row.due = std::min(state.due[slot], state.pickDue[slot]);
	for (const Event& e : state.events)
		if (e.unit == unit) row.events.push_back(static_cast<float>(e.kind));
}

void RowBook::Out(UnitId unit, const Columns::AMoveRow& row, Trace::Outputs& out) const {
	Columns::AMoveRow::Visit(row, Trace::ReplayColumns{out, unit});
}

// ---- the replay ----------------------------------------------------------------------------------------------------

void TraceReplayer::Input(std::string_view column, Trace::ByteReader& bytes, int32_t) {
	if (column == "init") {
		TraceInit init;
		if (!Get(bytes, init)) {
			error = "bad init row";
			return;
		}
		params = init.params;
		patrol = init.patrol;
		state.Init(init.maxUnits, init.allyTeams, params);
		port.Init(std::move(init.defs));
		ready = true;
	} else if (column == "call") {
		const std::span<const uint8_t> all = bytes.Take(bytes.Left());
		pending.emplace_back(all.begin(), all.end());
	}
}

void TraceReplayer::EndStep(int32_t, Trace::Outputs& out) {
	for (const std::vector<uint8_t>& row : pending) {
		Trace::ByteReader r(row);
		Call call;
		if (!ready || !Get(r, call) || !port.Load(r.Take(r.Left()))) {
			error = "bad call row";
			out.Give("state", {Orders::NO_UNIT, 0, 0}, {{0.0f}});   // DESIGN: a bad row shows as a difference
			continue;
		}
		Walker w{state, port, params, patrol, scratch, call.now};
		RunCall(w, call);
		if (call.kind == CallKind::Rows)
			book.Give(state, [&](UnitId unit) { return port.FocusOf(unit); }, out);
		if (port.Missing() != 0) {
			const auto& [q, a, b, c] = port.FirstMissing();
			// a question with no recorded answer: id -1, the question and its first key
			out.Give("state", {Orders::NO_UNIT, q, a}, {{static_cast<float>(port.Missing())}});
		}
	}
	pending.clear();
}

bool TraceReplayer::Compares(std::string_view column) const {
	bool mine = false;
	Columns::AMoveRow row;
	Columns::AMoveRow::Visit(row, [&](const char* name, const auto&, bool) { mine = mine || column == name; });
	return mine;
}

} // namespace KT1::Core::AMove
