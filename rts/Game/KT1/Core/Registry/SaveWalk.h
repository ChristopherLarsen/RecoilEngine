/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 registry core: one walk over a state's fields that writes it and reads it back (LUA-FREE H06). A struct gives
//   template<class A> void Walk(A& a) { a(x, y, list, map); }
// and WalkOut / WalkIn do the rest: numbers, bools, strings, optionals, arrays, vectors, sets and int-keyed maps. No engine include.
// A field that came with save version n is walked by a.Since(n, field): a WalkIn told that its record is older leaves it at its default.

#ifndef KT1_CORE_REGISTRY_SAVEWALK_H
#define KT1_CORE_REGISTRY_SAVEWALK_H

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Game/KT1/Core/Registry/SaveLists.h"

namespace KT1::Core::Registry {

class WalkOut {
public:
	explicit WalkOut(Writer& writer) : w(writer) {}
	template<class... T> void operator()(T&... v) { (One(v), ...); }
	template<class... T> void Since(uint32_t, T&... v) { (One(v), ...); }   // the newest version is written

private:
	void One(int32_t& v) { w.I32(v); }
	void One(uint32_t& v) { w.U32(v); }
	void One(float& v) { w.F32(v); }
	void One(bool& v) { w.Bool(v); }
	void One(std::string& v) { w.Str(v); }
	template<class T> void One(std::optional<T>& v) {
		w.Bool(v.has_value());
		if (v) One(*v);
	}
	template<class T, size_t N> void One(std::array<T, N>& v) { for (T& x : v) One(x); }
	template<class T> void One(std::vector<T>& v) {
		PutCount(w, v.size());
		for (T& x : v) One(x);
	}
	void One(std::set<int32_t>& v) { PutIds(w, v); }
	template<class T> void One(std::map<int32_t, T>& v) {
		PutCount(w, v.size());
		for (auto& [k, x] : v) { w.I32(k); One(x); }
	}
	template<class T> void One(T& v) { v.Walk(*this); }
	Writer& w;
};

class WalkIn {
public:
	static constexpr uint32_t NEWEST = UINT32_MAX;
	explicit WalkIn(Reader& reader, uint32_t savedVersion = NEWEST) : r(reader), version(savedVersion) {}
	bool Ok() const { return ok && r.Ok(); }
	template<class... T> void operator()(T&... v) { (One(v), ...); }
	template<class... T> void Since(uint32_t first, T&... v) { if (version >= first) (One(v), ...); }

private:
	bool Count(size_t& n) { ok = ok && GetCount(r, n, 1) && r.Ok(); return ok; }   // DESIGN: an entry is a byte or more
	void One(int32_t& v) { v = r.I32(); }
	void One(uint32_t& v) { v = r.U32(); }
	void One(float& v) { v = r.F32(); }
	void One(bool& v) { v = r.Bool(); }
	void One(std::string& v) { v = r.Str(); }
	template<class T> void One(std::optional<T>& v) {
		v.reset();
		if (!r.Bool()) return;
		v.emplace();
		One(*v);
	}
	template<class T, size_t N> void One(std::array<T, N>& v) { for (T& x : v) One(x); }
	template<class T> void One(std::vector<T>& v) {
		v.clear();
		size_t n = 0;
		if (!Count(n)) return;
		v.resize(n);
		for (T& x : v) One(x);
	}
	void One(std::set<int32_t>& v) {
		v.clear();
		ok = ok && GetIds(r, [&v](int32_t id) { v.insert(id); return true; });
	}
	template<class T> void One(std::map<int32_t, T>& v) {
		v.clear();
		size_t n = 0;
		if (!Count(n)) return;
		Ascending order;
		for (size_t i = 0; i < n && ok; ++i) {
			const int32_t k = r.I32();
			if (!r.Ok() || !order.Next(k)) { ok = false; return; }
			One(v[k]);
		}
	}
	template<class T> void One(T& v) { v.Walk(*this); }
	Reader& r;
	uint32_t version;
	bool ok = true;
};

} // namespace KT1::Core::Registry

#endif
