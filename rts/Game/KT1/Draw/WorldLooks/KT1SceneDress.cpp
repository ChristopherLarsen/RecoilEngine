/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: SceneDress (version 1), WORLDDRAW family: what dresses the scene around the units. Port-missing-20.
//   tarmacs:   a darkened pad under each seen structure, tinted by faction, sized by its footprint (REN-062)
//   clutter:   small stones and tufts on dry, gentle ground near where the camera looks, close zoom only (REN-001)
//   glow:      an additive glow over the map overlay's lava and glow zones (REN-073)
//   ring:      the strip outside a playable rectangle smaller than the map is darkened, and the units and props out there
//              are not drawn (original parity)
//   ghosts:    a seen unit behind terrain, or a selected unit behind a visible obstacle (REN-044)
//   storage:   a block on each of your stores that rides higher the fuller the army's storage is
//   upgrading: sparks circling a seen unit while it builds an enhancement
//   economy:   what each of your own and allied units in view makes and uses, as a label over it (UI-454)
//
// Switch:     mod option kt1_scenedress, family kt1_fam_worlddraw. Unsynced, look only.
// Player:     config KardashevClutter (default 0 until the clutter has models), KardashevTarmacs, KardashevSilhouettes (each default 1),
//             KardashevEconOverlay (default 0, read live).
// Draws:      WorldPreUnit (glow, tarmacs, clutter), World (ghosts), WorldAlpha (ring), Screen (economy)

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "LookConfig.h"

#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/UnitAnim/Function.h"
#include "Game/KT1/Host/HudMarks.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/Host/SceneDraw.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/Common/MapOverlay.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Core/TerrainTypes/TerrainView.h"
#include "Rendering/GL/myGL.h"
#include "Sim/Features/Feature.h"          // KT1 lint: allow draw-sim-include hides the prop itself
#include "Sim/Features/FeatureHandler.h"   // KT1 lint: allow draw-sim-include the props by id
#include "Sim/Units/Unit.h"                // KT1 lint: allow draw-sim-include hides the unit itself
#include "Sim/Units/UnitHandler.h"         // KT1 lint: allow draw-sim-include the units that exist

namespace KT1 {
namespace {

constexpr const char* NAME = "SceneDress";
constexpr float SQUARE = 8.0f;            // DESIGN: elmos per map square
constexpr float HALF = 0.5f;              // DESIGN: halves
constexpr float PAD_SCALE = 1.35f;        // DESIGN: tarmac half-size over the footprint's
constexpr float PAD_ALPHA = 0.38f;        // DESIGN
constexpr int PAD_CELLS = 4;              // DESIGN: tarmac mesh cells per side, so it follows the ground
constexpr float LIFT = 0.8f;              // DESIGN: elmos above the ground
constexpr float CLUTTER_CELL = 48.0f;     // DESIGN: one clutter spot per cell at most, elmos
constexpr float CLUTTER_RADIUS = 900.0f;  // DESIGN: distance from the camera, in elmos
constexpr float CLUTTER_ZOOM = 2200.0f;   // DESIGN: no clutter when zoomed farther than this
constexpr float CLUTTER_STEEP = 6.0f;     // DESIGN: height change over CLUTTER_PROBE that reads as too steep
constexpr float CLUTTER_PROBE = 8.0f;     // DESIGN
constexpr float CLUTTER_SIZE = 3.0f;      // DESIGN: base size, elmos
constexpr float GLOW_ALPHA = 0.45f;       // DESIGN
constexpr float GLOW_PULSE = 0.15f;       // DESIGN: share of the alpha that pulses
constexpr float GLOW_RATE = 1.8f;         // DESIGN: radians per second
constexpr int GLOW_SIDES = 32;            // DESIGN
constexpr float RING_STEP = 4.0f * SQUARE;   // DESIGN: grid of the dark ring, elmos
constexpr float RING_ALPHA = 0.55f;          // DESIGN
constexpr float RING_LIFT = 0.5f;            // DESIGN: elmos above the ground
constexpr int RAY_STEPS = 24;             // DESIGN: ground samples between the camera and a unit
constexpr float RAY_CLEAR = 4.0f;         // DESIGN: elmos of ground above the ray that count as hiding
constexpr float GHOST_ALPHA = 0.35f;      // DESIGN
constexpr int MAX_GHOSTS = 64;            // DESIGN: per frame
constexpr float LABEL_PX = 12.0f;         // DESIGN: economy label text height
constexpr int MAX_LABELS = 200;           // DESIGN: per frame
constexpr float LABEL_MIN = 0.05f;        // DESIGN: flows under this read as none
constexpr float LABEL_REREAD_S = 1.0f;    // DESIGN: between reads of the setting
constexpr float STORE_LOW = 0.6f;         // DESIGN: block height at empty, in unit radii
constexpr float STORE_HIGH = 1.5f;        // DESIGN: and at full
constexpr float STORE_HALF = 0.28f;       // DESIGN: block half-width, in unit radii
constexpr int SPARKS = 10;                // DESIGN: per upgrading unit
constexpr float SPARK_RATE = 3.6f;        // DESIGN: radians per second
constexpr float SPARK_RISE = 0.6f;        // DESIGN: climbs per second
constexpr float SPARK_PX = 4.0f;          // DESIGN: point size
constexpr float TAU = 6.2831853f;         // DESIGN: a full turn

struct Tint { float r, g, b; };
// by the last part of the def's eco_code
Tint FactionTint(std::string_view code) {
	const auto dash = code.rfind('-');
	const std::string_view last = dash == std::string_view::npos ? code : code.substr(dash + 1);
	if (last == "X") return {0.16f, 0.07f, 0.06f};    // DESIGN: Arachnid
	if (last == "Y") return {0.13f, 0.13f, 0.14f};    // DESIGN: The Grey
	if (last == "Z") return {0.13f, 0.12f, 0.06f};    // DESIGN: Hadean
	return {0.07f, 0.10f, 0.14f};                     // DESIGN: Human
}

uint32_t Hash(int x, int z) {
	uint32_t h = static_cast<uint32_t>(x) * 73856093u ^ static_cast<uint32_t>(z) * 19349663u;   // DESIGN: spatial hash
	h ^= h >> 13;                                                                              // DESIGN
	h *= 1274126177u;                                                                          // DESIGN
	return h ^ (h >> 16);                                                                      // DESIGN
}
float Unit01(uint32_t h, int shift) { return static_cast<float>((h >> shift) & 255u) / 255.0f; }   // DESIGN: a byte

class SceneDressRule: public Rule, public DrawSystem {
public:
	SceneDressRule(): Rule({NAME, 1, false, "", true, true}) {}

	void Start() override {
		tarmacs = Looks::SettingOn("KardashevTarmacs", true);
		clutter = Looks::SettingOn("KardashevClutter", false);
		ghosts = Looks::SettingOn("KardashevSilhouettes", true);
		if (!Looks::FrontEnd()) DrawPhases::Add(this);
	}
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::Update) | PhaseBit(DrawPhase::WorldPreUnit) | PhaseBit(DrawPhase::World) | PhaseBit(DrawPhase::WorldAlpha) | PhaseBit(DrawPhase::Screen); }
	int Order() const override { return 7460; }   // DESIGN: WORLDDRAW, after MapEdge
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On; }
	bool ReadsVisibleUnits() const override { return true; }   // silhouettes, storage, upgrades and the economy overlay

	void Draw(const DrawContext& ctx) override {
		if (ctx.phase == DrawPhase::Update) {
			HideOutside();
			return;
		}
		if (ctx.phase == DrawPhase::Screen) {
			Economy(ctx);
			return;
		}
		glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT | GL_CURRENT_BIT | GL_POINT_BIT);
		glDisable(GL_TEXTURE_2D);
		glDisable(GL_LIGHTING);
		glDisable(GL_CULL_FACE);
		glEnable(GL_DEPTH_TEST);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDepthMask(GL_FALSE);
		if (ctx.phase == DrawPhase::WorldPreUnit) {
			glEnable(GL_POLYGON_OFFSET_FILL);
			glPolygonOffset(-2.0f, -2.0f);   // DESIGN: pulled over the ground
			if (tarmacs || clutter) Tarmacs(ctx);
			if (clutter) Clutter(ctx);
			Glow(ctx);
		} else if (ctx.phase == DrawPhase::World) {
			if (ghosts) Ghosts(ctx);
			Stores(ctx);
			Upgrading(ctx);
		} else {
			Ring(ctx);
		}
		glPopAttrib();
	}
	void Kill() override { pads.clear(); sites.clear(); hiddenUnits.clear(); hiddenFeatures.clear(); }

private:
	struct Pad { float halfX = 0, halfZ = 0; Tint tint{}; bool plated = false; };   // halfX 0: no structure

	const Pad& PadOf(const DrawView& view, int defId) {
		const auto it = pads.find(defId);
		if (it != pads.end()) return it->second;
		Pad pad;
		UnitDefView def;
		// A building decal owns the whole pad, including its zoom fade. Keep the flat fallback for unplated sites only.
		if (view.UnitDefInfo(defId, def) && def.immobile && !def.canFly) {
			pad.plated = HudSites::HasBuildingPlate(defId);
			pad.halfX = def.xsize * SQUARE * HALF * PAD_SCALE;
			pad.halfZ = def.zsize * SQUARE * HALF * PAD_SCALE;
			std::string_view code;
			view.UnitDefParam(defId, "eco_code", code);
			pad.tint = FactionTint(code);
		}
		return pads.emplace(defId, pad).first->second;
	}
	static void OnGround(const DrawView& view, float x, float z) { glVertex3f(x, std::max(view.GroundHeight(x, z), 0.0f) + LIFT, z); }

	void Tarmacs(const DrawContext& ctx) {
		sites.clear();
		UnitStatus unit;
		for (const int id: ctx.view.UnitIds()) {
			// a type known to have no pad is dropped before the full read
			int defId = 0;
			if (!ctx.view.SeenDefId(id, defId)) continue;
			if (const auto known = pads.find(defId); known != pads.end() && known->second.halfX <= 0.0f) continue;
			if (!ctx.view.Status(id, unit) || !unit.inLos) continue;
			Pad pad = PadOf(ctx.view, unit.defId);
			if (pad.halfX <= 0.0f) continue;
			// In sight does not imply drawn. Hidden structures must neither
			// paint a pad nor reveal their footprint by clearing ground clutter.
			UnitView visible;
			if (!ctx.view.Unit(id, visible) || visible.hidden) continue;
			if (unit.hasFront && std::abs(unit.front.x) > std::abs(unit.front.z)) std::swap(pad.halfX, pad.halfZ);
			const float x = unit.drawPos.x, z = unit.drawPos.z;
			if (Wet(ctx.view, x, z) || !HudMarks::InView(x, unit.drawPos.y, z, std::max(pad.halfX, pad.halfZ))) continue;
			// Clear clutter on plated sites too, without exposing hidden structures.
			if (clutter) sites.push_back({x, z, pad.halfX, pad.halfZ});
			if (!tarmacs || pad.plated) continue;
			glColor4f(pad.tint.r, pad.tint.g, pad.tint.b, PAD_ALPHA);
			const float dx = 2.0f * pad.halfX / PAD_CELLS, dz = 2.0f * pad.halfZ / PAD_CELLS;   // DESIGN: whole width
			glBegin(GL_QUADS);
			for (int i = 0; i < PAD_CELLS; ++i) {
				for (int j = 0; j < PAD_CELLS; ++j) {
					const float x0 = x - pad.halfX + i * dx, z0 = z - pad.halfZ + j * dz;
					OnGround(ctx.view, x0, z0);
					OnGround(ctx.view, x0 + dx, z0);
					OnGround(ctx.view, x0 + dx, z0 + dz);
					OnGround(ctx.view, x0, z0 + dz);
				}
			}
			glEnd();
		}
	}
	static bool Wet(const DrawView& view, float x, float z) { return view.GroundHeight(x, z) < 0.0f; }

	void Clutter(const DrawContext& ctx) {
		const float zoom = ctx.facts.ZoomDist();
		const auto& cam = ctx.facts.Camera();
		if (zoom <= 0.0f || zoom > CLUTTER_ZOOM) return;
		const auto map = HudMarks::Map();
		const auto xs = Core::TerrainView::Cells(cam.pos.x, CLUTTER_RADIUS, map.x, CLUTTER_CELL);
		const auto zs = Core::TerrainView::Cells(cam.pos.z, CLUTTER_RADIUS, map.z, CLUTTER_CELL);
		glDisable(GL_POLYGON_OFFSET_FILL);
		glBegin(GL_TRIANGLES);
		for (int cx = xs.first; cx <= xs.last; ++cx) {
			for (int cz = zs.first; cz <= zs.last; ++cz) {
				const uint32_t h = Hash(cx, cz);
				if ((h & 3u) != 0u) continue;   // DESIGN: one cell in four holds something
				const float x = (cx + Unit01(h, 8)) * CLUTTER_CELL, z = (cz + Unit01(h, 16)) * CLUTTER_CELL;   // DESIGN: bytes
				const float size = CLUTTER_SIZE * (HALF + Unit01(h, 24));   // DESIGN
				if (x < size || z < size || x + size >= map.x || z + size >= map.z) continue;
				const float y = ctx.view.GroundHeight(x, z);
				if (y <= 0.0f || !Core::TerrainView::InRadius(x - cam.pos.x, y - cam.pos.y, z - cam.pos.z, CLUTTER_RADIUS)
					|| !HudMarks::InView(x, y, z, size * 2.0f)) continue;
				const auto gentle = [&](float dx, float dz) {
					const float sampled = ctx.view.GroundHeight(x + dx, z + dz);
					return sampled > 0.0f && std::fabs(sampled - y) <= CLUTTER_STEEP;
				};
				if (!gentle(CLUTTER_PROBE, 0) || !gentle(-CLUTTER_PROBE, 0)
					|| !gentle(0, CLUTTER_PROBE) || !gentle(0, -CLUTTER_PROBE)) continue;
				if (std::any_of(sites.begin(), sites.end(), [&](const auto& site) { return site.Covers(x, z, size); })) continue;
				const float shade = 0.18f + 0.12f * Unit01(h, 4);           // DESIGN
				const bool tuft = (h & 4u) != 0u;                           // DESIGN: half tufts, half stones
				const Tint base = tuft ? Tint{shade, shade * 1.35f, shade * 0.7f} : Tint{shade * 1.15f, shade * 1.1f, shade};   // DESIGN
				const float top = y + size * (tuft ? 1.8f : 0.9f);          // DESIGN: tufts stand taller
				for (int k = 0; k < 3; ++k) {                              // DESIGN: a three-sided pyramid
					const float a = TAU * (k + Unit01(h, 12)) / 3.0f, b = a + TAU / 3.0f;   // DESIGN
					const float light = 1.0f - 0.2f * k;                   // DESIGN: each side its own shade
					glColor4f(base.r * light, base.g * light, base.b * light, 1.0f);
					glVertex3f(x + std::cos(a) * size, y, z + std::sin(a) * size);
					glVertex3f(x + std::cos(b) * size, y, z + std::sin(b) * size);
					glVertex3f(x, top, z);
				}
			}
		}
		glEnd();
		glEnable(GL_POLYGON_OFFSET_FILL);
	}

	void Glow(const DrawContext& ctx) {
		glBlendFunc(GL_SRC_ALPHA, GL_ONE);
		const float seconds = Looks::AnimationSeconds(ctx.facts.Step(), ctx.facts.StepFraction());
		const float pulse = 1.0f + GLOW_PULSE * std::sin(seconds * GLOW_RATE);
		for (const auto& zone: MapOverlay::Current().zones) {
			if (zone.type != "lava" && zone.type != "Lava" && zone.type != "glow") continue;
			glBegin(GL_TRIANGLES);
			for (int i = 0; i < GLOW_SIDES; ++i) {
				const float a = TAU * i / GLOW_SIDES, b = TAU * (i + 1) / GLOW_SIDES;
				glColor4f(1.0f, 0.42f, 0.08f, GLOW_ALPHA * pulse);   // DESIGN: ember orange
				OnGround(ctx.view, zone.x, zone.z);
				glColor4f(1.0f, 0.2f, 0.0f, 0.0f);                   // DESIGN: fades to nothing at the rim
				OnGround(ctx.view, zone.x + std::cos(a) * zone.radius, zone.z + std::sin(a) * zone.radius);
				OnGround(ctx.view, zone.x + std::cos(b) * zone.radius, zone.z + std::sin(b) * zone.radius);
			}
			glEnd();
		}
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	}

	static bool GroundHides(const DrawView& view, const float3& from, const float3& to, float top) {
		return Core::TerrainView::GroundHides({from.x, from.y, from.z}, {to.x, to.y, to.z}, RAY_STEPS, RAY_CLEAR, top,
			[&view](float x, float z) { return view.GroundHeight(x, z); });
	}
	void Ghosts(const DrawContext& ctx) {
		const float3 eye = ctx.facts.Camera().pos;
		const float top = ctx.view.GroundTop();
		glDepthFunc(GL_GREATER);
		glEnable(GL_CULL_FACE);
		const int rayBudget = Looks::GuardLimits() ? 0 : MAX_GHOSTS;
		int drawn = 0, rays = 0;
		UnitView unit;
		for (const int id: ctx.facts.VisibleUnits()) {
			if (drawn >= MAX_GHOSTS) break;
			if (!ctx.view.Unit(id, unit) || !unit.inLos || unit.hidden || unit.icon) continue;
			if (!GroundHides(ctx.view, eye, unit.drawMidPos, top)) {
				// Reserve the more expensive obstacle test for the player's current selection.
				if (rays >= rayBudget || !ctx.facts.IsSelected(id)) continue;
				++rays;
				if (!SceneDraw::Obscured(id, RAY_CLEAR)) continue;
			}
			float rgba[4];
			if (!ctx.view.TeamColour(unit.team, rgba)) continue;
			glColor4f(rgba[0], rgba[1], rgba[2], GHOST_ALPHA);
			if (SceneDraw::UnitModel(id)) ++drawn;
		}
		glDisable(GL_CULL_FACE);
	}

	void Stores(const DrawContext& ctx) {
		glDepthFunc(GL_LEQUAL);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		UnitView unit;
		UnitStatus status;
		for (const int id: ctx.facts.VisibleUnits()) {
			int defId = 0;
			if (!ctx.view.SeenDefId(id, defId)) continue;
			const SceneDraw::Store store = SceneDraw::StoreOf(defId);   // before the full read: few types store anything
			if (!store.mass && !store.energy) continue;
			if (!ctx.view.Unit(id, unit) || !unit.inLos || unit.hidden || unit.icon || !ctx.view.Status(id, status)) continue;
			if (!Core::UnitAnim::Function::ShowStorage(status.readAsAlly, status.beingBuilt, status.buildProgress)) continue;
			float fill = 0.0f;
			if (!ctx.view.TeamStorageFill(unit.team, !store.mass, fill)) continue;
			const float half = unit.radius * STORE_HALF;
			const float x = unit.drawPos.x, z = unit.drawPos.z;
			const float y = unit.drawPos.y + unit.radius * (STORE_LOW + (STORE_HIGH - STORE_LOW) * std::clamp(fill, 0.0f, 1.0f));
			if (store.mass) glColor4f(0.45f, 0.85f, 0.4f, 0.9f);   // DESIGN: mass green
			else glColor4f(1.0f, 0.8f, 0.25f, 0.9f);               // DESIGN: energy amber
			glBegin(GL_QUADS);
			glVertex3f(x - half, y, z - half);
			glVertex3f(x + half, y, z - half);
			glVertex3f(x + half, y, z + half);
			glVertex3f(x - half, y, z + half);
			glEnd();
		}
	}
	void Upgrading(const DrawContext& ctx) {
		glDepthFunc(GL_LEQUAL);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE);
		glPointSize(SPARK_PX);
		UnitView unit;
		const float seconds = Looks::AnimationSeconds(ctx.facts.Step(), ctx.facts.StepFraction());
		const float turn = seconds * SPARK_RATE;
		glBegin(GL_POINTS);
		for (const int id: ctx.facts.VisibleUnits()) {
			float on = 0.0f;
			if (!ctx.view.UnitRulesParam(id, "cmd_upgrading", on) || on < HALF) continue;
			if (!ctx.view.Unit(id, unit) || !unit.inLos || unit.hidden || unit.icon) continue;
			for (int i = 0; i < SPARKS; ++i) {
				const float share = static_cast<float>(i) / SPARKS;
				const float a = turn + TAU * share * 3.0f;                                    // DESIGN: three loops
				const float rise = std::fmod(share + seconds * SPARK_RISE, 1.0f);
				glColor4f(0.5f, 0.85f, 1.0f, 1.0f - rise);                                    // DESIGN: pale blue
				glVertex3f(unit.drawPos.x + std::cos(a) * unit.radius, unit.drawPos.y + rise * unit.radius * 2.0f,   // DESIGN: two radii high
					unit.drawPos.z + std::sin(a) * unit.radius);
			}
		}
		glEnd();
	}

	static std::string Short(float v) {
		const int tenths = static_cast<int>(std::lround(v * 10.0f));   // DESIGN: one decimal under ten
		if (tenths >= 100) return std::to_string(tenths / 10);          // DESIGN
		return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10);   // DESIGN
	}
	static std::string Rate(float made, float used) {
		std::string s;
		if (made >= LABEL_MIN) s += "+" + Short(made);
		if (used >= LABEL_MIN) s += (s.empty() ? "-" : "  -") + Short(used);
		return s;
	}
	void Economy(const DrawContext& ctx) {
		const int step = ctx.facts.Step();
		if (econRead < 0 || step - econRead >= Core::Rate::Every(LABEL_REREAD_S)) {
			econ = Looks::SettingOn("KardashevEconOverlay", false);
			econRead = step;
		}
		if (!econ) return;
		int drawn = 0;
		UnitStatus unit;
		SceneDraw::Flow flow;
		for (const int id: ctx.facts.VisibleUnits()) {
			if (drawn >= MAX_LABELS) break;
			if (!ctx.view.Status(id, unit) || !unit.readAsAlly || !SceneDraw::Economy(id, flow)) continue;
			const std::string mass = Rate(flow.massMade, flow.massUsed), energy = Rate(flow.energyMade, flow.energyUsed);
			if (mass.empty() && energy.empty()) continue;
			const auto at = HudSites::OnScreen(unit.drawPos.x, unit.drawPos.y, unit.drawPos.z);
			if (!mass.empty()) HudSites::DrawLabel(mass, at.x, at.y, LABEL_PX, {0.55f, 0.95f, 0.45f, 1.0f});   // DESIGN: mass green
			if (!energy.empty()) HudSites::DrawLabel(energy, at.x, at.y - LABEL_PX, LABEL_PX, {1.0f, 0.85f, 0.3f, 1.0f});   // DESIGN: energy amber
			++drawn;
		}
	}

	// The original's border look: the strip between the playable rectangle and the terrain edge is darkened.
	void Ring(const DrawContext& ctx) {
		const auto& bounds = Core::TerrainTypes::PathBounds();
		if (!bounds.bounded) return;
		const auto map = HudMarks::Map();
		Core::TerrainView::Band band[4];
		const int n = Core::TerrainView::RingBands(bounds.x0, bounds.z0, bounds.x1, bounds.z1, map.x, map.z, band);
		for (int i = 0; i < n; ++i) {
			const auto& r = band[i];
			const int nx = std::max(static_cast<int>(std::ceil((r.x1 - r.x0) / RING_STEP)), 1);
			const int nz = std::max(static_cast<int>(std::ceil((r.z1 - r.z0) / RING_STEP)), 1);
			glColor4f(0.0f, 0.0f, 0.0f, RING_ALPHA);   // DESIGN: black, translucent
			for (int iz = 0; iz < nz; ++iz) {
				const float za = r.z0 + (r.z1 - r.z0) * iz / nz, zb = r.z0 + (r.z1 - r.z0) * (iz + 1) / nz;
				glBegin(GL_QUAD_STRIP);
				for (int ix = 0; ix <= nx; ++ix) {
					const float x = r.x0 + (r.x1 - r.x0) * ix / nx;
					glVertex3f(x, std::max(ctx.view.GroundHeight(x, za), 0.0f) + RING_LIFT, za);
					glVertex3f(x, std::max(ctx.view.GroundHeight(x, zb), 0.0f) + RING_LIFT, zb);
				}
				glEnd();
			}
		}
	}

	// Entities outside the playable rectangle are not drawn, model or icon (original parity). Only those hidden here
	// are shown again; a unit or prop hidden by anything else is left as it is.
	void HideOutside() {
		const auto& bounds = Core::TerrainTypes::PathBounds();
		for (auto it = hiddenUnits.begin(); it != hiddenUnits.end();) {
			CUnit* u = unitHandler.GetUnit(*it);
			if (u == nullptr) { it = hiddenUnits.erase(it); continue; }
			if (bounds.Contains(u->pos.x, u->pos.z)) { u->noDraw = false; it = hiddenUnits.erase(it); } else ++it;
		}
		for (auto it = hiddenFeatures.begin(); it != hiddenFeatures.end();) {
			CFeature* f = featureHandler.GetFeature(*it);
			if (f == nullptr) { it = hiddenFeatures.erase(it); continue; }
			if (bounds.Contains(f->pos.x, f->pos.z)) { f->noDraw = false; it = hiddenFeatures.erase(it); } else ++it;
		}
		if (!bounds.bounded) return;
		for (CUnit* u: unitHandler.GetActiveUnits()) {
			if (u->noDraw || bounds.Contains(u->pos.x, u->pos.z)) continue;
			u->noDraw = true;
			hiddenUnits.insert(u->id);
		}
		for (const int id: featureHandler.GetActiveFeatureIDs()) {
			CFeature* f = featureHandler.GetFeature(id);
			if (f == nullptr || f->noDraw || bounds.Contains(f->pos.x, f->pos.z)) continue;
			f->noDraw = true;
			hiddenFeatures.insert(id);
		}
	}

	std::unordered_map<int, Pad> pads;
	std::vector<Core::TerrainView::Site> sites;
	std::unordered_set<int> hiddenUnits, hiddenFeatures;
	bool tarmacs = true, clutter = true, ghosts = true, econ = false;
	int econRead = -1;
};

} // namespace

KT1_REGISTER_SYSTEM(SceneDress, 7460, SceneDressRule)

} // namespace KT1
