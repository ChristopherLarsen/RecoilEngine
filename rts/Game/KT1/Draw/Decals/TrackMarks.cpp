/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxDecals: footprints, hover scuffs, downwash rings and the engine's tread switch (LUA-FREE D16;
// LuaRules/Gadgets/gfx_tracks.lua with gamedata/track_classes.lua and the print half of loco_gait.lua). A mark's tint is
// the config's first row; the system puts the map biome's colour in its place before it creates the decal.

#include "Game/KT1/Draw/Decals/TrackMarks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::FxDecals {
namespace {
using Core::Fx::Locomotion;
using Core::Fx::UnitDefFx;
using Slot = Core::DenseIndex::Slot;
constexpr float TAU = 6.28318530717958647692f;     // DESIGN: a full turn
constexpr float DEFAULT_SIDE = 8.0f;               // DESIGN (track_classes.lua Parse): a descriptor without w or l
constexpr int DEFAULT_LEGS = 4;                    // DESIGN (loco_gait.lua DEFAULT): a count with no gait row
constexpr uint8_t ON = 1, WANTED = 2;              // DESIGN: the bits of engineOn

float Width(const UnitDefFx& d) { return d.descW > 0.0f ? d.descW : DEFAULT_SIDE; }
float Length(const UnitDefFx& d) { return d.descL > 0.0f ? d.descL : DEFAULT_SIDE; }
float LongSide(const UnitDefFx& d) { return std::max(Width(d), Length(d)); }

const GaitRow& GaitOf(const TrackConfig& c, int legs) {
	static const GaitRow PLAIN;
	const GaitRow* fallback = &PLAIN;
	for (const GaitRow& row : c.gaits) {
		if (row.legs == legs) return row;
		if (row.legs == DEFAULT_LEGS) fallback = &row;
	}
	return *fallback;
}

// the size bucket (s, m, l, x) by the unit's longest side: its row's index
uint8_t SizeOf(const TrackConfig& c, const UnitDefFx& d) {
	const float side = LongSide(d);
	for (size_t i = 0; i < c.sizes.size(); ++i)
		if (c.sizes[i].long_side <= 0.0f || side <= c.sizes[i].long_side) return static_cast<uint8_t>(i);
	return 0;
}

const std::string& CodeOf(const FactionTex& t, Core::Fx::Faction faction) {
	switch (faction) {
		case Core::Fx::Faction::Arachnid: return t.code_arachnid;
		case Core::Fx::Faction::Grey: return t.code_grey;
		case Core::Fx::Faction::Hadean: return t.code_hadean;
		default: return t.code_human;
	}
}

float Stride(const TrackConfig& c, const UnitDefFx& d) {
	return d.descStride > 0.0f ? d.descStride : std::max(c.stride_min, d.descVmax * d.descGait);
}

float LegOffset(const GaitRow& gait, int leg) {
	if (gait.thirds) return static_cast<float>(leg % 3) / 3.0f;     // DESIGN: thirds of a cycle
	const int row = leg / 2, side = leg % 2;     // DESIGN: legs in pairs
	return static_cast<float>((row + side) % 2) * 0.5f;             // DESIGN: half a cycle apart
}

void Simple(DecalOutput& out, MarkKind kind, uint32_t handle) {
	DecalRequest r;
	r.op = DecalOp::Remove;
	r.kind = kind;
	r.handle = handle;
	out.requests.push_back(r);
}

struct NewMark {
	MarkKind kind = MarkKind::Print;
	const char* texture = "";
	float x = 0.0f, z = 0.0f, halfX = 0.0f, halfZ = 0.0f, rotation = 0.0f, alpha = 0.0f, life = 0.0f;
	float cutoffMu = 0.0f;     // camera zoom, map units (RND-006 R4a)
};

void Mark(TrackState& s, const TrackConfig& c, const NewMark& n, float now, DecalOutput& out) {
	// A later call for this same step also counts scuffs and wash in the original budget.
	if (n.kind != MarkKind::Print && n.life > 0.0f && s.hullMarks < s.budget.perStep) ++s.hullMarks;
	if (s.made >= s.budget.perStep) {
		++s.stats.dropped;
		return;
	}
	if (n.life <= 0.0f) return;
	++s.made;
	DecalRequest r;
	r.kind = n.kind;
	r.handle = out.nextHandle++;
	std::snprintf(r.texture, sizeof(r.texture), "%s", n.texture);
	r.normalMap = 1;
	r.x = n.x;
	r.z = n.z;
	r.halfX = n.halfX;
	r.halfZ = n.halfZ;
	r.rotation = n.rotation;
	r.alpha = n.alpha;
	r.alphaFalloff = n.alpha / n.life;
	if (!c.tints.empty())
		for (int i = 0; i < 3; ++i) r.tint[i] = c.tints.front().rgb[i];     // DESIGN: red, green, blue
	r.tint[3] = c.tint_alpha;
	r.zoomFade = 1;
	r.cutoff = n.cutoffMu * c.elmos_per_mu;
	r.lifeS = n.life;
	out.requests.push_back(r);
	(n.kind == MarkKind::Print ? s.prints : s.shortMarks).push_back({r.handle, now + n.life});
	++s.stats.created;
}

// over the cap: the oldest prints go first, then the oldest of the rest
void Trim(TrackState& s, DecalOutput& out) {
	const size_t cap = static_cast<size_t>(std::max(s.budget.cap, 0));
	size_t over = s.prints.size() + s.shortMarks.size();
	if (over <= cap) return;
	over -= cap;
	for (std::vector<LiveMark>* ring : {&s.prints, &s.shortMarks}) {
		const size_t n = std::min(over, ring->size());
		for (size_t i = 0; i < n; ++i) Simple(out, ring == &s.prints ? MarkKind::Print : MarkKind::Scuff, (*ring)[i].handle);
		ring->erase(ring->begin(), ring->begin() + static_cast<std::ptrdiff_t>(n));
		s.stats.capped += static_cast<uint32_t>(n);
		over -= n;
	}
}

// where leg `leg` stands: its published foot, else beside the body, the rows spread along its length
void FootPos(const TrackConfig& c, const WalkerIn& u, int legs, int leg, float& x, float& z) {
	if (u.feet != nullptr && leg < u.feet->feet && leg < Core::Fx::TRACK_FEET) {
		x = u.feet->footX[leg] - u.backX;
		z = u.feet->footZ[leg] - u.backZ;
		return;
	}
	const int rows = std::max(1, (legs + 1) / 2);     // DESIGN: legs in pairs
	const float side = (leg % 2 == 0 ? 1.0f : -1.0f) * Width(*u.def) * c.foot_side;     // leg 0 is front left; DESIGN: legs in pairs
	const float along = (0.5f - (static_cast<float>(leg / 2) + 0.5f) / static_cast<float>(rows)) * Length(*u.def) * c.foot_rows;     // DESIGN: from the middle
	x = u.x + u.frontZ * side + u.frontX * along;
	z = u.z - u.frontX * side + u.frontZ * along;
}

void Footprint(TrackState& s, const TrackConfig& c, const WalkerIn& u, float x, float z, float now, DecalOutput& out) {
	const bool allowed = s.printAt != nullptr ? s.printAt(x, z) : u.takesTracks;
	if (!allowed) return;
	const UnitDefFx& d = *u.def;
	const float width = std::max(c.foot_min, c.foot_width * Width(d) * GaitOf(c, d.legs).print);
	char texture[TEXTURE_NAME];
	std::snprintf(texture, sizeof(texture), c.textures.foot.c_str(), CodeOf(c.textures, d.faction).c_str());
	Mark(s, c, {MarkKind::Print, texture, x, z, width * 0.5f, width * c.foot_aspect * 0.5f,     // DESIGN: half sides
		std::atan2(u.frontX, -u.frontZ), c.print_alpha, c.life_prints, c.print_cutoff_mu}, now, out);     // RND-006 R4a: the one default
	++s.stats.prints;
}

// a walker is followed every walk_every_s, staggered by id: the steps follow the distance moved, so the same contacts come
void Walk(TrackState& s, const TrackConfig& c, Slot slot, const WalkerIn& u, int32_t step, float now,
	std::vector<Contact>& contacts, DecalOutput& out) {
	const int32_t every = std::max(1, Core::Rate::Every(c.walk_every_s));
	if (u.unit % every != step % every) return;
	const float dx = u.x - s.x[slot], dz = u.z - s.z[slot];
	s.x[slot] = u.x;
	s.z[slot] = u.z;
	if (dx == 0.0f && dz == 0.0f) return;
	const UnitDefFx& d = *u.def;
	const GaitRow& gait = GaitOf(c, d.legs);
	const float before = s.phase[slot];
	const float phase = before + (dx * u.frontX + dz * u.frontZ) / Stride(c, d);
	s.phase[slot] = phase;
	// Decide once for the whole foot group. A corrected mark must neither
	// suppress nor add another walker's contacts at the last slot.
	const bool visible = u.showable && u.y - u.groundY < c.contact_height;
	const bool contact = visible && s.hullMarks < s.budget.perStep;
	const bool print = visible && s.made < s.budget.perStep;
	for (int leg = 0; leg < d.legs; ++leg) {
		const float offset = LegOffset(gait, leg) - c.contact_phase;
		if (std::floor(phase + offset) == std::floor(before + offset)) continue;
		// past the published feet an alternating leg moves with the one eight before it, so it shares that count
		const int column = leg % Core::Fx::TRACK_FEET;
		if (leg < Core::Fx::TRACK_FEET) ++s.steps[column][slot];
		const uint32_t count = s.steps[column][slot];
		if (!contact && !print) continue;
		float x = 0.0f, z = 0.0f;
		FootPos(c, u, d.legs, leg, x, z);
		const uint32_t every_n = static_cast<uint32_t>(std::max(gait.print_every, 1));
		if (!s.budget.thin || count % every_n == 0) {
			if (u.takesTracks && c.life_prints > 0.0f && s.hullMarks < s.budget.perStep) ++s.hullMarks;
			if (print) Footprint(s, c, u, x, z, now, out);
		}
		if (contact) contacts.push_back({u.unit, x, u.y, z, SizeOf(c, d), d.legs, static_cast<int32_t>(count)});
	}
}

// a ring of blown dust under a hover unit on land, every body length
void Hover(TrackState& s, const TrackConfig& c, Slot slot, const WalkerIn& u, float now, DecalOutput& out) {
	const float dx = u.x - s.x[slot], dz = u.z - s.z[slot];
	s.x[slot] = u.x;
	s.z[slot] = u.z;
	const float side = LongSide(*u.def);
	s.travelled[slot] += std::sqrt(dx * dx + dz * dz);
	if (s.travelled[slot] < c.scuff_every * side) return;
	s.travelled[slot] = 0.0f;
	if (u.groundY <= 0.0f || !u.showable || !u.takesTracks) return;
	const float half = c.scuff_size * side * 0.5f;     // DESIGN: half sides
	Mark(s, c, {MarkKind::Scuff, c.textures.scuff.c_str(), u.x, u.z, half, half, s.random.Unit() * TAU, c.scuff_alpha,
		c.life_scuff, c.mark_cutoff_mu}, now, out);
	++s.stats.scuffs;
}

// a ring under a rotor aircraft flying low over land
void Rotor(TrackState& s, const TrackConfig& c, Slot slot, const WalkerIn& u, int32_t step, float now, DecalOutput& out) {
	if (static_cast<float>(step) < s.next[slot]) return;
	s.next[slot] = static_cast<float>(step + Core::Rate::Every(c.downwash_every_s));
	const float above = u.y - u.groundY;
	if (u.groundY <= 0.0f || above <= c.min_height || above >= c.max_height || !u.showable) return;
	const float share = above / c.max_height;
	const float half = c.ring_size * LongSide(*u.def) * 0.5f * (1.0f + c.ring_grow * share);     // DESIGN: half sides
	Mark(s, c, {MarkKind::Wash, c.textures.downwash.c_str(), u.x, u.z, half, half, s.random.Unit() * TAU,
		c.wash_alpha * (1.0f - c.ring_fade * share), c.life_downwash, c.mark_cutoff_mu}, now, out);
	++s.stats.washes;
}
} // namespace

TrackBudget BudgetOf(const TrackConfig& c, float scale) {
	const TrackBudgetConfig& b = c.budget;
	if (scale <= 0.0f) return {};
	const auto whole = [](float v) { return static_cast<int32_t>(std::floor(v)); };
	if (scale <= 1.0f)
		return {whole(b.low_cap * scale), std::max(1, whole(Core::Rate::Budget30(b.low_per_step) * scale)), whole(b.low_nearest * scale),
			b.low_print_life, false, true};
	const float h = std::min(1.0f, scale - 1.0f);
	const bool all = scale >= b.all_scale;
	return {whole(b.low_cap + b.high_cap_add * h), whole(Core::Rate::Budget30(b.low_per_step + b.high_per_step_add * h)),
		all ? -1 : whole(b.low_nearest * scale), b.low_print_life + b.high_print_life_add * h, all, !all};
}

void TreadCut(const TrackConfig& c, int tier, float& cutElmos, float& lifeS) {
	constexpr int ROWS = 4;     // DESIGN: T1, T2, T3, experimental
	const int row = tier >= c.experimental_tier ? ROWS - 1 : tier - 1;
	const bool known = tier > 0 && row >= 0 && row < ROWS;
	cutElmos = (known ? c.tread_cutoff_mu[row] : c.tread_cutoff_default_mu) * c.elmos_per_mu;
	lifeS = c.tread_life_s[known ? row : 0];     // DESIGN: no tier lives as tier one
}

TrackKind KindOf(const UnitDefFx& def) {
	if ((def.loco == Locomotion::Treads && (def.flags & Core::Fx::UnitDefFlag::TreadMarks) != 0) || def.loco == Locomotion::Wheels)
		return TrackKind::Treads;
	if (def.loco == Locomotion::Legs && def.legs > 0) return TrackKind::Prints;
	if (def.loco == Locomotion::Hover) return TrackKind::Scuff;
	if (def.loco == Locomotion::Rotor) return TrackKind::Downwash;
	return TrackKind::None;
}

void InitTracks(TrackState& s, const TrackConfig& c, int32_t maxUnits) {
	s.units.Init(maxUnits);
	s.kind.Init(s.units);
	s.defId.Init(s.units, -1);
	for (auto* column : {&s.x, &s.z, &s.phase, &s.travelled, &s.next, &s.seenX, &s.seenZ}) column->Init(s.units);
	s.seenStep.Init(s.units, -1);
	s.stepped.reserve(static_cast<size_t>(std::max(maxUnits, 0)));
	s.engineOn.Init(s.units);
	for (auto& column : s.steps) column.Init(s.units);
	s.prints.clear();
	s.shortMarks.clear();
	const size_t most = static_cast<size_t>(std::max(0.0f, c.budget.low_cap + c.budget.high_cap_add + c.budget.low_per_step
		+ c.budget.high_per_step_add));
	s.prints.reserve(most);
	s.shortMarks.reserve(most);
	s.switchOn.reserve(static_cast<size_t>(std::max(maxUnits, 0)));
	s.switchOff.reserve(static_cast<size_t>(std::max(maxUnits, 0)));
	s.budget = BudgetOf(c, s.scale);
}

void AddUnit(TrackState& s, const TrackConfig&, int32_t unit, int32_t defId, const UnitDefFx& def, float x, float z) {
	const TrackKind kind = KindOf(def);
	if (kind == TrackKind::None) return;
	RemoveUnit(s, unit);
	const Slot slot = s.units.Add(unit);
	if (slot == Core::DenseIndex::NONE) return;
	s.kind[slot] = static_cast<uint8_t>(kind);
	s.defId[slot] = defId;
	s.x[slot] = x;
	s.z[slot] = z;
	s.seenX[slot] = x;
	s.seenZ[slot] = z;
	s.engineOn[slot] = kind == TrackKind::Treads ? ON : 0;     // the unit definition starts it with tracks on
}

void RemoveUnit(TrackState& s, int32_t unit) {
	const Core::DenseIndex::Move move = s.units.Remove(unit);
	s.kind.Apply(move);
	s.defId.Apply(move);
	for (auto* column : {&s.x, &s.z, &s.phase, &s.travelled, &s.next, &s.seenX, &s.seenZ}) column->Apply(move);
	s.seenStep.Apply(move);
	s.engineOn.Apply(move);
	for (auto& column : s.steps) column.Apply(move);
}

// KT1 hot
void StepTracks(TrackState& s, const TrackConfig& c, std::span<const WalkerIn> units, int32_t step, float now,
	std::vector<Contact>& contacts, DecalOutput& out) {
	if (step != s.step) {
		s.step = step;
		s.made = 0;
		s.hullMarks = 0;
	}
	++s.stats.frames;
	if (s.scale <= 0.0f) return;
	// walkers first, then hovers, then rotors: the step's share of new marks goes in this order
	for (const TrackKind pass : {TrackKind::Prints, TrackKind::Scuff, TrackKind::Downwash}) {
		if (pass == TrackKind::Downwash && !s.budget.downwash) continue;
		for (const WalkerIn& u : units) {
			const Slot slot = s.units.SlotOf(u.unit);
			if (slot == Core::DenseIndex::NONE || u.def == nullptr || s.kind[slot] != static_cast<uint8_t>(pass)) continue;
			if (pass == TrackKind::Prints) Walk(s, c, slot, u, step, now, contacts, out);
			else if (pass == TrackKind::Scuff) Hover(s, c, slot, u, now, out);
			else Rotor(s, c, slot, u, step, now, out);
		}
	}
	Trim(s, out);
}

// a unit that moved faster than this since it was last given has jumped (a teleport, a reused id): it left no way between
constexpr float JUMP_ELMOS_PER_S = 1200.0f;     // DESIGN: above any unit's speed

// KT1 hot
void StepTracksOver(TrackState& s, const TrackConfig& c, std::span<const WalkerIn> units, int32_t from, int32_t to,
	std::vector<Contact>& contacts, DecalOutput& out) {
	for (int32_t step = from; step <= to; ++step) {
		std::span<const WalkerIn> there = units;
		if (step < to) {     // a passed-over step: each unit where it was then
			s.stepped.assign(units.begin(), units.end());
			for (WalkerIn& u : s.stepped) {
				const Slot slot = s.units.SlotOf(u.unit);
				if (slot == Core::DenseIndex::NONE) continue;
				const int32_t last = s.seenStep[slot] >= 0 ? s.seenStep[slot] : from - 1;
				if (to <= last) continue;
				const float dx = u.x - s.seenX[slot], dz = u.z - s.seenZ[slot];
				const float most = JUMP_ELMOS_PER_S * static_cast<float>(to - last) * Core::Rate::StepSeconds();
				if (dx * dx + dz * dz > most * most) continue;
				const float behind = std::clamp(static_cast<float>(to - step) / static_cast<float>(to - last), 0.0f, 1.0f);
				u.backX = dx * behind;
				u.backZ = dz * behind;
				u.x -= u.backX;
				u.z -= u.backZ;
			}
			there = s.stepped;
		}
		StepTracks(s, c, there, step, static_cast<float>(step) * Core::Rate::StepSeconds(), contacts, out);
	}
	for (const WalkerIn& u : units) {
		const Slot slot = s.units.SlotOf(u.unit);
		if (slot == Core::DenseIndex::NONE) continue;
		s.seenX[slot] = u.x;
		s.seenZ[slot] = u.z;
		s.seenStep[slot] = to;
	}
}

float MarkFadeFar(const TrackConfig& c, const IconView& view) {
	return view.screenIcons ? view.fadeStart * c.icon_size_factor : view.iconDist * c.icon_dist_factor;
}

void MarkFadeRange(const TrackConfig& c, const IconView& view, float& nearDist, float& farDist) {
	if (view.allIcons) {
		nearDist = 0.0f;
		farDist = 1.0f;     // DESIGN: every mark lies beyond one elmo from the camera
		return;
	}
	farDist = MarkFadeFar(c, view);
	nearDist = farDist * c.fade_from;
}

// engine tracks on only for the candidates, and below the all scale only for those nearest the view centre
void SwitchTreads(TrackState& s, std::span<TreadCandidate> candidates, bool decalsOn) {
	s.switchOn.clear();
	s.switchOff.clear();
	if (s.scale > 0.0f && decalsOn) {
		size_t wanted = candidates.size();
		if (s.budget.nearest >= 0) {
			std::sort(candidates.begin(), candidates.end(), [](const TreadCandidate& a, const TreadCandidate& b) {
				return a.d2 != b.d2 ? a.d2 < b.d2 : a.unit < b.unit;
			});
			wanted = std::min(wanted, static_cast<size_t>(s.budget.nearest));
		}
		for (size_t i = 0, taken = 0; i < candidates.size() && taken < wanted; ++i) {
			const Slot slot = s.units.SlotOf(candidates[i].unit);
			if (slot == Core::DenseIndex::NONE || s.kind[slot] != static_cast<uint8_t>(TrackKind::Treads)) continue;
			s.engineOn[slot] = static_cast<uint8_t>(s.engineOn[slot] | WANTED);
			++taken;
		}
	}
	s.stats.tracksOn = 0;
	for (const int32_t unit : s.units.AscendingIds()) {
		const Slot slot = s.units.SlotOf(unit);
		if (s.kind[slot] != static_cast<uint8_t>(TrackKind::Treads)) continue;
		const bool want = (s.engineOn[slot] & WANTED) != 0, on = (s.engineOn[slot] & ON) != 0;
		if (want != on) (want ? s.switchOn : s.switchOff).push_back(unit);
		s.engineOn[slot] = want ? ON : 0;
		if (want) ++s.stats.tracksOn;
	}
}

void ExpireTracks(TrackState& s, float now, DecalOutput& out) {
	// Footprints share one lifetime. Scuffs and downwash share a queue but expire out of order.
	size_t n = 0;
	while (n < s.prints.size() && s.prints[n].expires <= now) {
		Simple(out, MarkKind::Print, s.prints[n].handle);
		++n;
	}
	s.prints.erase(s.prints.begin(), s.prints.begin() + static_cast<std::ptrdiff_t>(n));
	std::erase_if(s.shortMarks, [&](const LiveMark& mark) {
		if (mark.expires > now) return false;
		Simple(out, MarkKind::Scuff, mark.handle);
		return true;
	});
	Trim(s, out);
}

void ForgetMarks(TrackState& s) {
	s.prints.clear();
	s.shortMarks.clear();
}

} // namespace KT1::FxDecals
