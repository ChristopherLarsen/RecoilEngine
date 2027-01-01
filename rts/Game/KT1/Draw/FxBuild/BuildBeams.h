/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: the build, repair, reclaim and capture beams, the band on a unit under construction and the welding arcs
// (replaces LuaRules/Gadgets/gfx_build_fx.lua and the drawn half of gamedata/fx_build_logic.lua). Work comes from
// Snapshot<Core::Fx::BuildSample>; spec column instances. The dying down ghost of an unfinished model is SiteGhost.h.
// Engine-free.

#ifndef KT1_BUILD_BEAMS_H
#define KT1_BUILD_BEAMS_H

#include <cstdint>
#include <span>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxSamples.h"
#include "Game/KT1/Draw/FxBuild/SiteSkin.h"
#include "Game/KT1/Draw/FxCommon/FxRandom.h"
#include "Game/KT1/Draw/FxCommon/FxShapes.h"

namespace KT1::FxBuild {

using Core::Fx::Vec3;
using KT1::FxDraw::Rgb;

constexpr int32_t BEAM_KINDS = 4;     // DESIGN: the members of Core::Fx::BuildWork

struct BeamStyle {
	float rgb[3] = {1.0f, 1.0f, 1.0f};    // DESIGN
	float flow = 1.0f;                // DESIGN: -1: mass flowing back
	float width = 2.2f;               // DESIGN
	bool orbs = false;                // DESIGN
	float orb[3] = {1.0f, 1.0f, 1.0f};    // DESIGN
	template<class S> void Describe(S& s) {
		s.Field("rgb", rgb);
		s.Field("flow", flow);
		s.Field("width", width);
		s.Field("orbs", orbs);
		s.Field("orb", orb);
	}
};

struct BeamForm {                     // a faction's beam shape (1 lattice, 2 spray, 3 silk, 4 flow)
	int id = 1;                       // DESIGN
	float width = 1.7f;               // DESIGN: factor
	int strands = 2;                  // DESIGN
	float spread = 1.0f;              // DESIGN
	float wave = 0.0f;                // DESIGN
	float segment = 12.0f;            // DESIGN
	float start_s = 0.0f;             // PARITY:AUD-BUILD-FX: seconds from the start of work on a target to its first beam
	// the textured construction look (build and repair on a unit): a textured beam in place of the welding arc
	bool textured = false;            // DESIGN
	float rgb[3] = {1.0f, 1.0f, 1.0f};    // DESIGN: beam, glow and sparks
	float beam_width = 3.0f;          // DESIGN: half width, elmos
	float scroll = 1.0f;              // DESIGN: texture tiles a second along the beam
	float hold = 0.5f;                // DESIGN: seconds from one hit point to the next
	bool slide = true;                // DESIGN: the hit point travels to the next one, else it jumps
	int sparks = 0;                   // DESIGN: sparks each spark_every
	float spark_every = 0.1f;         // DESIGN
	float spark_size = 1.4f;          // DESIGN: half width, elmos
	float glow = 7.0f;                // DESIGN: half size of the glow at the hit point
	float ring = 0.0f;                // DESIGN: half size a ring grows to at the hit point; 0: none
	float plasma = 0.0f;              // DESIGN: half size of the licks at the muzzle and hit point; 0: none
	template<class S> void Describe(S& s) {
		s.Field("id", id);
		s.Field("width", width);
		s.Field("strands", strands);
		s.Field("spread", spread);
		s.Field("wave", wave);
		s.Field("segment", segment);
		s.Field("start_s", start_s);
		s.Field("textured", textured);
		s.Field("rgb", rgb);
		s.Field("beam_width", beam_width);
		s.Field("scroll", scroll);
		s.Field("hold", hold);
		s.Field("slide", slide);
		s.Field("sparks", sparks);
		s.Field("spark_every", spark_every);
		s.Field("spark_size", spark_size);
		s.Field("glow", glow);
		s.Field("ring", ring);
		s.Field("plasma", plasma);
	}
};

struct WeldLook {
	float life = 0.1f;                // DESIGN: seconds per zap
	float rgb[3] = {1.0f, 1.0f, 1.0f};    // DESIGN
	float core = 0.7f;                // DESIGN: ribbon half widths, elmos
	float glow = 3.2f;                // DESIGN
	float core_alpha = 1.0f;          // DESIGN
	float glow_alpha = 0.28f;         // DESIGN
	float jitter = 0.35f;             // DESIGN: share of the target radius a hit point strays
	int sparks = 5;                   // DESIGN: per zap
	float spark_life = 0.28f;         // DESIGN
	float spark_speed = 55.0f;        // DESIGN
	float gravity = 160.0f;           // DESIGN
	float spark_trail = 0.03f;        // DESIGN: seconds of travel a streak shows
	float spark_width = 0.45f;        // DESIGN
	float spark_rgb[3] = {1.0f, 0.93f, 0.78f};   // DESIGN
	int max_sparks = 320;             // DESIGN
	int samples = 8;                  // DESIGN: target pieces a zap samples
	float built_floor = 0.08f;        // DESIGN: the least share of the height a weld point may reach
	float over = 2.0f;                // DESIGN: elmos above the built part
	template<class S> void Describe(S& s) {
		s.Field("life", life);
		s.Field("rgb", rgb);
		s.Field("core", core);
		s.Field("glow", glow);
		s.Field("core_alpha", core_alpha);
		s.Field("glow_alpha", glow_alpha);
		s.Field("jitter", jitter);
		s.Field("sparks", sparks);
		s.Field("spark_life", spark_life);
		s.Field("spark_speed", spark_speed);
		s.Field("gravity", gravity);
		s.Field("spark_trail", spark_trail);
		s.Field("spark_width", spark_width);
		s.Field("spark_rgb", spark_rgb);
		s.Field("max_sparks", max_sparks);
		s.Field("samples", samples);
		s.Field("built_floor", built_floor);
		s.Field("over", over);
	}
};

// how many small parts a worker shows (RaceWork.h WorkDetail)
struct CrowdLook {
	float near_by = 700.0f, far_out = 2200.0f;   // DESIGN: elmos from the camera: all parts, and ...
	float least = 0.3f;               // DESIGN: ... this share of them
	int workers = 12;                 // DESIGN: more at work than this share the parts of so many
	float limited = 0.5f;             // DESIGN: while the frame rate guard limits
	float floor = 0.08f;              // DESIGN: never less
	template<class S> void Describe(S& s) {
		s.Field("near", near_by);
		s.Field("far", far_out);
		s.Field("least", least);
		s.Field("workers", workers);
		s.Field("limited", limited);
		s.Field("floor", floor);
	}
};

// the cutting beam of construction (owner 2026-12-31, item 39)
struct CutLook {
	bool on = false;                  // DESIGN: off: the textured look builds too
	float rgb[static_cast<int>(Core::Fx::Faction::Count)][3] = {{1.0f, 0.10f, 0.06f}, {1.0f, 0.68f, 0.12f}, {0.30f, 0.90f, 0.85f}, {1.0f, 0.42f, 0.06f}};   // DESIGN
	float hold = 0.9f;                // DESIGN: seconds from one place on the part to the next
	float width = 1.15f;              // DESIGN: half width of the colour, elmos
	float core = 0.38f;               // DESIGN: and of the pale middle
	float halo_alpha = 0.85f;         // DESIGN
	float contact = 5.0f;             // DESIGN: radius of the light where it cuts
	float every = 0.10f;              // DESIGN: seconds between bursts of burning bits
	int bits = 2;                     // DESIGN: a burst
	float bit_size = 1.1f;            // DESIGN
	float bit_life = 0.5f;            // DESIGN: seconds
	float red = 0.35f;                // DESIGN: how far a bit leans to red
	float spark = 0.25f;              // DESIGN: chance of a white spark with a burst
	float smoke_every = 0.28f;        // DESIGN: seconds between puffs
	float smoke_life = 1.3f;          // DESIGN: seconds
	float smoke_rise = 13.0f;         // DESIGN: elmos over its life
	float smoke_size[2] = {1.8f, 7.0f};   // DESIGN: radius, elmos
	float smoke_rgb[3] = {0.44f, 0.43f, 0.42f};   // DESIGN (owner 2026-12-31): grey
	float smoke_alpha = 0.55f;        // DESIGN
	int smoke_max = 90;               // DESIGN
	// the hot needle (owner 2027-01-01, item 30): one fine line whose end runs along the edge being built and leaves a seam that cools
	bool needle[static_cast<int>(Core::Fx::Faction::Count)] = {true, true, true, true};   // DESIGN (owner)
	float needle_width = 0.40f;       // DESIGN: half width of the colour, elmos
	float needle_core = 0.14f;        // DESIGN: and of its white middle
	float needle_contact = 3.0f;      // DESIGN: radius of the light where it touches
	float needle_speed = 1.9f;        // DESIGN: how fast it swings to and fro along the edge
	float needle_sweep = 1.05f;       // DESIGN: and how far to each side, in radians around the site
	float seam_life = 1.5f;           // DESIGN: seconds
	float seam_width = 0.34f;         // DESIGN: half width, elmos
	template<class S> void Describe(S& s) {
		s.Field("on", on);
		static constexpr const char* NEEDLES[static_cast<int>(Core::Fx::Faction::Count)] = {"needle_human", "needle_arachnid", "needle_grey", "needle_hadean"};
		for (int i = 0; i < static_cast<int>(Core::Fx::Faction::Count); ++i) s.Field(NEEDLES[i], needle[i]);
		s.Field("needle_width", needle_width);
		s.Field("needle_core", needle_core);
		s.Field("needle_contact", needle_contact);
		s.Field("needle_speed", needle_speed);
		s.Field("needle_sweep", needle_sweep);
		s.Field("seam_life", seam_life);
		s.Field("seam_width", seam_width);
		static constexpr const char* KEYS[static_cast<int>(Core::Fx::Faction::Count)] = {"human", "arachnid", "grey", "hadean"};
		for (int i = 0; i < static_cast<int>(Core::Fx::Faction::Count); ++i) s.Field(KEYS[i], rgb[i]);
		s.Field("hold", hold);
		s.Field("width", width);
		s.Field("core", core);
		s.Field("halo_alpha", halo_alpha);
		s.Field("contact", contact);
		s.Field("every", every);
		s.Field("bits", bits);
		s.Field("bit_size", bit_size);
		s.Field("bit_life", bit_life);
		s.Field("red", red);
		s.Field("spark", spark);
		s.Field("smoke_every", smoke_every);
		s.Field("smoke_life", smoke_life);
		s.Field("smoke_rise", smoke_rise);
		s.Field("smoke_size", smoke_size);
		s.Field("smoke_rgb", smoke_rgb);
		s.Field("smoke_alpha", smoke_alpha);
		s.Field("smoke_max", smoke_max);
	}
};

// how each race's units and buildings come into being (Core/UnitMaterial/BuildLook.h; owner 2027-01-01, item 7)
struct SiteLooks {
	int look[static_cast<int>(Core::Fx::Faction::Count)] = {4, 3, 2, 1};   // DESIGN (owner): 0 scaffold, 1 rises from the fire, 2 poured, 3 blocks, 4 lattice and plates
	float ember_rate = 40.0f;         // DESIGN: a second and site, close by
	float ember_size = 0.55f;         // DESIGN
	int ember_max = 600;              // DESIGN: at once, over all sites
	template<class S> void Describe(S& s) {
		static constexpr const char* KEYS[static_cast<int>(Core::Fx::Faction::Count)] = {"human", "arachnid", "grey", "hadean"};
		for (int i = 0; i < static_cast<int>(Core::Fx::Faction::Count); ++i) s.Field(KEYS[i], look[i]);
		s.Field("ember_rate", ember_rate);
		s.Field("ember_size", ember_size);
		s.Field("ember_max", ember_max);
	}
};

struct BeamsConfig {                  // game/data/kt1/fxbuild.json "beams"
	int max_beams = 160;              // DESIGN: builders drawn per frame, nearest first
	int max_frames = 48;              // DESIGN: units under construction with the band, nearest first
	float band_alpha = 0.9f;          // DESIGN
	float beam_alpha = 0.95f;         // DESIGN
	float band_width = 1.6f;          // DESIGN
	float surface_share = 0.55f;      // DESIGN: a beam ends this share of the target radius short of its centre
	std::string setting = "KardashevFxBuild";   // DESIGN
	// DESIGN: build, repair, reclaim, capture (build green: fx_style.lua palette.build)
	BeamStyle styles[BEAM_KINDS] = {
		{{0.45f, 1.0f, 0.70f}, 1.0f, 2.6f, false, {1.0f, 1.0f, 1.0f}},
		{{0.55f, 0.85f, 1.0f}, 1.0f, 2.2f, false, {1.0f, 1.0f, 1.0f}},
		{{1.0f, 0.72f, 0.30f}, -1.0f, 2.6f, true, {1.0f, 0.88f, 0.55f}},
		{{0.85f, 0.55f, 1.0f}, 1.0f, 2.2f, false, {1.0f, 1.0f, 1.0f}},
	};
	// DESIGN: by Core::Fx::Faction: Human, Arachnid, The Grey, Hadean. start_s: PARITY:AUD-BUILD-FX (Arachnid beams wait
	// 0.2 s, the others none; docs/parity/audit-build-effects-timing.tsv BFX-02)
	BeamForm forms[static_cast<int>(Core::Fx::Faction::Count)] = {{1, 1.7f, 2, 1.0f, 0.0f, 12.0f}, {3, 1.9f, 3, 1.0f, 0.15f, 0.0f, 0.2f},
		{2, 1.0f, 0, 2.8f, 0.0f, 0.0f}, {4, 1.5f, 1, 1.3f, 0.3f, 30.0f}};   // KT1 lint: allow frame-literal DESIGN: a segment length in elmos
	WeldLook weld;
	CutLook cut;
	CrowdLook crowd;
	SiteLooks site;
	// the textures of the textured look, in the shader's order (FxBeamShaders.h): the beam of each faction, then
	std::string tex_beam_human = "bitmaps/fx_world/build_beam_human.png";         // DESIGN
	std::string tex_beam_arachnid = "bitmaps/fx_world/build_beam_arachnid.png";   // DESIGN
	std::string tex_beam_grey = "bitmaps/fx_world/build_beam_grey.png";           // DESIGN
	std::string tex_beam_hadean = "bitmaps/fx_world/build_beam_hadean.png";       // DESIGN
	std::string tex_spark = "bitmaps/fx_world/build_spark.png";                   // DESIGN: 2x2 variants
	std::string tex_glow = "bitmaps/fx_world/build_glow.png";                     // DESIGN
	std::string tex_ring = "bitmaps/fx_world/build_ring.png";                     // DESIGN
	std::string tex_plasma = "bitmaps/fx_world/build_plasma.png";                 // DESIGN: 2x2 variants
	template<class S> void Describe(S& s) {
		s.Field("max_beams", max_beams);
		s.Field("max_frames", max_frames);
		s.Field("band_alpha", band_alpha);
		s.Field("beam_alpha", beam_alpha);
		s.Field("band_width", band_width);
		s.Field("surface_share", surface_share);
		s.Field("setting", setting);
		static constexpr const char* KIND_KEYS[BEAM_KINDS] = {"build", "repair", "reclaim", "capture"};
		static constexpr const char* FORM_KEYS[static_cast<int>(Core::Fx::Faction::Count)] = {"human", "arachnid", "grey", "hadean"};
		for (int i = 0; i < BEAM_KINDS; ++i) s.Object(KIND_KEYS[i], [&](auto& o) { styles[i].Describe(o); });
		for (int i = 0; i < static_cast<int>(Core::Fx::Faction::Count); ++i)
			s.Object(FORM_KEYS[i], [&](auto& o) { forms[i].Describe(o); });
		s.Object("weld", [&](auto& o) { weld.Describe(o); });
		s.Object("cut", [&](auto& o) { cut.Describe(o); });
		s.Object("crowd", [&](auto& o) { crowd.Describe(o); });
		s.Object("site", [&](auto& o) { site.Describe(o); });
		s.Field("tex_beam_human", tex_beam_human);
		s.Field("tex_beam_arachnid", tex_beam_arachnid);
		s.Field("tex_beam_grey", tex_beam_grey);
		s.Field("tex_beam_hadean", tex_beam_hadean);
		s.Field("tex_spark", tex_spark);
		s.Field("tex_glow", tex_glow);
		s.Field("tex_ring", tex_ring);
		s.Field("tex_plasma", tex_plasma);
	}
};

struct BeamLook {
	bool on = false;
	Rgb colour, orbColour;
	float flow = 1.0f, width = 0.0f;
	bool orbs = false;
	BeamForm form;
};

struct Spark { Vec3 pos, vel; float born = 0.0f; float size = 0.0f; Rgb colour; float life = 0.0f; };   // size 0: a plain streak; life 0: the weld's
struct Smoke { Vec3 pos, drift; float born = 0.0f; };
struct CutNow { Vec3 from, at; int32_t builder = -1; Core::Fx::Faction faction = Core::Fx::Faction::Human; bool first = true, needle = false; };   // a cutting beam this frame
// where a needle's end went, for the seam it leaves
struct Seam {
	struct Point { Vec3 at; float born = 0.0f; };
	int32_t builder = -1, target = -1;
	Core::Fx::Faction faction = Core::Fx::Faction::Human;
	std::vector<Point> points;
	float sparked = 0.0f;
};
// a welding arc, or in the textured look the hit point's travel from one place to the next
struct Zap {
	Vec3 from, to;
	float born = 0.0f;
	int32_t builder = -1;
	float life = 0.0f;
	float sparked = 0.0f;
	Vec3 panelShift{}, mixedShift{};
	float taper = 0.0f;
	float smoked = 0.0f;
};   // life 0: the weld's
struct WorkStart { int32_t builder = -1, target = -1; float at = 0.0f; };   // when a builder began on its target

// QA L001. A live, model-local deck strip in world space. Weight zero uses the untouched contact.
struct LandDeck { Vec3 center, along; float weight = 0.0f; };

// t1_fac_air_y. Lower edge, tangent and local up for a planar panel of the base.
struct GreyPanel { Vec3 low{}, span{}, up{}; };

// t1_fac_air_z. The posed model axes that place the sloped front of its base; off leaves the contact alone.
struct HadeanFront { Vec3 origin{}, x{}, y{}, z{}; bool on = false; };

struct BuilderIn {                    // one working builder, as seen this frame
	int32_t builder = -1;
	const Core::Fx::BuildSample* work = nullptr;
	Core::Fx::Faction faction = Core::Fx::Faction::Human;
	float dist = 0.0f;                // camera distance
	bool visible = false;
	const Vec3* capAxis = nullptr;    // stationary generator origin in this frame's unit samples
	LandDeck landDeck = {};
	GreyPanel greyPanel = {};
	HadeanFront hadeanFront = {};
	bool rises = false;               // the target comes up out of the fire (BuildLook::Rise)
	bool framed = false;              // its plates go on from the foot up (BuildLook::Frame)
	bool pours = false;               // it is filled from below (BuildLook::Pour)
	Skin skin = {};                   // the target's surface; without points a hit point is a piece and a stray
};

struct BuildStats {
	uint32_t beams = 0, bands = 0, welds = 0, sparks = 0, orbs = 0;
	float costMs = 0.0f;
	uint32_t textured[static_cast<int>(Core::Fx::Faction::Count)] = {};  // submitted ribbons by builder faction
	uint32_t showers[static_cast<int>(Core::Fx::Faction::Count)] = {};  // textured spark bursts
};

struct BeamsState {
	KT1::FxDraw::InstanceList<KT1::FxDraw::BeamInstance> beams;
	std::vector<Zap> zaps;
	std::vector<Spark> sparks;
	std::vector<Smoke> smokes;
	std::vector<CutNow> cuts;         // of this frame
	std::vector<Seam> seams;
	std::vector<WorkStart> starts;    // every builder at work, drawn or not
	std::vector<int32_t> order;       // scratch: nearest first
	KT1::FxDraw::Random random;
	BuildStats stats;
	float weldTime = 0.0f;
	float AdvanceWeldTime(float now, float stepEnd);
};

BeamLook LookOfBeam(const BeamsConfig& c, Core::Fx::BuildWork kind, bool limiting, Core::Fx::Faction faction);
bool Welds(Core::Fx::BuildWork kind);
Vec3 SurfaceEnd(const BeamsConfig& c, const Vec3& source, const Vec3& target, float targetRadius);
// the band's height on a unit under construction and the share still to build
void BandOf(float progress, float height, float& bandY, float& left);
Vec3 WeldPoint(const BeamsConfig& c, const Core::Fx::BuildSample& work, KT1::FxDraw::Random& random, bool insetEdges = false,
	const Vec3* capAxis = nullptr, bool* basePick = nullptr);
Vec3 SparkAt(const BeamsConfig& c, const Spark& spark, float age);
void InitBeamsState(BeamsState& s, const BeamsConfig& c);
// writes the frame's beams, bands, zaps and sparks
void StepBeams(BeamsState& s, const BeamsConfig& c, std::span<const BuilderIn> builders, bool limiting, float now);

} // namespace KT1::FxBuild

#endif
