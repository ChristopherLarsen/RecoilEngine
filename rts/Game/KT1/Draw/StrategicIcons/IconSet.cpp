/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw: keeping the icon set (see IconRuntime.h; LUA-FREE D01, a port of icon_lex's strategic pass): events mark
// units, a changed option, selection, Alt, switch or viewer remakes the set, radar contacts are rewritten each drawn
// frame, and a damaged unit's icon flickers. What a unit then looks like is Core's (Core/IconLexicon/IconState.h).

#include <algorithm>
#include <cmath>
#include <string_view>

#include "IconRuntime.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/IconLexicon/IconForce.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"

#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/FarView/KT1FarView.h"
#include "Game/KT1/Draw/ViewSettings/ZoomGatesApi.h"
#include "Game/KT1/Host/DrawWrites.h"
#include "Game/KT1/Prof/KT1ScopeTimer.h"
#include "Game/KT1/Rules/Intel/IntelMemoryApi.h"
#include "Rendering/SupComZoomLevel.h"
#include "Sim/Misc/TeamHandler.h"
#include "System/Input/KeyInput.h"

#include <SDL_keycode.h>

namespace KT1::Icons {

namespace {

constexpr float NONE_SIZE = 0.1f;        // DESIGN (icon_lex): the transparent engine icon's size
constexpr float NONE_DISTANCE = 1.0f;    // DESIGN (icon_lex): and its distance factor
constexpr float HALF_UP = 0.5f;          // DESIGN: the switch distance rounds to a whole elmo, as the HUD set it
constexpr int RGBA = 4;                  // DESIGN: red, green, blue, alpha
constexpr int SLICES = 8;                // DESIGN: frames a look at every unit is spread over; at 60 fps, at most 133 ms
constexpr int MOST_INSERTS = 16;         // DESIGN: units put inside the draw order in a frame; past it one rebuild costs less
constexpr int FEW_HOLES = 64;            // DESIGN: places of units that left, kept without looking at their share
constexpr float BLINK_OVER = 1e-6f;      // DESIGN: an end time already past, for the next blink step to clear

std::string_view Param(const DrawView& view, int defId, const char* key) {
	std::string_view value;
	return view.UnitDefParam(defId, key, value) ? value : std::string_view();
}

IL::IconClass MakeClass(const DrawView& view, int defId, const IL::IconConfig& config) {
	UnitDefView def;
	if (!view.UnitDefInfo(defId, def)) return {};
	IL::IconDefFacts facts;
	facts.key = Param(view, defId, "icon_key");
	facts.outline = Param(view, defId, "icon_outline");
	facts.glyph = Param(view, defId, "icon_glyph");
	facts.tier = Param(view, defId, "icon_tier");
	facts.command = Param(view, defId, "icon_cmd");
	IL::ParseNumber(Param(view, defId, "icon_size"), facts.size);
	facts.walker = Param(view, defId, "icon_walker") == "1";
	facts.fake = Param(view, defId, "spc_blip") == "1";
	facts.canMove = def.canMove;
	facts.canFly = def.canFly;
	facts.extractor = def.extractsMetal > 0.0f;   // DS-000026
	facts.radar = def.radarRadius > 0.0f;
	IL::ParseNumber(Param(view, defId, "icon_switch_zoom"), facts.switchZoom);   // PARITY (icons I-2)
	IL::ParseNumber(Param(view, defId, "icon_priority"), facts.priority);        // PARITY (icons I-4)
	return IL::ClassFor(facts, config);
}

bool Differ(const ViewerView& a, const ViewerView& b) {
	return a.team != b.team || a.allyTeam != b.allyTeam || a.spectating != b.spectating || a.fullView != b.fullView;
}

} // namespace

void Runtime::Init(const IL::IconConfig& with) {
	config = with;
	const int defs = view.UnitDefCount();
	classes.assign(defs + 1, {});
	for (int def = 1; def <= defs; ++def) classes[def] = MakeClass(view, def, config);
	switchZooms.clear();
	for (int def = 1; def <= defs; ++def) switchZooms.push_back(classes[def].switchZoom);
	switchZooms.push_back(config.view.switch_zoom);
	std::sort(switchZooms.begin(), switchZooms.end());
	switchZooms.erase(std::unique(switchZooms.begin(), switchZooms.end()), switchZooms.end());
	band = -1;
	engineIcons.resize(defs + 1);
	const int units = view.UnitCapacity();
	state.Init(units, config.view.max_instances);
	facts.reserve(units);
	scratch.reserve(units);
	rects.reserve(config.view.max_instances);
	paints.reserve(view.TeamCount());
	rectsValid = false;
}

const IL::IconClass* Runtime::Class(int defId) const {
	return (defId > 0 && defId < static_cast<int>(classes.size())) ? &classes[defId] : nullptr;
}

IL::Relation Runtime::RelationOf(const DrawView& from, const ViewerView& who, int team) const {
	if (team == who.team) return IL::Relation::Self;
	if (from.TeamAllyTeam(team) == who.allyTeam) return IL::Relation::Ally;
	return team == teamHandler.GaiaTeamID() ? IL::Relation::Neutral : IL::Relation::Enemy;   // PARITY (icons I-6)
}

IL::Rgb Runtime::TeamFill(const DrawView& from, int team) const {
	float rgba[RGBA] = {HALF_UP, HALF_UP, HALF_UP, 1.0f};   // DESIGN (icon_lex): grey for a team without a colour
	from.TeamColour(team, rgba);
	return IL::FillColour({rgba[0], rgba[1], rgba[2]}, config.style);
}

// KT1 hot
bool Runtime::ReadUnit(const DrawView& from, const ViewerView& who, int id, IL::IconUnitFacts& out) const {
	out = IL::IconUnitFacts{};
	out.id = id;
	UnitStatus s;
	if (!from.Status(id, s)) return ReadRemembered(from, who, id, out);
	if (s.dead && ReadRemembered(from, who, id, out)) return true;
	out.dead = s.dead;
	out.defId = s.defId > 0 ? s.defId : -1;
	out.team = s.team;
	out.unitSlot = s.uniformSlot;
	out.relation = RelationOf(from, who, s.team);
	out.fullView = IL::ReadsAll(who.spectating, who.fullView);
	out.inLos = s.inLos;
	out.inRadar = s.inRadar;
	out.immobile = s.immobile;
	out.seenBefore = s.seenBefore;
	out.cloaked = s.cloaked;
	out.health = s.hasHealth ? s.health : 0.0f;
	out.maxHealth = s.hasHealth ? s.maxHealth : 0.0f;
	out.pos[0] = s.pos.x;
	out.pos[1] = s.pos.y;
	out.pos[2] = s.pos.z;
	if (!s.inLos) out.groundHeight = from.GroundHeight(s.pos.x, s.pos.z);
	out.beingBuilt = s.hasBuild && s.beingBuilt;   // PARITY (icons I-8)
	const bool ownSide = out.fullView || out.relation == IL::Relation::Self || out.relation == IL::Relation::Ally;
	if (!s.hasBuild && s.immobile && !ownSide) {   // PARITY (bug 18): an unfinished structure left in the fog stays unfinished
		const auto* records = IntelMemoryApi::Records(who.allyTeam);
		if (records != nullptr) {
			const auto it = records->find(id);
			out.beingBuilt = it != records->end() && !it->second.dead && it->second.build < 1.0f;
		}
	}
	bool holderMoves = false;
	if (from.Carried(id, holderMoves)) {
		const IL::IconClass* cls = Class(out.defId);
		out.carried = IL::HiddenAboard(cls != nullptr && cls->air, ownSide, holderMoves);
	}
	if (out.fullView || out.relation == IL::Relation::Self)   // PARITY (icons I-8): own units; a full view: every unit
		out.outside = !Core::TerrainTypes::PathBounds().Contains(s.pos.x, s.pos.z);
	out.stunned = s.stunned;
	std::string underlay;
	static const std::string key = "kt1_icon_underlay";
	if (from.UnitRulesParamText(id, key, underlay))
		out.underlay = IL::UnderlayKindFor(underlay);   // script-set ({public=true}); "": cleared, on a rewrite
	return true;
}

bool Runtime::ReadRemembered(const DrawView& from, const ViewerView& who, int id, IL::IconUnitFacts& out) const {
	if (IL::ReadsAll(who.spectating, who.fullView)) return false;
	const auto* records = IntelMemoryApi::Records(who.allyTeam);
	if (records == nullptr) return false;
	const auto it = records->find(id);
	if (it == records->end() || !it->second.dead || !it->second.snapshot) return false;
	const Core::IntelMemory::Record& record = it->second;
	out = IL::IconUnitFacts{};
	out.id = id;
	out.defId = record.def;
	out.team = record.team;
	out.relation = RelationOf(from, who, record.team);
	out.immobile = out.seenBefore = out.remembered = true;
	out.health = record.health;
	out.maxHealth = record.maxHealth;
	out.groundHeight = from.GroundHeight(record.x, record.z);
	out.pos[0] = record.x;
	out.pos[1] = std::max(out.groundHeight, 0.0f);   // at sea: on the surface
	out.pos[2] = record.z;
	out.beingBuilt = record.build < 1.0f;
	return true;
}

void Runtime::ReadGone(const DrawView& from, const ViewerView& who, std::vector<IL::IconUnitFacts>& out) const {
	const auto* records = IntelMemoryApi::Records(who.allyTeam);
	if (records == nullptr) return;
	IL::IconUnitFacts unit;
	for (const auto& [id, record] : *records) {
		if (record.dead && !from.Exists(id) && ReadRemembered(from, who, id, unit)) out.push_back(unit);
	}
}

void Runtime::ReadViewer(const DrawView& from) {
	const ViewerView now = from.Viewer();
	if (!Differ(now, viewer)) return;
	viewer = now;
	IL::IconMarkAll(state);
}

void Runtime::ReadPaints(const DrawView& from) {
	paints.resize(from.TeamCount());
	for (int team = 0; team < static_cast<int>(paints.size()); ++team)
		paints[team] = IL::PaintFor(config, options.relation, false, RelationOf(from, viewer, team), TeamFill(from, team));
}

// the scale option, Alt, the switch band, the options and the selection: any change remakes the set.
// PARITY (icons I-1 to I-3): the view's zoom width times the detail scale (1 / the sweep's factor: a finer detail
// level switches later) against each class's switch zoom, clamped to a share of the widest view
void Runtime::ReadParams(const FrameFacts& frame) {
	const float scale = IL::WorldScale(config.sizes, options.iconScale);
	const bool alt = KeyInput::GetKeyModState(KMOD_ALT);
	const float factor = ZoomGates::DetailFactor(config.view.switch_sweep);
	const float lod = factor > 0.0f ? 1.0f / factor : 1.0f;
	const float maxWidth = SupComZoomLevel::MaxViewWidth();
	const float zoom = frame.ZoomDist() >= 0.0f ? SupComZoomLevel::ViewWidth() * lod : 0.0f;
	const float clampZoom = maxWidth > 0.0f ? config.view.switch_clamp * maxWidth : 0.0f;
	// the far map view forces icons on at any distance (icon_lex FarViewOn), as does the always-show option
	const bool force = IL::IconsForced(options, FarView::IsFar());   // 19-053
	const bool off = options.iconsOff;
	int nowBand = 0;
	for (const float z: switchZooms) {
		if (zoom >= (clampZoom > 0.0f ? std::min(z, clampZoom) : z)) ++nowBand;
	}
	if (scale != params.scale || alt != params.alt || nowBand != band || force != params.force || off != params.iconsOff)
		IL::IconMarkAll(state);
	band = nowBand;
	params.scale = scale;
	params.alt = alt;
	params.zoom = zoom;
	params.clampZoom = clampZoom;
	params.force = force;
	params.iconsOff = off;
	const float defaultZoom = clampZoom > 0.0f ? std::min(config.view.switch_zoom, clampZoom) : config.view.switch_zoom;
	pastDefault = !off && (force || zoom >= defaultZoom);
	const float dist = SupComZoomLevel::DistForWidth(defaultZoom / lod);
	switchDistance = dist > 0.0f ? std::floor(dist + HALF_UP) : -1.0f;
	if (frame.SelectionChanges() != selectionChanges && !state.rebuild) MarkSelection(frame);
	selectionChanges = frame.SelectionChanges();
}

// a selection changes the icons of the units that joined or left it
void Runtime::MarkSelection(const FrameFacts& frame) {
	scratch.clear();
	for (int32_t slot = 0; slot < state.units.Size(); ++slot) {
		const int32_t id = state.units.IdOf(slot);
		if (((state.bits[slot] & IL::ICON_SELECTED) != 0) != frame.IsSelected(id)) scratch.push_back(id);
	}
	if (static_cast<int>(scratch.size()) > MOST_INSERTS) return IL::IconMarkAll(state);
	for (const int32_t id: scratch) IL::IconMark(state, id);
}

// the topmost box under the pointer: read when the pointer or the camera moved, and every few frames under a still one
void Runtime::Hover(const FrameFacts& frame) {
	const PointerFacts& p = frame.Pointer();
	const CameraFacts& cam = frame.Camera();
	const bool moved = p.x != pointerX || p.y != pointerY || cam.pos != camPos || cam.forward != camForward;
	if (!moved && ++hoverAge < config.view.hover_frames) return;
	pointerX = p.x;
	pointerY = p.y;
	camPos = cam.pos;
	camForward = cam.forward;
	hoverAge = 0;
	const int hit = IL::HitRect(Rects(), static_cast<float>(p.x), static_cast<float>(p.y));
	if (hit == params.hovered) return;
	// PARITY (icons I-4): the hovered unit draws last, above every other icon; the one before goes back to its own run
	for (const int id: {params.hovered, hit}) {
		if (id >= 0 && state.units.Has(id)) IL::IconMark(state, id);
	}
	params.hovered = hit;
}

bool Runtime::ApplyUnit(const DrawContext& ctx, int id) {
	IL::IconUnitFacts unit;
	if (ReadUnit(ctx.view, viewer, id, unit)) unit.selected = ctx.facts.IsSelected(id);
	const bool team = unit.team >= 0 && unit.team < static_cast<int>(paints.size());
	return IL::ApplyIcon(state, config, params, unit, Class(unit.defId), team ? paints[unit.team] : IL::Paint{});
}

void Runtime::Apply(const DrawContext& ctx) {
	for (const int32_t id : state.pending) {
		if (!ApplyUnit(ctx, id)) break;   // an insertion inside the order: the rebuild takes the rest
	}
	state.pending.clear();
}

// a radar contact's position carries the radar error, which moves: every contact is rewritten each drawn frame
void Runtime::ApplyContacts(const DrawContext& ctx) {
	scratch.clear();
	for (const int32_t at : state.contacts) scratch.push_back(state.order[at]);
	for (const int32_t id : scratch) {
		if (!ApplyUnit(ctx, id)) return;
	}
}

// A change no event named: every refresh_frames each unit is written again, a slice a frame. Unchanged ones cost no upload.
void Runtime::Sweep(const DrawContext& ctx) {
	const int slice = age - config.view.refresh_frames;
	if (slice < 0) return;
	if (slice >= SLICES) {
		age = 0;
		const int holes = IL::IconHoles(state);
		if (holes > FEW_HOLES && holes * 4 > static_cast<int>(state.order.size())) IL::IconMarkAll(state);   // DESIGN: a quarter
		return;
	}
	if (slice == 0) ReadPaints(ctx.view);
	for (int slot = slice; slot < state.units.Size(); slot += SLICES) IL::IconMark(state, state.units.IdOf(slot));
	const auto& ids = ctx.view.UnitIds();   // and the ones no event ever named
	for (size_t i = slice; i < ids.size(); i += SLICES) {
		if (!state.units.Has(ids[i])) IL::IconMark(state, ids[i]);
	}
}

void Runtime::Rebuild(const DrawContext& ctx) {
	Prof::ScopeTimer timer("KT1::Icons::Rebuild");
	facts.clear();
	IL::IconUnitFacts unit;
	for (const int id : ctx.view.UnitIds()) {
		if (!ReadUnit(ctx.view, viewer, id, unit)) continue;
		unit.selected = ctx.facts.IsSelected(id);
		facts.push_back(unit);
	}
	ReadGone(ctx.view, viewer, facts);
	ReadPaints(ctx.view);
	IL::RebuildIcons(state, config, params, facts, classes, paints);
	age = 0;
}

float Runtime::Seconds(const FrameFacts& facts) {
	return (static_cast<float>(facts.Step()) + facts.StepFraction()) * Core::Rate::StepSeconds();
}

void Runtime::Update(const DrawContext& ctx) {
	ReadViewer(ctx.view);
	ReadParams(ctx.facts);
	Hover(ctx.facts);
	++age;
	state.inserts = MOST_INSERTS;
	// Pause, stun, transport and script markers can change without a draw
	// event. Spread reads over eight frames and leave unchanged GPU data alone.
	if (!state.rebuild) {
		IL::IconUnitFacts unit;
		for (int slot = (age - 1) % SLICES; slot < state.units.Size(); slot += SLICES) {
			if (ReadUnit(ctx.view, viewer, state.units.IdOf(slot), unit))
				IL::RefreshIconStatus(state, slot, unit);
		}
		Sweep(ctx);
	}
	if (!state.rebuild) Apply(ctx);
	if (!state.rebuild) ApplyContacts(ctx);
	if (state.rebuild) Rebuild(ctx);
	IL::BlinkStep(state, config.view, Seconds(ctx.facts));
}

// creation order is kept while the system is switched off too, so a set remade later draws in the same order
void Runtime::OnEvent(const DrawFeed::Event& e, bool running) {
	using Kind = DrawFeed::Kind;
	switch (e.kind) {
		case Kind::UnitCreated:
			IL::IconGone(state, e.id);   // an id used again whose old unit left unseen
			IL::IconCreated(state, e.id);
			break;
		case Kind::UnitRemoved: {
			IL::IconGone(state, e.id);
			IL::IconUnitFacts unit;
			if (ReadRemembered(view, viewer, e.id, unit)) IL::IconMark(state, e.id);   // it stays until its place is seen
			break;
		}
		case Kind::UnitDestroyed:   // a killing hit does not blink
			IL::IconDying(state, e.id);   // and its creation number: it draws first after the next rebuild
			if (state.units.Has(e.id) && state.blinkUntil[state.units.SlotOf(e.id)] > 0.0f)
				state.blinkUntil[state.units.SlotOf(e.id)] = BLINK_OVER;
			break;
		case Kind::UnitEnteredLos:
		case Kind::UnitEnteredRadar: IL::IconSeen(state, e.id); break;
		case Kind::UnitDamaged:
			// Record a health hit even below the switch zoom. A queued hit keeps
			// its simulation time, independent of drawing, pausing or replay speed.
			if (running && !e.paralyzer && e.damage > 0.0f && e.team == viewer.team)
				IL::BlinkStart(state, config.view, e.id, static_cast<float>(e.step) * Core::Rate::StepSeconds());
			break;
		case Kind::PlayerChanged: IL::IconMarkAll(state); break;
		default:
			if (state.units.Has(e.id)) IL::IconMark(state, e.id);
			break;
	}
}

void Runtime::SwapEngineIcons() {
	if (swapped) return;
	const std::string& none = config.view.engine_icon;
	if (!DrawWrite::IconTypeExists(none))
		DrawWrite::AddIconType(none, config.view.engine_icon_texture, NONE_SIZE, NONE_DISTANCE, false);
	for (int id = 1; id < static_cast<int>(engineIcons.size()); ++id) {
		UnitDefView def;
		if (!view.UnitDefInfo(id, def)) continue;
		if (def.iconType != none) engineIcons[id] = std::string(def.iconType);
		DrawWrite::SetUnitDefIcon(id, none);
	}
	swapped = true;
}

} // namespace KT1::Icons
