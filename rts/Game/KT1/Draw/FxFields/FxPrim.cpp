/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: FxPrim.h. Every figure here is the look's own (DESIGN; gfx_strategic.lua and gfx_tactical.lua).

#include "Game/KT1/Draw/FxFields/FxPrim.h"

#include <algorithm>
#include <cmath>

#include "Rendering/GL/myGL.h"
#include "Rendering/Textures/NamedTextures.h"

namespace KT1::FxFields {
namespace {

constexpr float TAU = 6.28318530717958647692f;   // DESIGN: a full turn
constexpr int DISC_SEGMENTS = 32;                // DESIGN
constexpr int RING_SEGMENTS = 48;                // DESIGN
constexpr int CIRCLE_SEGMENTS = 24;              // DESIGN
constexpr int SIDES = 8;                         // DESIGN: the hull's
constexpr float NOSE_AT = 0.78f;                 // DESIGN: share of the length
constexpr int FINS = 4;                          // DESIGN
constexpr int SHELL_SIDES = 48, SHELL_BANDS = 24;   // DESIGN: a shell is large, so it has twice the mesh body's
constexpr float SHELL_TILES = 1.2f;              // DESIGN: the texture's repeats from its top down to its waist
constexpr float SHELL_FACE = 0.3f;               // DESIGN: how thick it is where it faces the camera, its outline being 1
constexpr int MESH_SIDES = 24, MESH_BANDS = 12;  // DESIGN: the mesh body's segments around and pole to pole

float At(const GroundAt& g, float x, float z) { return g.height(g.ctx, x, z); }
void Vertex(const Vec3& v) { glVertex3f(v.x, v.y, v.z); }
Vec3 Cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

} // namespace

void Blend(bool additive) { glBlendFunc(GL_SRC_ALPHA, additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA); }

void Glow(const CameraFacts& cam, const Vec3& at, float radius, const Rgba& c, int segments) {
	glDisable(GL_DEPTH_TEST);
	glBegin(GL_TRIANGLE_FAN);
	glColor4f(c.r, c.g, c.b, c.a);
	Vertex(at);
	glColor4f(c.r, c.g, c.b, 0.0f);
	for (int i = 0; i <= segments; ++i) {
		const float a = static_cast<float>(i) / static_cast<float>(segments) * TAU;
		const float u = radius * std::cos(a), v = radius * std::sin(a);
		glVertex3f(at.x + cam.right.x * u + cam.up.x * v, at.y + cam.right.y * u + cam.up.y * v, at.z + cam.right.z * u + cam.up.z * v);
	}
	glEnd();
	glEnable(GL_DEPTH_TEST);
}

void MeshBody(const Vec3& at, float rx, float ry, const Rgba& c, bool hemi) {
	constexpr float HALF_TURN = TAU * 0.5f;
	const int first = hemi ? MESH_BANDS / 2 : 0;
	glDepthMask(GL_FALSE);
	for (int band = first; band < MESH_BANDS; ++band) {
		glBegin(GL_TRIANGLE_STRIP);
		for (int i = 0; i <= MESH_SIDES; ++i) {
			const float a = static_cast<float>(i) / static_cast<float>(MESH_SIDES) * TAU;
			for (const int k: {band, band + 1}) {
				const float lat = static_cast<float>(k) / static_cast<float>(MESH_BANDS) * HALF_TURN - HALF_TURN * 0.5f;
				const float up = std::sin(lat), across = std::cos(lat);
				glColor4f(c.r, c.g, c.b, c.a * (0.35f + 0.65f * std::max(0.0f, up)));   // DESIGN: lit from above
				glVertex3f(at.x + rx * across * std::cos(a), at.y + ry * up, at.z + rx * across * std::sin(a));
			}
		}
		glEnd();
	}
	glDepthMask(GL_TRUE);
}

void ShellBody(const CameraFacts& cam, const Vec3& at, float rx, float ry, const Rgba& c, const std::string& texture, float shift) {
	constexpr float HALF_TURN = TAU * 0.5f;
	glActiveTexture(GL_TEXTURE0);
	if (!CNamedTextures::Bind(texture)) return;   // a missing file draws nothing: a plain ball would hide the place
	glEnable(GL_TEXTURE_2D);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	glEnable(GL_CULL_FACE);
	glCullFace(GL_BACK);
	glDepthMask(GL_FALSE);
	for (int band = 0; band < SHELL_BANDS; ++band) {
		glBegin(GL_TRIANGLE_STRIP);
		for (int i = 0; i <= SHELL_SIDES; ++i) {
			const float a = static_cast<float>(i) / static_cast<float>(SHELL_SIDES) * TAU;
			for (const int k: {band, band + 1}) {
				const float share = static_cast<float>(k) / static_cast<float>(SHELL_BANDS);
				const float lat = share * HALF_TURN - HALF_TURN * 0.5f;
				const float3 n(std::cos(lat) * std::cos(a), std::sin(lat), std::cos(lat) * std::sin(a));
				const float3 p(at.x + rx * n.x, at.y + ry * n.y, at.z + rx * n.z);
				float3 to = cam.pos - p;
				const float facing = std::min(1.0f, std::fabs(n.dot(to.SafeNormalize())));
				glColor4f(c.r, c.g, c.b, c.a * (1.0f - (1.0f - SHELL_FACE) * facing));
				// laid on from the top, as the camera looks down on it: the texture's pinch is at the bottom, in the ground
				const float down = (1.0f - share) * 2.0f * SHELL_TILES;
				glTexCoord2f(down * std::cos(a), down * std::sin(a) - shift);
				glVertex3f(p.x, p.y, p.z);
			}
		}
		glEnd();
	}
	glDepthMask(GL_TRUE);
	glDisable(GL_CULL_FACE);
	glDisable(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, 0);
}

void Trail(const TrailLine& points, float now, float life, const Rgba& c) {
	if (points.size() < 2) return;   // DESIGN: a line needs two points
	glBegin(GL_LINE_STRIP);
	for (const TrailPoint& p: points) {
		glColor4f(c.r, c.g, c.b, c.a * std::max(0.0f, 1.0f - (now - p.time) / life));
		Vertex(p.at);
	}
	glEnd();
}

void Mesh(const PlumeMesh& mesh) {
	if (mesh.empty()) return;
	glBegin(GL_TRIANGLES);
	for (const PlumeVertex& v: mesh) {
		glColor4fv(v.rgba);
		Vertex(v.at);
	}
	glEnd();
}

void GroundDisc(const GroundAt& g, float x, float z, float radius, const Rgba& c, float edge, float lift) {
	glBegin(GL_TRIANGLE_FAN);
	glColor4f(c.r, c.g, c.b, c.a);
	glVertex3f(x, At(g, x, z) + lift, z);
	glColor4f(c.r, c.g, c.b, edge);
	for (int i = 0; i <= DISC_SEGMENTS; ++i) {
		const float a = static_cast<float>(i) / DISC_SEGMENTS * TAU;
		const float px = x + radius * std::cos(a), pz = z + radius * std::sin(a);
		glVertex3f(px, At(g, px, pz) + lift, pz);
	}
	glEnd();
}

void GroundRing(const GroundAt& g, float x, float z, float radius, float width, const Rgba& c, float lift) {
	glBegin(GL_TRIANGLE_STRIP);
	for (int i = 0; i <= RING_SEGMENTS; ++i) {
		const float a = static_cast<float>(i) / RING_SEGMENTS * TAU;
		const float u = std::cos(a), v = std::sin(a);
		const float ix = x + (radius - width) * u, iz = z + (radius - width) * v, ox = x + radius * u, oz = z + radius * v;
		glColor4f(c.r, c.g, c.b, 0.0f);
		glVertex3f(ix, At(g, ix, iz) + lift, iz);
		glColor4f(c.r, c.g, c.b, c.a);
		glVertex3f(ox, At(g, ox, oz) + lift, oz);
	}
	glEnd();
}

void MiniCircle(float x, float y, float radius, const Rgba& c) {
	glColor4f(c.r, c.g, c.b, c.a);
	glBegin(GL_LINE_LOOP);
	for (int i = 0; i < CIRCLE_SEGMENTS; ++i) {
		const float a = static_cast<float>(i) / CIRCLE_SEGMENTS * TAU;
		glVertex2f(x + radius * std::cos(a), y + radius * std::sin(a));
	}
	glEnd();
}

void MissileBody(const Vec3& at, const Vec3& d, float length, float width, float exhaust) {
	if (width <= 0.0f && exhaust <= 0.0f) return;
	const Vec3 axis = std::abs(d.y) > 0.95f ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 1.0f, 0.0f};   // DESIGN
	Vec3 s = Cross(d, axis);
	const float n = std::sqrt(s.x * s.x + s.y * s.y + s.z * s.z);
	s = {s.x / n, s.y / n, s.z / n};
	const Vec3 t = Cross(s, d);
	const float r = width * 0.5f;                                               // DESIGN: half
	const Vec3 h{at.x - d.x * length * 0.5f, at.y - d.y * length * 0.5f, at.z - d.z * length * 0.5f};   // DESIGN: the tail
	const auto point = [&](float along, float a, float rad) {
		const float c = std::cos(a) * rad, v = std::sin(a) * rad;
		return Vec3{h.x + d.x * along + s.x * c + t.x * v, h.y + d.y * along + s.y * c + t.y * v, h.z + d.z * along + s.z * c + t.z * v};
	};
	const Vec3 nose{h.x + d.x * length, h.y + d.y * length, h.z + d.z * length};
	Blend(false);
	glDepthMask(GL_TRUE);
	glBegin(GL_TRIANGLES);
	for (int i = 0; i < SIDES; ++i) {
		const float a0 = static_cast<float>(i) / SIDES * TAU, a1 = static_cast<float>(i + 1) / SIDES * TAU;
		const float shade = 0.28f + 0.14f * std::max(0.0f, std::sin((a0 + a1) * 0.5f));   // DESIGN: lit from above
		const float band = i % 4 == 0 ? 0.8f : 1.0f;                               // DESIGN: panel bands
		glColor4f(shade * band, shade * band, shade * band * 1.05f, 1.0f);         // DESIGN
		const Vec3 a = point(0.0f, a0, r), b = point(0.0f, a1, r), c = point(length * NOSE_AT, a1, r), e = point(length * NOSE_AT, a0, r);
		for (const Vec3& v: {a, b, c, a, c, e}) Vertex(v);
		glColor4f(shade * 1.1f, shade * 1.1f, shade * 1.15f, 1.0f);                // DESIGN: the nose
		for (const Vec3& v: {e, c, nose}) Vertex(v);
	}
	glColor4f(0.22f, 0.22f, 0.24f, 1.0f);                                         // DESIGN: the fins
	for (int i = 0; i < FINS; ++i) {
		const float a = (static_cast<float>(i) + 0.5f) / FINS * TAU;              // DESIGN
		for (const Vec3& v: {point(0.0f, a, r), point(length * 0.22f, a, r), point(0.0f, a, r * 2.6f)}) Vertex(v);   // DESIGN
	}
	glEnd();
	glDepthMask(GL_FALSE);
	Blend(true);
	if (exhaust <= 0.0f) return;
	glLineWidth(2.0f);                                                            // DESIGN
	glBegin(GL_LINES);
	glColor4f(1.0f, 0.95f, 0.8f, 1.0f);                                           // DESIGN
	Vertex(h);
	glColor4f(1.0f, 0.7f, 0.35f, 0.0f);                                           // DESIGN
	glVertex3f(h.x - d.x * exhaust, h.y - d.y * exhaust, h.z - d.z * exhaust);
	glEnd();
}

} // namespace KT1::FxFields
