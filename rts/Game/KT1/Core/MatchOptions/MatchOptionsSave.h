/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_MATCH_OPTIONS_SAVE_H
#define KT1_CORE_MATCH_OPTIONS_SAVE_H

#include "Game/KT1/Core/MatchOptions/MatchOptionsCore.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::MatchOptions {

constexpr uint32_t SAVE_VERSION = 2; // H06: resolved option values, the first-frame freeze, and since 2 the units whose button goes.
using Units = std::vector<int32_t>;  // in the order they came

inline void Save(KT1::Core::Registry::Writer& out, const Config& config, bool started, const Units& hide = {}) {
	out.Bool(started);
	out.U32(static_cast<uint32_t>(config.size()));
	for (const auto& [id, value] : config) {
		out.Str(id);
		out.U8(static_cast<uint8_t>(value.kind));
		switch (value.kind) {
			case Value::Kind::Bool: out.Bool(value.b); break;
			case Value::Kind::Number: out.F32(value.n); break;
			case Value::Kind::String: out.Str(value.s); break;
			case Value::Kind::Nil: break;
		}
	}
	out.U32(static_cast<uint32_t>(hide.size()));
	for (const int32_t id : hide) out.I32(id);
}

// the whole chunk, to its end; false: nothing is changed
inline bool Load(KT1::Core::Registry::Reader& in, Config& config, bool& started, Units& hide) {
	const uint8_t savedStarted = in.U8();
	if (savedStarted > 1 || in.U32() != config.size()) return false;
	Config saved;
	for (const auto& [id, value] : config) {
		if (in.Str() != id || in.U8() != static_cast<uint8_t>(value.kind)) return false;
		switch (value.kind) {
			case Value::Kind::Bool: {
				const uint8_t flag = in.U8();
				if (flag > 1) return false;
				saved.emplace(id, Value::Bool(flag != 0));
				break;
			}
			case Value::Kind::Number: saved.emplace(id, Value::Number(in.F32())); break;
			case Value::Kind::String: saved.emplace(id, Value::String(in.Str())); break;
			case Value::Kind::Nil: saved.emplace(id, Value::Nil()); break;
		}
	}
	const uint32_t n = in.U32();
	if (!in.Ok() || !in.Fits(n, sizeof(int32_t))) return false;
	Units units(n);
	for (int32_t& id : units) id = in.I32();
	if (!in.Ok() || !in.AtEnd()) return false;
	hide = std::move(units);
	config = std::move(saved);
	started = savedStarted != 0;
	return true;
}

inline bool LoadChecked(KT1::Core::Registry::Reader& in, Config& config, bool& started, Units& hide,
		const Config& published, bool expectedStarted) {
	Config candidate = config;
	bool candidateStarted = false;
	Units units;
	if (!Load(in, candidate, candidateStarted, units) || candidateStarted != expectedStarted || candidate.size() != published.size())
		return false;
	for (const auto& [id, value] : candidate) {
		const auto expected = published.find(id);
		if (expected == published.end() || value.kind != expected->second.kind) return false;
		if (value.kind == Value::Kind::Number) {
			// Use the exact saved float bits, including a legal lenient value's representation.
			if (std::memcmp(&value.n, &expected->second.n, sizeof(value.n)) != 0) return false;
		} else if (value != expected->second) {
			return false;
		}
	}
	hide = std::move(units);
	config = std::move(candidate);
	started = candidateStarted;
	return true;
}

} // namespace KT1::Core::MatchOptions

#endif
