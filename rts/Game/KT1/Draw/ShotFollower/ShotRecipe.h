/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ShotFollower: what a followed shot looks like (replaces the recipes LuaUI/fx/shots.lua and gamedata/fx_shots.lua
// build for gfx_shots.lua). One row per look, found by Core::Fx::WeaponFx::look. All of it is data: defaults are empty or
// neutral. Lengths elmos, times seconds, speeds elmos per second. A part that is not there has `on` false or an empty
// list. Cut-offs are view depths; negative: none. Engine-free.

#ifndef KT1_SHOT_RECIPE_H
#define KT1_SHOT_RECIPE_H

#include <cstdint>
#include <string>
#include <vector>

namespace KT1::ShotFollower {

struct RecipeColour {
	float rgba[4] = {1.0f, 1.0f, 1.0f, 1.0f};   // DATA
	template<class S> void Describe(S& s) { s.Field("colour", rgba); }
};

struct RibbonPart : RecipeColour {    // the main ribbon, a dash or a thread
	bool on = false;                  // DATA
	std::string look;                 // DATA: the ribbon pool
	float w0 = 0.0f;                  // DATA
	float w1 = 0.0f;                  // DATA
	float life = 0.0f;                // DATA
	float length = 0.0f;              // DATA: 0: by life
	float flight = 0.0f;              // DATA: 0: not set
	float cutoff = -1.0f;             // DATA
	bool has_cutoff = false;          // DATA
	bool full = false;                // DATA
	bool smoke = false;               // DATA
	float min_px = 0.0f;              // DATA: least width on screen, pixels of a 1080-line view; 0: the pool's
	bool essential = false;           // DATA: the body is the ribbon: drawn at Medium too
	float waver_amp = 0.0f;           // DATA
	float waver_hz = 0.0f;            // DATA
	template<class S> void Describe(S& s) {
		RecipeColour::Describe(s);
		s.Field("on", on);
		s.Field("look", look);
		s.Field("w0", w0);
		s.Field("w1", w1);
		s.Field("life", life);
		s.Field("length", length);
		s.Field("flight", flight);
		s.Field("cutoff", cutoff);
		s.Field("has_cutoff", has_cutoff);
		s.Field("full", full);
		s.Field("smoke", smoke);
		s.Field("min_px", min_px);
		s.Field("essential", essential);
		s.Field("waver_amp", waver_amp);
		s.Field("waver_hz", waver_hz);
	}
};

struct RampColour {
	float rgba[4] = {1.0f, 1.0f, 1.0f, 1.0f};   // DATA
	template<class S> void Describe(S& s) { s.Field("rgba", rgba); }
};

struct Birth {
	float at_s = 0.0f;                // DATA: after the event
	int count = 0;                    // DATA
	template<class S> void Describe(S& s) {
		s.Field("at_s", at_s);
		s.Field("count", count);
	}
};

// One layer of a pooled impact, muzzle or trail. The bake keys distinct specs separately, even if source codes match.
struct PoolLayer {
	std::string code;                 // DATA: pool identity shared by aliases of this spec
	std::string role;                 // DATA: palette role of the colour
	std::string file;                 // DATA: the texture
	float dark = 0.0f;                // DATA
	int grid_cols = 1;                // DATA
	int grid_rows = 1;                // DATA
	bool flat = false;                // DATA
	bool stretch = false;             // DATA
	bool straight = false;            // DATA
	std::vector<RampColour> ramp;     // DATA: five keys over life, or none
	float gain = 1.0f;                // DATA
	std::vector<Birth> births;        // DATA
	float life[2] = {0.0f, 0.0f};     // DATA: least, most
	float size0[2] = {0.0f, 0.0f};    // DATA
	float size1[2] = {0.0f, 0.0f};    // DATA
	float spread = 0.0f;              // DATA
	float radius = 0.0f;              // DATA
	float speed = 0.0f;               // DATA
	float along = 0.0f;               // DATA
	float gravity = 0.0f;             // DATA
	float drag = 0.0f;                // DATA
	float cutoff = -1.0f;             // DATA
	float spin = 0.0f;                // DATA
	float elong = 0.0f;               // DATA
	float grow = 0.5f;                // DATA: ParticlePoolConfig::grow
	int blend_code = -1;              // DATA: the pack row's blend code, for the effect log only; -1: none stated
	template<class S> void Describe(S& s) {
		s.Field("code", code);
		s.Field("role", role);
		s.Field("file", file);
		s.Field("dark", dark);
		s.Field("grid_cols", grid_cols);
		s.Field("grid_rows", grid_rows);
		s.Field("flat", flat);
		s.Field("stretch", stretch);
		s.Field("straight", straight);
		s.List("ramp", ramp, [](auto& o, RampColour& c) { c.Describe(o); });
		s.Field("gain", gain);
		s.List("births", births, [](auto& o, Birth& b) { b.Describe(o); });
		s.Field("life", life);
		s.Field("size0", size0);
		s.Field("size1", size1);
		s.Field("spread", spread);
		s.Field("radius", radius);
		s.Field("speed", speed);
		s.Field("along", along);
		s.Field("gravity", gravity);
		s.Field("drag", drag);
		s.Field("cutoff", cutoff);
		s.Field("spin", spin);
		s.Field("elong", elong);
		s.Field("grow", grow);
		s.Field("blend_code", blend_code);
	}
};

struct PuffStream : RecipeColour {    // puffs laid along the path
	std::string pool;                 // DATA: smoke, glow, bubble
	float every_s = 0.0f;             // DATA: between puffs; 0: by rate
	float rate = 0.0f;                // DATA: per second along the path
	float pack_speed = 0.0f;          // DATA: the speed the rate is given at
	float s0 = 0.0f;                  // DATA
	float s1 = 0.0f;                  // DATA
	float life = 0.0f;                // DATA
	float life_jitter = 0.0f;         // DATA
	float rise = 0.0f;                // DATA
	float gravity = 0.0f;             // DATA
	std::string medium;               // DATA: air, water; empty: both
	bool body = false;                // DATA: the stream is the shot's body
	float cutoff = -1.0f;             // DATA
	bool layer_cutoff = false;        // DATA: it carries its own cut-offs
	bool made_unseen = false;         // DATA: laid also where no camera or army of the viewer sees the shot (EmitIfVisible, CreateIfVisible false)
	std::vector<PoolLayer> pfx;       // DATA
	template<class S> void Describe(S& s) {
		RecipeColour::Describe(s);
		s.Field("pool", pool);
		s.Field("every_s", every_s);
		s.Field("rate", rate);
		s.Field("pack_speed", pack_speed);
		s.Field("s0", s0);
		s.Field("s1", s1);
		s.Field("life", life);
		s.Field("life_jitter", life_jitter);
		s.Field("rise", rise);
		s.Field("gravity", gravity);
		s.Field("medium", medium);
		s.Field("body", body);
		s.Field("cutoff", cutoff);
		s.Field("layer_cutoff", layer_cutoff);
		s.Field("made_unseen", made_unseen);
		s.List("pfx", pfx, [](auto& o, PoolLayer& l) { l.Describe(o); });
	}
};

struct Burst : RecipeColour {         // entering water, an impact's shrink, release and waves
	std::string pool;                 // DATA
	int count = 0;                    // DATA
	float delay = 0.0f;               // DATA
	float gap = 0.0f;                 // DATA
	float every_s = 0.0f;             // DATA
	float radius = 0.0f;              // DATA
	float life = 0.0f;                // DATA
	float s0 = 0.0f;                  // DATA
	float s1 = 0.0f;                  // DATA
	float speed = 0.0f;               // DATA
	float cutoff = -1.0f;             // DATA: view depth (elmos), entering water only; <= 0: none
	template<class S> void Describe(S& s) {
		RecipeColour::Describe(s);
		s.Field("pool", pool);
		s.Field("count", count);
		s.Field("cutoff", cutoff);
		s.Field("delay", delay);
		s.Field("gap", gap);
		s.Field("every_s", every_s);
		s.Field("radius", radius);
		s.Field("life", life);
		s.Field("s0", s0);
		s.Field("s1", s1);
		s.Field("speed", speed);
	}
};

struct WakePart : RecipeColour {
	bool on = false;                  // DATA
	std::string look;                 // DATA
	float w0 = 0.0f;                  // DATA
	float w1 = 0.0f;                  // DATA
	float life = 0.0f;                // DATA
	float max_depth = 0.0f;           // DATA
	float cutoff = -1.0f;             // DATA: view depth (elmos), a layered look; <= 0: none
	template<class S> void Describe(S& s) {
		RecipeColour::Describe(s);
		s.Field("on", on);
		s.Field("look", look);
		s.Field("w0", w0);
		s.Field("w1", w1);
		s.Field("life", life);
		s.Field("max_depth", max_depth);
		s.Field("cutoff", cutoff);
	}
};

struct PrimPart : RecipeColour {      // the eight-sided slug (LuaRules/fx_prim.lua)
	bool on = false;                  // DATA
	float length = 0.0f;              // DATA
	float radius = 0.0f;              // DATA
	float cutoff = -1.0f;             // DATA: view depth (elmos), the projectile mesh's cut-off x 8 (PARITY); <= 0: none
	template<class S> void Describe(S& s) {
		RecipeColour::Describe(s);
		s.Field("on", on);
		s.Field("length", length);
		s.Field("radius", radius);
		s.Field("cutoff", cutoff);
	}
};

struct MeshPart {                     // a projectile model in place of the slug (Core/ShotFollower/ShotMesh.h)
	std::string model;                // DATA: model file; empty or not loaded: the slug stays
	float scale = 1.0f;               // DATA: the original's UniformScale
	float cutoff = -1.0f;             // DATA: view depth (elmos), the mesh's cut-off x 8; <= 0: none
	float min_px = 0.0f;              // DATA: least length on screen, pixels of a 1080-line view; 0: none
	float max_grow = 1.0f;            // DATA: the most min_px may enlarge the model
	template<class S> void Describe(S& s) {
		s.Field("model", model);
		s.Field("scale", scale);
		s.Field("cutoff", cutoff);
		s.Field("min_px", min_px);
		s.Field("max_grow", max_grow);
	}
};

struct BodyPart : RecipeColour {
	bool on = false;                  // DATA
	std::string look;                 // DATA: capsule, glow, bomb
	std::string medium;               // DATA
	float length = 0.0f;              // DATA
	float width = 0.0f;               // DATA
	float min_px = 0.0f;              // DATA: least width on screen, pixels of a 1080-line view; 0: none
	float cutoff = -1.0f;             // DATA: view depth (elmos), a layered look; <= 0: none
	float pulse = 0.0f;               // DATA
	float amp = 0.0f;                 // DATA
	template<class S> void Describe(S& s) {
		RecipeColour::Describe(s);
		s.Field("on", on);
		s.Field("look", look);
		s.Field("medium", medium);
		s.Field("length", length);
		s.Field("width", width);
		s.Field("min_px", min_px);
		s.Field("cutoff", cutoff);
		s.Field("pulse", pulse);
		s.Field("amp", amp);
	}
};

constexpr int32_t MAX_ARC_PIECES = 32;   // DESIGN: points of one arc at most
struct ArcPart : RecipeColour {
	bool on = false;                  // DATA
	float w0 = 0.0f;                  // DATA
	float w1 = 0.0f;                  // DATA
	float life = 0.0f;                // DATA
	float length = 0.0f;              // DATA
	int pieces = 0;                   // DATA
	float jag = 0.0f;                 // DATA
	int branches = 0;                 // DATA
	float every_s = 0.0f;             // DATA
	float core[4] = {1.0f, 1.0f, 1.0f, 1.0f};   // DATA
	template<class S> void Describe(S& s) {
		RecipeColour::Describe(s);
		s.Field("on", on);
		s.Field("w0", w0);
		s.Field("w1", w1);
		s.Field("life", life);
		s.Field("length", length);
		s.Field("pieces", pieces);
		s.Field("jag", jag);
		s.Field("branches", branches);
		s.Field("every_s", every_s);
		s.Field("core", core);
	}
};

struct ImpactPart {                   // an energy family's own impact
	bool on = false;                  // DATA
	bool implode = false;             // DATA
	bool pulse = false;               // DATA
	Burst implosion;                  // the matter falling in, when implode
	Burst shrink, release, waves;
	float stain_size = 0.0f;          // DATA: 0: no stain
	float stain_life = 0.0f;          // DATA
	template<class S> void Describe(S& s) {
		s.Field("on", on);
		s.Field("implode", implode);
		s.Field("pulse", pulse);
		s.Object("implosion", [&](auto& o) { implosion.Describe(o); });
		s.Object("shrink", [&](auto& o) { shrink.Describe(o); });
		s.Object("release", [&](auto& o) { release.Describe(o); });
		s.Object("waves", [&](auto& o) { waves.Describe(o); });
		s.Field("stain_size", stain_size);
		s.Field("stain_life", stain_life);
	}
};

struct ShotRecipe {
	std::string name;                 // DATA: the look's key
	int priority = 9;                 // DATA: cap order, lower first
	bool missile = false;             // DATA
	bool flak = false;                // DATA
	int high_only = -1;               // DATA: -1 as the class, 0 no, 1 yes
	bool tiers = false;               // DATA: the far band keeps the core only
	bool layered = false;             // DATA: no bands: every part follows only its own cut-off (the original's rule), or none
	bool family = false;              // DATA: an energy family (arcs, waves, implosions, its own impact)
	// projectile flight orientation (WVFX-RKT-001 v7; VFX only, sim velocity untouched)
	bool velocity_align = true;       // DATA: turn the drawn forward toward the velocity
	bool stay_upright = false;        // DATA: rebuild the drawn basis from fwd alone each step
	float turn_rate_deg_s = 363.0f;   // DATA: the align cap; 0: no turn (232 for the 230 class)
	float rotational_deg_s = 0.0f;    // DATA: spin speed; a geared look may set e.g. 505, 909, 9090
	float rotational_range_deg_s = 0.0f;   // DATA: spin spread either side of rotational_deg_s
	RibbonPart ribbon, dash, thread;
	std::vector<PoolLayer> muzzle, land, unit_hit, fragments;   // DATA
	std::vector<PoolLayer> water, underwater;   // DATA: hit sets on and under the water; empty: the land set
	std::vector<PoolLayer> air;       // DATA: the set of a shot that ends in mid-air; empty: the land set, one layer without births: nothing
	WakePart wake;
	PuffStream puffs;                 // pool empty: none
	std::vector<PuffStream> extra_puffs;   // DATA
	std::vector<Burst> enter_water;   // DATA
	std::vector<Burst> exit_water;    // DATA: where the shot comes up out of the water
	std::vector<PoolLayer> enter_layers, exit_layers;   // DATA: the same two moments as textured layers (a flat ring, a plume)
	PrimPart prim;
	MeshPart mesh;
	BodyPart body;
	ArcPart arc;
	Burst waves;                      // every_s 0: none
	Burst implode;                    // every_s 0: none
	float core_size = 0.0f;           // DATA: 0: none
	float core_colour[4] = {1.0f, 1.0f, 1.0f, 1.0f};   // DATA
	ImpactPart impact;
	float glow_radius = 0.0f;         // DATA: the post pass's glow source; 0: none
	float glow_amount = 0.0f;         // DATA
	bool EmitsUnseen() const {        // a stream of it goes on while the shot itself is not drawn
		if (puffs.made_unseen) return true;
		for (const PuffStream& p : extra_puffs)
			if (p.made_unseen) return true;
		return false;
	}
	template<class S> void Describe(S& s) {
		s.Field("name", name);
		s.Field("priority", priority);
		s.Field("missile", missile);
		s.Field("flak", flak);
		s.Field("high_only", high_only);
		s.Field("tiers", tiers);
		s.Field("layered", layered);
		s.Field("family", family);
		s.Field("velocity_align", velocity_align);
		s.Field("stay_upright", stay_upright);
		s.Field("turn_rate_deg_s", turn_rate_deg_s);
		s.Field("rotational_deg_s", rotational_deg_s);
		s.Field("rotational_range_deg_s", rotational_range_deg_s);
		s.Object("ribbon", [&](auto& o) { ribbon.Describe(o); });
		s.Object("dash", [&](auto& o) { dash.Describe(o); });
		s.Object("thread", [&](auto& o) { thread.Describe(o); });
		const auto layer = [](auto& o, PoolLayer& l) { l.Describe(o); };
		s.List("muzzle", muzzle, layer);
		s.List("land", land, layer);
		s.List("unit_hit", unit_hit, layer);
		s.List("water", water, layer);
		s.List("underwater", underwater, layer);
		s.List("air", air, layer);
		s.List("fragments", fragments, layer);
		s.Object("wake", [&](auto& o) { wake.Describe(o); });
		s.Object("puffs", [&](auto& o) { puffs.Describe(o); });
		s.List("extra_puffs", extra_puffs, [](auto& o, PuffStream& p) { p.Describe(o); });
		s.List("enter_water", enter_water, [](auto& o, Burst& b) { b.Describe(o); });
		s.List("exit_water", exit_water, [](auto& o, Burst& b) { b.Describe(o); });
		s.List("enter_layers", enter_layers, layer);
		s.List("exit_layers", exit_layers, layer);
		s.Object("prim", [&](auto& o) { prim.Describe(o); });
		s.Object("mesh", [&](auto& o) { mesh.Describe(o); });
		s.Object("body", [&](auto& o) { body.Describe(o); });
		s.Object("arc", [&](auto& o) { arc.Describe(o); });
		s.Object("waves", [&](auto& o) { waves.Describe(o); });
		s.Object("implode", [&](auto& o) { implode.Describe(o); });
		s.Field("core_size", core_size);
		s.Field("core_colour", core_colour);
		s.Object("impact", [&](auto& o) { impact.Describe(o); });
		s.Field("glow_radius", glow_radius);
		s.Field("glow_amount", glow_amount);
	}
};

// The parts that are the shot itself. Detail may be saved on everything else (the frame rate guard, the Medium setting, a heavy
// fight), never on these: without them the weapon fires and hits and no shot is seen.
struct ShotCore {
	bool ribbon = false;              // its lit strip
	bool dash = false;                // its lit dash, where that is the wider strip or the only one
	bool puffs = false;               // its puffs, where it has neither a lit strip nor a solid
};
inline ShotCore CoreOf(const ShotRecipe& r) {
	const auto lit = [](const RibbonPart& p) { return p.on && !p.smoke && p.rgba[3] > 0.0f; };
	ShotCore core;
	core.dash = lit(r.dash) && (!lit(r.ribbon) || r.dash.w0 > r.ribbon.w0);
	core.ribbon = r.ribbon.on && (r.ribbon.essential || lit(r.ribbon) || core.dash);
	core.puffs = !core.ribbon && !r.body.on && !r.prim.on && r.mesh.model.empty();
	return core;
}

} // namespace KT1::ShotFollower

#endif
