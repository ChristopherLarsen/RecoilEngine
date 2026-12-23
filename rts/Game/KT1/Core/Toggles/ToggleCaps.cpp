/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Toggles core (ToggleCaps.h). No engine include.

#include "Game/KT1/Core/Toggles/ToggleCaps.h"

#include <string>

namespace KT1::Core::Toggles {

namespace {

constexpr Cap CAPS[] = {Cap::Shield, Cap::Weapon, Cap::Jamming, Cap::Intel, Cap::Production, Cap::Stealth, Cap::Generic,
	Cap::Special, Cap::Cloak};

bool Separator(char ch) {
	return ch == ',' || ch == ' ' || ch == ';' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '|' || ch == '+';
}

std::string Lower(std::string_view text) {
	std::string out(text);
	for (char& ch: out)
		if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
	return out;
}

std::string KindName(std::string_view text) {
	std::string name = Lower(text);
	if (name.starts_with("ruleutc_")) name.erase(0, 8);
	if (name.size() > 6 && name.ends_with("toggle")) name.erase(name.size() - 6);
	if (name == "sensors") return "intel"; // generated radar, sonar and omni definitions
	return name;
}

} // namespace

// PARITY:DS-000211 a shield starts on; the hiding scout's cloak switch starts off, so it is built revealed
uint32_t StartBits(uint32_t caps, bool hides) {
	uint32_t bits = Allowed(caps, Cap::Shield) ? Value(Cap::Shield) : 0;
	if (hides && Allowed(caps, Cap::Cloak)) bits = Set(bits, Cap::Cloak, true);
	return bits;
}

uint32_t InitialBits(uint32_t caps, bool activated) {
	uint32_t bits = 0;
	for (const Cap cap : CAPS) {
		if (!Test(caps, cap)) continue;
		if (cap == Cap::Shield || Inverted(cap))
			bits = Set(bits, cap, Inverted(cap) ? !activated : activated);
	}
	return bits;
}

uint32_t Value(Cap cap) { return static_cast<uint32_t>(cap); }

const char* Name(Cap cap) {
	switch (cap) {
		case Cap::Shield: return "shield";
		case Cap::Weapon: return "weapon";
		case Cap::Jamming: return "jamming";
		case Cap::Intel: return "intel";
		case Cap::Production: return "production";
		case Cap::Stealth: return "stealth";
		case Cap::Generic: return "generic";
		case Cap::Special: return "special";
		case Cap::Cloak: return "cloak";
		default: return "";
	}
}

int BitIndex(uint32_t value) {
	if (value == 0 || value > 256) return -1;
	int bit = 0;
	while (value > 1) {
		value >>= 1;
		++bit;
	}
	return bit;
}

uint32_t MaskFromKinds(std::string_view kinds) {
	uint32_t mask = 0;
	std::string token;
	for (const char ch: kinds) {
		if (!Separator(ch)) { token += ch; continue; }
		if (token.empty()) continue;
		const std::string name = KindName(token);
		token.clear();
		for (const Cap cap: CAPS)
			if (name == Name(cap)) mask |= Value(cap);
	}
	if (!token.empty()) {
		const std::string name = KindName(token);
		for (const Cap cap: CAPS)
			if (name == Name(cap)) mask |= Value(cap);
	}
	return mask;
}

Cap KindFrom(std::string_view kinds) {
	const uint32_t mask = MaskFromKinds(kinds);
	for (const Cap cap: CAPS)
		if (mask == Value(cap)) return cap;
	return Cap::None;
}

bool Test(uint32_t blueprint, Cap cap) { return (blueprint & Value(cap)) != 0; }
bool Allowed(uint32_t runtime, Cap cap) { return (runtime & Value(cap)) != 0; }
bool MayFlip(uint32_t runtime, Cap cap, bool carried) { return !carried && Allowed(runtime, cap); }

uint32_t Set(uint32_t bits, Cap cap, bool on) { return on ? bits | Value(cap) : bits & ~Value(cap); }
uint32_t Flip(uint32_t bits, Cap cap) { return bits ^ Value(cap); }
uint32_t AddCap(uint32_t runtime, Cap cap) { return runtime | Value(cap); }
uint32_t RemoveCap(uint32_t runtime, Cap cap) { return runtime & ~Value(cap); }
uint32_t RestoreCaps(uint32_t blueprint) { return blueprint; }

std::string NamesForMask(uint32_t runtime) {
	std::string names;
	for (const Cap cap : CAPS) {
		if (!Allowed(runtime, cap)) continue;
		if (!names.empty()) names += ',';
		names += Name(cap);
	}
	return names;
}

void SyncUpgrades(uint32_t blueprint, uint32_t managed, uint32_t installed, uint32_t& runtime, uint32_t& bits) {
	managed &= ~blueprint;
	const uint32_t next = (runtime & ~managed) | (installed & managed);
	const uint32_t added = next & ~runtime;
	for (const Cap cap : CAPS)
		if (Allowed(added, cap)) bits = Set(bits, cap, !Inverted(cap));
	runtime = next;
}

bool UpgradeLocked(Cap cap, bool upgrading) {
	return upgrading && (cap == Cap::Weapon || cap == Cap::Production || cap == Cap::Generic || cap == Cap::Special);
}

uint32_t Unlocked(uint32_t runtime, bool upgrading) {
	for (const Cap cap : CAPS)
		if (UpgradeLocked(cap, upgrading)) runtime = RemoveCap(runtime, cap);
	return runtime;
}

uint32_t Offered(uint32_t runtime, bool upgrading, uint32_t taken) { return Unlocked(runtime, upgrading) & ~taken; }

bool Inverted(Cap cap) {
	switch (cap) {
		case Cap::Jamming: case Cap::Intel: case Cap::Production: case Cap::Stealth: case Cap::Generic: case Cap::Cloak:
			return true;
		default: return false;
	}
}

bool Working(uint32_t bits, Cap cap) {
	const bool set = Test(bits, cap);
	return Inverted(cap) ? !set : set;
}

// PARITY (icons I-7): the shield or an inverted switch turned off; weapon and special are modes, never a pause
bool PausedLook(uint32_t runtime, uint32_t bits) {
	for (const Cap cap : CAPS)
		if ((cap == Cap::Shield || Inverted(cap)) && Allowed(runtime, cap) && !Working(bits, cap)) return true;
	return false;
}

bool Wanted(bool hasParam, float param, bool current) { return hasParam ? param >= 0.5f : !current; }

} // namespace KT1::Core::Toggles
