/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The selection marker (code/LuaUI/Widgets/hud_reticle.lua, docs/ui/SELECTION-RETICLE.md): four chamfered corner brackets on the
// ground round each selected unit, white with a soft black glow.

#include "InputPanel.h"

#include "Game/KT1/Core/HudMarks/ZoomCap.h"
#include "Game/KT1/Core/Input/Cursor.h"
#include "Game/KT1/Core/Input/ReticleMesh.h"
#include "Game/KT1/Host/HudMarks.h"
#include "Game/KT1/Host/InputWorld.h"
#include "Game/KT1/KT1Register.h"
#include "Rendering/GL/myGL.h"
#include "System/Config/ConfigHandler.h"

#include <algorithm>

CONFIG(bool, KT1ReticleBatch).defaultValue(KT1::Core::Input::RETICLE_BATCH_DEFAULT).description("The markers of the selected units go to the graphics card in one piece. Off: a call to the driver for each point; the picture is the same.");

namespace KT1 {
namespace {

namespace I = Core::Input;
namespace M = HudMatch;
namespace U = HudUnits;

constexpr char NAME[] = "InputReticle";
constexpr size_t MOST = 400;              // DESIGN: drawn a frame
constexpr float LIFT = 1.5f, STEP = 6.0f, GLOW = 0.6f;     // DESIGN: elmos (glow 1.0 until owner 2026-12-09: thinner lines)
// DESIGN (owner 2026-12-09, "fix the skew"): at least the selection volume's ground square (the share UnitMarks gives its
// corner brackets), so a model taller than its footprint (the commander) does not hide the far corners
constexpr float SELECTION_SHARE = 0.375f;
constexpr float WHITE = 0.95f, DARK = 0.7f;                // DESIGN: the stroke's and the glow's opacity
constexpr float AROUND = 1.5f, OFFSET = -4.0f;             // DESIGN: view test, depth bias
constexpr I::Xz SIGNS[] = {{1.0f, 1.0f}, {-1.0f, 1.0f}, {-1.0f, -1.0f}, {1.0f, -1.0f}};

using Tone = I::ReticleTone;

// a band on the ground along a bracket from offset d1 to d2 (across the line), split so it follows the slope; mitred joins
void Band(float cx, float cz, float base, const I::Bracket& pts, float d1, float d2, Tone a, Tone b) {
	const auto off = I::MitreOffsets(pts);
	const auto put = [base](float x, float z, Tone t) {
		glColor4f(t.grey, t.grey, t.grey, t.alpha);
		glVertex3f(x, std::max(U::Height(x, z), base) + LIFT, z);
	};
	glBegin(GL_TRIANGLE_STRIP);
	for (size_t i = 0; i + 1 < pts.size(); ++i) {
		const float sx = pts[i + 1].x - pts[i].x, sz = pts[i + 1].z - pts[i].z;
		const int steps = std::max(1, static_cast<int>(std::ceil(std::hypot(sx, sz) / STEP)));
		for (int j = i == 0 ? 0 : 1; j <= steps; ++j) {
			const float t = static_cast<float>(j) / static_cast<float>(steps);
			const float x = cx + pts[i].x + sx * t, z = cz + pts[i].z + sz * t;
			const float ox = off[i].x + (off[i + 1].x - off[i].x) * t, oz = off[i].z + (off[i + 1].z - off[i].z) * t;
			put(x + ox * d1, z + oz * d1, a);
			put(x + ox * d2, z + oz * d2, b);
		}
	}
	glEnd();
}

class InputReticle final: public InputPanel {
public:
	InputReticle(): InputPanel(PanelInfo(NAME, "LuaUI/input/input_reticle.lua (hud_reticle)")) {}

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On) return {};
		return {0, {{"step", "", ""}, {"callin", "DrawWorldPreUnit", "draw"}, {"api", "selectionReticle.Units", "units"}}};
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		if (name == "draw") Draw();
		else if (name == "units") return PushList(drawn);   // checks: the units marked in the last frame, one entry a reticle
		return 0;
	}

private:
	using Place = I::ReticleSite;

	void Draw() {
		std::vector<Place> list;
		drawn.clear();
		for (const int u: M::Selection()) {
			if (list.size() >= MOST) break;
			const auto p = HudMarks::BracketPlace(L, u);
			if (!p) continue;
			const auto size = Input::SizesOf(U::Seen(u).def);
			const float half = std::max(I::ReticleHalf(size.x, size.z, Input::RadiusOf(u)), HudMarks::SelectionSize(u) * SELECTION_SHARE);
			const float base = HudMarks::ReticleFloor(L, u);
			const U::Spot ground{p->x, std::max(U::Height(p->x, p->z), base), p->z};
			if (!Input::InView(ground, half * AROUND)) continue;
			// DESIGN (owner 2026-12-26): close up the lines and arms stop growing, as the unit's bars do
			const float pixel = HudMarks::PixelWidth(ground);
			const float share = Core::HudMarks::CapShare(pixel, static_cast<float>(HudKit::ViewSize().height));
			list.push_back({p->x, p->z, base, half, I::ReticleStroke(half, pixel) * share, share});
			drawn.push_back(u);
		}
		if (list.empty()) return;
		glEnable(GL_DEPTH_TEST);
		glEnable(GL_POLYGON_OFFSET_FILL);
		glPolygonOffset(OFFSET, OFFSET);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		constexpr Tone edge{0.0f, DARK}, out{0.0f, 0.0f}, white{1.0f, WHITE};
		if (configHandler->GetBool("KT1ReticleBatch")) {
			const auto& points = mesh.Build(list, {LIFT, STEP, GLOW, edge, out, white}, [](float x, float z) { return U::Height(x, z); });
			glBindBuffer(GL_ARRAY_BUFFER, 0);
			glEnableClientState(GL_VERTEX_ARRAY);
			glEnableClientState(GL_COLOR_ARRAY);
			glVertexPointer(3, GL_FLOAT, sizeof(I::ReticlePoint), &points[0].x);   // DESIGN: x, y, z
			glColorPointer(4, GL_FLOAT, sizeof(I::ReticlePoint), &points[0].r);    // DESIGN: r, g, b, a
			glDrawArrays(GL_TRIANGLE_STRIP, 0, static_cast<GLsizei>(points.size()));
			glDisableClientState(GL_COLOR_ARRAY);
			glDisableClientState(GL_VERTEX_ARRAY);
		} else {
		// all glows first, so a neighbour's glow never covers a stroke
		for (const auto& p: list) for (const auto& s: SIGNS) {
			const float h = p.stroke * 0.5f, glow = GLOW * p.share;
			const auto b = I::ReticleBracket(p.half, s.x, s.z, p.share);
			Band(p.x, p.z, p.base, b, -h, h, edge, edge);
			Band(p.x, p.z, p.base, b, h, h + glow, edge, out);
			Band(p.x, p.z, p.base, b, -h, -h - glow, edge, out);
		}
		for (const auto& p: list) for (const auto& s: SIGNS) {
			const float h = p.stroke * 0.5f;
			Band(p.x, p.z, p.base, I::ReticleBracket(p.half, s.x, s.z, p.share), -h, h, white, white);
		}
		}
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
		glDisable(GL_POLYGON_OFFSET_FILL);
		glDisable(GL_DEPTH_TEST);
	}

	std::vector<int> drawn;
	I::ReticleMesh mesh;
};

} // namespace

KT1_REGISTER_SYSTEM(InputReticle, 8311, InputReticle)

} // namespace KT1
