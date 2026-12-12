/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: the saved state (AiState.h). One field list serves the writing and the reading side.

#include "Game/KT1/Core/AI/AiState.h"

namespace KT1::Core::AI {

namespace {
struct Out {
	Registry::Writer& w;
	bool ok = true;
	template<class T> void operator()(const T& v) { Put(v); }

	void Put(bool v) { w.Bool(v); }
	void Put(int v) { w.I32(v); }
	void Put(float v) { w.F32(v); }
	void Put(const std::string& v) { w.Str(v); }
	void Put(Phase v) { w.U8(static_cast<uint8_t>(v)); }
	template<class A, class B> void Put(const std::pair<A, B>& v) { Put(v.first); Put(v.second); }
	template<class... T> void Put(const std::tuple<T...>& v) { std::apply([this](const auto&... e) { (Put(e), ...); }, v); }
	template<class T, size_t N> void Put(const std::array<T, N>& v) { for (const T& e : v) Put(e); }
	template<class T> void Put(const std::shared_ptr<T>& v) { Put(*v); }
	template<class T> void Put(const std::vector<T>& v) { w.U32(static_cast<uint32_t>(v.size())); for (const T& e : v) Put(e); }
	template<class T> void Put(const std::set<T>& v) { w.U32(static_cast<uint32_t>(v.size())); for (const T& e : v) Put(e); }
	template<class K, class T> void Put(const std::map<K, T>& v) { w.U32(static_cast<uint32_t>(v.size())); for (const auto& e : v) Put(e); }
	template<class T> requires requires(T& t, Out& o) { Fields(o, t); } void Put(const T& v) { Fields(*this, const_cast<T&>(v)); }
};

struct In {
	Registry::Reader& r;
	bool ok = true;
	template<class T> void operator()(T& v) { if (ok) Get(v); ok = ok && r.Ok(); }

	bool Count(size_t& n) {
		n = r.U32();
		ok = ok && r.Ok() && r.Fits(n, 1);
		return ok;
	}
	void Get(bool& v) { v = r.Bool(); }
	void Get(int& v) { v = r.I32(); }
	void Get(float& v) { v = r.F32(); }
	void Get(std::string& v) { v = r.Str(); }
	void Get(Phase& v) {
		const uint8_t p = r.U8();
		ok = ok && p <= static_cast<uint8_t>(Phase::Final);
		v = ok ? static_cast<Phase>(p) : Phase::Stage;
	}
	template<class A, class B> void Get(std::pair<A, B>& v) { Get(v.first); Get(v.second); }
	template<class... T> void Get(std::tuple<T...>& v) { std::apply([this](auto&... e) { (Get(e), ...); }, v); }
	template<class T, size_t N> void Get(std::array<T, N>& v) { for (T& e : v) Get(e); }
	template<class T> void Get(std::shared_ptr<const T>& v) {
		auto made = std::make_shared<T>();
		Get(*made);
		v = made;
	}
	template<class T> void Get(std::vector<T>& v) {
		v.clear();
		size_t n = 0;
		if (!Count(n)) return;
		for (size_t i = 0; i < n && ok && r.Ok(); ++i) {
			T e{};
			Get(e);
			v.push_back(std::move(e));
		}
	}
	template<class T> void Get(std::set<T>& v) {
		v.clear();
		size_t n = 0;
		if (!Count(n)) return;
		for (size_t i = 0; i < n && ok && r.Ok(); ++i) {
			T e{};
			Get(e);
			if (!v.empty() && !(*v.rbegin() < e)) ok = false;
			v.insert(v.end(), std::move(e));
		}
	}
	template<class K, class T> void Get(std::map<K, T>& v) {
		v.clear();
		size_t n = 0;
		if (!Count(n)) return;
		for (size_t i = 0; i < n && ok && r.Ok(); ++i) {
			K k{};
			T e{};
			Get(k);
			Get(e);
			if (!v.empty() && !(v.rbegin()->first < k)) ok = false;
			v.emplace_hint(v.end(), std::move(k), std::move(e));
		}
	}
	template<class T> requires requires(T& t, In& i) { Fields(i, t); } void Get(T& v) { Fields(*this, v); }
};

template<class Io> void Fields(Io& io, Point2& p) { io(p.x); io(p.z); }
template<class Io> void Fields(Io& io, TeamJob& j) { io(j.start); io(j.what); io(j.target); }
template<class Io> void Fields(Io& io, Wave& w) {
	io(w.id); io(w.units); io(w.stage); io(w.target); io(w.goal); io(w.phase); io(w.since); io(w.move); io(w.stageWait); io(w.walkAt);
	io(w.retarget); io(w.hasFinalLog); io(w.finalLog);
}
template<class Io> void Fields(Io& io, Carried& c) {
	io(c.x); io(c.z); io(c.tx); io(c.tz); io(c.transport); io(c.from); io(c.again);
}
template<class Io> void Fields(Io& io, Sighting& s) { io(s.kind); io(s.frame); io(s.first); io(s.x); io(s.z); io(s.cost); }
template<class Io> void Fields(Io& io, AllySeen& s) { io(s.frame); io(s.units); }
template<class Io> void Fields(Io& io, Claim& c) { io(c.team); io(c.until); }
template<class Io> void Fields(Io& io, PointClaim& c) { io(c.unit); io(c.until); }
template<class Io> void Fields(Io& io, Reserve& r) { io(r.unit); io(r.def); io(r.x); io(r.z); }
template<class Io> void Fields(Io& io, Route& r) { io(r.frame); io(r.len); io(r.ok); io(r.pts); }
template<class Io> void Fields(Io& io, Paths& p) {
	io(p.frame); io(p.used); io(p.size); io(p.queries); io(p.hits); io(p.pending); io(p.cache);
}
template<class Io> void Fields(Io& io, Team& t) {
	io(t.team); io(t.setting); io(t.side);
	io(t.sx); io(t.sz); io(t.gx); io(t.gz); io(t.rx); io(t.rz); io(t.hx); io(t.hz); io(t.ex); io(t.ez);
	io(t.hasWater); io(t.water); io(t.waterLine); io(t.mapKind);
	io(t.jobs); io(t.retask); io(t.nextPoll); io(t.pool); io(t.expanders); io(t.inWave); io(t.waves); io(t.waveSize);
	io(t.firstOrder); io(t.storeOffered); io(t.navUpgraded); io(t.scouted); io(t.scoutDue); io(t.firstCombat);
	io(t.capHeld); io(t.landBlocked); io(t.detour); io(t.heldRest); io(t.firstSent); io(t.fleetOut);
	io(t.lowSince); io(t.hasEcoKey); io(t.ecoKey); io(t.phase); io(t.upgrades);
	io(t.threatUntil); io(t.facPending); io(t.noStoreSpotLog); io(t.noTechSpotLog); io(t.pdUntil);
	io(t.storePending); io(t.airSeen); io(t.lastScout); io(t.scoutAlive); io(t.scoutN);
	io(t.landSeq); io(t.airSeq); io(t.navSeq);
	io(t.engOrder); io(t.defenders); io(t.defendUntil); io(t.landedUnits); io(t.roleSeq);
	io(t.hasTplBase); io(t.tplBase); io(t.hasEff); io(t.effMass); io(t.effEnergy); io(t.effFrame);
	io(t.noCarry); io(t.carryBusy); io(t.carried); io(t.navPool); io(t.reserves);
}
template<class Io> void Fields(Io& io, State& s) {
	io(s.started); io(s.waiting); io(s.usingTeam); io(s.nextWave); io(s.teams); io(s.seen); io(s.claims); io(s.points); io(s.paths);
	io(s.firstRing); io(s.noSpotUntil); io(s.dry); io(s.landing);
}
} // namespace

const char* PhaseName(Phase p) { return p == Phase::Stage ? "stage" : p == Phase::Target ? "target" : "final"; }

void SaveState(const State& s, Registry::Writer& out) {
	Out o{out};
	Fields(o, const_cast<State&>(s));
}

bool LoadState(State& s, Registry::Reader& in) {
	State loaded;
	In i{in};
	Fields(i, loaded);
	if (!i.ok || !in.Ok()) return false;
	s = std::move(loaded);
	return true;
}

} // namespace KT1::Core::AI
