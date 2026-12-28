/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxFields rules, engine-free: the cases of the removed Lua (fx_shield_fx.lua, fx_blast.lua, fx_depth.lua). Run:
// python -I tools/engine/core_tests.py --tree rc-<yours> --only FXF-

#include "../KT1Test.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/Shields/ShieldState.h"
#include "Game/KT1/Draw/FxFields/FxFieldsConfig.h"

using namespace KT1::FxFields;
namespace Fx = KT1::Core::Fx;

namespace {
bool Near(float a, float b, float by = 0.001f) { return std::fabs(a - b) <= by; }
Fx::ShieldState State(int up, float fraction) {
	Fx::ShieldState e;
	e.unit = 5;
	e.up = static_cast<int8_t>(up);
	e.fraction = fraction;
	e.radius = 100.0f;
	return e;
}
} // namespace

KT1_CASE("FXF-SHIELD", "up assembles, one that breaks or is switched off is gone at once, gone forgets") {
	ShieldConfig c;
	ShieldState s;
	InitShields(s, c, 16);
	KT1_CHECK(OnShieldState(s, c, State(1, 1.0f), 10.0f) == ShieldChange::None);
	Shield& sh = s.shields[s.units.SlotOf(5)];
	KT1_CHECK(Near(Assemble(c, sh, 10.45f), 0.5f));
	KT1_CHECK(OnShieldState(s, c, State(0, 0.6f), 20.0f) == ShieldChange::PowerDown);
	KT1_CHECK(!sh.up && !Animating(c, sh, 20.0f));   // PARITY: lua/shield.lua RemoveShield
	KT1_CHECK(OnShieldState(s, c, State(1, 0.2f), 22.0f) == ShieldChange::Assemble);
	KT1_CHECK(OnShieldState(s, c, State(0, 0.02f), 25.0f) == ShieldChange::Collapse);
	KT1_CHECK(!sh.up && !Animating(c, sh, 25.0f));
	KT1_CHECK(Near(ShieldOpacity(c, 1.0f), 0.1f) && Near(ShieldOpacity(c, 0.0f), 1.0f) && Near(ShieldFlicker(c, 0.0f), 0.85f)
		&& ShieldFlicker(c, 0.5f) == 0.0f);
	OnShieldState(s, c, State(1, 1.0f), 30.0f);
	KT1_CHECK(Near(ShownGlow(c, sh, 31.0f), 1.0f) && Near(ShownGlow(c, sh, 34.5f), 0.5f) && ShownGlow(c, sh, 37.5f) == 0.0f);
	OnShieldState(s, c, State(-1, 0.0f), 26.0f);
	KT1_CHECK_EQ(s.units.Size(), 0);
}

KT1_CASE("FXF-GREY-PERSONAL", "resolve a visible Grey personal shield once, honour the first scene override and retain hit state") {
	ShieldConfig c;
	ShieldState s;
	InitShields(s, c, 16);
	const ShieldPlace place{{1, 2, 3}, {1, 9, 3}, 20.0f, {}, {}};
	constexpr std::string_view names[] = {"hum_cmd_01", "ara_cmd_01", "y_cmd_01", "z_cmd_01", "y_cmd"};
	for (const auto name : names) {
		Fx::UnitDefFx def;
		def.flags = Fx::UnitDefFlag::Command;
		std::copy(name.begin(), name.end(), def.name);
		for (const bool named : {false, true}) {
			auto e = State(1, 1.0f);
			e.kind = Fx::ShieldKind::Personal;
			OnShieldState(s, c, e, 0, named);
			Shield& sh = s.shields[s.units.SlotOf(5)];
			KT1_CHECK(sh.StyleFaction() == Fx::Faction::Human);
			OnShieldState(s, c, e, 0.1f);   // no change to the first override
			sh.ResolvePersonal(def);
			const bool grey = !named && name == "y_cmd_01";
			const auto before = PackShield(c, sh, place, 0.25f, true);
			KT1_CHECK(Near(before.rim[3], grey ? 2 : 0));
			KT1_CHECK(Near(before.fill[0], grey ? 0.784f : 0.498f) && Near(before.fill[1], grey ? 0.722f : 0.827f));
			KT1_CHECK(Near(before.fill[2], 1) && Near(before.fill[3], grey ? 0.24f : 0.30f));
			KT1_CHECK(OnShieldHit(s, c, 5, 0.3f));
			AddPatch(s, c, 5, {100, 50, 0}, {}, 0.3f);
			OnShieldState(s, c, e, 0.4f);
			auto after = PackShield(c, sh, place, 0.4f, true);
			PackHits(c, sh, 0.4f, s.texels, after);
			KT1_CHECK(Near(after.hits[1], 1) && Near(after.rim[3], before.rim[3]) && Near(after.fill[3], before.fill[3]));
			KT1_CHECK(Near(PackShield(c, sh, place, 0.4f, false).rim[3], before.rim[3]));
			e.kind = Fx::ShieldKind::Bubble;
			OnShieldState(s, c, e, 0.5f);
			KT1_CHECK(sh.StyleFaction() == Fx::Faction::Human);
			OnShieldState(s, c, State(-1, 0), 0.6f);
		}
	}
}

KT1_CASE("FXF-HIT", "a hit counts for 2 s; a dome's stays above the ground; a hit makes the fall a collapse") {
	ShieldConfig c;
	ShieldState s;
	InitShields(s, c, 16);
	KT1_CHECK(!OnShieldHit(s, c, 5, 0.0f));      // no such shield
	OnShieldState(s, c, State(1, 0.5f), 0.0f);
	KT1_CHECK(OnShieldHit(s, c, 5, 1.45f));
	AddPatch(s, c, 5, {100, -50, 0}, {0, 0, 0}, 1.45f);
	const Shield& sh = s.shields[s.units.SlotOf(5)];
	KT1_CHECK(sh.hits.size() == 1u && sh.hits[0].dir.y > 0.04f && Near(RippleAge(c, sh, sh.hits[0], 2.45f), 0.5f));
	KT1_CHECK(RippleAge(c, sh, sh.hits[0], 3.44f) > 0.99f && RippleAge(c, sh, sh.hits[0], 3.46f) < 0.0f);
	KT1_CHECK(OnShieldState(s, c, State(0, 0.5f), 1.5f) == ShieldChange::Collapse);
	const ShieldInstance o = PackShield(c, sh, {{1, 2, 3}, {1, 9, 3}, 20.0f, {}}, 1.6f, true);
	KT1_CHECK(Near(o.posRad[1], 2) && Near(o.state[3], 1) && Near(o.posRad[3], 100) && o.hits[1] == 0.0f);
	KT1_CHECK(OnShieldState(s, c, State(1, 1.0f), 1.65f) == ShieldChange::Assemble);
	KT1_CHECK(sh.hits.empty());
	KT1_CHECK(OnShieldState(s, c, State(0, 1.0f), 1.7f) == ShieldChange::PowerDown);
}

KT1_CASE("FXF-HIT-LIFE", "PARITY lua/shield.lua CzarShield CreateImpactEffect: a shield's own patch life, 5 s, holds over the common 2 s") {
	ShieldConfig c;
	ShieldState s;
	InitShields(s, c, 16);
	Fx::ShieldState e = State(1, 1.0f);
	e.kind = Fx::ShieldKind::Personal;
	e.patchLife = 5.0f;
	OnShieldState(s, c, e, 0.0f);
	const Shield& sh = s.shields[s.units.SlotOf(5)];
	AddPatch(s, c, 5, {100, 50, 0}, {0, 0, 0}, 10.0f);
	KT1_CHECK(Near(RippleAge(c, sh, sh.hits[0], 12.5f), 0.5f));
	KT1_CHECK(RippleAge(c, sh, sh.hits[0], 14.9f) > 0.9f && RippleAge(c, sh, sh.hits[0], 15.1f) < 0.0f);
	KT1_CHECK(OnShieldHit(s, c, 5, 14.9f) && sh.hits.size() == 1u);   // a later hit keeps the live one
	KT1_CHECK(OnShieldHit(s, c, 5, 15.1f) && sh.hits.empty());
}

KT1_CASE("FXF-HIT-CZAR", "PARITY lua/shield.lua CzarShield CreateImpactEffect: past 1 map unit above or below, the pulse stands over the middle; else at the hit") {
	ShieldConfig c;
	ShieldState s;
	InitShields(s, c, 16);
	Fx::ShieldState e = State(1, 1.0f);
	e.kind = Fx::ShieldKind::Czar;
	OnShieldState(s, c, e, 0.0f);
	const Shield& sh = s.shields[s.units.SlotOf(5)];
	AddPatch(s, c, 5, {40, 10, 30}, {0, 0, 0}, 1.0f);     // 1.25 map units up
	AddPatch(s, c, 5, {40, -10, 30}, {0, 0, 0}, 1.0f);
	AddPatch(s, c, 5, {40, 6, 30}, {0, 0, 0}, 1.0f);     // 0.75: the edge
	KT1_CHECK_EQ(sh.hits.size(), 3u);
	KT1_CHECK(Near(sh.hits[0].dir.y, 1.0f) && Near(sh.hits[0].dir.x, 0.0f) && Near(sh.hits[1].dir.y, -1.0f));
	KT1_CHECK(Near(sh.hits[2].dir.x, 0.7943f) && Near(sh.hits[2].dir.y, 0.1191f));
	std::vector<HitTexel> list;
	ShieldInstance o{};
	PackHits(c, sh, 1.35f, list, o);                     // half of its light's time: the two large pulses are marked for the shader
	KT1_CHECK(list.size() == 3u && Near(list[0].age, 2.5f) && Near(list[1].age, 2.5f) && Near(list[2].age, 0.5f));
	Shield worn = sh;
	worn.kind = Fx::ShieldKind::Personal;
	KT1_CHECK(Near(DrawRadius(c, sh, 20.0f), DrawRadius(c, worn, 20.0f)));
	e.unit = 6;
	e.kind = Fx::ShieldKind::Personal;                   // any other worn shield: at the hit
	OnShieldState(s, c, e, 0.0f);
	AddPatch(s, c, 6, {30, 40, 0}, {0, 0, 0}, 1.0f);
	KT1_CHECK(Near(s.shields[s.units.SlotOf(6)].hits[0].dir.x, 0.6f));
}

KT1_CASE("FXF-HIT-SHOWN", "PARITY effects/mesh.fx ShieldImpact: a hit's light is gone after 0.7 s, 1.27 s on an Arachnid shield, it lights under 1 % of the bubble, and the hit counts on for its 2 s") {
	ShieldConfig c;
	ShieldState s;
	InitShields(s, c, 16);
	for (const Fx::Faction f : {Fx::Faction::Human, Fx::Faction::Arachnid, Fx::Faction::Grey, Fx::Faction::Hadean}) {
		Fx::ShieldState e = State(1, 1.0f);
		e.unit = 10 + static_cast<int>(f);
		e.faction = f;
		OnShieldState(s, c, e, 0.0f);
		AddPatch(s, c, e.unit, {100, 50, 0}, {0, 0, 0}, 20.0f);   // the dome's own show is long over
		const Shield& sh = s.shields[s.units.SlotOf(e.unit)];
		const float gone = f == Fx::Faction::Arachnid ? 1.27f : 0.7f;
		KT1_CHECK(Near(HitAge(c, sh, sh.hits[0], 20.0f + gone * 0.5f), 0.5f) && Animating(c, sh, 20.0f + gone * 0.9f));
		KT1_CHECK(HitAge(c, sh, sh.hits[0], 20.01f + gone) < 0.0f && !Animating(c, sh, 20.01f + gone));
		KT1_CHECK(RippleAge(c, sh, sh.hits[0], 21.9f) > 0.9f && RippleAge(c, sh, sh.hits[0], 22.1f) < 0.0f);
		std::vector<HitTexel> list;
		ShieldInstance o{};
		PackHits(c, sh, 20.01f + gone, list, o);
		KT1_CHECK(list.empty() && o.hits[1] == 0.0f);
	}
	KT1_CHECK(Near(c.human.hit_full_s, 0.2f) && Near(c.arachnid.hit_full_s, 0.6f));
	// a hit's light keeps to its own place: a cap of chord r covers r * r / 4 of the sphere, so six hits side by side light under 4 % of it
	for (const ShieldStyle* st : {&c.human, &c.grey, &c.hadean}) KT1_CHECK(st->hit_reach > 0.0f && 6.0f * st->hit_reach * st->hit_reach / 4.0f < 0.04f);
	KT1_CHECK(Near(c.arachnid.hit_reach, 0.28f));
}

KT1_CASE("FXF-HIT-THIN", "PARITY lua/shield.lua ApplyDamage: above ten live patches a hit makes none when 0.2 size <= roll < live") {
	for (int roll = 1; roll <= 26; ++roll) KT1_CHECK(!Thinned(10, 26.0f, roll));
	KT1_CHECK(!Thinned(11, 26.0f, 5) && Thinned(11, 26.0f, 6) && Thinned(11, 26.0f, 10) && !Thinned(11, 26.0f, 11));
	KT1_CHECK(!Thinned(40, 26.0f, 5) && Thinned(40, 26.0f, 26));
	KT1_CHECK(Thinned(11, 3.0f, 1) && Thinned(11, 3.0f, 3));   // PARITY UEL0001_unit.bp:441: a commander's personal shield, 3 across: always thinned
}

KT1_CASE("FXF-HIT-HEAVY", "under heavy fire patches are thinned, none is cut short, and the live ones pass ten") {
	ShieldConfig c;
	ShieldState s;
	InitShields(s, c, 16);
	OnShieldState(s, c, State(1, 1.0f), 0.0f);   // 100 elmos: 25 across
	const Shield& sh = s.shields[s.units.SlotOf(5)];
	int made = 0;
	size_t most = 0;
	float now = 1.0f;
	std::vector<float> born;
	for (int i = 0; i < 2000; ++i, now += 0.005f) {   // 200 a second
		if (OnShieldHit(s, c, 5, now)) {
			AddPatch(s, c, 5, {100, 50, 0}, {0, 0, 0}, now);
			born.push_back(now);
			++made;
		}
		if (i < 11) KT1_CHECK_EQ(made, i + 1);       // the first eleven always
		size_t live = 0;
		for (const float t : born) live += (now - t) / c.ripple_life_s < 1.0f;
		size_t kept = 0;
		for (const ShieldHitMark& h : sh.hits) kept += RippleAge(c, sh, h, now) >= 0.0f;
		KT1_CHECK_EQ(kept, live);                    // each for its whole life
		most = std::max(most, live);
	}
	KT1_CHECK(most > 40u && made < 1000 && s.stats.thinned == static_cast<uint32_t>(2000 - made));
}

KT1_CASE("FXF-HIT-THINNED-FALL", "a hit that made no patch still makes the fall a collapse") {
	ShieldConfig c;
	ShieldState s;
	InitShields(s, c, 16);
	Fx::ShieldState e = State(1, 1.0f);
	e.radius = 12.0f;                            // 3 across: above ten live every roll is thinned
	OnShieldState(s, c, e, 0.0f);
	for (int i = 0; i < 11; ++i) AddPatch(s, c, 5, {10, 5, 0}, {0, 0, 0}, 1.0f);   // no hit heard yet
	KT1_CHECK(!OnShieldHit(s, c, 5, 1.0f));
	KT1_CHECK(OnShieldState(s, c, State(0, 0.5f), 1.1f) == ShieldChange::Collapse);
}

KT1_CASE("FXF-HIT-LIST", "the drawn shields' live patches stand one after the other; a shield breaker's counts once and draws twice") {
	ShieldConfig c;
	ShieldState s;
	InitShields(s, c, 16);
	for (const int unit : {5, 6}) {
		Fx::ShieldState e = State(1, 1.0f);
		e.unit = unit;
		OnShieldState(s, c, e, 0.0f);
	}
	const Shield &a = s.shields[s.units.SlotOf(5)], &b = s.shields[s.units.SlotOf(6)];
	AddPatch(s, c, 5, {100, 50, 0}, {0, 0, 0}, 1.0f);
	AddPatch(s, c, 5, {0, 100, 0}, {0, 0, 0}, 2.5f, 2);
	AddPatch(s, c, 5, {0, 100, 0}, {0, 0, 0}, 2.5f, 0);      // the budget let none through
	AddPatch(s, c, 6, {0, 50, 100}, {0, 0, 0}, 2.325f);
	KT1_CHECK_EQ(a.hits.size(), 2u);
	std::vector<HitTexel> list;
	ShieldInstance oa{}, ob{};
	PackHits(c, a, 2.85f, list, oa);             // the first shows no more
	PackHits(c, b, 2.85f, list, ob);
	KT1_CHECK(list.size() == 3u && oa.hits[0] == 0.0f && oa.hits[1] == 2.0f && ob.hits[0] == 2.0f && ob.hits[1] == 1.0f);
	KT1_CHECK(Near(list[0].age, 0.5f) && Near(list[1].age, 0.5f) && Near(list[2].age, 0.75f));
	KT1_CHECK(list[0].direction == PackDirection({0, 1, 0}));
}

// the shader's direction(), in C++
Fx::Vec3 Direction(float p) {
	const float x = std::floor(p / 4096.0f) / 4095.0f * 2.0f - 1.0f, z = std::fmod(p, 4096.0f) / 4095.0f * 2.0f - 1.0f;
	Fx::Vec3 d{x, 1.0f - std::abs(x) - std::abs(z), z};
	if (d.y < 0.0f) d = {(1.0f - std::abs(z)) * (x < 0.0f ? -1.0f : 1.0f), d.y, (1.0f - std::abs(x)) * (z < 0.0f ? -1.0f : 1.0f)};
	const float l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
	return {d.x / l, d.y / l, d.z / l};
}

KT1_CASE("FXF-HIT-PACK", "a hit's direction survives its one float all round the sphere") {
	for (int i = 0; i <= 12; ++i)
		for (int j = 0; j < 24; ++j) {
			const float a = i * 3.14159265f / 12.0f, b = j * 3.14159265f / 12.0f;
			const Fx::Vec3 d{std::sin(a) * std::cos(b), std::cos(a), std::sin(a) * std::sin(b)};
			const float p = PackDirection(d);
			const Fx::Vec3 e = Direction(p);
			KT1_CHECK(p == std::floor(p) && p >= 0.0f && p < 16777216.0f);
			KT1_CHECK(d.x * e.x + d.y * e.y + d.z * e.z > 0.99999f);
		}
}

KT1_CASE("FXF-FOCUS", "a new viewer sees the active shield without old hit ripples or a false collapse") {
	ShieldConfig c;
	ShieldState s;
	InitShields(s, c, 16);
	OnShieldState(s, c, State(1, 1.0f), 0.0f);
	OnShieldHit(s, c, 5, 1.0f);
	AddPatch(s, c, 5, {100, 0, 0}, {0, 0, 0}, 1.0f);
	Shield& sh = s.shields[s.units.SlotOf(5)];
	sh.ClearHits();
	KT1_CHECK(sh.up && sh.hits.empty());
	KT1_CHECK(OnShieldState(s, c, State(0, 1.0f), 1.02f) == ShieldChange::PowerDown);
}

KT1_CASE("FXF-PB-DRAW", "a personal bubble draws as a full sphere at pos+height with its own radius, not a dome nor the unit's") {
	ShieldConfig c;
	ShieldState s;
	InitShields(s, c, 16);
	Fx::ShieldState e = State(1, 1.0f);
	e.kind = Fx::ShieldKind::PersonalBubble;
	e.radius = 25.0f;
	e.height = 10.0f;
	KT1_CHECK(OnShieldState(s, c, e, 0.0f) == ShieldChange::None);
	const Shield& sh = s.shields[s.units.SlotOf(5)];
	const ShieldInstance o = PackShield(c, sh, {{1, 2, 3}, {1, 9, 3}, 20.0f, {}}, 1.0f, true);
	KT1_CHECK(Near(DrawRadius(c, sh, 20.0f), 25.0f) && Near(o.posRad[1], 12) && Near(o.posRad[3], 25) && Near(o.state[3], 0));
	KT1_CHECK(o.axes[0][0] == 1.0f && o.axes[1][1] == 1.0f && o.axes[2][2] == 1.0f && o.axes[0][2] == 0.0f);   // a true sphere
	const auto centre = ShieldCentre(sh, {1, 2, 3}, {1, 9, 3});
	AddPatch(s, c, 5, {26, 12, 3}, centre, 1.1f);
	KT1_CHECK_EQ(sh.hits.size(), 1u);
	KT1_CHECK(Near(sh.hits[0].dir.x, 1) && Near(sh.hits[0].dir.y, 0));
}

KT1_CASE("FXF-HULL-DOME", "owner 2026-12-23: the Czar's dome is drawn, struck and lit on one surface: an ellipsoid that turns with the unit") {
	ShieldConfig c;
	ShieldState s;
	InitShields(s, c, 16);
	Fx::ShieldState e = State(1, 1.0f);
	e.kind = Fx::ShieldKind::Czar;
	e.hullHalf = {40, 20, 100};
	e.hullCentre = {0, 16, -15};
	OnShieldState(s, c, e, 0.0f);
	const Shield& sh = s.shields[s.units.SlotOf(5)];
	const ShieldAxes east{{0, 0, -1}, {0, 1, 0}, {1, 0, 0}};   // it points along +x
	const ShieldPlace place{{1000, 200, 500}, {1000, 200, 500}, 80.0f, {}, east};
	const ShieldInstance o = PackShield(c, sh, place, 1.0f, true);
	KT1_CHECK(Near(o.posRad[0], 985) && Near(o.posRad[1], 216) && Near(o.posRad[2], 500) && Near(o.posRad[3], 100));
	const Fx::Vec3 centre = ShieldCentre(sh, place.pos, place.mid, east);
	const KT1::Core::Shields::HullDome dome{{40, 20, 100}, {0, 16, -15}};
	const KT1::Core::Shields::UnitFrame frame{{1000, 200, 500}, {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}}};
	int side = 0, large = 0;
	for (int i = 0; i <= 12; ++i)
		for (int j = 0; j < 24; ++j) {
			const float a = i * 3.14159265f / 12.0f, b = j * 3.14159265f / 12.0f;
			const float n[3] = {std::sin(a) * std::cos(b), std::cos(a), std::sin(a) * std::sin(b)};   // a corner of the mesh
			float drawn[3], from[3], struck[3];
			const float to[3] = {centre.x, centre.y, centre.z};
			for (int k = 0; k < 3; ++k) {     // the vertex shader's place for it
				drawn[k] = o.posRad[k] + (o.axes[0][k] * n[0] + o.axes[1][k] * n[1] + o.axes[2][k] * n[2]) * o.posRad[3];
				from[k] = to[k] + (drawn[k] - to[k]) * 3.0f;
			}
			KT1_CHECK(MeetHull(dome, frame, from, to, struck));   // a shot at its middle stops there
			for (int k = 0; k < 3; ++k) KT1_CHECK(Near(struck[k], drawn[k], 0.01f));
			AddPatch(s, c, 5, {struck[0], struck[1], struck[2]}, centre, 1.0f, 1, east);
			const ShieldHitMark& h = sh.hits.back();
			const float over = 20.0f * n[1];
			if (std::fabs(std::fabs(over) - 8.0f) < 0.01f) continue;
			if (std::fabs(over) > 8.0f) KT1_CHECK(h.large && Near(h.dir.y, over > 0 ? 1.0f : -1.0f));
			else KT1_CHECK(!h.large && Near(h.dir.x, n[0]) && Near(h.dir.y, n[1]) && Near(h.dir.z, n[2]));   // and the patch is lit there
			++(h.large ? large : side);
		}
	KT1_CHECK(side > 50 && large > 50);
}

KT1_CASE("FXF-CLOAK", "own haze, ally outline, enemy nothing, a flash for who sees the decloak") {
	CloakConfig c;
	CloakState s;
	InitCloaks(s, c, 16);
	TrackCloak(s, 3, false, 0.0f, c);
	Cloak& k = s.cloaks[s.units.SlotOf(3)];
	KT1_CHECK(SetCloaked(k, 1.0f, true) == CloakChange::Cloak);
	KT1_CHECK(DrawingOf(c, k, 1.125f, Relation::Own, true).mode == CloakMode::Haze && Near(DrawingOf(c, k, 1.125f, Relation::Own, true).amount, 0.5f));
	KT1_CHECK(DrawingOf(c, k, 2.0f, Relation::Ally, true).mode == CloakMode::Outline);
	KT1_CHECK(DrawingOf(c, k, 2.0f, Relation::Enemy, true).mode == CloakMode::None);
	KT1_CHECK(SetCloaked(k, 3.0f, false) == CloakChange::Decloak);
	KT1_CHECK(DrawingOf(c, k, 3.1f, Relation::Enemy, true).mode == CloakMode::Flash);
	KT1_CHECK(DrawingOf(c, k, 3.1f, Relation::Enemy, false).mode == CloakMode::None);
	KT1_CHECK(RelationOf(1, 1, 0, 0, true) == Relation::Own && RelationOf(1, 0, 0, 0, false) == Relation::Ally);
}

KT1_CASE("FXF-BLAST", "the plan by class, family and medium; the gates; the frame's limit") {
	BlastConfig c;
	using Fx::BlastClass;
	using Fx::BlastFamily;
	using Fx::Medium;
	KT1_CHECK(MediumOf(c, -10, -50) == Medium::Underwater && MediumOf(c, 1, -50) == Medium::Water && MediumOf(c, 60, 10) == Medium::Air
		&& MediumOf(c, 12, 10) == Medium::Ground);
	BlastPlan p = PlanBlast(c, BlastClass::Artillery, BlastFamily::Missile, Medium::Ground, {});
	KT1_CHECK(p.smoke == 5 && p.debris == 12 && p.bubbles == 0);
	p = PlanBlast(c, BlastClass::Artillery, BlastFamily::Torpedo, Medium::Underwater, {});
	KT1_CHECK(p.smoke == 0 && p.bubbles == 18);
	BlastView guard;
	guard.limiting = true;
	KT1_CHECK(PlanBlast(c, BlastClass::SmallArms, BlastFamily::Cannon, Medium::Ground, guard).skipped != nullptr);
	BlastView far;
	far.dist = 2201.0f;
	KT1_CHECK(PlanBlast(c, BlastClass::SmallArms, BlastFamily::Cannon, Medium::Ground, far).skipped != nullptr);
	KT1_CHECK(Admit(c, 590, 20) == 10 && Admit(c, 700, 5) == 0);
	BlastState s;
	KT1::FxDraw::ParticlePoolConfig pool;
	pool.max = 64;
	for (auto* q: {&s.smoke, &s.spark, &s.bubble, &s.fire}) InitPool(*q, pool);
	Fx::Blast e;
	e.cls = BlastClass::BuildingDeath;
	e.family = BlastFamily::Cannon;
	p = PlanBlast(c, e.cls, e.family, Medium::Ground, {});
	p.fire = true;
	EmitBlast(s, c, e, p, Medium::Ground, {}, 2.0f, 1);
	KT1_CHECK(s.smoke.added == 5 && s.spark.added == 22 && s.fire.added == 1 && Near(s.smoke.slots[0].color[0], 0.66f));
}

KT1_CASE("FXF-BLAST-OWN", "a weapon that draws its whole hit gets no smoke, sparks or haze of its size class; a death keeps them") {
	using Fx::BlastClass;
	KT1_CHECK(HasExtras(BlastClass::SmallArms, 0) && HasExtras(BlastClass::Artillery, Fx::WeaponFlag::Gauss));
	KT1_CHECK(!HasExtras(BlastClass::SmallArms, Fx::WeaponFlag::BallOff) && !HasExtras(BlastClass::Artillery, Fx::WeaponFlag::BallOff | Fx::WeaponFlag::Gauss));
	KT1_CHECK(HasExtras(BlastClass::BuildingDeath, Fx::WeaponFlag::BallOff) && HasExtras(BlastClass::ExperimentalDeath, Fx::WeaponFlag::BallOff));
}

KT1_CASE("FXF-DEPTH", "under water: flash, bubbles, ring, dome; at the surface a patch; an interception; an entry; the limit") {
	DepthConfig c;
	KT1::FxDraw::Random r(7);
	std::vector<DelayedParticle> out;
	KT1_CHECK(HitPlan(c, {0, -40, 0}, -100, 1, r, out) == DepthMedium::Under);
	KT1_CHECK_EQ(out.size(), 1u + 22u + 16u + 11u);
	for (const DelayedParticle& d: out) KT1_CHECK(d.pool != DepthPool::Smoke || (d.add.pos.y > 0 && d.delay > 0.2f));
	out.clear();
	HitPlan(c, {0, -200, 0}, -300, 1, r, out);
	KT1_CHECK_EQ(out.size(), 1u + 22u + 16u);
	out.clear();
	KT1_CHECK(HitPlan(c, {0, 0, 0}, -100, 2, r, out) == DepthMedium::Surface && out.size() == 6u);
	out.clear();
	const Fx::Vec3 from{10, 0, 0};
	InterceptPlan(c, &from, {0, -20, 0}, -100, r, out);
	KT1_CHECK(out.size() == 3u + 1u + 8u + 8u && Near(out[3].delay, 0.12f));
	out.clear();
	EntryPlan(c, 0, 0, r, out);
	KT1_CHECK_EQ(out.size(), 15u);
	DepthState s;
	KT1::FxDraw::ParticlePoolConfig pool;
	pool.max = 16;
	for (auto& q: s.pools) InitPool(q, pool);
	c.per_frame = 10;
	s.plan = out;
	EmitDepth(s, c, 1.0f, 1);
	KT1_CHECK(s.stats.particles == 10 && s.stats.skipped == 1 && s.plan.empty());
}
