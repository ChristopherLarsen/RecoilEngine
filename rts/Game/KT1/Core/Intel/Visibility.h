/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_INTEL_VISIBILITY_H
#define KT1_CORE_INTEL_VISIBILITY_H

#include <cstdint>

namespace KT1::Core::Visibility {

// Two bits per relationship. Default preserves ordinary KT1 detection and ally sharing.
enum class Relation : uint8_t { Focus, Allies, Enemies, Neutrals };
enum class Mode : uint8_t { Default, Always, Never, Intel };

constexpr Relation For(bool owner, bool neutral, bool allied) {
	return owner ? Relation::Focus : neutral ? Relation::Neutrals : allied ? Relation::Allies : Relation::Enemies;
}
constexpr Mode Get(uint8_t modes, Relation relation) {
	return static_cast<Mode>((modes >> (2 * static_cast<unsigned>(relation))) & 3);
}
constexpr uint8_t Set(uint8_t modes, Relation relation, Mode mode) {
	const int shift = 2 * static_cast<unsigned>(relation);
	return static_cast<uint8_t>((modes & ~(3 << shift)) | (static_cast<unsigned>(mode) << shift));
}

} // namespace KT1::Core::Visibility
#endif
