/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxFields: the look rules of strategic missiles and interceptors (replaces
// LuaUI/fx/strategic.lua). The widgets that draw and warn (gfx_strategic, gfx_tactical: step D17) stay Lua until then and
// keep their own copy; their native ports call these. Fed by the Strategic* events. Times are seconds here (the Lua
// counted frames). Engine-free.

#ifndef KT1_FIELD_STRATEGIC_H
#define KT1_FIELD_STRATEGIC_H

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Core/ViewSettings/CameraShake.h"

namespace KT1::FxFields {

// The distant marker stays a fixed pixel size. Reduced motion keeps the halo steady.
inline float MarkerGlow(float seconds, bool reduced) {
	constexpr float MID = 0.08f, AMPLITUDE = 0.07f, HALF_TURN = 3.14159265f;  // PARITY:19-057 two-second cycle
	return reduced ? MID : MID - AMPLITUDE * std::cos(HALF_TURN * seconds);
}
inline bool ShowMarker(int zoom, bool overview, bool active, bool visible) {
	constexpr int FIRST = 4;   // DESIGN: the first level beyond the tactical model
	return active && visible && (overview || zoom >= FIRST);
}

struct StrategicLookConfig {          // "strategic"
	std::string warn_own = "Strategic missile launched";          // DESIGN
	std::string warn_enemy = "Nuclear launch detected";           // DESIGN
	std::string warn_spectator = "Nuclear launch detected: %s";   // DESIGN
	std::string warn_intercepted = "Strategic missile intercepted";   // DESIGN
	std::string alert_kind = "nuclear_launch";                    // DESIGN: the sound cue alert kinds
	std::string alert_kind_own = "strategic_launch";              // DESIGN
	std::string alert_kind_intercept = "nuclear_intercept";       // DESIGN
	float ping_life = 10.0f;          // DESIGN: MISSILE_DEFENCE brief 2026-11-10 s5
	float ping_merge_dist = 80.0f;    // DESIGN: elmos (10 map units)
	float ping_merge_s = 8.0f;        // DESIGN
	float edge_life = 4.0f;           // DESIGN
	float climb_s = 2.0f;             // DESIGN: straight up before the arc
	float climb_height = 700.0f;      // DESIGN
	float apex_factor = 0.22f;        // DESIGN
	float apex_max = 2400.0f;         // DESIGN
	// the drawn flight in seconds and elmos, not shares of it (owner bug nuke speed 2026-12-19: a share-based cruise flew 78% of the
	// way in 12% of the time). PARITY: the original's strategic missile script and blueprint (MaxSpeed 30, Acceleration 3 a second).
	float rise_s = 7.5f;              // PARITY: straight up for three 2.5 s waits before it tracks the target
	float rise_height = 675.0f;       // PARITY: 3 map units a second squared for 7.5 s (84 map units)
	float turn_s = 2.0f;              // PARITY: a 47.4 degree a second turn for 2 s, about a quarter turn
	float turn_radius = 240.0f;       // PARITY: about 25 map units a second over that turn (30 map units)
	float cruise_speed = 240.0f;      // PARITY: MaxSpeed 30 map units a second (elmos a second); the straight drop after the dive turn
	float dive_radius = 256.0f;       // PARITY: it turns down within 32 map units of the target
	float dive_turn_s = 1.8f;         // PARITY: a quarter turn at 50 degrees a second
	float trail_stages[3] = {0.0f, 2.6f, 5.2f};   // DESIGN: seconds after liftoff
	float intercept_lead_s = 1.5f;    // DESIGN
	float interceptor_climb = 220.0f; // DESIGN
	float interceptor_climb_s = 0.667f;   // DESIGN
	float min_liftoff_s = 0.5f;       // DESIGN
	bool prep_glow = true;            // DESIGN
	float trail_life = 3.0f;          // DESIGN
	float flash_time = 0.9f;          // DESIGN
	float flash_radius = 1400.0f;     // DESIGN
	float ring_time = 2.6f;           // DESIGN
	float ring_radius = 1600.0f;      // DESIGN: a silo's outer ring wins
	float cloud_time = 9.0f;          // DESIGN
	float cloud_height = 900.0f;      // DESIGN
	float cloud_width = 420.0f;       // DESIGN
	float crater_life = 150.0f;       // DESIGN
	float crater_fade = 20.0f;        // DESIGN
	float crater_radius_share = 0.45f;    // DESIGN
	float shake_time = 1.6f;          // DESIGN
	float shake_amp = 28.0f;          // DESIGN
	float shake_reach = 4500.0f;      // DESIGN
	float burst_time = 1.2f;          // DESIGN
	float burst_radius = 320.0f;      // DESIGN
	template<class S> void Describe(S& s) {
		s.Field("warn_own", warn_own);
		s.Field("warn_enemy", warn_enemy);
		s.Field("warn_spectator", warn_spectator);
		s.Field("warn_intercepted", warn_intercepted);
		s.Field("alert_kind", alert_kind);
		s.Field("alert_kind_own", alert_kind_own);
		s.Field("alert_kind_intercept", alert_kind_intercept);
		s.Field("ping_life", ping_life);
		s.Field("ping_merge_dist", ping_merge_dist);
		s.Field("ping_merge_s", ping_merge_s);
		s.Field("edge_life", edge_life);
		s.Field("climb_s", climb_s);
		s.Field("climb_height", climb_height);
		s.Field("apex_factor", apex_factor);
		s.Field("apex_max", apex_max);
		s.Field("rise_s", rise_s);
		s.Field("rise_height", rise_height);
		s.Field("turn_s", turn_s);
		s.Field("turn_radius", turn_radius);
		s.Field("cruise_speed", cruise_speed);
		s.Field("dive_radius", dive_radius);
		s.Field("dive_turn_s", dive_turn_s);
		s.Field("trail_stages", trail_stages);
		s.Field("intercept_lead_s", intercept_lead_s);
		s.Field("interceptor_climb", interceptor_climb);
		s.Field("interceptor_climb_s", interceptor_climb_s);
		s.Field("min_liftoff_s", min_liftoff_s);
		s.Field("prep_glow", prep_glow);
		s.Field("trail_life", trail_life);
		s.Field("flash_time", flash_time);
		s.Field("flash_radius", flash_radius);
		s.Field("ring_time", ring_time);
		s.Field("ring_radius", ring_radius);
		s.Field("cloud_time", cloud_time);
		s.Field("cloud_height", cloud_height);
		s.Field("cloud_width", cloud_width);
		s.Field("crater_life", crater_life);
		s.Field("crater_fade", crater_fade);
		s.Field("crater_radius_share", crater_radius_share);
		s.Field("shake_time", shake_time);
		s.Field("shake_amp", shake_amp);
		s.Field("shake_reach", shake_reach);
		s.Field("burst_time", burst_time);
		s.Field("burst_radius", burst_radius);
	}
};

enum class StrategicEffect : uint8_t { Warning, Marker, Missile, Prep, Launch, Trail, Flash, Ring, Cloud, Crater, Shake, Burst };
enum class Viewer : uint8_t { Own, Enemy, Spectator };

struct EffectSwitches { bool particles = true, lights = true, decals = true, shake = true, reduceMotion = false; };

struct MapPing { float x = 0.0f, z = 0.0f; const char* label = ""; };
struct Warning {
	bool on = false;                  // false: none (a tactical missile has no global warning)
	Viewer relation = Viewer::Enemy;
	std::string text, sound;
	float at = 0.0f;                  // seconds
	MapPing pings[2];
	int32_t pingCount = 0;
	bool edge = false;                // flash the minimap border: no position to show
	bool row = true;                  // an alert row; false: the voice alone (ui-scan UI25)
};
struct RecentPing { float x = 0.0f, z = 0.0f, time = 0.0f; int32_t team = 0; };

struct FlightPlan {                   // seconds
	float order = 0.0f, liftoff = 0.0f, hit = 0.0f, ends = 0.0f;
	bool intercepted = false;
	float intercept = 0.0f, interceptorStart = 0.0f;
};
// the engine's own lights at a silo launch and on the missile, per warhead class: red, green, blue and strength (0: off)
struct LaunchGlow {
	float wait[4] = {1.0f, 0.45f, 0.15f, 1.0f};   // DESIGN: the pulsing ground disc between the order and the lift-off
	float ring[4] = {1.0f, 0.7f, 0.4f, 1.0f};     // DESIGN: the ground ring at the lift-off
	float lift[4] = {1.0f, 0.75f, 0.45f, 1.0f};   // DESIGN: the glow at the lift-off
	float head[4] = {1.0f, 0.97f, 0.92f, 1.0f};   // DESIGN: the missile's head; its white core takes the strength only
};
// the parts of a launch effect: layers from the order (vapour in the open silo) and layers from the lift-off
enum class LaunchPart : uint8_t { Order, Liftoff };
// is this part to be started now? The order's part is dropped once the missile has left (a match loaded or seen late)
bool PartDue(const FlightPlan& plan, LaunchPart part, float now);

enum class FlightPhase : uint8_t { None, Climb, Arc };
struct FlightPoint { FlightPhase phase = FlightPhase::None; Core::Fx::Vec3 pos; float share = 0.0f; };

struct GroundAt { void* ctx = nullptr; float (*height)(void* ctx, float x, float z) = nullptr; };

bool Allowed(StrategicEffect effect, const EffectSwitches& switches);
Viewer ViewerOf(int32_t allyTeam, int32_t viewerAllyTeam, bool spectatorFullView);
// enemyRow: the option enemynukewarn. Off, an enemy hears the voice alone, with no row and no border, as the original
// (lua.nx2:lua/ui/game/nukelaunchping.lua DoNukePing skips a launch that carries no location; ui-scan PNG-024)
// PARITY: given when the missile leaves, not at the order: the original warns once the projectile exists
// (lua.nx2:lua/sim/weapons/DefaultProjectileWeapon.lua:1094-1101), so a launcher that dies first gives none
Warning LaunchWarning(const StrategicLookConfig& c, const Core::Fx::StrategicLaunch& e, Viewer viewer,
	const char* teamName, float stepSeconds, bool enemyRow = false);
Warning InterceptWarning(const StrategicLookConfig& c, const Core::Fx::StrategicLaunch& e, Viewer viewer,
	bool involvedAlly, bool seesIntercept, float x, float z, float stepSeconds);
bool MergePing(const StrategicLookConfig& c, std::vector<RecentPing>& recent, float x, float z, int32_t team, float now);
FlightPlan PlanFlight(const StrategicLookConfig& c, const Core::Fx::StrategicLaunch& e, float stepSeconds);
FlightPoint MissileAt(const StrategicLookConfig& c, const Core::Fx::StrategicLaunch& e, const FlightPlan& plan, float now,
	const GroundAt& ground);
// where a launch effect sits: on the ground; over the sea floor, at the launcher's tube. known: the tube's height is told
float LaunchHeight(float ground, bool known, float tube);
// what its ground light lies on: the ground; at sea the surface, or a submerged launcher's own depth
float LaunchFloor(float ground, bool known, float tube);
int32_t TrailStage(const StrategicLookConfig& c, const FlightPlan& plan, float now);
void SimMissileAt(const Core::Fx::StrategicLaunch& e, float now, float stepSeconds, float& x, float& z);
// where a real interceptor is drawn: from its simulated place toward the drawn missile as it closes
Core::Fx::Vec3 InterceptorDrawn(const StrategicLookConfig& c, const Core::Fx::StrategicLaunch& e, const FlightPlan& plan,
	float ix, float iz, float startDistance, float age, float now, float stepSeconds, const GroundAt& ground,
	const float* simMissile = nullptr,    // x, z of a missile that flies its own path; none: SimMissileAt
	const Core::Fx::Vec3* tube = nullptr,    // its tube less the simulated start on the ground: drawn from there, and off by nothing once it has climbed or arrived
	const Core::Fx::Vec3* way = nullptr);    // along the tube: it climbs that way at first, and bends onto its path; none: straight up
// a launcher with more tubes than its one muzzle fires them in turn, as a look: tube `shot` (0: the muzzle) off the muzzle.
// more: to the side and ahead of the muzzle, a pair for each further tube (gamedata/fx_largelook "tubes")
Core::Fx::Vec3 TubeOff(const std::vector<float>& more, int shot, float frontX, float frontZ);
FlightPoint InterceptorAt(const FlightPlan& plan, const Core::Fx::Vec3& from, const Core::Fx::Vec3& meet, float now);
float ShakeAt(float distance, float age, float amplitude, float reach, float time, bool linear = false);
bool StrategicOffset(const Core::ViewSettings::Shake& event, const Core::Fx::Vec3& eye, float now, bool ortho, float strength, Core::Fx::Vec3& offset);

} // namespace KT1::FxFields

#endif
