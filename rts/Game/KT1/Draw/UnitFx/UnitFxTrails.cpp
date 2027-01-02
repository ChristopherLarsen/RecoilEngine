/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: footfall dust and the trails of flying pieces, thrown wrecks and high aircraft (LUA-FREE D03;
// gfx_unit_fx.lua Foot, CountWalkers, EmitTrails).

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string_view>
#include <vector>

#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"

namespace KT1::UnitFx {
namespace {

using Core::Fx::Faction;
using Core::Fx::Priority;
using Core::Fx::SizeBucket;

enum class Medium : uint8_t { Ground, Water, Under };

Medium FootMedium(const UnitFxConfig& c, float footY, float groundY) {
	if (groundY >= 0.0f) return Medium::Ground;
	return footY > -c.foot_surface ? Medium::Water : Medium::Under;
}

void Dust(UnitFxState& s, const Frame& f, const Recipe& recipe, const Vec3& at, float mul, const float biomeRgb[3]) {
	for (const Part& p : recipe.parts) {
		const Rgb colour = p.dust ? Rgb{biomeRgb[0], biomeRgb[1], biomeRgb[2]} : PartColour(f, Faction::Human, p);
		for (int32_t i = 0; i < p.count; i++) EmitPart(s, f, p, at, colour, mul);
	}
}

// the parts of one foot contact: dust (and a ring for large walkers), spray on water, silt under it
void Contact(UnitFxState& s, const Frame& f, const Env& e, int32_t unit, const Vec3& foot, float groundY, SizeBucket size,
	const float biomeRgb[3]) {
	const Medium medium = FootMedium(f.config, foot.y, groundY);
	const float y = medium == Medium::Water ? 0.0f : (medium == Medium::Ground ? groundY : foot.y) + Shape::FOOT_LIFT;
	const Vec3 at{foot.x, y, foot.z};
	const int bucket = std::clamp(static_cast<int>(size), 0, static_cast<int>(SizeBucket::Count) - 1);
	const float mul = f.config.foot_size[bucket];
	Reseed(s, Seed::Foot, unit, f.time.step);
	if (medium == Medium::Water) return Dust(s, f, e.book->footSpray, at, mul, biomeRgb);
	if (medium == Medium::Under) return Dust(s, f, e.book->footSilt, at, mul, biomeRgb);
	Dust(s, f, e.book->footDust, at, mul, biomeRgb);
	if (size == SizeBucket::L || size == SizeBucket::X) Dust(s, f, e.book->footRing, at, mul, biomeRgb);
}

// DESIGN: many legs: every second contact (U.FootThin)
bool FootThin(const UnitFxConfig& c, int32_t legs, int32_t step) { return legs < c.foot_thin_legs || step % 2 == 0; }

} // namespace

void CountWalkers(Walkers& walkers, const Frame& f, Counters* counters) {
	const int32_t oldest = f.time.step - Core::Rate::Every(Shape::FOOT_MEMORY_S);
	std::erase_if(walkers.list, [oldest](const Walker& w) { return w.step < oldest; });
	walkers.counted = static_cast<int32_t>(walkers.list.size());
	if (counters != nullptr) counters->footUnits = static_cast<uint32_t>(walkers.counted);
}

void Footfall(UnitFxState& s, const Frame& f, const Env& e, Walkers& walkers, int32_t unit, const Vec3& foot, float groundY,
	SizeBucket size, int32_t legs, int32_t step) {
	if (!Made(s, Pool::Smoke)) return;
	if (!e.gates.Open(Gate::Foot)) return CountClosed(e, Gate::Foot);
	const int32_t cap = CapAt(f.config.walker_caps, f.scale);
	const auto known = std::find_if(walkers.list.begin(), walkers.list.end(), [unit](const Walker& w) { return w.unit == unit; });
	const bool counted = known != walkers.list.end() && known->step >= f.time.step - Core::Rate::Every(Shape::FOOT_MEMORY_S);
	// the walkers are counted at each look only, so more than the cap can join between two looks (as the Lua)
	if (!counted && walkers.counted >= cap) return CountSkip(e, Skip::Cap);
	if (!FootThin(f.config, legs, step)) return;
	if (Distance(e.camera, foot) > f.config.near_dist) return CountSkip(e, Skip::Far);
	if (!AdmitOrSkip(e, Priority::Ambient)) return;
	if (known != walkers.list.end()) known->step = f.time.step;
	else walkers.list.push_back({unit, f.time.step});
	const Rgb dust = DustColour(f, e.biome);
	const float rgb[3] = {dust.r, dust.g, dust.b};
	Contact(s, f, e, unit, foot, groundY, size, rgb);
	Count(e, &Counters::foot);
}

void Footfall(UnitFxState& s, const Frame& f, const Env& e, const Vec3& foot, float groundY, SizeBucket size, int32_t legs,
	int32_t step, const float biomeRgb[3]) {
	if (!Made(s, Pool::Smoke) || !FootThin(f.config, legs, step) || !AdmitOrSkip(e, Priority::Ambient)) return;
	Contact(s, f, e, 0, foot, groundY, size, biomeRgb);
	Count(e, &Counters::foot);
}

void EmitPieceTrails(UnitFxState& s, const Frame& f, const Env& e, std::span<const Core::Fx::ShotSample> pieces,
	std::span<const int32_t> ids) {
	const TrailRules& t = f.config.trails;
	const Recipe& recipe = e.book->pieceTrail;
	if (!e.gates.Open(Gate::Trees) || f.time.step % Core::Rate::Every(t.piece_every_s) != 0 || recipe.parts.empty()) return;
	const int32_t sparkEvery = Core::Rate::Every(Shape::PIECE_SPARK_S);
	int32_t n = 0;
	for (size_t i = 0; i < pieces.size() && n < t.max_pieces; i++) {
		const Core::Fx::ShotSample& p = pieces[i];
		if (p.piece == 0 || !Core::Fx::Sees(p.seen, e.allyTeam, f.fullView)) continue;
		// the sample is the step's end; the Lua read the piece before the step moved it
		const Vec3 at = {p.pos.x - p.vel.x, p.pos.y - p.vel.y, p.pos.z - p.vel.z};
		if (DetailOf(f.config, Distance(e.camera, at), false, e.fullOpen, e.anyOpen) == DetailBand::None) continue;
		n++;
		const int32_t id = i < ids.size() ? ids[i] : static_cast<int32_t>(i);
		Reseed(s, Seed::Piece, id, f.time.step);
		EmitPart(s, f, recipe.parts[0], at, PartColour(f, Faction::Human, recipe.parts[0]), 1.0f);
		// step + id: with a piece look on even steps only, odd ids never spark (as the Lua; a correction note)
		if ((f.time.step + id) % sparkEvery == 0)
			EmitPart(s, f, recipe.parts[1], at, PartColour(f, Faction::Human, recipe.parts[1]), 1.0f);
		Count(e, &Counters::pieceTrail);
	}
}

void EmitWreckTrails(UnitFxState& s, const Frame& f, const Env& e, std::span<const Core::Fx::FeatureFxSample> wrecks) {
	const TrailRules& t = f.config.trails;
	const Recipe& recipe = e.book->wreckTrail;
	if (!e.gates.Open(Gate::Trees) || f.time.step % Core::Rate::Every(t.wreck_every_s) != 0 || recipe.parts.empty()) return;
	int32_t n = 0;
	for (size_t i = 0; i < wrecks.size() && n < t.max_wrecks; i++) {
		const Vec3 pos = wrecks[i].pos;
		if (DetailOf(f.config, Distance(e.camera, pos), false, e.fullOpen, e.anyOpen) == DetailBand::None) continue;
		// a wreck afloat or sinking is not in the air: from the water's surface, not from the lake bed
		if (pos.y - std::max(GroundAt(e, pos.x, pos.z), 0.0f) <= t.wreck_min_air || !SeenAt(f, e, pos)) continue;
		n++;
		Reseed(s, Seed::Wreck, static_cast<int32_t>(i), f.time.step);
		EmitPart(s, f, recipe.parts[0], pos, PartColour(f, Faction::Human, recipe.parts[0]), 1.0f);
		Count(e, &Counters::wreckTrail);
	}
}

int32_t ContrailPoints(const SeenUnit& u, float backSteps, Vec3 (&out)[Core::Fx::CONTRAIL_POINTS]) {
	if (u.contrail != nullptr && u.contrail->count > 0 && u.sample != nullptr) {
		// the pieces are the step's; the hull is drawn between steps: move them with it
		const Vec3 shift{u.pos.x - u.sample->pos.x, u.pos.y - u.sample->pos.y, u.pos.z - u.sample->pos.z};
		const int32_t n = std::min<int32_t>(u.contrail->count, Core::Fx::CONTRAIL_POINTS);
		for (int32_t i = 0; i < n; i++) {
			const Vec3& p = u.contrail->point[i];
			out[i] = {p.x + shift.x, p.y + shift.y, p.z + shift.z};
		}
		return n;
	}
	const Vec3 v = u.sample != nullptr ? u.sample->vel : Vec3{};
	out[0] = {u.pos.x - v.x * backSteps, u.pos.y, u.pos.z - v.z * backSteps};
	return 1;
}

// past the contrail's LOD cutoff
static bool ContrailFar(const TrailRules& t, const Env& e, const SeenUnit& u) {
	if (t.contrail_view_width > 0.0f && e.viewWidthKnown)
		return Core::MeshDissolve::WidthAt(e.viewWidth, u.pos.x, u.pos.y, u.pos.z) > t.contrail_view_width;
	return u.dist > t.contrail_lod;
}

// past the exhaust beam's LOD cutoff
static bool ExhaustFar(const TrailRules& t, const Env& e, const SeenUnit& u) {
	if (t.exhaust_view_width > 0.0f && e.viewWidthKnown)
		return Core::MeshDissolve::WidthAt(e.viewWidth, u.pos.x, u.pos.y, u.pos.z) > t.exhaust_view_width;
	return u.dist > t.exhaust_lod;
}

// a ribbon per contrail point, laid from where it was at the last look to where it is now; an aircraft missed at a
// look starts its ribbons afresh. What is laid fades by its own age, as in the original (CEfxTrailEmitter.cpp:484), so an
// aircraft that slows down keeps the last 1.5 s of its trail
void EmitContrails(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> aircraft) {
	const TrailRules& t = f.config.trails;
	const int32_t every = Core::Rate::Every(t.contrail_every_s);
	if (!e.gates.Open(Gate::Damage) || f.time.step % every != 0 || s.contrails.slots.empty()) {
		s.tails.clear();
		return;
	}
	const float perSecond = static_cast<float>(Core::Rate::StepsPerSecond());
	const float back = Shape::CONTRAIL_BACK_S * perSecond;     // steps of flight
	const KT1::FxDraw::RibbonStyle style{t.contrail_width0, t.contrail_width1, t.contrail_life_s,
		{1.0f, 1.0f, 1.0f, t.contrail_alpha}};
	std::vector<ContrailTail> next;
	int32_t n = 0;
	for (size_t i = 0; i < aircraft.size() && n < t.max_air; i++) {
		const SeenUnit& u = aircraft[i];
		if (u.def == nullptr || u.sample == nullptr || (u.def->flags & Core::Fx::UnitDefFlag::CanFly) == 0) continue;
		if ((u.def->flags & Core::Fx::UnitDefFlag::Contrail) == 0 || (u.sample->flags & Core::Fx::UnitFlag::NoFuel) != 0) continue;   // listed contrails, and fuel
		if (!f.fullView && (!u.visible || (!u.allied && (u.sample->flags & Core::Fx::UnitFlag::Cloaked) != 0))) continue;
		if (u.icon || !e.anyOpen || ContrailFar(t, e, u)) continue;   // PARITY: the effect's own LOD cutoff, not the shared detail bands
		const Vec3 v = u.sample->vel;     // elmos per step
		const float height = u.pos.y - std::max(GroundAt(e, u.pos.x, u.pos.z), 0.0f);
		const float speed = std::sqrt(v.x * v.x + v.z * v.z) * perSecond;     // over the ground: a climb or dive does not count
		const float need = u.def->speed > 0.0f ? u.def->speed * t.contrail_top_ratio : t.contrail_min_speed;
		if ((t.contrail_min_height > 0.0f && height < t.contrail_min_height) || speed <= need) continue;
		n++;
		ContrailTail tail;
		tail.unit = u.unit;
		tail.step = f.time.step;
		tail.time = f.time.simNow;
		tail.count = static_cast<uint8_t>(ContrailPoints(u, back, tail.last));
		const auto old = std::lower_bound(s.tails.begin(), s.tails.end(), u.unit,
			[](const ContrailTail& a, int32_t id) { return a.unit < id; });
		const bool joined = old != s.tails.end() && old->unit == u.unit && old->step == f.time.step - every
			&& old->count == tail.count;
		for (int32_t k = 0; joined && k < tail.count; k++) {
			const Vec3 &a = old->last[k], &b = tail.last[k];
			const float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
			KT1::FxDraw::AddSegment(s.contrails, {a, old->time}, {b, tail.time}, style, old->u[k]);
			tail.u[k] = old->u[k] + std::sqrt(dx * dx + dy * dy + dz * dz);
		}
		next.push_back(tail);
		Count(e, &Counters::contrail);
	}
	std::sort(next.begin(), next.end(), [](const ContrailTail& a, const ContrailTail& b) { return a.unit < b.unit; });
	s.tails = std::move(next);
}

// M031: the puff some aircraft leave at their nozzles while they travel, apart from any beam or ribbon.
// PARITY: which aircraft have one, and the Hadean scale: blueprint Display.MovementEffects.Air.Effects of the paired unit
// (AirMoveExhaust01: a pale mist left behind; AirMoveExhaust03: a small blue glow that stays at the nozzle).
struct AirPuff { std::string_view name; float glow; };   // glow: 0: mist, else the glow's scale
constexpr AirPuff AIR_PUFFS[] = {
	{"t1_air_bomb_y", 0.0f}, {"t2_air_bomb_y", 0.0f}, {"t2_air_fight_y", 0.0f}, {"t3_air_torp_y", 0.0f},
	{"t3_air_fight_y", 0.0f}, {"t3_air_hbomb_y", 0.0f}, {"t3_air_scout_y", 0.0f},
	{"t3_air_fight_a", 0.0f}, {"t1_air_bomb_x", 0.0f}, {"t2_air_torp_x", 0.0f}, {"t3_air_scout_x", 0.0f},
	{"t1_air_bomb_z", 1.0f}, {"t2_air_bomb_b_z", 0.5f}, {"t3_air_fight_z", 1.0f}, {"t3_air_hbomb_z", 1.0f},
	{"t1_air_trans_z", 2.5f}, {"t2_air_trans_z", 2.5f}};

static void EmitPuff(UnitFxState& s, const Frame& f, const Env& e, const SeenUnit& u, const Vec3& travel, float socketAge) {
	constexpr float MOVING = 0.1f;   // DESIGN: of the top speed; a hovering or lifting aircraft leaves none
	constexpr auto unavailable = Core::Fx::UnitFlag::BeingBuilt | Core::Fx::UnitFlag::Carried;
	if (e.world.nozzles == nullptr || f.scale <= 0.0f || (u.sample->flags & unavailable) != 0) return;
	if (std::hypot(travel.x, travel.z) <= std::max(u.def->speed * MOVING, 1.0f)) return;
	const std::string_view name = u.def->name;
	const auto row = std::find_if(std::begin(AIR_PUFFS), std::end(AIR_PUFFS), [name](const AirPuff& p) { return p.name == name; });
	if (row == std::end(AIR_PUFFS)) return;
	const Pool pool = row->glow > 0.0f ? Pool::Glow : Pool::Smoke;
	if (!Made(s, pool)) return;
	Vec3 at[2];
	const int32_t n = e.world.nozzles(e.world.ctx, u.unit, at);
	for (int32_t i = 0; i < n; i++) {
		// the nozzle is read at draw time: put the birth back to where it was at the step
		const Vec3 from{at[i].x - travel.x * socketAge, at[i].y - travel.y * socketAge, at[i].z - travel.z * socketAge};
		// DESIGN: our own look. Mist: half widths 1 to 4 elmos over 1.4 s, still in the air. Glow: it rides just behind the
		// nozzle. A glow's light sits in the inner third of its disc, so the disc is wider than the original's sprite; two or
		// three overlap and keep it steady.
		if (row->glow > 0.0f) {
			const float size = 1.4f + 2.6f * row->glow;
			const float behind = 0.35f * size / std::hypot(travel.x, travel.y, travel.z);
			Mote(PoolIn(s, pool), {from.x - travel.x * behind, from.y - travel.y * behind, from.z - travel.z * behind}, travel,
				f.time.now, 0.25f, size, 0.7f * size, {0.32f, 0.64f, 1.0f}, 0.9f);
		} else
			// PARITY: 20 puffs a second; the exhaust runs at half that, so each time also leaves the one from halfway back
			for (const float back : {f.config.trails.exhaust_every_s * 0.5f, 0.0f})
				Mote(PoolIn(s, pool), {from.x - travel.x * back, from.y - travel.y * back, from.z - travel.z * back}, {},
					f.time.now - back, 1.4f, 1.0f, 4.0f, {0.92f, 0.94f, 0.96f}, 0.2f);
	}
}

// 03-006: the exhaust and thruster glow of flying aircraft, behind the hull along the motion, larger with speed
void EmitExhaust(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> aircraft, float socketAge) {
	const TrailRules& t = f.config.trails;
	const Recipe& recipe = e.book->exhaust;
	if (!e.gates.Open(Gate::Damage) || f.time.step % Core::Rate::Every(t.exhaust_every_s) != 0 || recipe.parts.empty()) return;
	const float perSecond = static_cast<float>(Core::Rate::StepsPerSecond());
	int32_t n = 0;
	for (size_t i = 0; i < aircraft.size() && n < t.max_exhaust; i++) {
		const SeenUnit& u = aircraft[i];
		if (u.def == nullptr || u.sample == nullptr || (u.def->flags & Core::Fx::UnitDefFlag::CanFly) == 0) continue;
		if (!f.fullView && (!u.visible || (!u.allied && (u.sample->flags & Core::Fx::UnitFlag::Cloaked) != 0))) continue;
		if (u.icon || !e.fullOpen || ExhaustFar(t, e, u)) continue;   // PARITY: the beam's own LOD cutoff, not the shared detail bands
		if (u.pos.y - std::max(GroundAt(e, u.pos.x, u.pos.z), 0.0f) < t.exhaust_min_height) continue;
		const Vec3 v = u.sample->vel;     // elmos per step
		const float flat = std::sqrt(v.x * v.x + v.z * v.z);
		const float speed = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z) * perSecond;
		const float full = std::max(t.exhaust_full_speed, 1.0f);
		const float mul = t.exhaust_idle + (1.0f - t.exhaust_idle) * std::min(speed / full, 1.0f);
		n++;
		Reseed(s, Seed::Exhaust, u.unit, f.time.step);
		EmitPuff(s, f, e, u, {v.x * perSecond, v.y * perSecond, v.z * perSecond}, socketAge);
		// the original beams from the def's exhaust bones: a long cruise flame while moving, a short idle one otherwise, each only
		// when the blueprint flags it; a def listing none keeps the single glow behind the hull
		Vec3 none;
		int32_t noFlags = 0;
		const int32_t bones = e.world.exhaust != nullptr ? e.world.exhaust(e.world.ctx, u.unit, -1, none, noFlags) : 0;
		if (bones > 0) {
			const float threshold = full * t.exhaust_cruise_ratio;
			const bool fast = speed >= threshold;
			// M029: this cruise-only VTOL tops out below the common threshold. Use the
			// planar top-speed test for its cruise sockets only, never for vertical lift.
			constexpr auto unavailable = Core::Fx::UnitFlag::BeingBuilt | Core::Fx::UnitFlag::Carried | Core::Fx::UnitFlag::NoFuel;
			const bool levelCruise = !fast && u.def->speed > 0.0f && u.def->speed < threshold
				&& t.contrail_top_ratio > 0.0f && flat * perSecond > u.def->speed * t.contrail_top_ratio
				&& (u.sample->flags & unavailable) == 0 && std::string_view(u.def->name) == "t4_air_mega_x";
			const Vec3 travel{v.x * perSecond, v.y * perSecond, v.z * perSecond};
			for (int32_t b = 0; b < bones; b++) {
				Vec3 where;
				int32_t flags = 0;
				if (e.world.exhaust(e.world.ctx, u.unit, b, where, flags) <= 0) continue;
				// M032. A co-moving hot centre and a cooler expanding wake per bank.
				// DESIGN pilot values. Require horizontal travel and the two actual sockets.
				if (flags == FLIGHT_BANK) {
					if (bones != 2 || std::string_view(u.def->name) != "t4_air_mega_z"
						|| (u.sample->flags & unavailable) != 0 || flat * perSecond < threshold
						|| f.scale <= 0.0f || !Made(s, Pool::Glow)) continue;
					const Vec3 at{where.x - travel.x * socketAge, where.y - travel.y * socketAge, where.z - travel.z * socketAge};
					auto& pool = PoolIn(s, Pool::Glow);
					Mote(pool, at, travel, f.time.now, 0.13f, 6, 4, {0.92f, 0.95f, 1.0f}, 0.78f);
					Mote(pool, at, travel, f.time.now, 0.22f, 5, 10, {0.32f, 0.64f, 1.0f}, 0.42f, 0, 4);
					continue;
				}
				const bool cruise = fast || (levelCruise && flags == EXHAUST_CRUISE);
				if ((flags & (cruise ? EXHAUST_CRUISE : EXHAUST_IDLE)) == 0) continue;
				const float beam = cruise ? 1.0f : t.exhaust_idle;
				// ExhaustAt returns the nozzle at draw time. Backdate the origin by the same displacement
				// the shader will apply, including fractional steps and any catch-up births in this draw.
				const Vec3 origin{where.x - travel.x * socketAge, where.y - travel.y * socketAge, where.z - travel.z * socketAge};
				for (const Part& p : recipe.parts) {
					const Rgb colour = PartColour(f, Faction::Human, p);
					if (p.pool == Pool::Glow && p.sprite == Pool::Count && p.drag == 0.0f)
						EmitPart(s, f, p, origin, colour, beam, &travel);
					else
						EmitPart(s, f, p, where, colour, beam);
				}
			}
			Count(e, &Counters::exhaust);
			continue;
		}
		Vec3 at = u.pos;
		if (flat > 1e-4f) {
			const float back = u.radius * t.exhaust_back / flat;
			at = {u.pos.x - v.x * back, u.pos.y, u.pos.z - v.z * back};
		}
		for (const Part& p : recipe.parts) EmitPart(s, f, p, at, PartColour(f, Faction::Human, p), mul);
		Count(e, &Counters::exhaust);
	}
}

} // namespace KT1::UnitFx
