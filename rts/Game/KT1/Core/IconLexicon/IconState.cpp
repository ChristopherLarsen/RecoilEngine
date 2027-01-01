/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the icon instance set (see IconState.h). Once a port of icon_lex's strategic pass; since the icon parity
// plan (Planning/docs/plans/parity/PARITY-PLAN-1-UNIT-ICONS.md) the original's switch, runs, badges and blink.

#include "IconState.h"
#include "GenericIcon.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::IconLexicon {

namespace {

constexpr float HALF = 0.5f;              // DESIGN: a centre is half a size in
constexpr int ALT_LOD = 2;                // DESIGN: with Alt a box below this detail level is enlarged (icon_lex Icon)
constexpr uint16_t QUEUED = 0x8000;       // DESIGN: a private bit of `bits`: the unit is in `pending`
constexpr int32_t GONE = -1;              // an order entry whose unit left
constexpr int AXES = 3;                   // DESIGN: x, y, z, and red, green, blue

// the sRGB transfer function and Rec. 709 luminance, as icon_lex Lin and Lum
float Linear(float c) {
	constexpr float KNEE = 0.04045f, SLOPE = 12.92f, OFFSET = 0.055f, GAMMA = 2.4f;   // DESIGN: IEC 61966-2-1
	return c <= KNEE ? c / SLOPE : std::pow((c + OFFSET) / (1.0f + OFFSET), GAMMA);
}

float Luminance(const Rgb& c) {
	constexpr float WR = 0.2126f, WG = 0.7152f, WB = 0.0722f;   // DESIGN: Rec. 709 weights
	return WR * Linear(c.r) + WG * Linear(c.g) + WB * Linear(c.b);
}

void SetColour(IconInstance& instance, const float (&rgb)[3]) {
	for (int i = 0; i < AXES; ++i) instance.colour[i] = rgb[i];
}

void Dirty(IconState& state, int32_t place) {
	if (!state.dirty.empty()) {
		SlotRange& last = state.dirty.back();
		if (place >= last.first && place < last.first + last.count) return;
		if (place == last.first + last.count) {
			++last.count;
			return;
		}
	}
	if (state.dirty.size() == state.dirty.capacity() && !state.dirty.empty()) {   // never consumed: everything is stale
		state.dirty.clear();
		state.dirty.push_back({0, static_cast<int>(state.instances.size())});
		return;
	}
	state.dirty.push_back({place, 1});
}

void DirtyRange(IconState& state, int32_t first, int32_t count) {
	if (state.dirty.size() == state.dirty.capacity() && !state.dirty.empty()) {
		state.dirty.clear();
		first = 0;
		count = static_cast<int32_t>(state.instances.size());
	}
	state.dirty.push_back({first, count});
}

void SetContact(IconState& state, int32_t place, bool contact) {
	const auto it = std::lower_bound(state.contacts.begin(), state.contacts.end(), place);
	const bool listed = it != state.contacts.end() && *it == place;
	if (contact && !listed) state.contacts.insert(it, place);
	if (!contact && listed) state.contacts.erase(it);
}

// Private status bits above ICON_OWN and below QUEUED. The two underlay
// bits distinguish a change of objective type as well as addition/removal.
constexpr uint16_t STATUS_MASK = 0x1f80;
uint16_t StatusBits(const IconUnitFacts& unit) {
	return (unit.stunned ? 0x80 : 0)
		| (unit.carried ? 0x100 : 0) | (unit.beingBuilt ? 0x200 : 0)
		| ((unit.underlay & 3u) << 10) | (unit.dead ? 0x1000 : 0);
}

uint16_t BitsOf(const IconStyleConfig& style, const IconParams& params, const IconUnitFacts& unit, IconKind kind) {
	uint16_t bits = StatusBits(unit);
	if (unit.selected) bits |= ICON_SELECTED;
	if (unit.id == params.hovered) bits |= ICON_HOVERED;
	if (kind == IconKind::Contact) bits |= ICON_CONTACT;
	if (unit.maxHealth > 0.0f && unit.health / unit.maxHealth < style.low_health) bits |= ICON_DAMAGED;
	if (unit.cloaked) bits |= ICON_CLOAKED;
	if (unit.relation == Relation::Self) bits |= ICON_OWN;
	return bits;
}

// the unit's slot, made when it has none; NONE for an id out of range
int32_t Slot(IconState& state, int32_t id) {
	const int32_t had = state.units.SlotOf(id);
	return had != DenseIndex::NONE ? had : state.units.Add(id);
}

// writes `instance` as unit `slot`'s own look at `place`; a blinking unit is hidden by the next BlinkStep
void Write(IconState& state, int32_t slot, int32_t place, const IconInstance& instance) {
	state.instances[place] = instance;
	state.ownWidth[slot] = instance.width;
}

void Remember(IconState& state, int32_t slot, const IconUnitFacts& unit, uint16_t bits, IconKind kind, Run run) {
	state.defId[slot] = unit.defId;
	state.team[slot] = unit.team;
	state.bits[slot] = bits;
	state.kind[slot] = static_cast<uint8_t>(kind);
	state.run[slot] = static_cast<uint8_t>(run);
}

// where a rebuild would put the unit: before order entry `result`. The unit's own entry and the holes do not count. A dying
// unit (born 0) keeps an old place in the middle of its run, so such an entry decides only when no other of the run does.
int32_t TargetPlace(const IconState& state, int32_t id, uint32_t born, uint8_t run) {
	int32_t behindUnborn = GONE;
	for (int32_t at = static_cast<int32_t>(state.order.size()) - 1; at >= 0; --at) {
		const int32_t other = state.order[at];
		if (other == GONE || other == id) continue;
		const int32_t slot = state.units.SlotOf(other);
		if (state.run[slot] > run) continue;
		if (state.run[slot] < run) return behindUnborn != GONE ? behindUnborn : at + 1;
		const uint32_t theirs = state.born[slot];
		if (theirs == 0 && born != 0) {
			if (behindUnborn == GONE) behindUnborn = at + 1;
		} else if (theirs < born || (theirs == born && other < id)) return at + 1;
	}
	return behindUnborn != GONE ? behindUnborn : 0;
}

// moves the entry at `at` before the entry `before`; the ones between close up. Returns its new place.
int32_t MoveEntry(IconState& state, int32_t at, int32_t before) {
	const int32_t to = before > at ? before - 1 : before;
	if (to == at) return at;
	const int32_t first = std::min(at, to), last = std::max(at, to);
	const auto turn = [&](auto& list) {
		const auto begin = list.begin();
		if (to > at) std::rotate(begin + at, begin + at + 1, begin + to + 1);
		else std::rotate(begin + to, begin + at, begin + at + 1);
	};
	turn(state.order);
	turn(state.instances);
	for (int32_t i = first; i <= last; ++i) {
		if (state.order[i] != GONE) state.place[state.units.SlotOf(state.order[i])] = i;
	}
	const auto from = std::lower_bound(state.contacts.begin(), state.contacts.end(), first);
	const auto end = std::upper_bound(from, state.contacts.end(), last);
	for (auto it = from; it != end; ++it) *it = *it == at ? to : *it + (to > at ? -1 : 1);
	std::sort(from, end);
	DirtyRange(state, first, last - first + 1);
	return to;
}


} // namespace

Rgb FillColour(const Rgb& team, const IconStyleConfig& style) {
	constexpr float FLARE = 0.05f;   // DESIGN: the WCAG 2 contrast flare term; white has luminance 1
	Rgb c = team;
	for (int i = 0; i < style.team_darken_steps; ++i) {
		if ((1.0f + FLARE) / (Luminance(c) + FLARE) >= style.team_contrast) break;
		c = {c.r * style.team_darken, c.g * style.team_darken, c.b * style.team_darken};
	}
	return c;
}

Paint PaintFor(const IconConfig& config, RelationMode mode, bool minimap, Relation relation, const Rgb& teamFill) {
	if (mode != RelationMode::Everywhere && !(mode == RelationMode::Minimap && minimap)) return {teamFill, false};
	const IconStyleConfig& s = config.style;
	const float* c = relation == Relation::Self ? s.relation_self : relation == Relation::Ally ? s.relation_ally
		: relation == Relation::Neutral ? s.relation_neutral : s.relation_enemy;
	return {{c[0], c[1], c[2]}, relation == Relation::Enemy};
}

float SwitchZoom(const IconClass& cls, const IconParams& params) {
	return params.clampZoom > 0.0f ? std::min(cls.switchZoom, params.clampZoom) : cls.switchZoom;
}

bool PastSwitch(const IconClass* cls, const IconParams& params) {
	if (cls == nullptr) return false;
	return params.force || params.zoom >= SwitchZoom(*cls, params);
}

Run RunOf(const IconClass* cls, const IconUnitFacts& unit, const IconParams& params, const IconConfig& config, IconKind kind) {
	if (unit.id == params.hovered) return Run::Hovered;
	if (unit.selected && kind != IconKind::Contact) return Run::Selected;
	if (cls != nullptr && kind != IconKind::Contact && cls->priority < config.view.priority_split) return Run::Priority;
	const bool air = (cls != nullptr && kind != IconKind::Contact)
		? cls->air : LayerOf(unit.pos[1], unit.groundHeight, config.view) == ContactLayer::Air;
	return air ? Run::Air : Run::Ground;
}

bool HiddenAboard(bool air, bool ownSide, bool holderMoves) { return air && (holderMoves || !ownSide); }

// PARITY (icons I-2, I-7, I-8): past its switch zoom a unit the viewer may see is an icon, unless it is under
// construction or carried; below it (or with icons off) it shows none. DESIGN: a paused or switched-off unit has no
// badge, unlike the original (owner, playtest 1257 bug 28: "No red icons.")
IconKind KindOf(const IconClass* cls, const IconUnitFacts& unit, const IconParams& params) {
	if (unit.dead || unit.outside || unit.carried) return IconKind::None;   // PARITY (bug 18): at the kill, not when the wreck has come down
	if (cls != nullptr && cls->fake) return IconKind::None;
	const bool other = unit.relation == Relation::Enemy || unit.relation == Relation::Neutral;
	const bool unseenEnemy = !unit.fullView && other && !unit.inLos;
	const bool ghost = unit.seenBefore && cls != nullptr && (!cls->canMove || unit.inRadar || unit.remembered);   // a structure seen before keeps its icon; 12-037: an identified mobile unit tracked on radar too, not a grey blip
	const bool contact = unseenEnemy && !ghost;
	if (contact) return (unit.inRadar && !params.iconsOff) ? IconKind::Contact : IconKind::None;
	if (cls == nullptr || unit.beingBuilt) return IconKind::None;
	return (!params.iconsOff && PastSwitch(cls, params)) ? IconKind::Full : IconKind::None;
}

// the script-set underlay names (SimObjectives' objective types); "" and any other name: no underlay
uint8_t UnderlayKindFor(std::string_view name) {
	if (name == "icon_objective_primary") return 1;
	if (name == "icon_objective_secondary") return 2;
	if (name == "icon_objective_bonus") return 3;
	return 0;
}

ContactLayer LayerOf(float height, float groundHeight, const IconViewConfig& view) {
	if (height > std::max(groundHeight, 0.0f) + view.contact_air_above) return ContactLayer::Air;
	if (height < view.contact_sub_below) return ContactLayer::Sub;
	return groundHeight < 0.0f ? ContactLayer::Naval : ContactLayer::Land;
}

bool MakeInstance(const IconConfig& config, const IconParams& params, const IconClass* cls, const IconUnitFacts& unit,
                  const Paint& paint, IconKind kind, IconInstance& out) {
	if (kind == IconKind::None || (kind != IconKind::Contact && cls == nullptr)) return false;
	const bool contact = kind == IconKind::Contact;
	Shape shape = Shape::Diamond;
	if (!contact) shape = cls->shape;
	// PARITY 19-049, DS-000101: faf-re CWldSession.cpp:2892-2913: an unidentified structure has the structure shape
	else shape = GenericShape(GenericLayerOf(unit.immobile, LayerOf(unit.pos[1], unit.groundHeight, config.view)));   // 19-049
	const float scale = params.scale;
	const IconBox box = BoxFor(shape, scale, config);
	float w = box.w, h = box.h;
	const float px = std::max(w, h);
	if (params.alt && config.style.alt_min_px > 0.0f && Lod(px, config.style) < ALT_LOD) {
		w = w * config.style.alt_min_px / px;
		h = h * config.style.alt_min_px / px;
	}
	out = IconInstance{};
	out.lift = box.lift;
	out.unitSlot = static_cast<float>(unit.unitSlot);
	out.width = w;
	out.height = h;
	out.shape = static_cast<float>(shape);
	out.scale = scale;
	if (contact) {
		SetColour(out, config.style.contact_grey);
		for (int i = 0; i < AXES; ++i) out.world[i] = unit.pos[i];
		out.world[3] = 1.0f;
		return true;
	}
	if (unit.remembered) {   // no unit is left to read the place from
		for (int i = 0; i < AXES; ++i) out.world[i] = unit.pos[i];
		out.world[3] = 1.0f;
	}
	out.bars = static_cast<float>(cls->bars);
	const bool underlay = unit.underlay >= 1 && unit.underlay <= 3;   // Full only: Contact returned above
	out.flags = static_cast<float>((unit.selected ? SHADE_SELECTED : 0) | (unit.id == params.hovered ? SHADE_HOVERED : 0)
	                               | (cls->mark ? SHADE_MARK : 0) | (cls->builder ? SHADE_BUILDER : 0) | (unit.stunned ? SHADE_STUNNED : 0)
	                               | (underlay ? SHADE_UNDERLAY : 0));
	if (underlay) out.unused[0] = static_cast<float>(unit.underlay);   // spare slot: the shader's par.z
	out.colour[0] = paint.colour.r;
	out.colour[1] = paint.colour.g;
	out.colour[2] = paint.colour.b;
	const bool shownCloaked = unit.cloaked && unit.relation != Relation::Enemy;
	out.colour[3] = shownCloaked ? config.style.cloak_alpha : 1.0f;
	return true;
}

// IconShader.h rounds so too: keep the two alike
static float WholePx(float px) { return std::max(1.0f, std::floor(px + HALF)); }

IconRect DrawnBox(const IconConfig& config, const IconInstance& icon, float x, float y) {
	constexpr float LEAST_PIP = 2.0f;   // DESIGN: as the shader
	const IconStyleConfig& style = config.style;
	const float scale = icon.scale;
	float body[2];
	BodyOf(static_cast<Shape>(static_cast<int>(icon.shape)), config, body);
	const float halfW = std::floor(body[0] * scale * HALF) + HALF, halfH = std::floor(body[1] * scale * HALF) + HALF;
	float around = WholePx(style.border_px * scale);
	// the marks' row begins one frame line inside the border and ends one below the pips
	const float marks = icon.bars > 0.0f ? std::max(LEAST_PIP, WholePx(style.pip_px * scale)) + WholePx(style.pip_border_px * scale) : 0.0f;
	if ((static_cast<int>(icon.flags) & SHADE_SELECTED) != 0) around += WholePx(style.ring_px * scale);
	IconRect out;
	out.x = std::floor(x) + HALF;       // the body's centre is a pixel's
	out.y = std::floor(y) + HALF - marks * HALF;
	out.w = (halfW + around) / HALF;
	out.h = (halfH + around) / HALF + marks;
	return out;
}

IconRect FrameRound(const IconConfig& config, const IconInstance& icon, float x, float y) {
	IconRect out = DrawnBox(config, icon, x, y);
	const float clear = WholePx(config.style.border_px * icon.scale) + FRAME_PX;
	out.w += clear / HALF;
	out.h += clear / HALF;
	return out;
}

int32_t HitRect(std::span<const IconRect> rects, float x, float y) {
	for (auto it = rects.rbegin(); it != rects.rend(); ++it) {
		if (std::abs(x - it->x) <= it->w * HALF && std::abs(y - it->y) <= it->h * HALF) return it->unit;
	}
	return -1;
}

bool IsDoubleClick(float seconds, float dx, float dy, bool sameDef, float gap, float px) {
	return sameDef && seconds <= gap && std::abs(dx) <= px && std::abs(dy) <= px;
}

void IconState::Init(int32_t maxIds, int32_t maxInstances) {
	units.Init(maxIds);
	born.Init(units);
	defId.Init(units);
	team.Init(units);
	bits.Init(units);
	kind.Init(units);
	place.Init(units, GONE);
	run.Init(units);
	blinkUntil.Init(units);
	ownWidth.Init(units);
	limit = std::max(maxInstances, 0);
	const size_t ids = static_cast<size_t>(units.Capacity());
	order.clear();
	order.reserve(std::max(ids, static_cast<size_t>(limit)));
	instances.clear();
	instances.reserve(static_cast<size_t>(limit));
	contacts.clear();
	contacts.reserve(static_cast<size_t>(limit));
	pending.clear();
	pending.reserve(ids);
	lit.clear();
	lit.reserve(ids);
	dirty.clear();
	dirty.reserve(static_cast<size_t>(limit));
	bornCount = 0;
	newestBorn = 0;
	tailRun = 0;
	changes = 0;
	rebuild = true;
}

void IconCreated(IconState& state, int32_t id) {
	const int32_t slot = Slot(state, id);
	if (slot == DenseIndex::NONE) return;
	state.born[slot] = ++state.bornCount;
	IconMark(state, id);
}

void IconSeen(IconState& state, int32_t id) {
	const int32_t slot = Slot(state, id);
	if (slot == DenseIndex::NONE) return;
	if (state.born[slot] == 0) state.born[slot] = ++state.bornCount;
	IconMark(state, id);
}

// The unit is read again at the next drawn frame, which takes its icon away (KindOf). It gives up its creation number:
// a structure still remembered is drawn first from the next rebuild on.
void IconDying(IconState& state, int32_t id) {
	const int32_t slot = state.units.SlotOf(id);
	if (slot == DenseIndex::NONE) return;
	state.born[slot] = 0;
	IconMark(state, id);
}

void IconGone(IconState& state, int32_t id) {
	const int32_t slot = state.units.SlotOf(id);
	if (slot == DenseIndex::NONE) return;
	const int32_t at = state.place[slot];
	if (at != GONE) {
		state.order[at] = GONE;
		state.instances[at] = IconInstance{};   // width 0: hidden
		SetContact(state, at, false);
		Dirty(state, at);
		++state.changes;
	}
	if (state.blinkUntil[slot] > 0.0f) state.lit.erase(std::find(state.lit.begin(), state.lit.end(), id));
	if ((state.bits[slot] & QUEUED) != 0) state.pending.erase(std::find(state.pending.begin(), state.pending.end(), id));
	const DenseIndex::Move move = state.units.Remove(id);
	state.born.Apply(move);
	state.defId.Apply(move);
	state.team.Apply(move);
	state.bits.Apply(move);
	state.kind.Apply(move);
	state.place.Apply(move);
	state.run.Apply(move);
	state.blinkUntil.Apply(move);
	state.ownWidth.Apply(move);
}

void IconMark(IconState& state, int32_t id) {
	const int32_t slot = Slot(state, id);
	if (slot == DenseIndex::NONE || (state.bits[slot] & QUEUED) != 0) return;
	state.bits[slot] = static_cast<uint16_t>(state.bits[slot] | QUEUED);
	state.pending.push_back(id);
}

void RefreshIconStatus(IconState& state, int32_t slot, const IconUnitFacts& unit) {
	if ((state.bits[slot] & STATUS_MASK) != StatusBits(unit)) IconMark(state, unit.id);
}

void IconMarkAll(IconState& state) { state.rebuild = true; }

int32_t IconHoles(const IconState& state) {
	return static_cast<int32_t>(std::count(state.order.begin(), state.order.end(), GONE));
}

void RebuildIcons(IconState& state, const IconConfig& config, const IconParams& params,
                  std::span<const IconUnitFacts> facts, std::span<const IconClass> classes, std::span<const Paint> paints) {
	for (int32_t slot = 0; slot < state.units.Size(); ++slot) {
		state.place[slot] = GONE;
		state.kind[slot] = static_cast<uint8_t>(IconKind::None);
		state.bits[slot] = static_cast<uint16_t>(state.bits[slot] & ~QUEUED);
	}
	state.pending.clear();
	state.contacts.clear();
	state.instances.clear();
	state.order.clear();
	const auto classOf = [classes](int32_t def) -> const IconClass* {
		return (def >= 0 && def < static_cast<int32_t>(classes.size())) ? &classes[def] : nullptr;
	};
	const auto paintOf = [paints](int32_t team) -> Paint {
		return (team >= 0 && team < static_cast<int32_t>(paints.size())) ? paints[team] : Paint{};
	};
	// the units that show something; `order` holds indices into `facts` until the instances are written
	IconInstance made;
	for (int32_t i = 0; i < static_cast<int32_t>(facts.size()); ++i) {
		const IconUnitFacts& unit = facts[i];
		const int32_t slot = Slot(state, unit.id);
		if (slot == DenseIndex::NONE) continue;
		const IconClass* cls = classOf(unit.defId);
		const IconKind kind = KindOf(cls, unit, params);
		Remember(state, slot, unit, BitsOf(config.style, params, unit, kind), kind, RunOf(cls, unit, params, config, kind));
		if (MakeInstance(config, params, cls, unit, paintOf(unit.team), kind, made)) state.order.push_back(i);
		else state.kind[slot] = static_cast<uint8_t>(IconKind::None);
	}
	// the runs, later on top; inside one creation order; past the limit the earliest keep their icons
	std::sort(state.order.begin(), state.order.end(), [&state, facts](int32_t a, int32_t b) {
		const int32_t sa = state.units.SlotOf(facts[a].id), sb = state.units.SlotOf(facts[b].id);
		if (state.run[sa] != state.run[sb]) return state.run[sa] < state.run[sb];
		const uint32_t x = state.born[sa], y = state.born[sb];
		return x != y ? x < y : facts[a].id < facts[b].id;
	});
	if (static_cast<int32_t>(state.order.size()) > state.limit) {
		for (size_t i = state.limit; i < state.order.size(); ++i)
			state.kind[state.units.SlotOf(facts[state.order[i]].id)] = static_cast<uint8_t>(IconKind::None);
		state.order.resize(state.limit);
	}
	state.newestBorn = 0;
	state.tailRun = 0;
	for (int32_t at = 0; at < static_cast<int32_t>(state.order.size()); ++at) {
		const IconUnitFacts& unit = facts[state.order[at]];
		const int32_t slot = state.units.SlotOf(unit.id);
		state.newestBorn = std::max(state.newestBorn, state.born[slot]);
		state.tailRun = std::max(state.tailRun, state.run[slot]);
		const IconKind kind = static_cast<IconKind>(state.kind[slot]);
		MakeInstance(config, params, classOf(unit.defId), unit, paintOf(unit.team), kind, made);
		state.order[at] = unit.id;
		state.place[slot] = at;
		state.instances.push_back(made);
		Write(state, slot, at, made);
		if (kind == IconKind::Contact) state.contacts.push_back(at);
	}
	state.dirty.clear();
	if (!state.instances.empty()) state.dirty.push_back({0, static_cast<int>(state.instances.size())});
	++state.changes;
	state.rebuild = false;
}

bool ApplyIcon(IconState& state, const IconConfig& config, const IconParams& params, const IconUnitFacts& unit,
               const IconClass* cls, const Paint& paint) {
	const int32_t slot = Slot(state, unit.id);
	if (slot == DenseIndex::NONE) return true;
	state.bits[slot] = static_cast<uint16_t>(state.bits[slot] & ~QUEUED);
	IconKind kind = KindOf(cls, unit, params);
	IconInstance made;
	const bool shown = MakeInstance(config, params, cls, unit, paint, kind, made);
	if (!shown) kind = IconKind::None;
	Run run = RunOf(cls, unit, params, config, kind);
	int32_t at = state.place[slot];
	if (at != GONE && !shown) run = static_cast<Run>(state.run[slot]);   // a hidden unit keeps its place, so its run too
	if (at != GONE && static_cast<uint8_t>(run) != state.run[slot]) {   // it moves to another run
		if (state.inserts <= 0) {
			state.rebuild = true;
			return false;
		}
		--state.inserts;
		at = MoveEntry(state, at, TargetPlace(state, unit.id, state.born[slot], static_cast<uint8_t>(run)));
		state.tailRun = std::max(state.tailRun, static_cast<uint8_t>(run));
	}
	if (at == GONE && shown) {
		// only the newest unit of the latest run has its place at the end; any other has to be inserted inside the order
		const bool room = static_cast<int32_t>(state.order.size()) < state.limit;
		const bool last = state.born[slot] > state.newestBorn && static_cast<uint8_t>(run) >= state.tailRun;
		if (!room || (!last && state.inserts <= 0)) {
			state.rebuild = true;
			return false;
		}
		at = static_cast<int32_t>(state.order.size());
		state.order.push_back(unit.id);
		state.instances.push_back(IconInstance{});
		state.place[slot] = at;
		if (!last) {
			--state.inserts;
			at = MoveEntry(state, at, TargetPlace(state, unit.id, state.born[slot], static_cast<uint8_t>(run)));
		}
		state.newestBorn = std::max(state.newestBorn, state.born[slot]);
		state.tailRun = std::max(state.tailRun, static_cast<uint8_t>(run));
	}
	const bool was = state.kind[slot] != static_cast<uint8_t>(IconKind::None);
	Remember(state, slot, unit, BitsOf(config.style, params, unit, kind), kind, run);
	if (at == GONE || (!shown && !was)) return true;
	Write(state, slot, at, shown ? made : IconInstance{});   // a hidden unit keeps its place
	SetContact(state, at, kind == IconKind::Contact);
	Dirty(state, at);
	++state.changes;
	return true;
}

bool BlinkHidden(const IconViewConfig& view, float until, float seconds) {
	if (seconds >= until) return false;
	// Repeated hits extend the window without restarting the hidden half.
	const float cycle = seconds * view.blink_hz;
	return cycle - std::floor(cycle) < HALF;   // the first half of each cycle is off
}

void BlinkStart(IconState& state, const IconViewConfig& view, int32_t id, float seconds) {
	const int32_t slot = state.units.SlotOf(id);
	if (slot == DenseIndex::NONE || view.blink_s <= 0.0f) return;
	if (state.blinkUntil[slot] <= 0.0f) state.lit.push_back(id);
	state.blinkUntil[slot] = seconds + view.blink_s;
}

void BlinkStep(IconState& state, const IconViewConfig& view, float seconds) {
	for (size_t i = 0; i < state.lit.size();) {
		const int32_t slot = state.units.SlotOf(state.lit[i]);
		const float until = state.blinkUntil[slot];
		const bool over = seconds >= until || (state.bits[slot] & ICON_OWN) == 0;
		const int32_t at = state.place[slot];
		if (at != GONE && state.kind[slot] == static_cast<uint8_t>(IconKind::Full)) {
			IconInstance& instance = state.instances[at];
			const float want = (!over && BlinkHidden(view, until, seconds)) ? 0.0f : state.ownWidth[slot];
			if (instance.width != want) {
				instance.width = want;
				Dirty(state, at);
				++state.changes;
			}
		}
		if (!over) {
			++i;
			continue;
		}
		state.blinkUntil[slot] = 0.0f;
		state.lit[i] = state.lit.back();
		state.lit.pop_back();
	}
}

} // namespace KT1::Core::IconLexicon
