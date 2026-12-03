/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 VisionFog: FogSources.h.

#include "FogSources.h"

#include <cstdlib>
#include <string>
#include <string_view>

namespace KT1::VisionFog {
namespace {

constexpr float MAP_UNIT = 8.0f;          // REQ OUT-0001: elmos per map unit
constexpr float DEFAULT_VISION = 10.0f;   // PARITY R2-MEASURED O9: a vision-0 structure's circle, map units
const std::string VISION_PARAM = "int_vision";
const std::string FAKE_PARAM = "spc_blip";   // a fake contact (Host/Fakes.h): it lights nothing and leaves no ghost
const std::string LANDED_PARAM = "int_landed";

// RAD.Vision(RAD.Of(def)): the parameter when there is one (0 or no number: none), else the engine's sight
float VisionOf(const DrawView& view, int defId) {
	std::string_view text;
	float units = 0.0f;
	if (view.UnitDefParam(defId, VISION_PARAM, text)) {
		units = std::strtof(std::string(text).c_str(), nullptr);
	} else {
		UnitDefView def;
		if (view.UnitDefInfo(defId, def)) units = def.sight / MAP_UNIT;
	}
	return (units > 0.0f ? units : DEFAULT_VISION) * MAP_UNIT;
}

bool IsFake(const DrawView& view, int defId) {
	std::string_view text;
	return view.UnitDefParam(defId, FAKE_PARAM, text) && text == "1";
}

} // namespace

void Sources::Reset() {
	defs.clear();
	overrides.clear();
	circles.clear();
}

void Sources::SetRadius(int unit, float radius) {
	if (radius < 0.0f) overrides.erase(unit);
	else overrides[unit] = radius;
}

float Sources::Radius(const DrawView& view, int unit, int defId) {
	if (!overrides.empty()) {
		if (const auto it = overrides.find(unit); it != overrides.end()) return it->second;
	}
	if (static_cast<size_t>(defId) >= defs.size()) defs.resize(defId + 1);
	DefFacts& def = defs[defId];
	if (def.radius < 0.0f) {
		UnitDefView info;
		def.flies = view.UnitDefInfo(defId, info) && info.canFly;
		def.radius = IsFake(view, defId) ? 0.0f : VisionOf(view, defId);
	}
	float down = 0.0f;
	const bool isDown = def.flies && view.UnitRulesParam(unit, LANDED_PARAM, down) && down == 1.0f;
	return isDown ? def.radius * landed : def.radius;
}

void Sources::ReadUnits(const DrawView& view) {
	units.clear();
	const int me = view.Viewer().team;
	for (int team = 0; team < view.TeamCount(); ++team) {
		if (team != me && !view.TeamsAllied(me, team)) continue;
		if (!view.TeamUnits(team, teamUnits)) continue;
		units.insert(units.end(), teamUnits.begin(), teamUnits.end());
	}
}

void Sources::ReadLit(const DrawView& view, std::vector<Lit>& out) {
	out.clear();
	ReadUnits(view);
	for (const int id: units) {
		UnitStatus s;
		if (view.Carried(id) || !view.Status(id, s) || s.defId <= 0) continue;
		if (const float r = Radius(view, id, s.defId); r > 0.0f) out.push_back({r, static_cast<float>(s.uniformSlot)});
	}
}

void Sources::ReadCircles(const DrawView& view) {
	circles.clear();
	ReadUnits(view);
	for (const int id: units) {
		UnitView u;
		if (view.Carried(id) || !view.Unit(id, u) || u.defId <= 0) continue;
		if (const float r = Radius(view, id, u.defId); r > 0.0f) circles.push_back({u.drawPos.x, u.drawPos.z, r});
	}
}

bool Sources::Inside(float x, float z, float margin) const {
	for (const Source& c: circles) {
		const float r = c.radius - margin, dx = x - c.x, dz = z - c.z;
		if (r > 0.0f && dx * dx + dz * dz <= r * r) return true;
	}
	return false;
}

void Ghosts::Note(const DrawView& view, int unit, bool live) {
	UnitStatus s;
	UnitDefView def;
	if (!view.Status(unit, s) || !view.UnitDefInfo(s.defId, def) || def.canMove || !def.immobile || IsFake(view, s.defId)) return;
	const int me = view.Viewer().team;
	if (s.team == me || view.TeamsAllied(me, s.team)) return;
	ghosts[unit] = {s.defId, s.team, s.pos, view.Heading(unit), live};
}

void Ghosts::Scan(const DrawView& view) {
	ghosts.clear();
	for (const int id: view.UnitIds()) {
		UnitStatus s;
		if (!view.Status(id, s)) continue;
		if (s.inLos) Note(view, id, true);
		else if (s.seenBefore) Note(view, id, false);
	}
}

void Ghosts::Apply(const DrawView& view, const DrawFeed::Event& event) {
	using DrawFeed::Kind;
	switch (event.kind) {
		case Kind::UnitEnteredLos: Note(view, event.id, true); break;
		case Kind::UnitLeftLos:
			if (const auto it = ghosts.find(event.id); it != ghosts.end()) it->second.live = false;
			break;
		case Kind::UnitDestroyed:
		case Kind::UnitGiven:
		case Kind::UnitTaken: Drop(event.id); break;
		case Kind::PlayerChanged: Scan(view); break;
		default: break;
	}
}

} // namespace KT1::VisionFog
