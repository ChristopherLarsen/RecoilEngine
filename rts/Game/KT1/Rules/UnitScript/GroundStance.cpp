/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 GroundStance (GroundStance.h).

#include "Game/KT1/Rules/UnitScript/GroundStance.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/Move/GroundStance.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Placement/HeightCell.h"
#include "Game/KT1/Rules/Common/FactoryDeck.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Map/SupComHeightStamp.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/LocalModel.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "System/SupComExactVerify.h"
#include "System/Log/ILog.h"
#include "System/SupComMatch.h"
#include "System/Threading/ThreadPool.h"

namespace KT1::GroundStance {
namespace {

namespace SC = Core::Move::Stance;
using SC::V3;

constexpr float LEVEL = 0.02f;          // DESIGN: elmos between a sole and the ground no one sees: a unit on level ground keeps its pose to the bit
constexpr float TOUCH = 0.5f;           // DESIGN: elmos over a model's lowest point that still touch the ground
constexpr float TOUCH_SHARE = 0.03f;    // DESIGN: or this share of its height
constexpr float SOLE = 0.25f;           // DESIGN: half the least width a sole is taken to have
constexpr float TIP = 0.35f;            // DESIGN: a last piece longer than this share of the leg is its shin; a shorter one is a foot
constexpr float JOINT = 0.15f;          // DESIGN: a joint nearer to either end than this share of the leg is no knee
constexpr float NEAR_KNEE = 0.125f;     // DESIGN: the share of the shin that counts as its knee
constexpr float HALF = 0.5f;            // DESIGN: the middle of two
constexpr size_t FEW_LEGS = 2;          // DESIGN: a model that lies on the slope sets its feet only with more legs than this
constexpr size_t FEW_WALKERS = 16;      // DESIGN: fewer cost less than waking the threads
constexpr int BELLY = 3;                // DESIGN: points along each side of a walker's body that stay out of the ground

struct Leg {
	int hip = -1, knee = -1, foot = -1;  // pieces; no knee: the whole leg slides
	int toe = -1;
	bool tip = false;                    // the foot piece is the shin itself, down to its tip
	float3 sole;                         // the middle of the sole, in the foot piece's space
	float hx = 0.0f, hz = 0.0f;          // half its size
	float knob = 0.0f;                   // how thick the shin is at the knee
};
struct HingeMesh {
	int piece = -1;
	std::vector<float3> points;          // unposed, duplicates at texture seams removed once
};
struct Rig {
	std::vector<std::vector<HingeMesh>> hinged;   // R7 only, each shin followed by its ankle and pads
	std::vector<int> anklePads;          // R7 only: both ankles and their six directly hinged pads
	enum Kind { NONE, HULL, LEGS } kind = NONE;
	size_t pieces = 0;
	bool fitStride = false;              // upright commanders with a measured walk or blend contact error
	bool crest = false, start = false;
	std::vector<std::vector<float3>> contact;   // foot, articulated toe and shin, indexed by piece
	std::vector<Leg> legs;
	std::vector<std::vector<float3>> shins;   // only the long-shinned Arachnid giant, in knee-piece space
	std::vector<int> bones;              // every piece from the root to the feet, a parent before its children
	std::vector<V3> under;               // the underside of its body
	float reach = 0.0f;                  // elmos from the unit's centre to its farthest foot
};

struct Box {
	float3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};   // DESIGN: past any model
	void Add(const float3& p) { lo = float3::min(lo, p); hi = float3::max(hi, p); }
	bool Any() const { return lo.x <= hi.x; }
};
struct Piece { int parent = -1; Box all, low; };   // its mesh at rest in the model's space, and the part of it that touches the ground

bool Starts(std::string_view name, std::string_view with) { return name.substr(0, with.size()) == with; }
bool Unseen(std::string_view name) { return Starts(name, "shield") || name.find("wake") != std::string_view::npos; }
bool Hull(int i, std::string_view name) {
	return i == 0 || name == "base" || name == "body_visual" || Starts(name, "wheel") || Starts(name, "track") || Starts(name, "crawler") || Starts(name, "fan");
}

struct Shape {
	std::vector<Piece> p;
	std::vector<int> touch;
	float low = 1e9f, high = -1e9f;   // DESIGN: past any model
	bool Under(int top, int i) const { for (; i >= 0; i = p[i].parent) if (i == top) return true; return false; }   // i is top, or hangs from it
	int Shared(int a, int b) const { while (!Under(a, b)) a = p[a].parent; return a; }
};

Shape Read(const LocalModel& lm) {
	Shape s;
	s.p.resize(lm.pieces.size());
	const auto Each = [&](auto&& f) {
		for (size_t i = 0; i < lm.pieces.size(); ++i) {
			const S3DModelPiece* o = lm.pieces[i].original;
			if (o == nullptr || !o->HasGeometryData() || Unseen(o->name)) continue;
			for (const SVertexData& v : o->GetVerticesVec()) f(s.p[i], o->bposeTransform * v.pos);
		}
	};
	for (size_t i = 0; i < lm.pieces.size(); ++i) s.p[i].parent = lm.pieces[i].parent != nullptr ? lm.pieces[i].parent->GetLModelPieceIndex() : -1;
	Each([&](Piece& p, const float3& at) { p.all.Add(at); s.low = std::min(s.low, at.y); s.high = std::max(s.high, at.y); });
	const float limit = s.low + std::max(TOUCH, TOUCH_SHARE * (s.high - s.low));
	Each([&](Piece& p, const float3& at) { if (at.y <= limit) p.low.Add(at); });
	for (size_t i = 0; i < s.p.size(); ++i) if (s.p[i].low.Any()) s.touch.push_back(int(i));
	return s;
}

bool Overlap(const Box& a, const Box& b) { return a.lo.x <= b.hi.x && b.lo.x <= a.hi.x && a.lo.z <= b.hi.z && b.lo.z <= a.hi.z; }

// T4-LAND-MEGA-Z R7: the heel and two hinged toes are disjoint low meshes on one ankle.
// Keep the six authored pivots under their two ankle joints. Older four-legged rigs fall through.
std::vector<int> AnkleFeet(const Shape& s, const LocalModel& lm) {
	if (s.touch.size() != 8) return {};   // DESIGN: two sets of ankle, heel and two toes
	const auto find = [&](std::string_view name) {
		for (int t : s.touch) if (lm.pieces[t].original->name == name) return t;
		return -1;
	};
	std::vector<int> feet;
	for (const char side : {'1', '2'}) {
		const int ankle = find(std::string("ankle") + side);
		if (ankle < 0) return {};
		for (const char* part : {"heel", "toe_inner", "toe_outer"}) {
			const int t = find(std::string(part) + side);
			if (t < 0 || s.p[t].parent != ankle) return {};
		}
		feet.push_back(ankle);
	}
	return feet;
}

// the pieces the legs end in: of several that touch the ground at one place (an ankle in its foot), the lowest, else the last in the leg
std::vector<int> Feet(const Shape& s) {
	std::vector<int> feet;
	const auto SameLeg = [&](int a, int b) {
		if (!Overlap(s.p[a].low, s.p[b].low)) return false;
		const int joint = s.Shared(a, b);
		return std::any_of(s.touch.begin(), s.touch.end(), [&](int t) { return !s.Under(joint, t); });   // all legs hang from it: the body
	};
	for (const int t : s.touch) {
		const bool other = std::any_of(s.touch.begin(), s.touch.end(), [&](int o) {
			if (o == t || !SameLeg(t, o)) return false;
			const float d = s.p[o].low.lo.y - s.p[t].low.lo.y;
			return d != 0.0f ? d < 0.0f : (s.Under(t, o) || (!s.Under(o, t) && o < t));
		});
		if (!other) feet.push_back(t);
	}
	return feet;
}

// how far the shin's mesh reaches from the line knee to foot, near the knee
float Knob(const S3DModelPiece& shin, const float3& knee, const float3& end) {
	float wide = 0.0f;
	const float3 line = end - knee;
	const float len2 = line.dot(line);
	if (len2 <= 0.0f || !shin.HasGeometryData()) return wide;
	for (const SVertexData& v : shin.GetVerticesVec()) {
		const float3 at = shin.bposeTransform * v.pos - knee;
		const float along = at.dot(line) / len2;
		if (along <= NEAR_KNEE) wide = std::max(wide, (at - line * along).Length());
	}
	return wide;
}

Leg MakeLeg(const LocalModel& lm, const Shape& s, const std::vector<int>& feet, int foot) {
	Leg leg;
	leg.hip = leg.foot = foot;
	const auto Alone = [&](int i) { return std::none_of(feet.begin(), feet.end(), [&](int o) { return o != foot && s.Under(i, o); }); };
	std::vector<int> joints;
	for (int i = foot; i > 0 && Alone(i); i = s.p[i].parent) { leg.hip = i; joints.push_back(i); }
	Box b = s.p[foot].low;
	for (const int t : s.touch) if (t != foot && s.Under(foot, t)) { b.Add(s.p[t].low.lo); b.Add(s.p[t].low.hi); }   // its toes
	const float3 tip{(b.lo.x + b.hi.x) * HALF, b.lo.y, (b.lo.z + b.hi.z) * HALF};
	const auto At = [&](int i) { return lm.pieces[i].original->bposeTransform.t; };
	leg.sole = lm.pieces[foot].original->bposeTransform.InvertAffine() * tip;
	leg.hx = std::max(SOLE, (b.hi.x - b.lo.x) * HALF);
	leg.hz = std::max(SOLE, (b.hi.z - b.lo.z) * HALF);
	const float3 hip = At(leg.hip);
	leg.tip = leg.hip != foot && At(foot).distance(tip) > TIP * hip.distance(tip);
	const float3 end = leg.tip ? tip : At(foot);
	float best = JOINT * hip.distance(end);
	for (const int i : joints) {
		const float off = std::min(hip.distance(At(i)), end.distance(At(i)));
		if (off > best) { best = off; leg.knee = i; }
	}
	if (leg.knee >= 0) leg.knob = Knob(*lm.pieces[leg.knee].original, At(leg.knee), end);
	return leg;
}

// the lowest part of the body over each cell of a small grid; what is high up needs no room
void BellyPoints(Rig& r, const Shape& s) {
	Box body;
	std::vector<const Box*> parts;
	for (size_t i = 0; i < s.p.size(); ++i) {
		const bool leg = std::any_of(r.legs.begin(), r.legs.end(), [&](const Leg& l) { return s.Under(l.hip, int(i)); });
		if (leg || !s.p[i].all.Any() || s.p[i].all.lo.y > (s.low + s.high) * HALF) continue;
		parts.push_back(&s.p[i].all);
		body.Add(s.p[i].all.lo); body.Add(s.p[i].all.hi);
	}
	for (int i = 0; i < BELLY && !parts.empty(); ++i) for (int k = 0; k < BELLY; ++k) {
		V3 at{body.lo.x + (body.hi.x - body.lo.x) * i / (BELLY - 1), body.hi.y, body.lo.z + (body.hi.z - body.lo.z) * k / (BELLY - 1)};
		bool any = false;
		for (const Box* b : parts) if (b->lo.x <= at.x && at.x <= b->hi.x && b->lo.z <= at.z && at.z <= b->hi.z) { at.y = std::min(at.y, b->lo.y); any = true; }
		if (any) r.under.push_back(at);
	}
}

// The three rigid tread runs bridge multiple heightmap cells. The corners alone miss the middle
// crawler on a crest. Sample the contact patches, never the empty space between tread runs.
void CrawlerPoints(Rig& r, const Shape& s, const LocalModel& lm) {
	constexpr float SPACING = SQUARE_SIZE * 0.5f;   // DESIGN: half a terrain cell
	for (const int t : s.touch) {
		if (!Starts(lm.pieces[t].original->name, "crawler_")) continue;
		const Box& b = s.p[t].low;
		const int nx = std::max(1, int(std::ceil((b.hi.x - b.lo.x) / SPACING)));
		const int nz = std::max(1, int(std::ceil((b.hi.z - b.lo.z) / SPACING)));
		for (int i = 0; i <= nx; ++i) for (int j = 0; j <= nz; ++j) {
			r.under.push_back({b.lo.x + (b.hi.x - b.lo.x) * i / nx, b.lo.y, b.lo.z + (b.hi.z - b.lo.z) * j / nz});
		}
	}
	if (r.under.empty()) return;
	const S3DModelPiece* base = lm.pieces[0].original;
	if (base == nullptr || base->name != "base" || !base->HasGeometryData()) return;
	SC::CrawlerRim rim;
	for (const SVertexData& v : base->GetVerticesVec()) {
		const float3 p = base->bposeTransform * v.pos;
		rim.Add({p.x, p.y, p.z});
	}
	if (!rim.any) return;
	for (const V3& p : rim.point) {
		r.under.push_back(p);
		r.reach = std::max(r.reach, std::sqrt(p.x * p.x + p.z * p.z));
	}
}

// L24333: the crest cut through the middle of the shin, away from the knee and sole.
// Keep actual mesh points, once per rig. The same position occurs at several texture seams.
void ShinPoints(Rig& r, const LocalModel& lm) {
	r.shins.resize(r.legs.size());
	for (size_t i = 0; i < r.legs.size(); ++i) {
		const Leg& leg = r.legs[i];
		if (leg.knee < 0 || leg.tip) continue;
		auto& points = r.shins[i];
		for (const SVertexData& v : lm.pieces[leg.knee].original->GetVerticesVec()) {
			if (std::none_of(points.begin(), points.end(), [&](const float3& p) { return p.same(v.pos); }))
				points.push_back(v.pos);
		}
	}
}

// Only the measured Arachnid and Hadean commander rigs. Cache identical seam positions once.
void ContactPoints(Rig& r, const Shape& s, const LocalModel& lm, std::string_view model) {
	const bool crest = model == "t0_land_cmd_x" && r.legs.size() == 4;   // DESIGN: four ankles
	const bool start = model == "t0_land_cmd_z" && r.legs.size() == 2;   // DESIGN: two articulated toes
	if (!crest && !start) return;
	for (Leg& leg : r.legs) {
		if (leg.tip || leg.knee < 0) return;
		for (int i : s.touch) if (i != leg.foot && s.Under(leg.foot, i)) {
			if (!start || leg.toe >= 0 || !Starts(lm.pieces[i].original->name, "toe")) return;
			leg.toe = i;
		}
		if (start && leg.toe < 0) return;
	}
	r.start = start;
	r.crest = crest;
	r.contact.resize(r.pieces);
	for (const Leg& leg : r.legs) {
		if (leg.toe >= 0) {
			for (size_t i = 0; i < r.pieces; ++i)
				if (int(i) != leg.foot && s.Under(leg.foot, int(i)) && s.Under(int(i), leg.toe)) r.bones.push_back(int(i));
		}
		for (int index : {leg.foot, leg.toe, leg.knee}) {
			if (index < 0) continue;
			auto& points = r.contact[index];
			for (const SVertexData& v : lm.pieces[index].original->GetVerticesVec())
				if (std::none_of(points.begin(), points.end(), [&](const float3& p) { return p.same(v.pos); })) points.push_back(v.pos);
		}
	}
}

// R7 has a joint between the solver knee (foot1/2) and the ankle. Keep its own pose,
// including its animation. The knee mesh alone misses the terrain crossing at this joint.
void HingePoints(Rig& r, const LocalModel& lm, const Shape& s) {
	if (r.anklePads.empty()) return;
	for (const Leg& leg : r.legs) {
		const int shin = s.p[leg.foot].parent;
		if (leg.tip || leg.knee < 0 || shin < 0 || s.p[shin].parent != leg.knee) return;
		const auto* mesh = lm.pieces[shin].original;
		if (mesh == nullptr || !mesh->HasGeometryData()) return;
		const auto& ankle = lm.pieces[leg.foot].original->name;
		if ((ankle == "ankle1" && mesh->name != "shin1") || (ankle == "ankle2" && mesh->name != "shin2")) return;
	}
	for (const Leg& leg : r.legs) {
		auto& parts = r.hinged.emplace_back();
		const auto add = [&](int piece) {
			auto& mesh = parts.emplace_back();
			mesh.piece = piece;
			for (const SVertexData& v : lm.pieces[piece].original->GetVerticesVec()) {
				if (std::none_of(mesh.points.begin(), mesh.points.end(), [&](const float3& p) { return p.same(v.pos); }))
					mesh.points.push_back(v.pos);
			}
		};
		add(s.p[leg.foot].parent);
		for (const int piece : r.anklePads)
			if (piece == leg.foot || s.p[piece].parent == leg.foot) add(piece);
	}
}

Rig Make(const CUnit& u) {
	Rig r;
	const LocalModel& lm = u.localModel;
	r.pieces = lm.pieces.size();
	const UnitDef& d = *u.unitDef;
	if (d.IsImmobileUnit() || d.pathType == -1u || moveDefHandler.GetMoveDefByPathType(d.pathType)->speedModClass == MoveDef::Ship) return r;
	const Shape s = Read(lm);
	if (s.touch.empty()) return r;
	r.kind = Rig::HULL;
	std::vector<int> feet;
	if (const auto model = d.customParams.find("art_model"); d.upright && model != d.customParams.end() && model->second == "t4_land_mega_z")
		feet = AnkleFeet(s, lm);
	if (feet.empty()) feet = Feet(s);
	else r.anklePads = s.touch;
	if (std::none_of(s.touch.begin(), s.touch.end(), [&](int t) { return Hull(t, lm.pieces[t].original->name); }) && feet.size() >= FEW_LEGS && (d.upright || feet.size() > FEW_LEGS)) {
		r.kind = Rig::LEGS;
		for (const int f : feet) r.legs.push_back(MakeLeg(lm, s, feet, f));
		for (size_t i = 0; i < s.p.size(); ++i)
			if (std::any_of(feet.begin(), feet.end(), [&](int f) { return s.Under(int(i), f); })) r.bones.push_back(int(i));   // the model lists a parent before its children
		// AnkleFeet guarantees direct children. All parent poses are already ordered above.
		for (const int p : r.anklePads)
			if (std::find(feet.begin(), feet.end(), p) == feet.end()) r.bones.push_back(p);
		HingePoints(r, lm, s);
		BellyPoints(r, s);
		if (const auto it = d.customParams.find("art_model"); it != d.customParams.end()) {
			if (it->second == "t4_land_mega_b_x") ShinPoints(r, lm);
			if (d.upright) ContactPoints(r, s, lm, it->second);
			r.fitStride = (it->second == "t0_land_cmd_a" || it->second == "t0_land_cmd_y") && d.upright && r.legs.size() == 2   // DESIGN: a biped
				&& !r.legs[0].tip && !r.legs[1].tip;
		}
	} else if (const auto it = d.customParams.find("art_model"); it != d.customParams.end() && it->second == "t4_land_mega_a") {
		CrawlerPoints(r, s, lm);
	}
	for (const int t : s.touch) for (const float x : {s.p[t].low.lo.x, s.p[t].low.hi.x}) for (const float z : {s.p[t].low.lo.z, s.p[t].low.hi.z})
		r.reach = std::max(r.reach, std::sqrt(x * x + z * z));
	return r;
}

// one per unit def, read from its model; not saved
const Rig& RigOf(const CUnit& u) {
	static std::vector<Rig> rigs;
	static std::vector<char> made;
	static unsigned match = SupComMatch::NO_MATCH;
	if (match != SupComMatch::Number()) { rigs.clear(); made.clear(); match = SupComMatch::Number(); }
	const size_t id = u.unitDef->id;
	if (id >= rigs.size()) { rigs.resize(id + 1); made.resize(id + 1, 0); }
	if (made[id] == 0) { rigs[id] = Make(u); made[id] = 1; }
	return rigs[id];
}

V3 To(const float3& v) { return {v.x, v.y, v.z}; }
float3 From(V3 v) { return {v.x, v.y, v.z}; }
CQuaternion From(SC::Turn t) { return CQuaternion(t.x, t.y, t.z, t.r); }

// how far the ground at a point of the unit's own level lies over that level, along the unit's up. A model's +x is the unit's left (CollisionVolume.h)
struct Level {
	const CUnit& u;
	KT1::FactoryDeck deck;                // the raised platform it stands on, else none
	float operator()(float x, float z) const {
		// UnitDef caches the same whole-model scale the renderer applies to the commander.
		return SC::ModelGround(x, z, u.unitDef->kt1MuzzleScale, u.upright, LEVEL * HALF, [&](float sx, float sz, float t) {
			const float3 at = u.pos - u.rightdir * sx + u.frontdir * sz + u.updir * t;
			return (CGround::GetHeightReal(at.x, at.z) + deck.Lift(at.x, at.z) - at.y) * u.updir.y;
		});
	}
};

struct Step {                             // one leg, from the pose to the ground
	V3 hip, knee, end, target, normal;
	SC::Turn tilt;
	bool crest = false;
	float low = 0.0f;                     // the target's height with the middle of the sole on the ground
};

SC::Leg Reach(const Step& s, V3 down) { return SC::Bend(s.hip + down, s.knee + down, s.end + down, s.target); }
CQuaternion ShinTurn(const Step& s, const SC::Leg& to) { return From(SC::Between(s.end - s.knee, to.foot - to.knee)); }

// a shin that ends in its own sole cannot lay it along the slope: it stands on the sole's highest edge
void OnEdge(const Leg& leg, Step& s, V3 down) {
	if (!leg.tip || leg.knee < 0) return;
	for (int i = 0; i < 2; ++i) {   // DESIGN: the turn changes with the height; twice settles it
		const CQuaternion turn = ShinTurn(s, Reach(s, down));
		s.target.y = s.low + SC::SoleIn(To(turn.Rotate(float3{leg.hx, 0.0f, 0.0f})), To(turn.Rotate(float3{0.0f, 0.0f, leg.hz})), s.normal);
	}
}

struct Pose {
	struct Set { float3 lift; CQuaternion turn = CQuaternion(); };
	std::vector<Transform> at;            // the script's pose in the model's space, by piece
	std::vector<Set> set;                 // what the ground adds, by piece
};

float HighestUnder(const Rig& r, const Level& ground) {
	float high = -1e9f;   // DESIGN: under any ground
	for (const V3& p : r.under) high = std::max(high, ground(p.x, p.z) - p.y);
	return high;
}

// the foot on the ground: its sole lies along the slope under it, and no corner is under the ground. False: the ground is level with it
bool Plant(const Leg& leg, const Pose& pose, const Level& ground, Step& s) {
	const Transform& foot = pose.at[leg.foot];
	const V3 sole = To(foot * leg.sole);
	const float h[4] = {ground(sole.x + leg.hx, sole.z + leg.hz), ground(sole.x - leg.hx, sole.z + leg.hz),
		ground(sole.x + leg.hx, sole.z - leg.hz), ground(sole.x - leg.hx, sole.z - leg.hz)};
	const float mid = ground(sole.x, sole.z);
	s.crest = mid > (h[0] + h[1] + h[2] + h[3]) * 0.25f + LEVEL;   // DESIGN: interior above the mean corner plane
	const V3 n = SC::SlopeNormal(leg.hx, leg.hz, h);
	const float gx = -n.x / n.y * leg.hx, gz = -n.z / n.y * leg.hz;
	const float lift = std::max({mid, h[0] - gx - gz, h[1] + gx - gz, h[2] - gx + gz, h[3] + gx + gz});
	s.hip = To(pose.at[leg.hip].t);
	s.knee = leg.knee >= 0 ? To(pose.at[leg.knee].t) : s.hip;
	s.end = leg.tip ? sole : To(foot.t);
	s.target = s.end;
	s.tilt = SC::Between({0.0f, 1.0f, 0.0f}, n);
	const V3 on{sole.x, sole.y + lift, sole.z};
	s.target = leg.tip ? on : on + To(From(s.tilt).Rotate(From(s.end - sole)));
	s.normal = n;
	s.low = s.target.y;
	OnEdge(leg, s, {});
	return std::max({std::fabs(lift), std::fabs(gx), std::fabs(gz)}) >= LEVEL;
}

// a turn in the model's space, of a piece whose parent has itself been turned by `before`, as the piece takes it: in its parent's space
CQuaternion InParent(const CQuaternion& parent, const CQuaternion& before, const CQuaternion& turn) {
	return parent.InverseNormalized() * before.InverseNormalized() * turn * parent;
}

void SetLeg(const Leg& leg, const LocalModel& lm, Step& s, float shift, Pose& pose) {
	const auto ParentOf = [&](int i) { return pose.at[lm.pieces[i].parent->GetLModelPieceIndex()]; };   // no leg piece is the root
	const V3 down{0.0f, shift, 0.0f};
	CQuaternion last;                     // the turn of the leg over the foot
	if (leg.knee < 0) {
		const Transform p = ParentOf(leg.hip);
		pose.set[leg.hip].lift = p.r.InverseNormalized().Rotate(From(s.target - s.end - down)) / p.s;
	} else {
		OnEdge(leg, s, down);
		const SC::Leg to = Reach(s, down);
		const CQuaternion thigh = From(SC::Between(s.knee - s.hip, to.knee - s.hip - down));
		last = ShinTurn(s, to);
		pose.set[leg.hip].turn = InParent(ParentOf(leg.hip).r, CQuaternion{}, thigh);
		pose.set[leg.knee].turn = InParent(ParentOf(leg.knee).r, thigh, last);
	}
	if (!leg.tip) pose.set[leg.foot].turn = InParent(ParentOf(leg.foot).r, last, From(s.tilt));
}

void ReadPose(const Rig& r, const LocalModel& lm, Pose& pose) {
	pose.at.resize(r.pieces);
	const bool plain = std::none_of(r.bones.begin(), r.bones.end(), [&](int i) { return lm.pieces[i].Stanced(); });
	for (const int i : r.bones) {
		const LocalModelPiece& p = lm.pieces[i];
		if (plain) { pose.at[i] = p.GetModelSpaceTransform(); continue; }
		const Transform own = p.CalcPieceSpaceTransformPosed(p.GetPosition(), p.GetRotation(), p.GetScaling());
		pose.at[i] = p.parent != nullptr ? pose.at[p.parent->GetLModelPieceIndex()] * own : own;
	}
}

// Apply the same knee turn as SetLeg. Check the world height at the posed point directly:
// only a trial target needs adjustment, not the model's origin or its other planted feet.
void ClearShin(const Leg& leg, const std::vector<float3>& points, const CUnit& u, const Pose& pose, float shift, Step& s) {
	if (points.empty()) return;
	const Transform& bone = pose.at[leg.knee];
	const auto depth = [&](float lift) {
		Step trial = s;
		trial.target.y += lift;
		const SC::Leg to = Reach(trial, {0.0f, shift, 0.0f});
		const Transform shin{ShinTurn(trial, to) * bone.r, From(to.knee), bone.s};
		float in = 0.0f;
		for (const float3& point : points) {
			const float3 p = shin * point;
			const float3 at = u.pos - u.rightdir * p.x + u.updir * p.y + u.frontdir * p.z;
			in = std::max(in, CGround::GetHeightReal(at.x, at.z) - at.y);
		}
		return in;
	};
	s.target.y += SC::ShinLift(SC::Length(s.end - s.knee), depth, LEVEL);
}

// Only lives for the two legs of this Solve. Match Ground.cpp CornerCell exactly,
// including the synced map and edge clamp. Cache the cell, never a sampled height.
struct HingeGround {
	using Heights = Core::Placement::HeightCell;
	struct Cell { int tag = -1; Heights heights; float top = 0.0f; };
	static constexpr int WIDTH = 8;   // DESIGN: eight squares per axis cover the ordinary stride. A collision just refills.
	std::array<Cell, WIDTH * WIDTH> cells;
	const float* corners = readMap->GetSharedCornerHeightMap(true);

	float Depth(const float3& at) {
		const float x = std::clamp(at.x, 0.0f, float3::maxxpos) / SQUARE_SIZE;
		const float z = std::clamp(at.z, 0.0f, float3::maxzpos) / SQUARE_SIZE;
		if (!(x >= 0.0f && z >= 0.0f && x < mapDims.mapx && z < mapDims.mapy))
			return CGround::GetHeightReal(at.x, at.z) - at.y;
		const int ix = int(x), iz = int(z);
		const int tag = ix + iz * mapDims.mapxp1;
		Cell& cell = cells[ix % WIDTH + (iz % WIDTH) * WIDTH];
		if (cell.tag != tag) {
			cell.tag = tag;
			cell.heights = Heights::At(corners, tag, mapDims.mapxp1);
			const Heights& h = cell.heights;
			const float hi = std::max({h.h00, h.h10, h.h01, h.h11});
			const float lo = std::min({h.h00, h.h10, h.h01, h.h11});
			// Bilinear in [0,1]^2 cannot exceed hi in real arithmetic. DESIGN: allow
			// 16 epsilons at the corner scale for both float interpolation stages.
			cell.top = hi + 16.0f * std::numeric_limits<float>::epsilon() * (1.0f + std::fabs(lo) + std::fabs(hi));
		}
		// The caller only needs positive depth. Never reject a possible contact.
		if (at.y >= cell.top) return 0.0f;
		return cell.heights.Height(x - ix, z - iz) - at.y;
	}
};

// Check both sides of the articulated ankle against the actual terrain after bending.
// The knee carries the shin. The ankle cancels that turn and carries the tilt and pads.
// No change to the other foot, body shift, authored joint offsets or deck solve.
void ClearHinge(const std::vector<HingeMesh>& parts, HingeGround& terrain, const CUnit& u, const Pose& pose, float shift, Step& s) {
	const CQuaternion tilt = From(s.tilt);
	const auto depth = [&](float lift) {
		Step trial = s;
		trial.target.y += lift;
		const SC::Leg to = Reach(trial, {0.0f, shift, 0.0f});
		const CQuaternion turn = ShinTurn(trial, to);
		float in = 0.0f;
		for (const auto& mesh : parts) {
			const bool shin = &mesh == &parts.front();
			const CQuaternion& rotation = shin ? turn : tilt;
			const Transform& bone = pose.at[mesh.piece];
			const float3 origin = From(shin ? to.knee : to.foot) + rotation.Rotate(bone.t - From(shin ? s.knee : s.end));
			const Transform posed{rotation * bone.r, origin, bone.s};
			for (const float3& q : mesh.points) {
				const float3 p = posed * q;
				const float3 at = u.pos - u.rightdir * p.x + u.updir * p.y + u.frontdir * p.z;
				in = std::max(in, terrain.Depth(at));
				if (lift > 0.0f && in > LEVEL) return in;
			}
		}
		return in;
	};
	const float need = depth(0.0f);
	if (need <= LEVEL) return;
	const float limit = SC::Length(s.end - s.knee) * 0.25f;   // DESIGN: same cap as ShinLift
	float lo = 0.0f, hi = std::min(limit, need);
	if (depth(hi) > LEVEL) {
		// At full extension a small target lift may barely move the shin. Require a reachable clear result.
		if (hi >= limit || depth(limit) > LEVEL) return;
		lo = hi;
		hi = limit;
	}
	for (int i = 0; i < 4; ++i) {   // DESIGN: four refinements, always retain a measured clear upper bound
		const float mid = (lo + hi) * HALF;
		if (depth(mid) <= LEVEL) hi = mid;
		else lo = mid;
	}
	s.target.y += hi;
}

// Weighting a hinged walk against the bind pose can lower the whole foot even on flat ground.
// Measure the rigidly grouped heel, toes and ankle on Plant's plane. Leave the swing and authored hinges intact.
float AnkleLift(const Rig& r, size_t index, const LocalModel& lm, const Pose& pose, const Step& s) {
	const Leg& leg = r.legs[index];
	if (leg.tip || leg.knee < 0 || leg.sole.y >= 0.0f) return 0.0f;
	const Transform& ankle = pose.at[leg.foot];
	const float middle = (ankle * leg.sole).y;
	float low = ankle.t.y;
	if (!r.hinged.empty()) {
		// The first mesh is the shin. The rest are exactly the ankle and three direct pads.
		const auto& meshes = r.hinged[index];
		for (size_t j = 1; j < meshes.size(); ++j) {
			const Transform& part = pose.at[meshes[j].piece];
			const float3 up = part.r.InverseNormalized().Rotate(float3{0.0f, part.s, 0.0f});
			for (const float3& v : meshes[j].points)
				low = std::min(low, part.t.y + up.dot(v));
		}
	} else {
		for (const int piece : r.anklePads) {
			const LocalModelPiece& p = lm.pieces[piece];
			if (piece != leg.foot && p.parent != &lm.pieces[leg.foot]) continue;
			const Transform& part = pose.at[piece];
			const float3 up = part.r.InverseNormalized().Rotate(float3{0.0f, part.s, 0.0f});
			for (const SVertexData& v : p.original->GetVerticesVec())
				low = std::min(low, part.t.y + up.dot(v.pos));
		}
	}
	// DESIGN: at most the ankle's bind height. No extra ground queries or per-unit history.
	return std::clamp(-SC::PlantedGap(middle, low, s.normal.y) - LEVEL, 0.0f, -leg.sole.y);
}

// L24375: the Human stride lifts both feet and the Grey walk blend dips below the floor.
// Measure the posed mesh before stance, including heel/toe roll. Project onto the same plane
// as Plant, with no extra terrain queries. The existing solver still limits reach and folding.
float FootGap(const Leg& leg, const LocalModel& lm, const Pose& pose, const Step& s) {
	const Transform& foot = pose.at[leg.foot];
	const float3 up = foot.r.InverseNormalized().Rotate(float3{0.0f, foot.s, 0.0f});
	float low = 1e9f;   // DESIGN: above any foot
	for (const SVertexData& v : lm.pieces[leg.foot].original->GetVerticesVec())
		low = std::min(low, up.dot(v.pos));
	return SC::PlantedGap(foot.t.y + up.dot(leg.sole), foot.t.y + low, s.normal.y);
}

// Test the same two rotations as SetLeg against actual terrain, including all toe ancestors.
// Keep the body and every other leg fixed. On level ground the original pose bypassed Bend.
bool Refine(const Rig& r, const Leg& leg, const Pose& pose, const Level& ground,
		float shift, float fade, bool flat, Step& s) {
	const V3 down{0.0f, shift, 0.0f};
	Step trial = s;
	if (flat) { trial.target = s.end; trial.tilt = {}; }
	const SC::Leg old = flat ? SC::Leg{s.knee, s.end} : Reach(s, down);
	const auto depth = [&](int i, const SC::Leg& to) {
		const bool shin = i == leg.knee;
		const CQuaternion turn = shin ? ShinTurn(trial, to) : From(trial.tilt);
		const float3 pivot = From(shin ? s.knee : s.end);
		const float3 at = From(shin ? to.knee : to.foot);
		float worst = -1e9f;   // DESIGN: below any depth
		for (const float3& v : r.contact[i]) {
			const float3 p = at + turn.Rotate(pose.at[i] * v - pivot);
			worst = std::max(worst, ground(p.x, p.z) - p.y);
		}
		return worst;
	};
	const float foot = depth(leg.foot, old);
	const float toe = leg.toe < 0 ? foot : depth(leg.toe, old);
	const float before = std::max(foot, toe);
	const float lift = SC::ContactLift(before, LEVEL, fade);
	if (lift <= 0.0f) return false;
	trial.target.y += lift;
	const SC::Leg now = Reach(trial, down);
	const float nextFoot = depth(leg.foot, now);
	const float nextToe = leg.toe < 0 ? nextFoot : depth(leg.toe, now);
	if (nextFoot > foot || nextToe > toe || !SC::ContactSafe(before, std::max(nextFoot, nextToe),
			depth(leg.knee, old), depth(leg.knee, now), SC::Length(now.knee - old.knee), LEVEL)) return false;
	s = trial;
	return true;
}

struct Scratch { Pose pose; std::vector<Step> steps; std::vector<SC::Range> ranges; };   // one a thread

void Solve(const Rig& r, const CUnit& u, int deck, Scratch& scratch, float fade) {
	auto& [pose, steps, ranges] = scratch;
	const Level ground{u, KT1::FactoryDeck(deck >= 0 ? unitHandler.GetUnit(deck) : nullptr, &u)};
	ReadPose(r, u.localModel, pose);
	steps.resize(r.legs.size());
	ranges.clear();
	bool uneven = false;
	for (size_t i = 0; i < r.legs.size(); ++i)
		uneven |= Plant(r.legs[i], pose, ground, steps[i]);
	const bool checkHinges = uneven && !r.hinged.empty();
	if (!r.anklePads.empty() && deck < 0) {
		for (size_t i = 0; i < r.legs.size(); ++i) {
			const float lift = AnkleLift(r, i, u.localModel, pose, steps[i]);
			steps[i].target.y += lift;
			uneven |= lift > 0.0f;
		}
	}
	if (r.fitStride && deck < 0) {
		const float lift = SC::StrideLift(FootGap(r.legs[0], u.localModel, pose, steps[0]),
			FootGap(r.legs[1], u.localModel, pose, steps[1]), LEVEL);
		for (Step& s : steps) s.target.y += lift;
		uneven |= lift != 0.0f;
	}
	if (!uneven) {
		if (fade > 0.0f) for (size_t i = 0; i < r.legs.size(); ++i)
			if (Refine(r, r.legs[i], pose, ground, 0.0f, fade, true, steps[i]))
				SetLeg(r.legs[i], u.localModel, steps[i], 0.0f, pose);
		return;
	}
	for (size_t i = 0; i < r.legs.size(); ++i) {
		const Step& s = steps[i];
		const float dx = s.target.x - s.hip.x, dz = s.target.z - s.hip.z, rise = s.hip.y - s.end.y, lift = s.target.y - s.end.y;
		ranges.push_back(r.legs[i].knee < 0 ? SC::SlidingLeg(rise, lift)
			: SC::BentLeg(SC::Length(s.knee - s.hip), SC::Length(s.end - s.knee), rise, std::sqrt(dx * dx + dz * dz), lift));
	}
	const float shift = SC::KeepKnees(SC::BodyShift(ranges.data(), int(ranges.size()), HighestUnder(r, ground)), [&](float down) {
		float in = 0.0f;
		for (size_t i = 0; i < r.legs.size(); ++i) {
			if (r.legs[i].knee < 0) continue;
			const V3 knee = Reach(steps[i], {0.0f, down, 0.0f}).knee;
			in = std::max(in, ground(knee.x, knee.z) + r.legs[i].knob - knee.y);
		}
		return in;
	}, LEVEL);
	pose.set[0].lift.y = shift;
	if (deck < 0) {
		if (r.crest || fade > 0.0f) for (size_t i = 0; i < r.legs.size(); ++i) {
			if (r.crest && !steps[i].crest) continue;
			Refine(r, r.legs[i], pose, ground, shift, r.crest ? 1.0f : fade, false, steps[i]);
		}
		if (checkHinges) {
			HingeGround terrain;
			for (size_t i = 0; i < r.hinged.size(); ++i)
				ClearHinge(r.hinged[i], terrain, u, pose, shift, steps[i]);
		}
		for (size_t i = 0; i < r.shins.size(); ++i)
			ClearShin(r.legs[i], r.shins[i], u, pose, shift, steps[i]);
	}
	for (size_t i = 0; i < r.legs.size(); ++i) SetLeg(r.legs[i], u.localModel, steps[i], shift, pose);
}

struct Under { bool on = false; int deck = -1; };   // on the land, or on the raised platform of unit `deck`

Under Beneath(const CUnit& u) {
	if (u.UsingScriptMoveType() || u.GetTransporter() != nullptr || u.IsFlying() || u.IsFalling()) return {};
	const auto* mover = dynamic_cast<const CSupComGroundMoveType*>(u.moveType);
	if (mover == nullptr || !mover->OnTerrain()) return {};
	return {true, mover->OnDeck()};
}

// Exact reuse (SupComExactVerify.h): the stance is a function of the unit's place and axes, its pose and the heights under it
struct Memo { float3 pos, front, right, up; std::uint64_t stamp = 0; unsigned match = 0; int deck = -1; bool valid = false, on = false; float fade = 0.0f; };
std::vector<Memo> memos;   // by unit id; not saved, free to differ between clients. An entry of an earlier unit is harmless: a new unit's pieces are stirred

} // namespace

bool SetsFeet(const CUnit& unit) { return RigOf(unit).kind == Rig::LEGS; }
bool LiesOnSlope(const CUnit& unit) {
	const auto& params = unit.unitDef->customParams;   // a model of the game's own, with its description: a test's fixture keeps the axes its data gives it
	return params.find("pm_desc") != params.end() && RigOf(unit).kind == Rig::HULL;
}

namespace {

bool HasStance(const CUnit& u) {
	if (u.isDead || u.moveDef == nullptr) return false;
	const Rig& r = RigOf(u);
	return (r.kind == Rig::LEGS || !r.under.empty()) && r.pieces == u.localModel.pieces.size();
}

// u has a stance and its memo a place. again: computed whatever the memo says. True: a piece's stance changed
bool Set(CUnit& u, Scratch& scratch, bool again) {
	const Rig& r = RigOf(u);
	LocalModel& lm = u.localModel;
	Memo& m = memos[u.id];
	const auto [on, deck] = Beneath(u);
	float fade = 0.0f;
	if (on && deck < 0 && r.start) {
		if (const auto* script = dynamic_cast<const CKT1UnitScript*>(u.script)) {
			const auto [walk, turn] = script->ContactWeights();
			fade = SC::StartFade(walk, turn, u.speed.w * GAME_SPEED);
		}
	}
	const float reach = r.reach * std::max(1.0f, u.unitDef->kt1MuzzleScale) * 2.0f + SQUARE_SIZE;   // DESIGN: a leg at full stride
	const bool hit = m.valid && m.match == SupComMatch::Number() && m.on == on && m.deck == deck && m.fade == fade && !lm.SupComPiecesStirred() && m.pos.same(u.pos) && m.front.same(u.frontdir)
		&& m.right.same(u.rightdir) && m.up.same(u.updir) && SupComHeightStamp::Latest(u.pos.x - reach, u.pos.z - reach, u.pos.x + reach, u.pos.z + reach) <= m.stamp;
	if (hit && !again && !SupComExactVerify::On()) return false;
	const std::uint64_t stamp = SupComHeightStamp::Now();

	Pose& pose = scratch.pose;
	pose.set.assign(r.pieces, {});
	if (on && r.kind == Rig::LEGS) Solve(r, u, deck, scratch, fade);
	if (on && r.kind == Rig::HULL && deck < 0) {
		const Level ground{u, KT1::FactoryDeck(nullptr, &u)};
		pose.set[0].lift.y = SC::CrawlerRise(r.under, ground, LEVEL);
	}
	bool changed = false;
	for (size_t i = 0; i < r.pieces; ++i) changed |= lm.pieces[i].SetStance(pose.set[i].lift, pose.set[i].turn);
	if (hit) SupComExactVerify::Check(SupComExactVerify::STANCE, !changed, u.id);
	if (changed) lm.pieces[0].UpdateChildTransformRec(false);
	m = {u.pos, u.frontdir, u.rightdir, u.updir, stamp, SupComMatch::Number(), deck, true, on, fade};
	return changed;
}

Scratch scratches[ThreadPool::MAX_THREADS];

} // namespace

void Update(CUnit& u) {
	if (!HasStance(u)) return;
	if (size_t(u.id) >= memos.size()) memos.resize(u.id + 1);
	Set(u, scratches[0], false);
}

const std::vector<char>* UpdateAhead(const std::vector<CUnit*>& units) {
	namespace Move = Core::Move;
	if (!Move::Light(Move::LIGHT_FEET) || SupComExactVerify::On()) return nullptr;
	static std::vector<char> done;   // by place in the list
	static std::vector<int> work;
	work.clear();
	size_t ids = memos.size();
	for (size_t i = 0; i < units.size(); ++i) {   // here, so that every def's rig is made and every memo has its place before the threads start
		const CUnit& u = *units[i];
		if (!HasStance(u) || u.GetTransporter() != nullptr) continue;   // cargo waits for its turn: its carrier reads its pieces
		work.push_back(int(i));
		ids = std::max(ids, size_t(u.id) + 1);
	}
	if (work.size() < FEW_WALKERS) return nullptr;
	memos.resize(ids);
	done.assign(units.size(), 0);
	for_mt_chunk(0, int(work.size()), [&units](const int k) {
		CUnit& u = *units[work[k]];
		if (Beneath(u).deck >= 0) return;   // a platform is another unit's: in turn
		Set(u, scratches[ThreadPool::GetThreadNum()], false);
		done[work[k]] = 1;
	}, 1, 16);
	if (Move::Light(Move::LIGHT_CHECK))
		for (const int i : work)
			if (done[i] != 0 && Set(*units[i], scratches[0], true)) LOG_L(L_ERROR, "[KT1Light] MISMATCH feet of unit %d", units[i]->id);
	return &done;
}

} // namespace KT1::GroundStance
