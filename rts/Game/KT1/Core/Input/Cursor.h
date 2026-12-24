/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Which cursor the pointer shows and what an armed order takes (LuaUI/lib/cursor_rules.lua, hover_rules.lua, shot_predict.lua),
// and the selection reticle's shape (LuaUI/config/reticle.lua). No engine include.

#ifndef KT1_CORE_INPUT_CURSOR_H
#define KT1_CORE_INPUT_CURSOR_H

#include "Game/KT1/Core/HudKit/UnitText.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <optional>
#include <string>

namespace KT1::Core::Input {

enum class HoverKind { None, Unit, Contact, Feature };

// 19-071: reclaim is not taken with the camera this high over the ground (UI-143 v5 F); the cursor shows it unavailable and a
// reclaim order given there is dropped, as in the original
constexpr float RECLAIM_FAR_ZOOM = 150.0f;   // PARITY:19-071 CanIssueReclaimOrders, visible width in map units
inline bool ReclaimTooFar(float zoom) { return zoom >= RECLAIM_FAR_ZOOM; }
constexpr float RECLAIM_FAR_HEIGHT = 2600.0f;   // DESIGN: fallback for stock cameras without a width

struct HoverFacts { bool transported = false, fullView = false, allied = false, los = false, radar = false, cloaked = false; };
inline HoverKind Classify(const HoverFacts& f) {
	if (f.transported) return HoverKind::None;
	if (f.fullView || f.allied) return HoverKind::Unit;
	if (!f.los) return f.radar ? HoverKind::Contact : HoverKind::None;
	return f.cloaked ? HoverKind::None : HoverKind::Unit;
}
// the ray stopped at a shield's bubble: the ground point lies further than the slack from the shielded unit
inline bool BubbleOnly(float dx, float dz, float radius, float slack) { return dx * dx + dz * dz > radius * slack * (radius * slack); }

struct TargetFacts {
	HoverKind kind = HoverKind::None;
	bool allied = false;
	bool hasDef = false, repairable = false, reclaimable = false, capturable = false;   // of the unit's definition
	bool ecoReclaimable = true;           // eco_reclaimable is not "0"
	bool self = false, canLoad = false;
	bool airborne = false;                // DS-000163: finished and in the air, no reclaim
	bool own = false;                     // the unit is on my own team, not just allied
	bool featureReclaimable = false;
};
// A mixed selection may put an escort or an unupgraded unit first.
inline std::optional<int> OrderSource(const auto& selected, const auto& enabled) {
	for (const int id: selected) if (enabled(id)) return id;
	return std::nullopt;
}

struct OrderIds { int attack = 0, manualFire = 0, capture = 0, reclaim = 0, repair = 0, load = 0; };
// true, false ("not allowed"), nothing: the order does not target this
inline std::optional<bool> ValidTarget(int cmd, const OrderIds& c, const TargetFacts& t, bool unitOrder) {
	if (t.kind == HoverKind::None) return std::nullopt;
	if (cmd == c.attack && t.kind == HoverKind::Unit && t.allied) return false;   // UI-143-D
	if (cmd == c.attack || cmd == c.manualFire) {
		if (t.kind == HoverKind::Feature || (t.kind == HoverKind::Unit && t.allied)) return std::nullopt;
		return true;
	}
	if (t.kind == HoverKind::Contact) {
		if (cmd == c.capture || cmd == c.reclaim) return true;
		if (cmd == c.repair || cmd == c.load || unitOrder) return false;
		return std::nullopt;
	}
	const bool unit = t.kind == HoverKind::Unit;
	if (cmd == c.repair) return unit && t.allied && t.hasDef && t.repairable;
	if (cmd == c.reclaim) {
		if (!unit) return t.featureReclaimable;
		return !t.self && !t.airborne && t.hasDef && t.reclaimable && t.ecoReclaimable;
	}
	if (cmd == c.capture) return unit && t.hasDef && !t.allied && t.capturable;
	// PARITY: faf-re CWldSession.cpp:15579-15596 - transport modes need the hovered army to be the focus army; an ally's unit is refused
	if (cmd == c.load) return unit && t.own && t.canLoad;
	return unit && unitOrder ? std::optional<bool>(true) : std::nullopt;
}

// DS-000109 (PARITY:faf-re CWldSession right-click): over an enemy that cannot be attacked, a finished capturable unit takes
// Capture before Reclaim
inline bool RightClickCapture(bool canCapture, bool capturable, bool vetoed, bool beingBuilt) {
	return canCapture && capturable && !vetoed && !beingBuilt;
}

// PARITY:OR1e faf-re CWldSession.cpp:15578-15657: an engineer's plain right-click on a friendly unit. A unit going up is helped,
// but a factory or silo going up is guarded, as is every finished unit, damaged or not: the guard mends it first and stays.
enum class FriendClick { None, Repair, Load, Guard };
struct FriendFacts { bool beingBuilt = false, mobile = false, factoryOrSilo = false, canAssist = false, canRepair = false, canLoad = false, canGuard = false; };
inline FriendClick RightClickFriend(const FriendFacts& f) {
	if (f.canLoad) return FriendClick::Load;
	if (f.beingBuilt && f.canAssist && (f.mobile || !f.factoryOrSilo)) return FriendClick::Repair;
	if (f.canGuard) return FriendClick::Guard;
	return f.canAssist || f.canRepair ? FriendClick::Repair : FriendClick::None;
}

// the special shot's prediction (gamedata cmd_values shot)
struct ShotValues { float vsStructure = 0, vsCommand = 0, energyFraction = 0, energyPerDamage = 0, dmgMin = 0, dmgMax = 0, minStored = 0, radius = 0; };

// 17-068: each armed mode reads its own game data. A selection can include
// unrelated units. A larger radius from a different mode must not leak in.
enum class AimMode { None, Attack, Tactical, Strategic, Overcharge };
struct AimRings {
	float outer = 0, inner = 0;  // elmos
	void Include(AimMode mode, const HudKit::Def& d, const ShotValues* shot) {
		const auto radius = [&](const char* key) { return d.Number(key).value_or(0) * HudKit::ELMOS_PER_MU; };
		if (mode == AimMode::Overcharge) {
			if (shot && d.CommandUnit()) outer = std::max(outer, shot->radius * HudKit::ELMOS_PER_MU);
			return;
		}
		if (d.Param("spc_silo_manual") != "true") return;
		const auto kind = d.Param("spc_silo_kind");
		if (mode == AimMode::Tactical && kind == "tactical missile")
			outer = std::max(outer, radius("spc_silo_damage_radius"));
		if (mode == AimMode::Strategic && kind == "strategic missile") {
			inner = std::max(inner, radius("spc_silo_ring_inner_radius"));
			outer = std::max(outer, radius("spc_silo_ring_outer_radius"));
		}
	}
};
enum class ShotTarget { None, Structure, Command, Mobile };
inline const char* ShotCursor(const ShotValues* s, std::optional<float> energy, ShotTarget target, float health) {
	constexpr const char* UNKNOWN = "SpShotUnknown";
	if (s == nullptr || target == ShotTarget::None || !energy || !std::isfinite(*energy) || !std::isfinite(health) || health <= 0) return UNKNOWN;
	// ShotAllow rejects a new order below the threshold. The low-energy exception
	// at impact is for a shot that was already in flight.
	if (*energy < s->minStored) return "SpShotNokill";
	float amount = target == ShotTarget::Structure ? s->vsStructure : s->vsCommand;
	if (target == ShotTarget::Mobile) {
		if (!(s->energyPerDamage > 0)) return UNKNOWN;
		const float affordable = *energy * s->energyFraction / s->energyPerDamage;
		amount = std::max(s->dmgMin, std::min(s->dmgMax, std::min(health, affordable)));
	}
	return amount >= health ? "SpShotKill" : "SpShotNokill";
}

// PARITY (audit-order-cursors): the order the engine would give on a right-click over an unarmed hover names the cursor, as in the
// original's order-to-cursor map: capture, reclaim (unavailable when the camera is high), repair, guard, load and unload. The ids are
// the engine's: GUARD 25, REPAIR 40, LOAD_UNITS 75, LOAD_ONTO 76, UNLOAD_UNITS 80, RECLAIM 90, CAPTURE 130. Others (move, attack,
// patrol) are handled elsewhere; empty: no hover cursor.
inline std::string HoverOrderCursor(int cmd, bool reclaimFar) {
	switch (cmd) {
		case 25: return "guard";
		case 40: return "repair";
		case 75: case 76: return "load";
		case 80: return "unload";
		case 90: return reclaimFar ? "SpReclaimUnavailable" : "Reclaim";
		case 130: return "capture";
		default: return {};
	}
}

// PARITY:DS-000219 the option "Hold Alt to force attack move" (alt_to_force_attack_move): with units selected, Alt without Ctrl
// is attack-move wherever the pointer is, over units, wrecks and an armed order
inline bool ForcedFight(bool option, bool alt, bool ctrl, bool selection) { return option && alt && !ctrl && selection; }
// the armed order is put away while it holds and comes back after
struct ForcedHold {
	enum class Act { None, Clear, Restore };
	bool on = false;
	std::optional<int> held;
	Act Step(bool forced, std::optional<int> active) {
		if (forced == on) return Act::None;
		on = forced;
		if (on) {
			held = active;
			return held ? Act::Clear : Act::None;
		}
		return held ? Act::Restore : Act::None;   // held stays for the caller to arm
	}
};

// PARITY (UI2a): lua.nx2 lua/ui/controls/worldview.lua:378-405: with units selected and no order chosen, Alt shows the attack
// cursor where the right button would move and where it would give no order at all. The pointer only: the press is AltMove's.
// The engine answers Stop (0) where a selection that cannot move, e.g. a generator, has nothing to do: the original gives no order there.
inline bool NoOrder(std::optional<int> byDefault) { return byDefault.value_or(0) == 0; }
inline bool AltCursor(bool alt, bool ctrl, bool selection, bool noOrder, bool altMove) { return alt && !ctrl && (altMove || (selection && noOrder)); }

struct CursorFacts {
	std::string forced;
	std::string hoverOrder;               // HoverOrderCursor of the default order over an unarmed hover
	bool ping = false, middle = false, left = false, wpDrag = false, wpHover = false;
	std::optional<int> active;            // the armed order
	std::optional<bool> valid;
	std::string actionKind, shot;
	bool reclaimFar = false, groundAttack = false, alt = false, ctrl = false, altFight = false, hover = false, hostile = false, reclaim = false;
	bool forceFight = false;              // ForcedFight
	bool wpPatrol = false;                // 17-060, 17-160: show the order the drag or the click will produce
	bool move = false;                    // the default order is Move or Stop: the plain pointer
};
// the cursor's name; own kinds as "Sp..." or their kind, the engine's as they are; empty: left to the engine
inline std::string PickCursor(const CursorFacts& s) {
	if (!s.forced.empty()) return s.forced;
	if (s.ping) return "ping";
	if (s.middle) return "grab";
	if (s.wpDrag) return s.wpPatrol ? "Patrol" : "waypoint_drag";
	if (s.forceFight) return "Fight";
	if (s.wpPatrol && !s.left) return "Patrol";   // also with Move armed
	if (s.wpHover && !s.left && !s.active) return "waypoint_hover";
	if (s.active) {
		if (*s.active < 0) return {};
		if (s.valid == false) return "notallowed";
		if (s.reclaimFar) return "SpReclaimUnavailable";
		if (!s.shot.empty()) return s.shot;
		if (s.groundAttack) return "SpAttackGroundRed";
		return s.actionKind;
	}
	if (s.hostile && s.valid == false && !s.altFight) return "notallowed";
	if (s.hover && s.hostile) return "Attack";
	if (s.reclaim && !s.hover) return s.reclaimFar ? "SpReclaimUnavailable" : "Reclaim";
	if (!s.hoverOrder.empty()) return s.hoverOrder;
	// PARITY: lua.nx2 lua/ui/controls/worldview.lua:397-405: any other order first, then Alt shows the attack cursor; an
	// order to move names none, so the plain pointer stays. Shift changes nothing.
	if (s.alt && !s.ctrl && s.altFight) return "Attack";
	return s.move ? "Normal" : "";
}
// "attack_ground_red" -> "SpAttackGroundRed"
inline std::string CursorName(const std::string& kind) {
	std::string out = "Sp";
	bool upper = true;
	for (const char c: kind) {
		if (c == '_') upper = true;
		else {
			out += upper ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
			upper = false;
		}
	}
	return out;
}
// the sizes a hardware cursor takes unpadded
inline int CursorSize(float viewHeight, float scale) {
	constexpr float BASE = 40.0f, HEIGHT = 1080.0f;    // PLACEHOLDER (playtest): px at that height
	constexpr std::array<int, 3> SIZES{32, 48, 64};    // DESIGN
	const float want = BASE * (viewHeight / HEIGHT) * scale;
	int best = SIZES[0];
	for (const int s: SIZES) if (std::abs(static_cast<float>(s) - want) <= std::abs(static_cast<float>(best) - want)) best = s;
	return best;
}

// the selection reticle (all DESIGN, docs/ui/SELECTION-RETICLE.md)
struct Xz { float x = 0, z = 0; };
inline float ReticleHalf(int xsize, int zsize, float radius) {
	constexpr float LEAST = 6.0f, PAD = 1.15f, SHARE = 0.9f;                     // DESIGN: elmos, margins
	return std::max({LEAST, static_cast<float>(std::max(xsize, zsize)) * 2.0f * PAD, radius * SHARE});   // DESIGN: the def's sizes are half squares
}
inline float ReticleStroke(float half, float pixel = 0.0f) {
	constexpr float SHARE = 0.05f, LEAST = 0.6f, MOST = 3.5f;                    // DESIGN: elmos (owner 2026-12-09: half the old width, "they do look thick")
	// Keep the half-weight white line legible up to the icon handoff. Cap it before the corners fill in.
	constexpr float PIXELS = 1.5f;
	return std::max(std::clamp(half * SHARE, LEAST, MOST), std::min(half * 0.25f, pixel * PIXELS));
}
using Bracket = std::array<Xz, 4>;
inline Bracket ReticleBracket(float half, float sx, float sz) {
	constexpr float ARM = 0.5f, CHAMFER = 0.4f;                                  // DESIGN: shares
	const float arm = half * ARM, c = arm * CHAMFER;
	return {{{sx * (half - arm), sz * half}, {sx * (half - c), sz * half}, {sx * half, sz * (half - c)}, {sx * half, sz * (half - arm)}}};
}
// mitred offsets (a unit half-width) of a polyline's points
inline Bracket MitreOffsets(const Bracket& pts) {
	Bracket off;
	for (size_t i = 0; i < pts.size(); ++i) {
		const size_t a = i == 0 ? 0 : i - 1, b = i + 1 == pts.size() ? pts.size() - 2 : i;
		const Xz da{pts[a + 1].x - pts[a].x, pts[a + 1].z - pts[a].z}, db{pts[b + 1].x - pts[b].x, pts[b + 1].z - pts[b].z};
		const float la = std::hypot(da.x, da.z), lb = std::hypot(db.x, db.z);
		const Xz na{-da.z / la, da.x / la}, nb{-db.z / lb, db.x / lb};
		Xz m{na.x + nb.x, na.z + nb.z};
		const float lm = std::hypot(m.x, m.z);
		m = {m.x / lm, m.z / lm};
		const float k = 1.0f / (m.x * na.x + m.z * na.z);
		off[i] = {m.x * k, m.z * k};
	}
	return off;
}

} // namespace KT1::Core::Input

#endif
