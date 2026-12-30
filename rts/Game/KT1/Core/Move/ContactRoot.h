/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 #32. Version 1 fixed-contact input. No model access and no per-unit state.
#ifndef KT1_CORE_MOVE_CONTACT_ROOT_H
#define KT1_CORE_MOVE_CONTACT_ROOT_H

#include <bit>
#include <cstdint>
#include <string_view>

namespace KT1::Core::Move {

struct ContactRoot {
	enum Role : unsigned { Absent = 0, Rigid = 1, Veto = 2, Site = 4 };
	Role role = Absent;
	float mins[3] = {};
	float maxs[3] = {};
	float radiusSq = 0.0f;
};

inline constexpr char CONTACT_KEY[] = "kt1_contact_root_v1";
inline constexpr unsigned CONTACT_SET = ContactRoot::Rigid | ContactRoot::Veto | ContactRoot::Site;

// The writer hashes the source assets. These are wire format checks, independent of local art.
inline bool DecodeContactRoot(std::string_view name, std::string_view model, std::string_view raw, ContactRoot& out)
{
	ContactRoot value;
	char tag = 0;
	if (name == "t3_land_arty_a" && model == "final/t3_land_arty_a.s3o") {
		value.role = ContactRoot::Rigid;
		tag = 'r';
	} else if (name == "t3_land_arty_x" && model == "final/t3_land_arty_x.s3o") {
		value.role = ContactRoot::Veto;
		tag = 'v';
	} else if (name == "t3_mfab_y" && model == "final/t3_mfab_y.s3o") {
		value.role = ContactRoot::Site;
		tag = 's';
	} else {
		return false;
	}
	const unsigned words = (tag == 's') ? 1u : 6u;
	if (raw.size() != 1 + 8 * words || raw.front() != tag) return false;
	for (unsigned i = 0; i < words; ++i) {
		std::uint32_t bits = 0;
		for (const char c: raw.substr(1 + 8 * i, 8)) {
			bits <<= 4;
			if (c >= '0' && c <= '9') bits |= c - '0';
			else if (c >= 'a' && c <= 'f') bits |= c - 'a' + 10;
			else return false;
		}
		const unsigned exponent = (bits >> 23) & 255u;
		if (exponent == 255 || (exponent == 0 && bits != 0)) return false;
		const float v = std::bit_cast<float>(bits);
		if (tag == 's') {
			if (!(v > 0.0f && v < 288.0f)) return false; // 2 * 12^2 for this site
			value.radiusSq = v;
		} else {
			if (v < -8.0f || v > 8.0f) return false;
			if (i < 3) value.mins[i] = v;
			else value.maxs[i - 3] = v;
		}
	}
	if (tag != 's') {
		for (int i = 0; i < 3; ++i) {
			if (value.mins[i] >= value.maxs[i]) return false;
			if (i != 1 && (value.mins[i] >= 0.0f || value.maxs[i] <= 0.0f)) return false;
		}
	}
	out = value;
	return true;
}

} // namespace KT1::Core::Move
#endif
