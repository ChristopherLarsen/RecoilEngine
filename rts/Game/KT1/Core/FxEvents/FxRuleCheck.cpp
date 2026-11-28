/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: check mode. See FxRuleCheck.h. No engine include.

#include "Game/KT1/Core/FxEvents/FxRuleCheck.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "Game/KT1/Core/FxEvents/FxEvent.h"

namespace KT1::Core::Fx {

namespace {

constexpr float NO_FROM = -1e9f;   // DESIGN: fx_core.lua's x of "the shooter is unknown" in fx_depth_intercept

constexpr size_t KINDS = static_cast<size_t>(CheckKind::Count);
// by kind: the Lua message name and the numbers it carries
constexpr std::array<const char*, KINDS> MESSAGES = {"fx_scale", "fx_parity_scorch", "fx_depth_hit", "fx_depth_intercept",
	"fx_script_blast", "fxev_tele", "fxev_crash", "fxev_rem", "fxev_sac"};   // DESIGN: the gadgets' message names
constexpr std::array<int32_t, KINDS> FIELDS = {1, 5, 4, 7, 4, 7, 1, 4, 7};   // DESIGN: numbers per message

bool Same(float a, float b) { return std::memcmp(&a, &b, sizeof(float)) == 0; }

bool Same(const CheckRecord& a, const CheckRecord& b) {
	if (a.kind != b.kind || a.count != b.count) return false;
	for (int32_t i = 0; i < a.count; ++i)
		if (!Same(a.v[i], b.v[i])) return false;
	return true;
}

float F(int32_t v) { return static_cast<float>(v); }

void Put(CheckRecord& r, CheckKind kind, std::initializer_list<float> values) {
	r.kind = kind;
	r.count = 0;
	r.v = {};
	for (const float v: values) r.v[r.count++] = v;
}

bool RecordOfRelay(const SimHost::DisplayEvent& e, CheckRecord& out) {
	if (Teleport t; e.Payload(t)) {
		Put(out, CheckKind::Teleport, {F(static_cast<int32_t>(t.kind)), F(t.unit), t.from.x, t.from.z, t.to.x, t.to.z, t.value});
		return true;
	}
	if (Crash c; e.Payload(c)) {
		Put(out, CheckKind::Crash, {F(c.unit)});
		return true;
	}
	if (Remnant m; e.Payload(m)) {
		Put(out, CheckKind::Remnant, {F(m.unit), m.pos.x, m.pos.y, m.pos.z});
		return true;
	}
	if (Sacrifice s; e.Payload(s)) {
		Put(out, CheckKind::Sacrifice, {F(s.engineer), F(s.site), s.pos.x, s.pos.y, s.pos.z, s.before, s.after});
		return true;
	}
	return false;
}

bool Nonzero(const Vec3& v) { return v.x != 0 || v.y != 0 || v.z != 0; }

std::string Text(const Vec3& v) {
	char line[96];   // DESIGN: three floats
	std::snprintf(line, sizeof(line), "(%.9g, %.9g, %.9g)", v.x, v.y, v.z);
	return line;
}

void Differ(CheckResult& r, const std::string& what) {
	++r.differed;
	if (r.detail.empty()) r.detail = what;
}

} // namespace

bool RecordOfEvent(const SimHost::DisplayEvent& e, CheckRecord& out) {
	if (Scale s; e.Payload(s)) {
		Put(out, CheckKind::Scale, {s.scale});
		return true;
	}
	if (Scorch s; e.Payload(s)) {
		if (s.source != ScorchSource::Parity) return false;   // gfx_scorch's and fx_blasts' messages
		Put(out, CheckKind::ParityScorch, {F(s.weaponDef), s.pos.x, s.pos.z, s.size, s.lifeS});
		return true;
	}
	if (DepthHit d; e.Payload(d)) {
		Put(out, CheckKind::DepthHit, {d.pos.x, d.pos.y, d.pos.z, F(d.tier)});
		return true;
	}
	if (DepthIntercept d; e.Payload(d)) {
		Put(out, CheckKind::DepthIntercept, {d.pos.x, d.pos.y, d.pos.z, F(d.hasFrom), d.from.x, d.from.y, d.from.z});
		return true;
	}
	if (ScriptBlast s; e.Payload(s)) {
		Put(out, CheckKind::ScriptBlast, {F(static_cast<int32_t>(s.tree)), s.pos.x, s.pos.y, s.pos.z});
		return true;
	}
	return RecordOfRelay(e, out);
}

bool RecordOfMessage(std::string_view message, std::span<const float> args, CheckRecord& out) {
	size_t kind = 0;
	while (kind < KINDS && message != MESSAGES[kind]) ++kind;
	if (kind == KINDS) return false;
	out = {};
	out.kind = static_cast<CheckKind>(kind);
	out.count = FIELDS[kind];
	for (int32_t i = 0; i < out.count && i < static_cast<int32_t>(args.size()); ++i) out.v[i] = args[i];
	if (out.kind != CheckKind::DepthIntercept) return true;
	// the Lua's x, y, z, sx, sy, sz as the event's x, y, z, hasFrom, from
	const float x = out.v[0], y = out.v[1], z = out.v[2];
	const auto at = [&](size_t i) { return (i < args.size()) ? args[i] : 0.0f; };
	const float sx = at(3), sy = at(4), sz = at(5);   // DESIGN: the message's fourth to sixth numbers
	if (Same(sx, NO_FROM)) Put(out, CheckKind::DepthIntercept, {x, y, z, 0.0f, 0.0f, 0.0f, 0.0f});
	else Put(out, CheckKind::DepthIntercept, {x, y, z, 1.0f, sx, sy, sz});
	return true;
}

std::string Describe(const CheckRecord& r) {
	const size_t kind = static_cast<size_t>(r.kind);
	std::string text = (kind < KINDS) ? MESSAGES[kind] : "?";
	for (int32_t i = 0; i < r.count; ++i) {
		char number[32];   // DESIGN: one float
		std::snprintf(number, sizeof(number), " %.9g", r.v[i]);
		text += number;
	}
	return text;
}

void FxRuleCheck::StartStep() { impulses.clear(); }

void FxRuleCheck::Native(const SimHost::DisplayEvent& e) {
	CheckRecord r;
	if (RecordOfEvent(e, r)) native.push_back(r);
}

bool FxRuleCheck::Lua(std::string_view message, std::span<const float> args) {
	CheckRecord r;
	if (!RecordOfMessage(message, args, r)) return false;
	lua.push_back(r);
	return true;
}

void FxRuleCheck::LuaImpulse(int32_t feature, float vx, float up, float vz) {
	Vec3& v = impulses[feature];
	v.x = v.x + vx;
	v.z = v.z + vz;
	if (up > 0.0f) v.y = v.y + up;
}

void FxRuleCheck::CompareEvents(CheckResult& r) const {
	const size_t n = (native.size() > lua.size()) ? native.size() : lua.size();
	for (size_t i = 0; i < n; ++i) {
		++r.compared;
		if (i < native.size() && i < lua.size() && Same(native[i], lua[i])) continue;
		Differ(r, "event " + std::to_string(i) + " native=" + (i < native.size() ? Describe(native[i]) : "none")
			+ " lua=" + (i < lua.size() ? Describe(lua[i]) : "none"));
	}
}

void FxRuleCheck::CompareColumn(const WreckState& wrecks, CheckResult& r) const {
	std::map<int32_t, std::array<Vec3, 2>> both;   // [0] native, [1] Lua
	for (DenseIndex::Slot i = 0; i < wrecks.moving.Size(); ++i)
		if (Nonzero(wrecks.impulse[i])) both[wrecks.moving.IdOf(i)][0] = wrecks.impulse[i];
	for (const auto& [feature, v]: impulses)
		if (Nonzero(v)) both[feature][1] = v;
	for (const auto& [feature, pair]: both) {
		++r.compared;
		const Vec3& a = pair[0];
		const Vec3& b = pair[1];
		if (Same(a.x, b.x) && Same(a.y, b.y) && Same(a.z, b.z)) continue;
		Differ(r, "wreck_impulse feature " + std::to_string(feature) + " native=" + Text(a) + " lua=" + Text(b));
	}
}

CheckResult FxRuleCheck::Close(const WreckState& wrecks) {
	CheckResult r;
	CompareEvents(r);
	CompareColumn(wrecks, r);
	native.clear();
	lua.clear();
	return r;
}

void FxRuleCheck::Clear() {
	native.clear();
	lua.clear();
	impulses.clear();
}

} // namespace KT1::Core::Fx
