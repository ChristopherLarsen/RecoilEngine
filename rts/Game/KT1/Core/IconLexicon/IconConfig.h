/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the config of the strategic and minimap icons (LUA-FREE H01, UNITDRAW §4.3). No engine include.
// Replaces the tunables of the widgets icon_lex and icon_minimap, LuaUI/lib/{icon_shape,icon_size,cam_switch}.lua,
// design/ui/icon_sizes.lua with its generated parity overlay, and LuaUI/config/icon_atlas.lua.
// The converter writes the values of the data source in use (design or overlay) into the file; the defaults are the
// design file's. Sizes are icon pixels at scale one. The adapter reads the mod options icon_lex and icon_gl4.

#ifndef KT1_CORE_ICON_CONFIG_H
#define KT1_CORE_ICON_CONFIG_H

#include <string>
#include <vector>

namespace KT1::Core::IconLexicon {

// one size group: the filled shape { w, h } and the shape with its tier bars (0, 0: none measured, see IconSizeConfig)
struct IconGroupSize {
	std::string group;             // land_vehicle, structure, factory, commander, super_unit
	float body[2] = {0.0f, 0.0f};
	float extent[2] = {0.0f, 0.0f};
	template<class S> void Describe(S& s) {
		s.Field("group", group);
		s.Field("body", body);
		s.Field("extent", extent);
	}
};

struct IconSizeConfig {
	std::vector<IconGroupSize> groups = {
		{"land_vehicle", {11.0f, 11.0f}, {16.0f, 16.0f}},   // REQ UI-424 v4 R1 (design layer, owner review 2026-11-13)
		{"structure", {9.0f, 9.0f}, {0.0f, 0.0f}},          // REQ UI-424 v4 R1 (design)
		{"commander", {10.0f, 10.0f}, {0.0f, 0.0f}},        // REQ UI-424 v4 R1 (design)
		{"super_unit", {9.0f, 9.0f}, {0.0f, 0.0f}},         // DESIGN: experimental
		{"naval", {11.0f, 8.0f}, {0.0f, 0.0f}},             // DESIGN: ships and submarines
		{"bomber", {15.0f, 8.0f}, {0.0f, 0.0f}},            // DESIGN: bomber
		{"factory", {13.0f, 7.0f}, {0.0f, 0.0f}},           // REQ UI-424 v4 R1 (design)
	};
	std::string unmeasured = "land_vehicle";   // DESIGN: the group of a shape with no measured size; its bar strip serves groups without extent
	float steps[3] = {0.8f, 1.0f, 1.2f};       // REQ owner 2026-12-31 (playtest 1290 bug 8): 80, 100 and 120 %
	// DESIGN (owner 2026-12-26: "Strategic icon sizes are still wrong... even at 200%, they're still half the size they should be...
	// let's start at 200%... double the size of all strategic icons"), then owner 2026-12-31: the 150 % of that is the new 100 %.
	// A world icon is this many times its group's size at 100 %
	float world_base = 3.0f;
	float minimap_base = 1.5f;                 // REQ owner 2026-12-31: the same step for the minimap's icons (1.0 before)
	float selected_rim_px = 2.0f;              // PARITY (icons I-5): the selection ring, px each side (original: a 4 px larger box)
	bool rotate = false;                       // REQ UI-424 R5: upright
	template<class S> void Describe(S& s) {
		s.List("groups", groups, [](auto& o, IconGroupSize& g) { g.Describe(o); });
		s.Field("unmeasured", unmeasured);
		s.Field("steps", steps);
		s.Field("world_base", world_base);
		s.Field("minimap_base", minimap_base);
		s.Field("selected_rim_px", selected_rim_px);
		s.Field("rotate", rotate);
	}
};

// colours and badges
struct IconStyleConfig {
	float relation_self[3] = {66.0f / 255.0f, 104.0f / 255.0f, 222.0f / 255.0f};    // PARITY (icons I-6): close to the original's self blue
	float relation_ally[3] = {2.0f / 255.0f, 98.0f / 255.0f, 6.0f / 255.0f};        // PARITY (icons I-6): close to its ally dark green
	float relation_enemy[3] = {230.0f / 255.0f, 12.0f / 255.0f, 12.0f / 255.0f};    // PARITY (icons I-6): close to its enemy red
	float relation_neutral[3] = {216.0f / 255.0f, 163.0f / 255.0f, 34.0f / 255.0f}; // PARITY (icons I-6): close to its neutral gold
	float contact_grey[3] = {128.0f / 255.0f, 128.0f / 255.0f, 128.0f / 255.0f};    // REQ UI-424 (owner review 2026-11-14): radar contact
	float team_contrast = 1.0f;            // PARITY (icons I-6): 1 = the flat team colour (the original never darkens it); > 1 darkens until white keeps this contrast
	float team_darken = 0.95f;             // DESIGN: factor per darkening step
	int team_darken_steps = 40;            // DESIGN: at most this many
	float low_health = 0.40f;              // DESIGN (ICON-02 section 6)
	float crit_health = 0.25f;             // DESIGN (ICON-02 section 6)
	float hover_lighten = 0.0f;            // PARITY (icons I-5): 0, the hovered outline takes the fill instead; > 0 mixes white into the body
	float cloak_alpha = 0.35f;             // DESIGN: fill alpha of a cloaked unit
	float halo_px = 0.0f;                  // PARITY (icons I-5): extra room around a selected icon beyond its ring
	float alt_min_px = 0.0f;               // PARITY (icons I-12): 0 = off (the original has no Alt enlarge); > 0: with Alt every icon is at least this large
	float wall_px = 5.0f;                  // PARITY (icons I-8): a wall's icon, px at scale one (the original shows walls small, never hides them)
	float stun_px[2] = {7.0f, 9.0f};       // PARITY (icons I-7): the stun badge
	float badge_rise = 6.0f;               // PARITY (icons I-7): px from the icon centre up to the badge centre
	float stun_colour[3] = {0.98f, 0.84f, 0.16f};    // DESIGN: our own yellow
	float underlay_scale = 1.04f;        // DESIGN: the script-set underlay's extra scale over the icon scale
	float underlay_expand = 1.52f;       // DESIGN: the underlay ring's size, x the body box
	float underlay_ring_px = 2.52f;      // DESIGN: the underlay ring's band, px at scale one
	float underlay_primary[3] = {0.93f, 0.72f, 0.21f};    // DESIGN: a primary objective's underlay ring
	float underlay_secondary[3] = {0.25f, 0.65f, 0.93f};  // DESIGN: a secondary objective's underlay ring
	float underlay_bonus[3] = {0.35f, 0.85f, 0.45f};      // DESIGN: a bonus objective's underlay ring
	float lod_px[4] = {12.0f, 18.0f, 28.0f, 48.0f};   // DESIGN: pixel sizes from which detail levels 1..4 hold
	// the drawn widths, px at scale one; the shader rounds each to whole pixels at the chosen size
	float border_px = 1.0f;                // DESIGN: the black border
	float ring_px = 1.5f;                  // DESIGN: the white ring round a selected icon
	float pip_px = 1.34f;                  // REQ owner 2026-12-31 (bug 12): a tier mark is a white pip ..
	float pip_border_px = 0.5f;            // .. in a thin black border, without a bar
	float mark_radius = 1.5f;              // DESIGN: the role mark
	float frame_in_px = 1.5f;              // DESIGN: an experimental's inner frame lies this far inside its edge
	float frame_px = 0.75f;                // DESIGN: and is this wide
	float cross_px = 2.2f;                 // DESIGN: a builder's cross, from its centre to the end of an arm
	float cross_half_px = 0.7f;            // DESIGN: half the width of an arm
	float fuel_low_fraction = 0.19f;       // DESIGN (2026-11-10, hud.Fuel): the low-fuel share where the unit sets none
	template<class S> void Describe(S& s) {
		s.Field("relation_self", relation_self);
		s.Field("relation_ally", relation_ally);
		s.Field("relation_enemy", relation_enemy);
		s.Field("relation_neutral", relation_neutral);
		s.Field("contact_grey", contact_grey);
		s.Field("team_contrast", team_contrast);
		s.Field("team_darken", team_darken);
		s.Field("team_darken_steps", team_darken_steps);
		s.Field("low_health", low_health);
		s.Field("crit_health", crit_health);
		s.Field("hover_lighten", hover_lighten);
		s.Field("cloak_alpha", cloak_alpha);
		s.Field("halo_px", halo_px);
		s.Field("alt_min_px", alt_min_px);
		s.Field("wall_px", wall_px);
		s.Field("stun_px", stun_px);
		s.Field("badge_rise", badge_rise);
		s.Field("stun_colour", stun_colour);
		s.Field("underlay_scale", underlay_scale);
		s.Field("underlay_expand", underlay_expand);
		s.Field("underlay_ring_px", underlay_ring_px);
		s.Field("underlay_primary", underlay_primary);
		s.Field("underlay_secondary", underlay_secondary);
		s.Field("underlay_bonus", underlay_bonus);
		s.Field("lod_px", lod_px);
		s.Field("border_px", border_px);
		s.Field("ring_px", ring_px);
		s.Field("pip_px", pip_px);
		s.Field("pip_border_px", pip_border_px);
		s.Field("mark_radius", mark_radius);
		s.Field("frame_in_px", frame_in_px);
		s.Field("frame_px", frame_px);
		s.Field("cross_px", cross_px);
		s.Field("cross_half_px", cross_half_px);
		s.Field("fuel_low_fraction", fuel_low_fraction);
	}
};

// when the world view shows icons, and how the set is kept
struct IconViewConfig {
	// PARITY (icons I-1, I-2): a unit shows its icon when the view's zoom width (visible ground width at the focus, map
	// units of 8 elmos) times the detail level's scale reaches min(its def's switch zoom, switch_clamp x the widest view)
	float switch_zoom = 130.0f;               // PARITY (icons I-2): the default switch zoom (def custom parameter icon_switch_zoom)
	float switch_clamp = 0.89f;               // PARITY (icons I-2): from this share of the widest view every unit is an icon
	std::string switch_sweep = "icons";       // REQ RND-006 v3 R6a: the detail sweep; its factor f gives the scale 1 / f
	int priority_default = 200;               // PARITY (icons I-4): a def's draw priority without icon_priority (0 on top .. 255)
	int priority_split = 64;                  // PARITY (icons I-4): below this a unit draws in the priority run
	bool mask_models = false;                 // DESIGN (Reference re-review 2026-11-14): models stay drawn under their icon
	float blink_s = 0.49f;                    // PARITY (icons I-9): an own damaged unit's icon blinks this long after a hit
	float blink_hz = 5.9f;                    // PARITY (icons I-9): blink cycles a second, hidden for the first half of each
	float contact_air_above = 40.0f;          // DESIGN: a contact this far above ground or water reads as air, elmos
	float contact_sub_below = -8.0f;          // DESIGN: a contact below this height reads as submerged
	float heading_ahead = 64.0f;              // DESIGN: elmos ahead of a unit for its screen heading (rotate only)
	float hover_pad_px = 48.0f;               // DESIGN: reach of the near hover search beyond the largest box
	int hover_frames = 10;                    // DESIGN: drawn frames between hover reads under a still cursor
	int max_instances = 32768;                // PARITY (icons I-8): icons drawn at most, above any reachable count (2,000 units x 8 armies)
	int refresh_frames = 300;                 // DESIGN (icon_lex): drawn frames after which the set is remade anyway
	float click_slop_px = 4.0f;               // DESIGN: pointer movement below this is a click
	float double_click_px = 6.0f;             // DESIGN: the second click within this many pixels
	std::string engine_icon = "lex3_none";    // DESIGN: the transparent engine icon type put on every def while icons draw
	std::string engine_icon_texture = "icons/none.png";   // DESIGN
	std::string icon_texture = "LuaUI/icons/lex3_icons.png";    // DESIGN: the baked icon atlas
	std::string badge_texture = "LuaUI/icons/lex_badges.png";   // DESIGN
	template<class S> void Describe(S& s) {
		s.Field("switch_zoom", switch_zoom);
		s.Field("switch_clamp", switch_clamp);
		s.Field("switch_sweep", switch_sweep);
		s.Field("priority_default", priority_default);
		s.Field("priority_split", priority_split);
		s.Field("mask_models", mask_models);
		s.Field("blink_s", blink_s);
		s.Field("blink_hz", blink_hz);
		s.Field("contact_air_above", contact_air_above);
		s.Field("contact_sub_below", contact_sub_below);
		s.Field("heading_ahead", heading_ahead);
		s.Field("hover_pad_px", hover_pad_px);
		s.Field("hover_frames", hover_frames);
		s.Field("max_instances", max_instances);
		s.Field("refresh_frames", refresh_frames);
		s.Field("click_slop_px", click_slop_px);
		s.Field("double_click_px", double_click_px);
		s.Field("engine_icon", engine_icon);
		s.Field("engine_icon_texture", engine_icon_texture);
		s.Field("icon_texture", icon_texture);
		s.Field("badge_texture", badge_texture);
	}
};

struct IconMinimapConfig {
	float size_px = 18.0f;               // PARITY (icons I-13): a unit's minimap icon, as large as in the world view
	float big_px = 17.0f;                // PARITY (icons I-13): commanders and experimentals, as in the world view
	int refresh_hz = 5;                  // DESIGN (owner 2026-11-21): MiniMapRefreshRate this session; 0: the engine's choice
	template<class S> void Describe(S& s) {
		s.Field("size_px", size_px);
		s.Field("big_px", big_px);
		s.Field("refresh_hz", refresh_hz);
	}
};

// one atlas key "shape|glyph|n|dbl": per detail level 0..4 its square cell { x, y, side } in the icon atlas
struct IconAtlasEntry {
	std::string key;
	float l0[3] = {0.0f, 0.0f, 0.0f};
	float l1[3] = {0.0f, 0.0f, 0.0f};
	float l2[3] = {0.0f, 0.0f, 0.0f};
	float l3[3] = {0.0f, 0.0f, 0.0f};
	float l4[3] = {0.0f, 0.0f, 0.0f};
	template<class S> void Describe(S& s) {
		s.Field("key", key);
		s.Field("l0", l0);
		s.Field("l1", l1);
		s.Field("l2", l2);
		s.Field("l3", l3);
		s.Field("l4", l4);
	}
};

// a badge "b|name|level" or dot "d|name|1": { x, y, w, h, offset x, offset y, bake px }
struct IconBadgeEntry {
	std::string key;
	float cell[7] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
	template<class S> void Describe(S& s) {
		s.Field("key", key);
		s.Field("cell", cell);
	}
};

// the generated atlas (tools/ui/icons/build_atlas.py): no defaults, an empty atlas draws shapes only
struct IconAtlasConfig {
	float bake[5] = {10.0f, 14.0f, 20.0f, 32.0f, 64.0f};   // DESIGN (ICON-02): px of the 64-unit box at each detail level
	float icon_size[2] = {2048.0f, 1024.0f};               // DESIGN: the icon atlas, px
	float badge_size[2] = {512.0f, 128.0f};                // DESIGN: the badge atlas, px
	std::string fallback_key = "land|none|0|0";            // DESIGN: the key of a def whose own is not in the atlas
	std::vector<IconAtlasEntry> icons;
	std::vector<IconBadgeEntry> badges;
	template<class S> void Describe(S& s) {
		s.Field("bake", bake);
		s.Field("icon_size", icon_size);
		s.Field("badge_size", badge_size);
		s.Field("fallback_key", fallback_key);
		s.List("icons", icons, [](auto& o, IconAtlasEntry& e) { e.Describe(o); });
		s.List("badges", badges, [](auto& o, IconBadgeEntry& e) { e.Describe(o); });
	}
};

// data/kt1/icons.json (the atlas is its "atlas" object, generated from icon_atlas.lua)
struct IconConfig {
	IconSizeConfig sizes;
	IconStyleConfig style;
	IconViewConfig view;
	IconMinimapConfig minimap;
	IconAtlasConfig atlas;
	template<class S> void Describe(S& s) {
		s.Object("sizes", [this](auto& o) { sizes.Describe(o); });
		s.Object("style", [this](auto& o) { style.Describe(o); });
		s.Object("view", [this](auto& o) { view.Describe(o); });
		s.Object("minimap", [this](auto& o) { minimap.Describe(o); });
		s.Object("atlas", [this](auto& o) { atlas.Describe(o); });
	}
};

} // namespace KT1::Core::IconLexicon

#endif
