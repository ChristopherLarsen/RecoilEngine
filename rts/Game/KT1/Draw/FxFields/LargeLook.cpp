/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: LargeLook.h.

#include "Game/KT1/Draw/FxFields/LargeLook.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"
#include "Game/KT1/Host/HudData.h"

namespace KT1::FxFields {
namespace {

using Data::Node;
constexpr float TAU = 6.28318530717958647692f;   // DESIGN: a full turn
constexpr float MAP_UNIT = 8.0f;                 // REQ OUT-0001: elmos per map unit
constexpr float TICK_S = 0.1f;                   // DESIGN: the packs' ticks

void Get(const Node& n, const char* key, float& out) {
	const Node* at = n.Find(key);
	if (at != nullptr && at->kind == Node::Kind::Number) Data::ReadNumber(at->text, out);
}
void Get(const Node& n, const char* key, int& out) {
	float v = static_cast<float>(out);
	Get(n, key, v);
	out = static_cast<int>(v);
}
void Get(const Node& n, const char* key, bool& out) {
	const Node* at = n.Find(key);
	if (at != nullptr && at->kind == Node::Kind::Bool) out = at->boolean;
}
void Get(const Node& n, const char* key, std::string& out) {
	const Node* at = n.Find(key);
	if (at != nullptr && at->kind == Node::Kind::String) out = at->text;
}
std::vector<float> Floats(const Node* n) {
	std::vector<float> out;
	if (n == nullptr || n->kind != Node::Kind::List) return out;
	for (const Node& item: n->items) {
		float v = 0.0f;
		if (item.kind == Node::Kind::Number) Data::ReadNumber(item.text, v);
		out.push_back(v);
	}
	return out;
}
template<size_t N> void Get(const Node& n, const char* key, float (&out)[N]) {
	const std::vector<float> v = Floats(n.Find(key));
	for (size_t i = 0; i < std::min(N, v.size()); ++i) out[i] = v[i];
}
void Get(const Node& n, const char* key, Range& out) {
	const std::vector<float> v = Floats(n.Find(key));
	if (v.size() >= 2) out = {true, v[0], v[1]};   // DESIGN: least and most
}
template<class F> void Each(const Node& n, const char* key, F fn) {
	const Node* list = n.Find(key);
	if (list == nullptr || list->kind != Node::Kind::List) return;
	for (const Node& item: list->items) fn(item);
}

NukeLayer ReadLayer(const Node& n) {
	NukeLayer l;
	Get(n, "id", l.id);
	Get(n, "pool", l.pool);
	Get(n, "shape", l.shape);
	Get(n, "count", l.count);
	Get(n, "t0", l.t0);
	Get(n, "dur", l.dur);
	Get(n, "life", l.life);
	Get(n, "size0", l.size0);
	Get(n, "size1", l.size1);
	Get(n, "radius", l.radius);
	Get(n, "speed", l.speed);
	Get(n, "up", l.up);
	Get(n, "height", l.height);
	Get(n, "y0", l.y0);
	Get(n, "color", l.color);
	Get(n, "drag", l.drag);
	Get(n, "gravity", l.gravity);
	Get(n, "top_shorter", l.topShorter);
	Get(n, "tangent", l.tangent);
	Get(n, "ground", l.ground);
	Get(n, "water", l.water);
	Get(n, "cutoff", l.cutoff);
	Get(n, "extra", l.extra);
	Get(n, "fog", l.fog);
	Get(n, "unit_only", l.unitOnly);
	Get(n, "from_order", l.fromOrder);
	Get(n, "blend_code", l.blendCode);
	l.births = Floats(n.Find("births"));
	return l;
}
std::vector<NukeLayer> ReadLayers(const Node& n, const char* key) {
	std::vector<NukeLayer> out;
	Each(n, key, [&](const Node& item) { out.push_back(ReadLayer(item)); });
	return out;
}

NamedPool ReadPool(const Node& n) {
	NamedPool p;
	KT1::FxDraw::ParticlePoolConfig& c = p.config;
	Get(n, "name", p.name);
	Get(n, "max", c.max);
	Get(n, "look", c.look);
	Get(n, "depth", c.depth);
	Get(n, "flat", c.flat);
	Get(n, "pull", c.pull);
	Get(n, "lift", c.lift);
	Get(n, "texture", c.texture);
	Get(n, "frames", c.frames);
	Get(n, "premul", c.premul);
	Get(n, "energy", c.energy);
	Get(n, "ramp_only", c.ramp_only);
	Get(n, "soft", c.soft);
	Get(n, "spin", c.spin);
	Get(n, "elong", c.elong);
	Get(n, "grow", c.grow);
	if (const std::vector<float> grid = Floats(n.Find("grid")); grid.size() >= 2) {   // DESIGN: columns and rows
		c.grid_cols = static_cast<int>(grid[0]);
		c.grid_rows = static_cast<int>(grid[1]);
		c.frames = c.grid_cols * c.grid_rows;
	}
	Each(n, "ramp", [&](const Node& item) {
		KT1::FxDraw::RampKey k;
		const std::vector<float> v = Floats(&item);
		for (size_t i = 0; i < std::min(std::size(k.rgba), v.size()); ++i) k.rgba[i] = v[i];
		c.ramp.push_back(k);
	});
	Each(n, "grade", [&](const Node& item) {
		KT1::FxDraw::GradeKey k;
		const std::vector<float> v = Floats(&item);
		for (size_t i = 0; i < std::min(std::size(k.rgb), v.size()); ++i) k.rgb[i] = v[i];
		c.grade.push_back(k);
	});
	return p;
}

PuffPart ReadPuff(const Node& n, const char* key) {
	PuffPart p;
	const Node* at = n.Find(key);
	if (at == nullptr) return p;
	Get(*at, "count", p.count);
	Get(*at, "dur", p.dur);
	Get(*at, "drag", p.drag);
	Get(*at, "up", p.up);
	Get(*at, "out", p.out);
	Get(*at, "size0", p.size0);
	Get(*at, "size1", p.size1);
	Get(*at, "life", p.life);
	Get(*at, "color", p.color);
	return p;
}
PuffLook ReadPuffs(const Node& n, const char* key) {
	const Node* at = n.Find(key);
	if (at == nullptr) return {};
	return {ReadPuff(*at, "column"), ReadPuff(*at, "skirt")};
}

void ReadNuke(const Node& t, NukeConfig& c) {
	c.layers = ReadLayers(t, "layers");
	Get(t, "reduced", c.reduced);
	Each(t, "shock", [&](const Node& n) { c.shock.push_back(n.text); });
	if (const Node* p = t.Find("pulse"); p != nullptr) {
		Get(*p, "t0", c.pulseT0);
		Get(*p, "amp", c.pulseAmp);
		Get(*p, "time", c.pulseTime);
		Get(*p, "reach", c.pulseReach);
		Each(*p, "extra", [&](const Node& n) {
			NukePhase ph;
			Get(n, "t0", ph.t0);
			Get(n, "amp", ph.amp);
			Get(n, "time", ph.time);
			Get(n, "reach", ph.reach);
			c.pulseExtra.push_back(ph);
		});
	}
	Each(t, "sets", [&](const Node& n) {
		NukeVariant v;
		Get(n, "name", v.name);
		Get(n, "scale", v.scale);
		Get(n, "count", v.count);
		Get(n, "decals", v.decals);
		Get(n, "light", v.light);
		Get(n, "bodies", v.bodies);
		if (v.bodies.empty()) Get(n, "body_set", v.bodies);   // DESIGN: either spelling of the set's name
		Get(n, "effect", v.effect);
		Get(n, "pulse", v.pulse);
		Each(n, "shake", [&](const Node& p) {     // the variant's own phases (the Cybran and Seraphim warheads shake differently)
			NukePhase ph;
			Get(p, "t0", ph.t0);
			Get(p, "amp", ph.amp);
			Get(p, "time", ph.time);
			Get(p, "reach", ph.reach);
			v.shake.push_back(ph);
		});
		Get(n, "hit_radius", v.hitRadius);
		Each(n, "layers", [&](const Node& id) {
			for (size_t i = 0; i < c.layers.size(); ++i) {
				if (c.layers[i].id == id.text && std::find(v.layers.begin(), v.layers.end(), static_cast<int>(i)) == v.layers.end()) {
					v.layers.push_back(static_cast<int>(i));
					break;
				}
			}
		});
		c.variants.push_back(v);
	});
	Each(t, "decal_sets", [&](const Node& n) {
		NukeDecalSet s;
		Get(n, "name", s.name);
		Each(n, "decals", [&](const Node& d) {
			NukeDecal decal;
			Get(d, "t0", decal.t0);
			Get(d, "radius", decal.radius);
			Get(d, "life", decal.life);
			Get(d, "color", decal.color);
			s.decals.push_back(decal);
		});
		Each(n, "marks", [&](const Node& d) {
			NukeMark mark;
			Get(d, "t0", mark.t0);
			Get(d, "width", mark.width);
			Get(d, "life", mark.life);
			Get(d, "cut", mark.cut);
			Get(d, "crater", mark.crater);
			s.marks.push_back(mark);
		});
		c.decalSets.push_back(s);
	});
	const auto readSets = [&](const char* key) {
		Each(t, key, [&](const Node& n) {
			NukeBodySet s;
			Get(n, "name", s.name);
			Each(n, "bodies", [&](const Node& d) {
				NukeBody body;
				Get(d, "name", body.name);
				Get(d, "shape", body.shape);
				Get(d, "t0", body.t0);
				Get(d, "grow", body.growS);
				if (body.growS == 0.0f) Get(d, "grow_s", body.growS);   // DESIGN: either spelling of the growth time
				Get(d, "life", body.life);
				Get(d, "r0", body.r0);
				if (body.r0 == 0.0f) Get(d, "radius0", body.r0);        // DESIGN: either spelling of the radii
				Get(d, "r1", body.r1);
				if (body.r1 == 0.0f) Get(d, "radius1", body.r1);
				Get(d, "h", body.h);
				Get(d, "color", body.color);
				Get(d, "k0", body.k0);
				Get(d, "cutoff", body.cutoff);
				if (body.k0 == 0.0f) body.k0 = 1.0f;   // DESIGN: not given, the full r0
				body.stages = Floats(d.Find("stages"));
				body.stages.resize(body.stages.size() / 5 * 5);   // DESIGN: whole stages only
				s.bodies.push_back(body);
			});
			c.bodySets.push_back(s);
		});
	};
	readSets("body_sets");
	if (c.bodySets.empty()) readSets("bodies");   // DESIGN: the other spelling of the sets' key
	Each(t, "lights", [&](const Node& n) {
		NukeLight l;
		Get(n, "name", l.name);
		Get(n, "life", l.life);
		Get(n, "radius", l.radius);
		Get(n, "color", l.color);
		c.lights.push_back(l);
	});
}

void ReadTactical(const Node& t, TacticalLook& c) {
	const Node* n = t.Find("tml");
	if (n == nullptr || n->kind != Node::Kind::Object) return;
	c.on = true;
	if (const Node* tr = n->Find("trail"); tr != nullptr) {
		Get(*tr, "every", c.every);
		Get(*tr, "blend_code", c.blendCode);
		Get(*tr, "offset", c.offset);
		Get(*tr, "life", c.life);
		Get(*tr, "size0", c.size0);
		Get(*tr, "size1", c.size1);
		Get(*tr, "speed", c.speed);
		Get(*tr, "color", c.color);
		Get(*tr, "cutoff", c.cutoff);
	}
	if (const Node* p = n->Find("trail_pool"); p != nullptr) c.pool = ReadPool(*p).config;
	c.launch = ReadLayers(*n, "launch");
	Get(*n, "exhaust", c.exhaust);
	Get(*n, "body_cutoff", c.bodyCutoff);
	Get(*n, "exhaust_cutoff", c.exhaustCutoff);
	if (const std::vector<float> body = Floats(n->Find("body")); body.size() >= 2) {   // DESIGN: length and width
		c.length = body[0];
		c.width = body[1];
	}
	if (const Node* f = n->Find("flight"); f != nullptr) {
		Get(*f, "min_height", c.minHeight);
		Get(*f, "height_distance_factor", c.heightFactor);
		Get(*f, "max_speed", c.maxSpeed);
		Get(*f, "launch_ticks", c.launchTicks);
		Get(*f, "terminal_time_factor", c.terminalFactor);
	}
}

FlightClass ReadClass(const Node& n) {
	FlightClass c;
	c.launch = ReadLayers(n, "launch");
	c.exitWater = ReadLayers(n, "exit_water");
	c.under = ReadLayers(n, "under");
	Each(n, "phases", [&](const Node& p) {
		FlightPhaseSet s;
		Get(p, "tick", s.tick);
		s.layers = ReadLayers(p, "layers");
		c.phases.push_back(s);
	});
	if (const Node* b = n.Find("beam"); b != nullptr && b->kind == Node::Kind::Object) {
		c.beam = true;
		Get(*b, "length", c.beamLength);
		Get(*b, "width", c.beamWidth);
		Get(*b, "rgb0", c.rgb0);
		Get(*b, "rgb1", c.rgb1);
		Get(*b, "a0", c.a0);
		Get(*b, "a1", c.a1);
	}
	Get(n, "rgb", c.rgb);
	Get(n, "width", c.width);
	Get(n, "wait_glow", c.glow.wait);
	Get(n, "lift_ring", c.glow.ring);
	Get(n, "lift_glow", c.glow.lift);
	Get(n, "head_glow", c.glow.head);
	return c;
}

bool Lower(char c) { return c >= 'a' && c <= 'z'; }

// the faction slot letter of a unit name: name:match("_(%l)$") or name:match("_(%l)_"); 0: none
char SlotOf(const std::string& s) {
	if (s.size() >= 2 && s[s.size() - 2] == '_' && Lower(s.back())) return s.back();   // DESIGN: the last two characters
	for (size_t i = 0; i + 2 < s.size(); ++i) {                                        // DESIGN: "_x_"
		if (s[i] == '_' && Lower(s[i + 1]) && s[i + 2] == '_') return s[i + 1];        // DESIGN
	}
	return 0;
}

} // namespace

float TacticalLook::Height(float p, float D, float launchHeight) const {
	p = std::clamp(p, 0.0f, 1.0f);
	const float cruise = std::max(minHeight * MAP_UNIT, D / heightFactor);
	const float flightS = D / (maxSpeed * MAP_UNIT);
	const float pl = std::min(0.15f, launchTicks * TICK_S / std::max(1e-3f, flightS));   // DESIGN: fx_tml.lua Height
	const float pb = std::min(0.35f, pl + 0.12f);                                        // DESIGN
	const float pt = 1.0f - terminalFactor * (1.0f - pb);
	float h = cruise;
	if (p < pl) h = cruise * 0.55f * (p / pl);                                           // DESIGN
	else if (p < pb) h = cruise * (0.55f + 0.45f * std::sin((p - pl) / (pb - pl) * TAU / 4.0f));   // DESIGN
	else if (p >= pt) h = cruise * (1.0f - std::pow((p - pt) / (1.0f - pt), 1.6f));      // DESIGN
	return h + launchHeight * (1.0f - p);
}

bool LargeLook::Read() {
	const Node* t = HudData::Table("gamedata/fx_largelook");
	if (t == nullptr) return false;
	ReadNuke(*t, nuke);
	Each(*t, "pools", [&](const Node& n) { pools.push_back(ReadPool(n)); });
	if (const Node* p = t->Find("puff"); p != nullptr) {
		Get(*p, "texture", puffTexture);
		Get(*p, "frames", puffFrames);
		Get(*p, "reduced", puffReduced);
		strategicPuff = ReadPuffs(*p, "strategic");
		tacticalPuff = ReadPuffs(*p, "tactical");
	}
	ReadTactical(*t, tactical);
	Each(*t, "classes", [&](const Node& n) {
		std::string name;
		Get(n, "name", name);
		classes[name] = ReadClass(n);
	});
	if (const Node* m = t->Find("trees"); m != nullptr) {
		for (size_t i = 0; i < m->keys.size(); ++i) trees[m->keys[i]] = m->items[i].text;
	}
	return true;
}

const FlightClass* LargeLook::ClassOf(const std::string& name) const {
	// DATA: the pack's order of the factions, a y x z (gamedata/fx_stm.lua ClassOf): B and F are the Grey's, C and G the Arachnids'
	static constexpr std::string_view SLOTS = "ayxz", LAND = "ABCD", SEA = "EFGH";
	// PARITY: projectiles/TIFMissileNukeCDR has the missile submarine's beam and trails (TIFMissileNuke02), so the class of its launcher
	if (name == "hum_cmd_01") return ClassOf("t3_nav_strikesub_a");
	const char slot = SlotOf(name);
	const size_t i = slot != 0 ? SLOTS.find(slot) : std::string_view::npos;
	if (i == std::string_view::npos) return nullptr;
	const bool sea = name.find("nav") != std::string::npos || name.find("sub") != std::string::npos || name.find("batt") != std::string::npos;
	const auto at = classes.find(std::string(1, sea ? SEA[i] : LAND[i]));
	return at != classes.end() ? &at->second : nullptr;
}

std::string LargeLook::TreeOf(const std::string& name) const {
	if (const auto own = trees.find(name); own != trees.end()) return own->second;
	const char slot = SlotOf(name);
	const auto at = slot != 0 ? trees.find(std::string(1, slot)) : trees.end();
	return at != trees.end() ? at->second : std::string();
}

std::vector<KT1::FxDraw::ParticleAdd> Puffs(const PuffLook& look, const Core::Fx::Vec3& at, float t0, float seed, float count) {
	std::vector<KT1::FxDraw::ParticleAdd> out;
	LuaRandom rng(std::abs(seed));
	const auto in = [&](float lo, float hi) { return lo + (hi - lo) * rng.Unit(); };
	for (const bool column: {true, false}) {
		const PuffPart& p = column ? look.column : look.skirt;
		const int n = std::max(1, static_cast<int>(std::floor(p.count * count + 0.5f)));   // DESIGN: rounded
		for (int i = 0; i < n; ++i) {
			const float angle = in(0.0f, TAU), speed = in(p.out.lo, p.out.hi), k = in(0.85f, 1.05f);   // DESIGN
			KT1::FxDraw::ParticleAdd a;
			a.pos = {at.x, at.y + (column ? in(0.0f, 8.0f) : 2.0f), at.z};   // DESIGN
			a.vel = {std::cos(angle) * speed, in(p.up.lo, p.up.hi), std::sin(angle) * speed};
			a.lead = p.dur * static_cast<float>(i) / static_cast<float>(n);
			a.birth = t0 + a.lead;
			a.life = in(p.life.lo, p.life.hi);
			a.size0 = in(p.size0.lo, p.size0.hi);
			a.size1 = in(p.size1.lo, p.size1.hi);
			a.drag = p.drag;
			a.color = {p.color[0] * k, p.color[1] * k, p.color[2] * k, p.color[3]};
			out.push_back(a);
		}
	}
	return out;
}

} // namespace KT1::FxFields
