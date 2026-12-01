/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_MATCH_OPTIONS_SAVE_H
#define KT1_CORE_MATCH_OPTIONS_SAVE_H

#include "Game/KT1/Core/MatchOptions/MatchOptionsCore.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::MatchOptions {

constexpr uint32_t SAVE_VERSION = 1; // H06: resolved option values and the first-frame freeze.

inline void Save(KT1::Core::Registry::Writer& out, const Config& config, bool started) {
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
}

inline bool Load(KT1::Core::Registry::Reader& in, Config& config, bool& started) {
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
	if (!in.Ok() || !in.AtEnd()) return false;
	config = std::move(saved);
	started = savedStarted != 0;
	return true;
}

} // namespace KT1::Core::MatchOptions

#endif
