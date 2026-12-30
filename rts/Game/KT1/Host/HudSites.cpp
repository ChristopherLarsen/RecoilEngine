/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudSites.h"
#include "Game/KT1/Core/HudMarks/MarkHeight.h"
#include "Game/KT1/Core/HudPlacement/SiteOrders.h"

#include "Game/KT1/Core/Placement/PlacementRules.h"
#include "Game/KT1/Core/Placement/PlacementKinds.h"
#include "Game/KT1/Core/Projectiles/EffectRate.h"
#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/Placement/PlacementApi.h"
#include "DrawShape.h"
#include "Fakes.h"
#include "HudData.h"
#include "HudMatchReads.h"

#include "Game/Camera.h"
#include "Game/GameHelper.h"
#include "Game/GameSetup.h"
#include "Game/GlobalUnsynced.h"
#include "Game/UI/GuiHandler.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Map/ReadMap.h"
#include "Rendering/Fonts/glFont.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Textures/NamedTextures.h"
#include "Sim/Features/Feature.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Units/BuildInfo.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/FileSystem/FileHandler.h"

#include <algorithm>
#include <cstdlib>
#include <set>
#include <tuple>

namespace KT1::HudSites {
namespace {

namespace C = Core::Placement;
constexpr float REACH = 96.0f;            // PLACEHOLDER: elmos past a site searched for structures reaching into it
constexpr float PICK_TOL = 2.0f;          // DESIGN: elmos of slack around a deposit
constexpr float PULL_MIN_PX = 12.0f;       // PLACEHOLDER (leaf 17-025): pixels a deposit pulls an extractor at the nearest zoom
constexpr float PULL_MAX_PX = 40.0f;       // PLACEHOLDER (leaf 17-025): pixels it pulls at the farthest zoom
constexpr float PULL_ZOOM_FAR = 4000.0f;   // PLACEHOLDER (leaf 17-025): camera height in elmos that counts as farthest zoom
constexpr float HALF = 0.5f;              // DESIGN: halves
constexpr float HALF_SQUARE = 4.0f;       // REQ OUT-0001: elmos of half a footprint square
constexpr float SQUARE = 8.0f;            // REQ OUT-0001
constexpr float CELL = 16.0f;             // PLACEHOLDER: the build grid without the table
constexpr float DEPOSIT_MARGIN = 64.0f;   // DESIGN: elmos around a deposit searched for its structure
constexpr float QUARTER = 90.0f;          // DESIGN: degrees
constexpr float LINE_PX = 3.0f;           // PARITY o BVI-03
constexpr float LIFT = 1.0f;              // DESIGN: elmos

const UnitDef* Def(int id) { return unitDefHandler == nullptr ? nullptr : unitDefHandler->GetUnitDefByID(id); }
bool Is(int def, const char* key) {
	const auto* d = HudUnits::Find(def);
	return d != nullptr && d->Param(key) == "1";
}
bool NeedsPoint(int def) { return Is(def, "eco_needs_point"); }
bool NeedsHydrocarbon(int def) { return !NeedsPoint(def) && Is(def, "eco_needs_hydrocarbon"); }
C::Half HalfOf(P::Size s) { return {s.w * HALF, s.h * HALF}; }

struct MapDeposits {
	std::vector<C::Deposit> mass, hydrocarbon;
};
// the map's deposits, read once a match; hydrocarbon spots as the match rules read them (MapOverlay and m2)
const MapDeposits& Deposits() {
	static MapDeposits points;
	static const void* match = nullptr;
	static std::string map;
	const void* now = unitDefHandler->GetUnitDefsVec().data();
	if (match == now && map == gameSetup->mapName) return points;   // the menu's map, reloaded into the match, can leave the same defs address
	match = now;
	map = gameSetup->mapName;
	points = {};
	points.mass = MatchFacts::MapPoints();
	points.hydrocarbon = MatchFacts::MapHydroPoints();
	return points;
}

struct Near { const CUnit* unit; float3 at; };
// Spring.GetUnitsInRectangle: what the viewer sees, at the place it sees it
std::vector<Near> UnitsIn(lua_State* L, const C::Rect& r) {
	const int ally = CLuaHandle::GetHandleReadAllyTeam(L);
	const bool full = CLuaHandle::GetHandleFullRead(L);
	float3 mins(r.x1, 0.0f, r.z1), maxs(r.x2, 0.0f, r.z2);
	if (!full) {
		const float error = losHandler->GetAllyTeamRadarErrorSize(ally);
		mins -= float3(error, 0.0f, error);
		maxs += float3(error, 0.0f, error);
	}
	QuadFieldQuery query;
	quadField.GetUnitsExact(query, mins, maxs);
	std::vector<Near> out;
	for (const auto* unit: *query.units) {
		if (Fakes::Is(unit)) continue;     // DS-000182: intel's false contacts stand on no site
		if (!LuaUtils::IsAllyUnit(L, unit) && !LuaUtils::IsUnitVisible(L, unit)) continue;
		const bool allied = LuaUtils::IsAllyUnit(L, unit);
		const float3 error = allied ? float3() : unit->GetLuaErrorVector(ally, full);
		const float3 mid = unit->midPos + error;
		if (mid.x < r.x1 || mid.x > r.x2 || mid.z < r.z1 || mid.z > r.z2) continue;
		out.push_back({unit, unit->pos + error});
	}
	return out;
}
bool Props(lua_State* L, const C::Rect& r) {
	QuadFieldQuery query;
	quadField.GetFeaturesExact(query, float3(r.x1, 0.0f, r.z1), float3(r.x2, 0.0f, r.z2));
	for (const auto* f: *query.features) if (LuaUtils::IsFeatureVisible(L, f)) return true;
	return false;
}

// leaf 17-203: the sites of the selected builders' build orders
P::SiteGrid QueuedSites(lua_State* L) {
	constexpr size_t FACING = 3;          // DESIGN: x, y, z, then the facing
	P::SiteGrid out;
	std::set<std::tuple<int, int, float, float>> seen;   // the builders of a group share their orders
	for (const int u: HudMatch::Selection()) {
		const auto* known = HudUnits::Of(L, u);
		if (known == nullptr || !known->builder || known->factory) continue;
		for (const auto& o: HudUnits::Orders(L, u)) {
			if (o.id >= 0 || o.params.size() < FACING || Def(-o.id) == nullptr) continue;
			const int facing = o.params.size() > FACING ? static_cast<int>(o.params[FACING]) : 0;
			if (!seen.insert({o.id, facing, o.params[0], o.params[2]}).second) continue;
			AddSite(out, -o.id, facing, o.params[0], o.params[2]);
		}
	}
	return out;
}

} // namespace

static C::Rect SiteRect(int def, int facing, float x, float z) {
	const auto at = SiteCentre(def, x, z, facing);
	return C::Around(at.x, at.z, HalfOf(PlaceSize(def, facing)));
}
void AddSite(P::SiteGrid& grid, int def, int facing, float x, float z) {
	if (Def(def) == nullptr) return;
	grid.Add(C::Around(x, z, HalfOf(Footprint(def, facing))), SiteRect(def, facing, x, z));
}

bool CanBuild(int builder, int def) {
	const auto* unit = unitHandler.GetUnit(builder);
	if (unit == nullptr || unit->team != gu->myTeam || HudUnits::ProductionLocked(builder) || !unit->unitDef->IsBuilderUnit() || unit->unitDef->IsFactoryUnit()) return false;
	for (const auto* command: unit->commandAI->GetPossibleCommands())
		if (command->id == -def && !command->disabled) return true;
	return false;
}

bool HasBuildingPlate(int def) {
	const UnitDef* ud = Def(def);
	return ud && ud->decalDef.useGroundDecal && !ud->decalDef.groundDecalTypeName.empty();
}

P::Size Footprint(int def, int facing) {
	const auto* d = Def(def);
	return d == nullptr ? P::Size{} : P::Footprint(d->xsize, d->zsize, facing);
}
static P::Size Sized(int def, int facing, P::Size (*fn)(const HudUnits::Def&, int, int, int)) {
	const auto* d = Def(def);
	const auto* k = HudUnits::Find(def);
	return d == nullptr || k == nullptr ? P::Size{} : fn(*k, d->xsize, d->zsize, facing);
}
P::Size PlaceSize(int def, int facing) { return Sized(def, facing, P::Place); }
P::Size SkirtSize(int def, int facing) { return Sized(def, facing, P::Skirt); }
P::Point SiteCentre(int def, float x, float z, int facing) {
	const auto* k = HudUnits::Find(def);
	return k == nullptr ? P::Point{x, z} : P::SiteCentre(*k, x, z, facing);
}
P::Size Pitch(int def, int facing, float gap) {
	const auto* d = Def(def);
	const auto* k = HudUnits::Find(def);
	return d == nullptr || k == nullptr ? P::Size{1.0f, 1.0f} : P::Pitch(*k, d->xsize, d->zsize, facing, gap);
}
float Cell() {
	const auto* table = HudData::Table("gamedata/place_values");
	const auto* cell = table == nullptr ? nullptr : table->Find("cell_elmos");
	return cell == nullptr ? CELL : std::strtof(cell->text.c_str(), nullptr);
}

// leaf 17-025: the deposit nearest the cursor on screen, if within a pixel tolerance that grows with the camera's height; -1: none
static int PulledDeposit(const std::vector<C::Deposit>& all, float x, float z, float cell) {
	const float zoom = std::clamp(camera->GetPos().y / PULL_ZOOM_FAR, 0.0f, 1.0f);
	const float tol = PULL_MIN_PX + (PULL_MAX_PX - PULL_MIN_PX) * zoom;
	const auto from = OnScreen(x, HudUnits::Height(x, z), z);
	int best = -1;
	float least = tol * tol;
	for (size_t k = 0; k < all.size(); ++k) {
		const auto r = C::DepositRect(all[k], cell);
		const float cx = (r.x1 + r.x2) * HALF, cz = (r.z1 + r.z2) * HALF;
		const auto at = OnScreen(cx, HudUnits::Height(cx, cz), cz);
		const float d = (at.x - from.x) * (at.x - from.x) + (at.y - from.y) * (at.y - from.y);
		if (d < least) { least = d; best = static_cast<int>(k); }
	}
	return best;
}

Site Snap(int def, float x, float z, int facing) {
	const float cell = Cell();
	const bool point = NeedsPoint(def), hydro = NeedsHydrocarbon(def);
	const bool fine = Is(def, "supcom_footprint_squares");
	Site out{x, 0.0f, z, def, facing};
	if (point || hydro) {                                                             // gamedata/deposit_cells.lua Place
		const auto& all = hydro ? Deposits().hydrocarbon : Deposits().mass;
		int k = C::OnCell(all, x, z, cell, PICK_TOL);
		if (k < 0) k = PulledDeposit(all, x, z, cell);                                // leaf 17-025: the pixel pull
		if (k >= 0) {
			const auto r = C::DepositRect(all[k], cell);
			x = (r.x1 + r.x2) * HALF;
			z = (r.z1 + r.z2) * HALF;
		}
	}
	const auto* d = Def(def);
	C::SnapKind(x, z, d == nullptr ? 0 : d->xsize, d == nullptr ? 0 : d->zsize, facing, cell, fine, out.x, out.z);   // the ghost stands where the rule and the engine build
	out.y = HudUnits::Height(out.x, out.z);
	return out;
}

void Reserve(std::vector<Site>& sites) {
	if (sites.size() < 2) return;
	P::Reservations kept;
	for (Site& s : sites) {
		if (!s.verdict.reason.empty()) continue;
		const auto block = C::Around(s.x, s.z, HalfOf(Footprint(s.def, s.facing)));
		const auto place = SiteRect(s.def, s.facing, s.x, s.z);
		if (!kept.Keep(block, place)) s.verdict.reason = "overlaps structure";
	}
}

P::Verdict Check(lua_State* L, const Site& s, Selected& selected, CheckMode mode) {
	const auto* def = Def(s.def);
	P::Found f;
	if (def == nullptr) return {};
	// Already-issued sites may be shown with a different selection. They
	// must not reject themselves as duplicate orders.
	if (mode == CheckMode::Preview) {
		const auto [at, fresh] = selected.builds.try_emplace(s.def, false);
		if (fresh) {
			const auto selection = HudMatch::Selection();
			at->second = std::any_of(selection.begin(), selection.end(), [&](int u) { return CanBuild(u, s.def); });
		}
		f.listed = at->second;
	}
	const auto site = C::Around(s.x, s.z, HalfOf(Footprint(s.def, s.facing))), place = SiteRect(s.def, s.facing, s.x, s.z);
	f.outside = site.x1 < 0.0f || site.z1 < 0.0f || site.x2 > static_cast<float>(mapDims.mapx) * SQUARE || site.z2 > static_cast<float>(mapDims.mapy) * SQUARE;
	if (f.listed && !f.outside) f.ground = Placement::GroundRefusal(s.def, s.x, s.z, s.facing);   // BLD-002 v3: the answer the order gets
	if (!f.listed || f.outside || !f.ground.empty()) return P::Judge(f);
	BuildInfo info;
	info.buildFacing = s.facing;
	info.def = def;
	info.pos = float3(s.x, s.y, s.z);
	info.pos = CGameHelper::Pos2BuildPos(info, false);
	CFeature* feature = nullptr;
	f.blocked = CGameHelper::TestUnitBuildSquare(info, feature, CLuaHandle::GetHandleReadAllyTeam(L), false) == CGameHelper::BUILDSQUARE_BLOCKED;
	const int mine = gu->myAllyTeam;
	for (const auto& [unit, at]: UnitsIn(L, {place.x1 - REACH, place.z1 - REACH, place.x2 + REACH, place.z2 + REACH})) {
		constexpr unsigned short TYPED = LOS_PREVLOS | LOS_CONTRADAR;
		const auto los = unit->losStatus[mine];
		const bool own = unit->allyteam == mine;
		if (!own && (los & LOS_INLOS) == 0 && (los & TYPED) != TYPED) continue;
		const auto* d = HudUnits::Of(L, unit->id);
		if (d != nullptr && C::StructureOnSite((!d->canMove && !d->canFly) || d->Placed(), d->Placed(),
				unit->beingBuilt && unit->buildProgress < 1)) {
			const bool seen = LuaUtils::IsAllyUnit(L, unit) || LuaUtils::IsUnitInLos(L, unit);
			const int facing = seen ? static_cast<int>(unit->buildFacing) : 0;
			f.structure = f.structure || C::SiteClash(site, place, C::Around(at.x, at.z, HalfOf(Footprint(d->id, facing))),
				SiteRect(d->id, facing, at.x, at.z));
		} else if (at.x > place.x1 && at.x < place.x2 && at.z > place.z1 && at.z < place.z2) (own ? f.unit : f.foe) = true;
	}
	f.prop = Props(L, {place.x1 + 1.0f, place.z1 + 1.0f, place.x2 - 1.0f, place.z2 - 1.0f});   // DESIGN: touching edges are outside
	if (f.blocked && !f.structure && !f.prop) {
		for (float x = site.x1 + HALF_SQUARE; x <= site.x2 - HALF_SQUARE; x += SQUARE)
			for (float z = site.z1 + HALF_SQUARE; z <= site.z2 - HALF_SQUARE; z += SQUARE) f.wet = f.wet || HudUnits::Height(x, z) < 0.0f;
		f.water = def->floatOnWater || def->minWaterDepth > 0.0f;
	}
	f.needsPoint = NeedsPoint(s.def) || NeedsHydrocarbon(s.def);
	f.deposit = !f.needsPoint || C::Find(NeedsHydrocarbon(s.def) ? Deposits().hydrocarbon : Deposits().mass, site, Cell()) >= 0;
	f.onDeposit = !f.needsPoint && (C::SkirtOver(Deposits().mass, place, Cell(), C::MASS_SQUARES)
		|| C::SkirtOver(Deposits().hydrocarbon, place, Cell(), C::HYDRO_SQUARES));
	auto verdict = P::Judge(f);
	// leaf 17-203: a site already queued by a selected builder is not free (the ghost shows invalid over it)
	if (mode == CheckMode::Preview && verdict.reason.empty()) {
		if (!selected.queued) selected.queued = QueuedSites(L);
		if (selected.queued->Clash(site, place)) verdict.reason = "already queued";
	}
	return verdict;
}

std::vector<P::Builder> Reach(lua_State* L, int def) {
	std::vector<P::Builder> out;
	for (const int u: HudMatch::Selection()) {
		const auto* known = HudUnits::Of(L, u);
		if (known == nullptr || !CanBuild(u, def)) continue;
		const float r = Def(known->id)->buildDistance;
		const auto at = Place(L, u);
		if (r > 0.0f && at) out.push_back({at->x, at->z, r, known->canMove || known->canFly});
	}
	return out;
}
std::vector<int> Builders(lua_State* L) {
	std::vector<int> out;
	for (const int u: HudMatch::Selection()) if (const auto* d = HudUnits::Of(L, u); d != nullptr && d->builder) out.push_back(u);
	return out;
}

const std::vector<C::Deposit>& Points() { return Deposits().mass; }

int Facing() { return guihandler == nullptr ? 0 : guihandler->buildFacing; }
void SetFacing(int facing) { if (guihandler != nullptr) guihandler->SetBuildFacing(facing); }
int Spacing() { return guihandler == nullptr ? 0 : guihandler->buildSpacing; }
std::string ColourOf(const std::string& path, const std::string& key) {
	CFileHandler file(path, SPRING_VFS_ALL);
	std::string text;
	if (!file.FileExists() || !file.LoadStringData(text)) return {};
	const auto at = text.find(key);
	if (at == std::string::npos) return {};
	const auto from = text.find_first_of("0123456789", at + key.size());
	if (from == std::string::npos) return {};
	return text.substr(from, text.find_first_not_of("0123456789. \t", from) - from);
}

std::optional<HudUnits::Spot> Place(lua_State* L, int id) {
	const auto* unit = unitHandler.GetUnit(id);
	if (unit == nullptr) return std::nullopt;
	const bool allied = LuaUtils::IsAllyUnit(L, unit);
	if (!allied && !LuaUtils::IsUnitVisible(L, unit)) return std::nullopt;
	const float3 at = unit->pos + (allied ? float3() : unit->GetLuaErrorVector(CLuaHandle::GetHandleReadAllyTeam(L), CLuaHandle::GetHandleFullRead(L)));
	return HudUnits::Spot{at.x, at.y, at.z};
}
std::optional<HudUnits::Spot> LinePlace(lua_State* L, int id) {
	auto at = Place(L, id);
	if (Core::Projectiles::EffectRate::AtSet(GAME_SPEED) || !at) return at;
	const auto* unit = unitHandler.GetUnit(id);
	const float3 ahead = unit->drawPos - unit->pos;
	return HudUnits::Spot{at->x + ahead.x, at->y + ahead.y, at->z + ahead.z};
}
std::vector<Structure> OwnInView(lua_State* L) {
	std::vector<Structure> out;
	for (const int id: HudUnits::OfTeam(HudMatch::MyTeam())) {
		const auto* unit = unitHandler.GetUnit(id);
		const auto* d = HudUnits::Of(L, id);
		if (unit == nullptr || d == nullptr || d->canFly || unit->GetTransporter() != nullptr || unit->noSelect || unit->GetIsIcon() || !HudUnits::Drawn(id)) continue;
		out.push_back({id, d->id, unit->buildFacing, unit->pos.x, unit->pos.z, d->canMove});
	}
	return out;
}
static int OnSite(lua_State* L, const Site& s, bool unfinished) {
	constexpr float NEAR = 12.0f;         // DESIGN: elmos
	for (const auto& [unit, at]: UnitsIn(L, {s.x - NEAR, s.z - NEAR, s.x + NEAR, s.z + NEAR})) {
		const float dx = unit->midPos.x - s.x, dz = unit->midPos.z - s.z;
		if (unit->team == HudMatch::MyTeam() && dx * dx + dz * dz <= NEAR * NEAR && unit->unitDef->id == s.def && (!unfinished || unit->buildProgress < 1.0f)) return unit->id;
	}
	return -1;
}
int Started(lua_State* L, const Site& s) { return OnSite(L, s, true); }
int Standing(lua_State* L, const Site& s) { return OnSite(L, s, false); }
Screen OnScreen(float x, float y, float z) {
	const auto at = camera->CalcViewPortCoordinates(float3(x, y, z));
	return {at.x, at.y};
}

float DrawHeight(int def, float x, float z) {
	const auto* d = Def(def);
	return Core::HudMarks::SiteHeight(HudUnits::Height(x, z), d != nullptr && d->floatOnWater);
}
void DrawModel(const Site& s, const P::Colour& c, float scale) {
	const auto* def = Def(s.def);
	if (def == nullptr) return;
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glDisable(GL_TEXTURE_2D);
	glEnable(GL_CULL_FACE);
	glCullFace(GL_BACK);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glColor4f(c.r, c.g, c.b, c.a);
	glPushMatrix();
	glTranslatef(s.x, DrawHeight(s.def, s.x, s.z), s.z);
	glRotatef(QUARTER * static_cast<float>(s.facing), 0.0f, 1.0f, 0.0f);
	if (scale != 1.0f) glScalef(scale, scale, scale);
	DrawShape::UnitDef(s.def, gu->myTeam, true, false);
	glPopMatrix();
	glDisable(GL_CULL_FACE);
	glDisable(GL_DEPTH_TEST);
}
void DrawOutline(float x, float z, P::Size size, P::Look look) {
	const auto c = P::OutlineColour(look);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glLineWidth(LINE_PX);
	glColor4f(c.r, c.g, c.b, c.a);
	glBegin(GL_LINE_LOOP);
	for (const auto& p: P::Path(x, z, size)) glVertex3f(p.x, std::max(HudUnits::Height(p.x, p.z), 0.0f) + LIFT, p.z);
	glEnd();
	glLineWidth(1.0f);
	glDisable(GL_DEPTH_TEST);
}
void DrawSiteIcon(float x, float y, float z, float size) {
	constexpr const char* ICON = "LuaUI/skin/img/site_wrench.png";     // DESIGN: tools/ui/make_site_wrench.py
	if (camera == nullptr) return;
	const float3 c(x, y, z), r = camera->GetRight() * (size * 0.5f), u = camera->GetUp() * (size * 0.5f);
	glDisable(GL_DEPTH_TEST);     // DESIGN: over its own ghost model
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_TEXTURE_2D);
	CNamedTextures::Bind(ICON);
	glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	glBegin(GL_QUADS);
	glTexCoord2f(0.0f, 0.0f); glVertex3f(c.x - r.x + u.x, c.y - r.y + u.y, c.z - r.z + u.z);
	glTexCoord2f(1.0f, 0.0f); glVertex3f(c.x + r.x + u.x, c.y + r.y + u.y, c.z + r.z + u.z);
	glTexCoord2f(1.0f, 1.0f); glVertex3f(c.x + r.x - u.x, c.y + r.y - u.y, c.z + r.z - u.z);
	glTexCoord2f(0.0f, 1.0f); glVertex3f(c.x - r.x - u.x, c.y - r.y - u.y, c.z - r.z - u.z);
	glEnd();
	glBindTexture(GL_TEXTURE_2D, 0);
	glDisable(GL_TEXTURE_2D);
}
void DrawLine(const P::Colour& c, float width, const HudUnits::Spot& a, const HudUnits::Spot& b) {
	glColor4f(c.r, c.g, c.b, c.a);
	glLineWidth(width);
	glBegin(GL_LINES);
	glVertex3f(a.x, a.y, a.z);
	glVertex3f(b.x, b.y, b.z);
	glEnd();
}
void DrawLabel(const std::string& text, float x, float y, float size, const P::Colour& c) {
	font->SetOutlineColor(0.15f, 0.15f, 0.15f, 0.8f);   // DESIGN: gl.Text's dark outline
	font->SetTextColor(c.r, c.g, c.b, c.a);
	font->glPrint(x, y, size, FONT_NEAREST | FONT_CENTER | FONT_OUTLINE, text);
}
void DrawEnd() {
	glLineWidth(1.0f);
	glDisable(GL_DEPTH_TEST);
	glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
}

} // namespace KT1::HudSites
