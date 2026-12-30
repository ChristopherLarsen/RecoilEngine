/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: build sites as the player's preview knows them (snap, refusal, builders' reach), the local build settings, and the
// drawing of a site, for HudPlacement and HudBuildSites. Deposits come from the running map's own file.

#ifndef KT1_HOST_HUD_SITES_H
#define KT1_HOST_HUD_SITES_H

#include "Game/KT1/Core/HudPlacement/Place.h"
#include "Game/KT1/Core/HudPlacement/SiteOrders.h"
#include "Game/KT1/Core/Placement/DepositCells.h"
#include "HudUnitReads.h"

#include <map>
#include <optional>

namespace KT1::HudSites {

namespace P = Core::HudPlacement;

struct Site {
	float x = 0, y = 0, z = 0;
	int def = 0, facing = 0;
	P::Verdict verdict = {};
};

bool HasBuildingPlate(int def);
P::Size Footprint(int def, int facing);
P::Size PlaceSize(int def, int facing);
P::Size SkirtSize(int def, int facing);
P::Point SiteCentre(int def, float x, float z, int facing);      // of both, for a structure at (x, z)
P::Size Pitch(int def, int facing, float gap);
const std::vector<Core::Placement::Deposit>& Points();          // the map's deposits
float Cell();                                                   // the build grid (gamedata/place_values), 16 without
Site Snap(int def, float x, float z, int facing);               // BLD-001 v12 R10
bool CanBuild(int builder, int def);                            // live site command, enabled on this builder
enum class CheckMode { Preview, Queued };
void AddSite(P::SiteGrid& grid, int def, int facing, float x, float z);   // a queued building's room, as the check reads it
void Reserve(std::vector<Site>& sites);
// What the selection can build and the sites it has queued, each read once, at the first site that needs it: one for all the sites of
// one drag step. Keep it no longer than that.
struct Selected {
	std::map<int, bool> builds;              // by def
	std::optional<P::SiteGrid> queued;
};
P::Verdict Check(lua_State* L, const Site& site, Selected& selected, CheckMode mode = CheckMode::Preview);   // BLD-004 v3 R6
std::vector<P::Builder> Reach(lua_State* L, int def);           // selected builders able to place this kind
std::vector<int> Builders(lua_State* L);                        // the selected units that build

int Facing();
void SetFacing(int facing);
int Spacing();
std::string ColourOf(const std::string& path, const std::string& key);   // a cursor colour file's value; empty: none

std::optional<HudUnits::Spot> Place(lua_State* L, int unit);    // Spring.GetUnitPosition
std::optional<HudUnits::Spot> LinePlace(lua_State* L, int unit);   // the same for a line drawn each frame: blended between steps at another rate than 30
struct Structure { int unit = 0, def = 0, facing = 0; float x = 0, z = 0; bool mobile = false; };
std::vector<Structure> OwnInView(lua_State* L);                 // own structures and surface units visible for skirt previews
int Started(lua_State* L, const Site& site);                    // my unfinished unit of the site's kind on it, -1: none
int Standing(lua_State* L, const Site& site);                   // my unit of the site's kind on it, finished or not, -1: none
struct Screen { float x = 0, y = 0; };
Screen OnScreen(float x, float y, float z);                     // Spring.WorldToScreenCoords

// drawing, inside Lua's world and screen draw call-ins
float DrawHeight(int def, float x, float z);                    // where the site's model stands: the water surface, or the floor for a sea-bed structure
void DrawModel(const Site& site, const P::Colour& colour, float scale = 1.0f);
void DrawOutline(float x, float z, P::Size size, P::Look look);
void DrawSiteIcon(float x, float y, float z, float size);       // owner 2026-12-19: the queued-site wrench, facing the camera
void DrawLine(const P::Colour& colour, float width, const HudUnits::Spot& a, const HudUnits::Spot& b);
void DrawLabel(const std::string& text, float x, float y, float size, const P::Colour& colour);   // gl.Text(..., "co")
void DrawEnd();                                                 // the state the widgets leave

} // namespace KT1::HudSites

#endif
