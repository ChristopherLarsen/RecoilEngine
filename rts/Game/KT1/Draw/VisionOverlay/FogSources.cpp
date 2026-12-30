/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 VisionFog: FogSources.h.

#include "FogSources.h"

#include "Game/KT1/Host/ReadAhead.h"

#include <cstdlib>
#include <string>
#include <string_view>

namespace KT1::VisionFog {
namespace {

const std::string VISION_PARAM = "int_vision";
const std::string FAKE_PARAM = "spc_blip";   // a fake contact (Host/Fakes.h): it lights nothing and leaves no ghost
const std::string LANDED_PARAM = "int_landed";
const std::string LIVE_PARAM = "int_vision_live";

bool IsFake(const DrawView& view, int defId) {
	std::string_view text;
	return view.UnitDefParam(defId, FAKE_PARAM, text) && text == "1";
}

float VisionOf(const DrawView& view, int defId) {
	std::string_view text;
	const bool param = view.UnitDefParam(defId, VISION_PARAM, text);
	UnitDefView def;
	const float sight = view.UnitDefInfo(defId, def) ? def.sight : 0.0f;
	return VisionElmos(param, param ? std::strtof(std::string(text).c_str(), nullptr) : 0.0f, sight, IsFake(view, defId));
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
		def.radius = VisionOf(view, defId);
	}
	// A buff can change the radius of any source, including a previously static definition.
	float live = -1.0f;
	if (view.UnitRulesParam(unit, LIVE_PARAM, live) && live >= 0.0f) return live;
	float down = 0.0f;
	const bool isDown = def.flies && view.UnitRulesParam(unit, LANDED_PARAM, down) && down == 1.0f;
	return CircleElmos(def.radius, def.flies, isDown, landed);
}

void Sources::ReadUnits(const DrawView& view) {
	units.clear();
	const auto who = view.Viewer();
	const int me = who.team;
	const Focus focus{me, who.allyTeam, who.fullView, who.globalLos};
	if (!focus.CanReadTeam(view.TeamAllyTeam(me))) return;
	bool dynamic = false;
	sharedTeams.assign(view.TeamCount(), false);
	for (int team = 0; team < view.TeamCount(); ++team) {
		if (!SharesSight(team == me, view.TeamsAllied(me, team), view.TeamsAllied(team, me))) continue;
		if (!view.TeamUnits(team, teamUnits)) {
			// TeamUnits deliberately exposes only the fixed ally team.
			// A negotiated alliance shares sight, not private team data.
			sharedTeams[team] = true;
			dynamic = true;
			continue;
		}
		units.insert(units.end(), teamUnits.begin(), teamUnits.end());
	}
	if (!dynamic) return;
	for (const int id : view.UnitIds()) {
		UnitStatus s;
		if (view.Status(id, s) && s.inLos && s.team >= 0 && s.team < view.TeamCount() && sharedTeams[s.team])
			units.push_back(id);
	}
}

void Sources::ReadLit(const DrawView& view, std::vector<Lit>& out) {
	out.clear();
	ReadUnits(view);
	const auto plain = [&](int id) {
		UnitStatus s;
		if (view.Carried(id) || !view.Status(id, s) || s.defId <= 0) return;
		if (const float r = Radius(view, id, s.defId); r > 0.0f) out.push_back(Lit::From(r, s.uniformSlot, s.pos.x, s.pos.z));
	};
	if (!ReadAhead::For(units.size())) {
		for (const int id: units) plain(id);
		return;
	}
	rows.resize(units.size());
	ReadAhead::Each(units.size(), [&](size_t i) { rows[i] = ReadRow(view, units[i]); });
	for (size_t i = 0; i < units.size(); ++i) {
		const size_t before = out.size();
		if (rows[i].found == Found::Ask) { plain(units[i]); continue; }
		if (ReadAhead::Checks()) {
			plain(units[i]);
			const bool lights = out.size() > before;
			if (lights != (rows[i].found == Found::Lights) || (lights && !(out.back() == rows[i].lit))) ReadAhead::Mismatch("a unit's sight circle", i);
			out.resize(before);
		}
		if (rows[i].found == Found::Lights) out.push_back(rows[i].lit);
	}
}

Sources::Row Sources::ReadRow(const DrawView& view, int id) {
	UnitStatus s;
	if (view.Carried(id) || !view.Status(id, s) || s.defId <= 0) return {};
	if (static_cast<size_t>(s.defId) >= defs.size() || defs[s.defId].radius < 0.0f) return {Found::Ask, {}};   // Radius would fill it in
	const float r = Radius(view, id, s.defId);
	return r > 0.0f ? Row{Found::Lights, Lit::From(r, s.uniformSlot, s.pos.x, s.pos.z)} : Row{};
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
	if (!view.Status(unit, s) || !view.UnitDefInfo(s.defId, def)) return;
	const int me = view.Viewer().team;
	const bool friendly = SharesSight(s.team == me, view.TeamsAllied(me, s.team), view.TeamsAllied(s.team, me));
	if (!LeavesGhost({def.immobile, def.canMove, IsFake(view, s.defId), friendly})) return;
	book.Note(unit, {def.immobile, def.canMove, false, friendly}, {s.defId, s.team, s.pos, view.Heading(unit), live});
}

void Ghosts::Scan(const DrawView& view) {
	book.Clear();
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
		case Kind::UnitLeftLos: book.Left(event.id); break;
		case Kind::UnitDestroyed:
		case Kind::UnitGiven:
		case Kind::UnitTaken: Drop(event.id); break;
		case Kind::PlayerChanged: Scan(view); break;
		default: break;
	}
}

} // namespace KT1::VisionFog
