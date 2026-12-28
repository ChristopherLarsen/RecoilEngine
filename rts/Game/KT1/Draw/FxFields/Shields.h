/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxFields: shields, drawn as one instanced sphere mesh (replaces LuaUI/fx/shield_fx.lua's shield rules and
// LuaRules/Gadgets/fx_shields.lua). Fed by the events ShieldState and ShieldHit (Core/FxEvents/FxEvent.h). Engine-free.

#ifndef KT1_FIELD_SHIELDS_H
#define KT1_FIELD_SHIELDS_H

#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/Column.h"
#include "Game/KT1/Core/Common/DenseIndex.h"
#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Draw/FxCommon/CommanderFx.h"
#include "Game/KT1/Draw/FxCommon/FxRandom.h"
#include "Game/KT1/Draw/FxCommon/FxShapes.h"

namespace KT1::FxFields {

using Core::Fx::Vec3;
using KT1::FxDraw::Rgb;

// one hit patch, a texel of the shader's list
struct HitTexel {
	float direction = 0.0f;      // from the centre (PackDirection)
	float age = 0.0f;            // 0 .. 1; LARGE_PULSE more: the pulse's light reaches four times as far
};
static_assert(sizeof(HitTexel) == 8);
constexpr float LARGE_PULSE = 2.0f;      // DESIGN: the shader parts it from an age at 1.5
constexpr size_t HIT_TEXELS = 65536;     // DESIGN: the longest list every GL 3.1 takes (GL_MAX_TEXTURE_BUFFER_SIZE)

// one instance, 34 floats (shader locations 1 .. 9)
struct ShieldInstance {
	float posRad[4];             // centre (dome: base), radius (a dome round a hull: its longest half axis)
	float fill[4];               // rgb, base alpha
	float rim[4];                // rgb, look (0 Human, 1 Arachnid, 2 Grey, 3 Hadean)
	float state[4];              // assemble 0 .. 1, down progress (-1 none), flicker, dome (0 sphere; 1 + cut share)
	float state2[4];             // unused, unused, health, seed
	float axes[3][4];            // the shape's half axes, of the radius: a sphere's are 1 long. [3]: unused
	float hits[2];               // its patches in the list: the first, how many
};
static_assert(sizeof(ShieldInstance) == 136);

// a unit vector in one float: its octahedral map in steps of 1 / 4095, x * 4096 + z, exact in a float; the shader undoes it (direction)
float PackDirection(const Vec3& d);

struct ShieldStyle {
	int look = 0;                // DESIGN
	float color[3] = {0.498f, 0.827f, 1.0f};   // DESIGN
	float alpha = 0.30f;         // DESIGN
	// PARITY: effects/mesh.fx ShieldImpact: a hit's light holds for 2 ticks and is gone after 7, long before its entity goes
	float hit_full_s = 0.2f, hit_gone_s = 0.7f;
	// PARITY: SphereSection01_lod0.scm, 22 degrees from the hit to its edge, under the scrolled ring of ShieldSection01_Albedo.dds: the light
	// starts at the hit and ends this far from it, as a chord of the unit sphere: under 1 % of a bubble, so that hits side by side stay apart
	float hit_reach = 0.16f;
	template<class S> void Describe(S& s) {
		s.Field("look", look);
		s.Field("color", color);
		s.Field("alpha", alpha);
		s.Field("hit_full_s", hit_full_s);
		s.Field("hit_gone_s", hit_gone_s);
		s.Field("hit_reach", hit_reach);
	}
};

struct ShieldConfig {            // game/data/kt1/fxfields.json "shields"
	int max = 1024;              // DESIGN: shields drawn
	int rings = 16;              // DESIGN: the mesh
	int sectors = 32;            // DESIGN
	float assemble_s = 0.9f;     // DESIGN
	float ripple_life_s = 2.0f;  // PARITY: lua/shield.lua CreateImpactEffect, 20 ticks: how long a hit counts as live (Thinned), not how long it shows (hit_gone_s);
	                             // the combat values' look.shield_impact_life wins, a shield's own patchLife over both
	float idle_opacity = 0.1f;   // DESIGN: owner 2026-12-18, faint dome at rest (ANM-004 allows <= 0.1)
	float shown_full_s = 2.0f;   // PARITY:SHIELD-VFX-GAP R2: after coming up the dome shows fully this long
	float shown_fade_s = 5.0f;   // PARITY:SHIELD-VFX-GAP R2: then fades to its resting opacity over this long
	float flicker_from = 0.5f;   // DESIGN
	float flicker_max = 0.85f;   // DESIGN
	float warn_from = 0.45f;     // DESIGN
	float warn_to = 0.1f;        // DESIGN
	float collapse_below = 0.05f;      // DESIGN
	float collapse_hit_window_s = 0.3f;   // DESIGN
	float team_tint = 0.45f;     // DESIGN
	float warn[3] = {1.0f, 0.36f, 0.30f};   // DESIGN
	float hemi_min_up = 0.05f;   // DESIGN: a dome's ripple at least this far up
	float personal_radius = 1.15f;     // DESIGN: of the unit's radius
	float transport_radius = 1.1f;     // DESIGN
	// DESIGN (the style sheets, section 8; Human's colour REQ HUMAN-STYLE s.8), by Core::Fx::Faction
	ShieldStyle human = {0, {0.498f, 0.827f, 1.0f}, 0.30f};
	ShieldStyle arachnid = {1, {0.957f, 0.945f, 0.918f}, 0.22f, 0.6f, 1.27f, 0.28f};   // PARITY: effects/mesh.fx CybranShieldImpact: 6 ticks, gone after 12.7; its web, ShieldSection01b, stands out to 16 degrees
	ShieldStyle grey = {2, {0.784f, 0.722f, 1.0f}, 0.24f};
	ShieldStyle hadean = {3, {0.878f, 0.255f, 0.165f}, 0.20f};
	template<class S> void Describe(S& s) {
		s.Field("max", max);
		s.Field("rings", rings);
		s.Field("sectors", sectors);
		s.Field("assemble_s", assemble_s);
		s.Field("ripple_life_s", ripple_life_s);
		s.Field("idle_opacity", idle_opacity);
		s.Field("shown_full_s", shown_full_s);
		s.Field("shown_fade_s", shown_fade_s);
		s.Field("flicker_from", flicker_from);
		s.Field("flicker_max", flicker_max);
		s.Field("warn_from", warn_from);
		s.Field("warn_to", warn_to);
		s.Field("collapse_below", collapse_below);
		s.Field("collapse_hit_window_s", collapse_hit_window_s);
		s.Field("team_tint", team_tint);
		s.Field("warn", warn);
		s.Field("hemi_min_up", hemi_min_up);
		s.Field("personal_radius", personal_radius);
		s.Field("transport_radius", transport_radius);
		s.Object("human", [&](auto& o) { human.Describe(o); });
		s.Object("arachnid", [&](auto& o) { arachnid.Describe(o); });
		s.Object("grey", [&](auto& o) { grey.Describe(o); });
		s.Object("hadean", [&](auto& o) { hadean.Describe(o); });
	}
};

enum class ShieldChange : uint8_t { None, Assemble, Collapse, PowerDown };   // Collapse and PowerDown look the same: PARITY lua/shield.lua RemoveShield, the dome is gone at once, and nothing stays on the ground

struct ShieldHitMark { Vec3 dir; float time = 0.0f; int32_t ripples = 1; bool large = false; };

struct Shield {
	bool up = false;
	bool checkPersonal = false, greyCommander = false;
	float fraction = 1.0f;
	Core::Fx::ShieldKind kind = Core::Fx::ShieldKind::Bubble;
	Core::Fx::Faction faction = Core::Fx::Faction::Human;
	float radius = 0.0f, height = 0.0f;
	Vec3 hullHalf, hullCentre;           // a dome round the hull (Core/Shields HullDome); 0: none
	bool Hull() const { return hullHalf.x > 0.0f && hullHalf.y > 0.0f && hullHalf.z > 0.0f; }
	float patchLife = 0.0f;              // seconds; 0: ShieldConfig::ripple_life_s
	float upSince = -100.0f, lastHit = -100.0f, seed = 0.0f;
	std::vector<ShieldHitMark> hits;     // the live ones, and the ended ones since the last hit

	// A shield may first register outside LOS. Resolve once its unit and def are visible.
	void ResolvePersonal(const Core::Fx::UnitDefFx& def) {
		if (!checkPersonal || kind != Core::Fx::ShieldKind::Personal) return;
		checkPersonal = false;
		greyCommander = def.faction == Core::Fx::Faction::Human && KT1::FxDraw::CommanderFaction(def) == Core::Fx::Faction::Grey;
	}
	Core::Fx::Faction StyleFaction() const {
		return greyCommander && kind == Core::Fx::ShieldKind::Personal ? Core::Fx::Faction::Grey : faction;
	}

	void ClearHits() {
		lastHit = Shield{}.lastHit;
		hits.clear();
	}
};

struct ShieldStats { uint32_t drawn = 0, draws = 0, ripples = 0, skipped = 0, thinned = 0, collapses = 0, fades = 0, breaker = 0; };

struct ShieldState {
	Core::DenseIndex units;                    // by unit id
	Core::Column<Shield> shields;
	std::vector<uint8_t> ripples;        // by weapon def id: the ripples its look asks (a shield breaker); 1: normal
	KT1::FxDraw::InstanceList<ShieldInstance> instances;
	std::vector<HitTexel> texels;        // the drawn shields' patches, shield by shield
	KT1::FxDraw::Random random{1};       // DESIGN: the seed. Look only: never the sim's
	bool hidden = false;                 // test hook: draw nothing
	ShieldStats stats;
};

struct ShieldAxes { Vec3 x{1.0f, 0.0f, 0.0f}, y{0.0f, 1.0f, 0.0f}, z{0.0f, 0.0f, 1.0f}; };   // DESIGN: the unit's own: across, up, ahead

struct ShieldPlace {                     // where a shield's unit is this frame
	Vec3 pos, mid;
	float unitRadius = 0.0f;
	Rgb teamColour;
	ShieldAxes axes;
};
Vec3 ShieldCentre(const Shield& shield, const Vec3& pos, const Vec3& mid, const ShieldAxes& axes = {});

void InitShields(ShieldState& s, const ShieldConfig& c, int32_t maxUnits);
// ShieldState event; up -1 removes the shield. Returns what changed
ShieldChange OnShieldState(ShieldState& s, const ShieldConfig& c, const Core::Fx::ShieldState& e, float now, bool named = false);
// PARITY: lua/shield.lua ApplyDamage: with `live` patches up, a hit whose roll (1 .. size, both ends) is this makes none.
// size: the shield's diameter in map units
bool Thinned(int32_t live, float size, int32_t roll);
// a hit is heard; false: it makes no patch (no such shield, or thinned out)
bool OnShieldHit(ShieldState& s, const ShieldConfig& c, int32_t unit, float now);
// its patch at the point (hemi: a dome, from its sphere's centre), as `ripples` on one another; it lives its whole life.
// On a dome round a hull its direction is kept in the unit's frame, where the dome is a unit sphere: it turns with the unit
void AddPatch(ShieldState& s, const ShieldConfig& c, int32_t unit, const Vec3& point, const Vec3& centre, float now, int32_t ripples = 1,
	const ShieldAxes& axes = {});
const ShieldStyle& StyleOf(const ShieldConfig& c, Core::Fx::Faction faction);
float ShieldOpacity(const ShieldConfig& c, float fraction);
float ShownGlow(const ShieldConfig& c, const Shield& shield, float now);   // 1 just after coming up, 0 once rested
float ShieldFlicker(const ShieldConfig& c, float fraction);
Rgb ShieldTint(const ShieldConfig& c, Core::Fx::Faction faction, float fraction);
Rgb ShieldRim(const ShieldConfig& c, const Rgb& fill, const Rgb& team);
float RippleAge(const ShieldConfig& c, const Shield& shield, const ShieldHitMark& hit, float now);   // of its counted life; -1: ended
float HitAge(const ShieldConfig& c, const Shield& shield, const ShieldHitMark& hit, float now);      // of the time its light shows; -1: gone
float Assemble(const ShieldConfig& c, const Shield& shield, float now);
bool Animating(const ShieldConfig& c, const Shield& shield, float now);
float DrawRadius(const ShieldConfig& c, const Shield& shield, float unitRadius);
float DomeCode(const Shield& shield, float radius);
ShieldInstance PackShield(const ShieldConfig& c, const Shield& shield, const ShieldPlace& place, float now, bool detail);
// the shield's live patches onto the end of the list, and where they are into its instance
void PackHits(const ShieldConfig& c, const Shield& shield, float now, std::vector<HitTexel>& list, ShieldInstance& instance);

} // namespace KT1::FxFields

#endif
