/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Resource deposit markers (gfx_mass_points.lua; owner mass points review 2026-11-04 items 4-10): badge, prop, far icon, taken
// mark, the armed site's outline and the minimap mark, drawn in the widget's own call-ins. The maps' deposits are mass (m2_resource_points.json);
// 05-023: hydrocarbon spots get their own colour, without the prop.

#include "Game/KT1/Core/HudMarks/Marks.h"
#include "Game/KT1/Core/Placement/PlacementRules.h"
#include "Game/KT1/Host/HudMarks.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/Host/UiLooks.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Rendering/GL/myGL.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

namespace KT1 {
namespace {

namespace C = Core::HudMarks;
namespace P = Core::Placement;
namespace M = HudMatch;
namespace U = HudUnits;
using Rgb = std::array<float, 3>;

constexpr Rgb GREEN{0.30f, 0.90f, 0.35f};          // DESIGN (owner 2026-11-04 item 5): mass
constexpr Rgb AMBER{0.95f, 0.65f, 0.15f};          // DESIGN (2026-12-11): hydrocarbon
constexpr float HYDRO_CELLS = 2.0f;                // DESIGN: half a hydrocarbon spot's side, in deposit cells
constexpr Rgb INK{0.0f, 0.0f, 0.0f};               // DESIGN: the thin black outline
constexpr Rgb PIP_OWN{0.25f, 0.55f, 1.0f}, PIP_ENEMY{0.95f, 0.25f, 0.2f};   // DESIGN: corner pips
constexpr Rgb VALID{0.3f, 0.95f, 0.4f}, INVALID{0.95f, 0.25f, 0.2f};        // DESIGN
constexpr float OUTLINE = 1.22f, DIM = 0.55f, GREY = 0.24f;                 // DESIGN: the rim, a taken nugget's share of colour, the grey
constexpr float ICON_PX = 14.0f, TAKEN_PX = 12.0f; // DESIGN: pixels before the player's scale
constexpr float LIFT = 0.6f;                       // DESIGN: elmos above the ground
constexpr float BADGE_INSET = 1.5f, PROP_INSET = 2.5f, BADGE_SCALE = 0.62f, SEA_PROP = 0.7f;   // DESIGN
constexpr float SCAN_SECONDS = 0.5f;               // DESIGN: between two scans for extractors
constexpr float SEEN = 0.001f;                     // DESIGN: the least alpha drawn
constexpr float ALPHAS = 32.0f;                    // DESIGN: the alpha's steps

// concept B's ore nugget, a six-sided outline
constexpr float NUG[6][2] = {{-1, 0.2f}, {-0.35f, -1}, {0.6f, -0.7f}, {1, 0.3f}, {0.2f, 1}, {-0.7f, 0.8f}};   // DESIGN
constexpr float SPIKES[3][4] = {{0, 0, 1, 0.36f}, {0.5f, 0.25f, 0.65f, 0.26f}, {-0.42f, 0.38f, 0.55f, 0.24f}};   // DESIGN: x, z, height, width

// the glyph's plane on the ground (z down) or on the screen
struct Plane { float x, y, z, scale; bool screen; };
void At(const Plane& p, float x, float z) {
	if (p.screen) glVertex3f(p.x + x * p.scale, p.y + z * p.scale, 0.0f);
	else glVertex3f(p.x + x * p.scale, p.y, p.z + z * p.scale);
}
void Fan(const Plane& p, std::initializer_list<int> points, float k) {
	glBegin(GL_TRIANGLE_FAN);
	At(p, 0.0f, 0.0f);
	for (const int i: points) At(p, NUG[i][0] * k, NUG[i][1] * k);
	glEnd();
}
void Glyph(const Plane& p, const Rgb& c, float alpha) {
	constexpr float SHADE = 0.62f, LIT = 1.25f, LIFTED = 0.12f;   // DESIGN: the two faces
	const float a = std::floor(alpha * ALPHAS + C::HALF) / ALPHAS, k = 1.0f / OUTLINE;
	const auto lit = [](float v) { return std::min(1.0f, v * LIT + LIFTED); };
	glColor4f(INK[0], INK[1], INK[2], a);
	Fan(p, {0, 1, 2, 3, 4, 5, 0}, 1.0f);   // DESIGN
	glColor4f(c[0], c[1], c[2], a);
	Fan(p, {0, 1, 2, 3, 4, 5, 0}, k);   // DESIGN
	glColor4f(c[0] * SHADE, c[1] * SHADE, c[2] * SHADE, a);
	Fan(p, {4, 5, 0}, k);   // DESIGN
	glColor4f(lit(c[0]), lit(c[1]), lit(c[2]), a);
	Fan(p, {1, 2}, k);   // DESIGN
}
void Pip(float x, float y, const Rgb& c, float radius) {
	constexpr float RIM = 1.35f;                   // DESIGN
	constexpr int SIDES = 16;                      // DESIGN
	for (const bool rim: {true, false}) {
		const float r = rim ? radius * RIM : radius;
		const auto& col = rim ? INK : c;
		glColor4f(col[0], col[1], col[2], 1.0f);
		glBegin(GL_TRIANGLE_FAN);
		glVertex3f(x, y, 0.0f);
		for (int n = 0; n <= SIDES; ++n) {
			const float t = static_cast<float>(n) / SIDES * 2.0f * math::PI;   // DESIGN
			glVertex3f(x + math::cos(t) * r, y + math::sin(t) * r, 0.0f);
		}
		glEnd();
	}
}
// the deposit prop (PLACEHOLDER look): three shaded crystal spikes
void Prop(float alpha) {   // PARITY (W032): alpha is the stage share, so the crystal hands over to the far icon smoothly
	constexpr float LEAN = 0.9f, BASE = 0.55f, SIDE = 0.45f;   // DESIGN: faces lit from one side
	glBegin(GL_TRIANGLES);
	for (const auto& s: SPIKES) {
		const float x = s[0], z = s[1], h = s[2], w = s[3];
		const float base[4][2] = {{x - w, z}, {x, z - w}, {x + w, z}, {x, z + w}};
		for (int k = 0; k < 4; ++k) {              // DESIGN: the spike's four faces
			const auto& a = base[k];
			const auto& b = base[(k + 1) % 4];     // DESIGN
			const float shade = BASE + SIDE * (k % 2 == 1 ? 1.0f : SIDE);   // DESIGN
			glColor4f(0.35f * shade, 0.85f * shade, 0.45f * shade, alpha);   // DESIGN
			glVertex3f(a[0], 0.0f, a[1]);
			glVertex3f(b[0], 0.0f, b[1]);
			glVertex3f(x * LEAN, h, z * LEAN);
		}
	}
	glEnd();
}
Rgb Dimmed(const Rgb& c) {
	Rgb out;
	for (size_t i = 0; i < c.size(); ++i) out[i] = c[i] * DIM + GREY * (1.0f - DIM);
	return out;
}
bool NeedsPoint(int def) {
	const auto* d = U::Find(def);
	return d != nullptr && d->Param("eco_needs_point") == "1";
}

bool IsHydro(int def) {
	const auto* d = U::Find(def);
	return d != nullptr && d->name.find("_hydro_") != std::string::npos;
}
bool SearchOnSpot(int def) { return NeedsPoint(def) || IsHydro(def); }
std::vector<int8_t> onSpot;   // KT1HudLight: by definition, -1: not asked yet; emptied with every load; the interface is one thread
bool onSpotSame = true;          // with KT1HudLight 2: every kept answer since the last scan was right
bool OnSpot(int def) {   // asked for every unit in view of the player: the answer is kept, a definition keeps its name and values
	const auto looks = UiLooks::Light();
	if (looks == UiLooks::PLAIN || def < 0) return SearchOnSpot(def);
	auto& known = onSpot;
	if (static_cast<size_t>(def) >= known.size()) known.resize(def + 1, -1);
	if (known[def] < 0) known[def] = SearchOnSpot(def) ? 1 : 0;
	if (looks == UiLooks::CHECK) onSpotSame = onSpotSame && (known[def] != 0) == SearchOnSpot(def);
	return known[def] != 0;
}

enum class Taken { No, Own, Enemy };
struct Point {
	float x = 0, z = 0, heading = 0;
	P::Rect rect = {};
	Taken taken = Taken::No;
	int enemy = 0, enemyDef = 0;   // the enemy extractor last seen on it: the point stays taken while its ghost stands (parity, coordinator 12-18)
	float y = 0;
	C::Stage stage;
	bool inView = false;
	bool hydro = false;
	const Rgb& Colour() const { return hydro ? AMBER : GREEN; }
};

class MassPoints final: public HudKit::Panel {
public:
	MassPoints(): Panel(PanelInfo("MassPoints", "LuaUI/Widgets/gfx_mass_points.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-40, {   // DESIGN: the widget's layer
			{"step", "", ""},
			{"callin", "DrawWorldPreUnit", "world"},
			{"callin", "DrawScreen", "screen"},
			{"callin", "DrawInMiniMap", "minimap"},
			{"callin", "UnitCreated", "changed"},
			{"callin", "UnitDestroyed", "changed"},
			{"callin", "UnitEnteredLos", "seen"},
		}};
	}
	void Attach() override { loaded = false; }
	void Update(float) override {
		if (!loaded) Load();
		if (const int f = M::Frame(); f >= scanAt) {
			scanAt = f + std::max(1, static_cast<int>(std::floor(SCAN_SECONDS * M::FramesPerSecond() + C::HALF)));
			Scan();
		}
		HoverExtractor();
		SelfTest();
	}
	int Event(const std::string& name) override {
		if (!loaded) Load();
		if (name == "world") World();
		else if (name == "screen") Icons();
		else if (name == "minimap") MiniMap(ArgNumber(0), ArgNumber(1));
		else if (name == "changed" && OnSpot(static_cast<int>(ArgNumber(1)))) scanAt = -1;
		else if (name == "seen" && OnSpot(U::Seen(static_cast<int>(ArgNumber(0))).def)) scanAt = -1;
		return 0;
	}

private:
	void SelfTest() {   // test only (mod option kt1_portleavestest 18-083): the map's hydrocarbon spots are marked, in their own colour
		if (testDone || M::Frame() <= 0) return;
		testDone = true;
		if (M::ModOption("kt1_portleavestest") != "18-083") return;
		int hydro = 0, mass = 0;
		for (const auto& p: points) (p.hydro ? hydro : mass)++;
		const bool ok = hydro > 0 && hydro == static_cast<int>(MatchFacts::MapHydroPoints().size()) && AMBER != GREEN;
		LOG("[PL18] 18-083 hydro markers %s (%d hydrocarbon, %d mass)", ok ? "ok" : "FAIL", hydro, mass);
	}
	bool testDone = false;
	void Load() {
		loaded = true;
		scanAt = -1;
		onSpot.clear();
		cell = HudSites::Cell();
		points.clear();
		const auto map = HudMarks::Map();
		for (const auto& d: HudSites::Points()) {
			Point p;
			p.rect = P::DepositRect(d, cell);
			const auto& r = p.rect;
			constexpr float EPS = 1e-3f;           // DESIGN: float slack
			if (r.x1 < -EPS || r.z1 < -EPS || r.x2 > map.x + EPS || r.z2 > map.z + EPS) continue;   // item 6
			p.x = (r.x1 + r.x2) * C::HALF;
			p.z = (r.z1 + r.z2) * C::HALF;
			p.heading = C::Heading(d.x, d.z, cell);
			points.push_back(p);
		}
		for (const auto& d: MatchFacts::MapHydroPoints()) {
			Point p;
			p.hydro = true;
			p.x = d.x;
			p.z = d.z;
			const float half = cell * HYDRO_CELLS;
			p.rect = {d.x - half, d.z - half, d.x + half, d.z + half};
			if (p.rect.x1 < 0 || p.rect.z1 < 0 || p.rect.x2 > map.x || p.rect.z2 > map.z) continue;
			points.push_back(p);
		}
	}
	void Scan() {
		const auto units = HudMarks::Units(L, OnSpot);
		if (UiLooks::Light() == UiLooks::CHECK) UiLooks::Compared("deposit kinds", std::exchange(onSpotSame, true));
		for (auto& p: points) {
			p.taken = Taken::No;
			for (const auto& u: units) {
				const auto half = HudMarks::Half(u.def);
				if (p.hydro) {
					if (!IsHydro(u.def) || u.x < p.rect.x1 || u.x > p.rect.x2 || u.z < p.rect.z1 || u.z > p.rect.z2) continue;
				} else if (!NeedsPoint(u.def) || !P::Nested({u.x - half.x, u.z - half.z, u.x + half.x, u.z + half.z}, p.rect)) continue;
				if (u.mine) p.taken = Taken::Own;
				else if (p.taken == Taken::No) { p.taken = Taken::Enemy; p.enemy = u.unit; p.enemyDef = u.def; }
			}
			if (p.taken == Taken::No && p.enemy != 0 && HudMarks::GhostStands(L, p.enemy, p.enemyDef)) p.taken = Taken::Enemy;
			else if (p.taken != Taken::Enemy) p.enemy = 0;
		}
	}
	// leaf 17-230 (option "extractorhover", off by default): with a mobile builder selected, the pointer over a free mass deposit
	// arms the first extractor the builder offers, so the site ghost follows and one click places it; leaving the deposit
	// disarms what this armed
	void HoverExtractor() {
		const auto active = U::ActiveId().value_or(0);
		const auto off = [&] {
			if (hoverId != 0 && active == hoverId) Input::Disarm();
			hoverId = 0;
		};
		const auto option = Profile("extractorhover");
		const auto* on = std::get_if<bool>(&option);
		const auto mouse = U::Mouse();
		if (on == nullptr || !*on || mouse.left || HudKit::OverHud() || (active != 0 && active != hoverId)) return off();
		bool builder = false;
		for (const int u: HudSites::Builders(L)) if (const auto* d = U::Of(L, u); d != nullptr && d->canMove && !d->factory) builder = true;
		const auto at = builder ? U::Ground(static_cast<int>(mouse.x), static_cast<int>(mouse.y)) : std::nullopt;
		bool free = false;
		if (at) for (const auto& p: points) {
			if (p.hydro || p.taken != Taken::No || !P::Nested({at->x - 1.0f, at->z - 1.0f, at->x + 1.0f, at->z + 1.0f}, p.rect)) continue;
			free = true;
			break;
		}
		if (!free) return off();
		if (active == hoverId && hoverId != 0) return;
		for (const auto& b: U::ActiveButtons()) {
			const auto* d = b.id < 0 && !b.disabled ? U::Find(-b.id) : nullptr;
			if (d == nullptr || !NeedsPoint(d->id)) continue;
			U::Arm(b.index);
			hoverId = b.id;
			return;
		}
	}
	// the site under the pointer while a deposit kind is armed, as the placement panel snaps it
	std::optional<HudSites::Site> Site() const {
		const auto id = U::ActiveId();
		if (!id || *id >= 0 || !NeedsPoint(-*id) || HudKit::OverHud()) return std::nullopt;
		const auto mouse = U::Mouse();
		const auto at = U::Ground(static_cast<int>(mouse.x), static_cast<int>(mouse.y));
		if (!at) return std::nullopt;
		return HudSites::Snap(-*id, at->x, at->z, HudSites::Facing());
	}
	void World() {
		constexpr float OFFSET = -2.0f;            // DESIGN: the depth offset
		const auto eye = HudMarks::CameraPos();
		const auto site = Site();
		const auto option = Profile("worldresources");   // 20-054: on unless switched off
		const auto* wanted = std::get_if<bool>(&option);
		shown = wanted == nullptr || *wanted;
		glEnable(GL_DEPTH_TEST);
		glEnable(GL_POLYGON_OFFSET_FILL);
		glPolygonOffset(OFFSET, OFFSET);
		for (auto& p: points) {
			p.y = U::Height(p.x, p.z);
			const float dx = eye.x - p.x, dy = eye.y - p.y, dz = eye.z - p.z;
			p.stage = shown && p.taken == Taken::No ? C::StageAt(math::sqrt(dx * dx + dy * dy + dz * dz), p.hydro) : C::Stage{};
			p.inView = HudMarks::InView(p.x, p.y, p.z, cell);
			if (!p.inView) continue;
			if (site && !p.hydro && P::Nested({site->x - 1.0f, site->z - 1.0f, site->x + 1.0f, site->z + 1.0f}, p.rect)) Outline(p);   // item 7
			if (p.stage.badge > SEEN) Glyph({p.x, p.y + LIFT, p.z, (cell * C::HALF - BADGE_INSET) * BADGE_SCALE, false}, p.Colour(), p.stage.badge);
			if (p.stage.prop > SEEN && !p.hydro) {
				const float r = cell * C::HALF - PROP_INSET;
				glPushMatrix();
				glTranslatef(p.x, p.y, p.z);
				glRotatef(p.heading, 0.0f, 1.0f, 0.0f);
				glScalef(r, r * (p.y < 0.0f ? SEA_PROP : 1.0f), r);
				Prop(p.stage.prop);
				glPopMatrix();
			}
		}
		glDisable(GL_POLYGON_OFFSET_FILL);
		glDisable(GL_DEPTH_TEST);
		glLineWidth(1.0f);
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	}
	static void Outline(const Point& p) {
		constexpr float ALPHA = 0.9f, WIDTH = 1.5f;   // DESIGN
		const auto& c = p.taken == Taken::No ? VALID : INVALID;
		const float y = p.y + LIFT;
		glColor4f(c[0], c[1], c[2], ALPHA);
		glLineWidth(WIDTH);
		glBegin(GL_LINE_LOOP);
		glVertex3f(p.rect.x1, y, p.rect.z1); glVertex3f(p.rect.x2, y, p.rect.z1); glVertex3f(p.rect.x2, y, p.rect.z2); glVertex3f(p.rect.x1, y, p.rect.z2);
		glEnd();
	}
	void Icons() {                                 // item 6: the far icon; item 8: the taken mark at the cell's corner
		constexpr float PIP_AT = 0.52f, PIP_SIZE = 0.21f, PIP_LEAST = 2.0f;   // DESIGN
		const auto text = M::Config("DepositIconScale");
		const float scale = C::DepositScale(text);
		if (scale == 0.0f) return;
		const float px = ICON_PX * scale, tpx = TAKEN_PX * scale;
		for (const auto& p: points) {
			if (!p.inView) continue;
			if (p.stage.icon > SEEN) {
				const auto s = HudSites::OnScreen(p.x, p.y, p.z);
				// PARITY:19-048 RenderResources snaps splats to whole screen pixels.
				Glyph({std::floor(s.x), std::floor(s.y), 0.0f, px * C::HALF, true}, p.Colour(), p.stage.icon);
			}
			if (!shown || p.taken == Taken::No) continue;
			const auto s = HudSites::OnScreen(p.rect.x2, p.y, p.rect.z1);
			Glyph({s.x, s.y, 0.0f, tpx * C::HALF, true}, Dimmed(p.Colour()), 1.0f);
			Pip(s.x + tpx * PIP_AT, s.y + tpx * PIP_AT, p.taken == Taken::Own ? PIP_OWN : PIP_ENEMY, std::max(PIP_LEAST, tpx * PIP_SIZE));
		}
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	}
	void MiniMap(float w, float h) {               // item 10: cell-sized, centred; MM-RESOURCES, off by default
		const auto on = Profile("mmresources");
		const auto* flag = std::get_if<bool>(&on);
		if (std::holds_alternative<std::monostate>(on) || (flag != nullptr && !*flag)) return;
		const auto map = HudMarks::Map();
		const float half = C::MinimapHalf(cell, map.x, w);
		for (const auto& p: points) {
			if (p.taken != Taken::No) continue;
			const float x = p.x / map.x * w, y = h - p.z / map.z * h;
			glColor4f(p.Colour()[0], p.Colour()[1], p.Colour()[2], 1.0f);
			glRectf(x - half, y - half, x + half, y + half);
		}
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	}

	std::vector<Point> points;
	bool loaded = false, shown = true;
	int scanAt = -1, hoverId = 0;                  // hoverId: the order id the hover armed, 0: none
	float cell = 16.0f;                            // PLACEHOLDER: until read
};

} // namespace

KT1_REGISTER_SYSTEM(MassPoints, 8092, MassPoints)

} // namespace KT1
