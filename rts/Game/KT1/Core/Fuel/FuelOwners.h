/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free: who a per-unit-id state belongs to (Fuel). An id is reused, and the engine's unit pool may hand the same
// address to the new unit too, so the address alone does not tell the old unit from the new one: the new unit's creation
// drops the old binding (Drop, from the engine's UnitCreated), and only Bind makes a state belong to a unit again.

#pragma once

#include <cstddef>
#include <vector>

namespace KT1 {
namespace Core {
namespace Fuel {

template <typename T>
class Owners {
public:
	void Grow(size_t n) { if (owner.size() < n) owner.resize(n, nullptr); }
	size_t Size() const { return owner.size(); }
	// whether the state under id belongs to u (a living unit)
	bool Is(int id, const T* u) const { return u != nullptr && id >= 0 && (size_t)id < owner.size() && owner[id] == u; }
	void Bind(int id, const T* u) { if (id >= 0 && (size_t)id < owner.size()) owner[id] = u; }
	// a new unit u was made under id: a state bound to its id and address is a dead unit's and belongs to nobody now
	void Drop(int id, const T* u) { if (Is(id, u)) owner[id] = nullptr; }
	void Clear(int id) { if (id >= 0 && (size_t)id < owner.size()) owner[id] = nullptr; }
	const T* Of(int id) const { return (id >= 0 && (size_t)id < owner.size()) ? owner[id] : nullptr; }

private:
	std::vector<const T*> owner;
};

} // namespace Fuel
} // namespace Core
} // namespace KT1
