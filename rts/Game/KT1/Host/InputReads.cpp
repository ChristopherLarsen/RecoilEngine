/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "InputReads.h"
#include "HudKit.h"
#include "HudSites.h"
#include <algorithm>
#include <variant>
#include "HudUnitReads.h"
#include "MapDrawing.h"
#include "Game/KT1/Core/Input/Queue.h"
#include "Game/KT1/Core/Input/MapDrawing.h"
#include "Game/KT1/Core/Input/Minimap.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/KT1/Rules/Wrecks/WreckNames.h"

#include "Game/Camera.h"
#include "Game/Camera/CameraController.h"
#include "Game/CameraHandler.h"
#include "Game/GlobalUnsynced.h"
#include "Game/InMapDrawModel.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Game/SelectedUnitsHandler.h"
#include "Game/TraceRay.h"
#include "Game/UI/GuiHandler.h"
#include "Game/UI/MiniMap.h"
#include "Game/UI/MouseHandler.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Rendering/GlobalRendering.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Config/ConfigHandler.h"
#include "System/GlobalConfig.h"
#include "System/StringUtil.h"
#include "lib/lua/include/LuaInclude.h"

#include <SDL_mouse.h>
#include <sstream>

namespace KT1::Input {

static_assert(STOP == CMD_STOP && INSERT == CMD_INSERT && REMOVE == CMD_REMOVE && MOVE == CMD_MOVE && PATROL == CMD_PATROL && FIGHT == CMD_FIGHT
	&& ATTACK == CMD_ATTACK && AREA_ATTACK == CMD_AREA_ATTACK && GUARD == CMD_GUARD && REPAIR == CMD_REPAIR && LOAD == CMD_LOAD_UNITS
	&& RECLAIM == CMD_RECLAIM && MANUALFIRE == CMD_MANUALFIRE && CAPTURE == CMD_CAPTURE && SELFD == CMD_SELFD);
static_assert(ALT == ALT_KEY && CTRL == CONTROL_KEY && SHIFT == SHIFT_KEY && LEFT_BUTTON == SDL_BUTTON_LEFT && RIGHT_BUTTON == SDL_BUTTON_RIGHT);

Pointer Mouse() {
	if (mouse == nullptr) return {};
	return {static_cast<float>(mouse->lastx - globalRendering->viewPosX), static_cast<float>(globalRendering->viewSizeY - mouse->lasty - 1),
		mouse->buttons[SDL_BUTTON_LEFT].pressed, mouse->buttons[SDL_BUTTON_MIDDLE].pressed, mouse->buttons[SDL_BUTTON_RIGHT].pressed};
}

static Trace Cast(float fx, float fy, bool ground) {
	const int x = static_cast<int>(fx), y = static_cast<int>(fy);
	if (x < 0 || x >= globalRendering->viewSizeX || y < 0 || y >= globalRendering->viewSizeY) return {};
	const CUnit* unit = nullptr;
	const CFeature* feature = nullptr;
	const float range = camera->GetFarPlaneDist() * 1.4f;                   // DESIGN: as Spring.TraceScreenRay
	const float3 from = camera->GetPos();
	const float3 dir = camera->CalcPixelDir(x + globalRendering->viewPosX, globalRendering->viewSizeY - 1 - y);
	// The cursor and the hover rings ask for the same ray every frame: keep the last answer while nothing can have changed it.
	static struct { float3 from, dir; unsigned int drawFrame = 0; int simFrame = -1; Trace trace; bool known = false; } last;
	if (!ground && last.known && last.drawFrame == globalRendering->drawFrame && last.simFrame == gs->frameNum
			&& last.from.same(from) && last.dir.same(dir)) return last.trace;
	const auto keep = [&](const Trace& t) {
		if (!ground) last = {from, dir, globalRendering->drawFrame, gs->frameNum, t, true};
		return t;
	};
	const float dist = TraceRay::GuiTraceRay(from, dir, range, nullptr, unit, feature, true, ground, false);
	const float3 at = from + dir * dist;
	if (!ground && unit != nullptr) return keep({Hit::Unit, unit->id, {at.x, at.y, at.z}});
	if (!ground && feature != nullptr) return keep({Hit::Feature, feature->id, {at.x, at.y, at.z}});
	if ((dist < 0.0f || dist > range - 300.0f) && unit == nullptr && feature == nullptr) return keep({});   // DESIGN: as Spring.TraceScreenRay
	return keep({Hit::Ground, -1, {at.x, at.y, at.z}});
}
Trace TraceAt(float x, float y) { return Cast(x, y, false); }
std::optional<Spot> GroundAt(float x, float y, bool onMinimap) {
	const int mx = static_cast<int>(x), my = static_cast<int>(y);
	if (onMinimap && minimap != nullptr && !minimap->GetMinimized()) {
		const int px = minimap->GetPosX() - globalRendering->viewPosX, py = minimap->GetPosY() - globalRendering->viewPosY;
		if (mx >= px && mx < px + minimap->GetSizeX() && my >= py && my < py + minimap->GetSizeY()) {
			const float3 at = minimap->GetMapPosition(mx + globalRendering->viewPosX, globalRendering->viewSizeY - 1 - my);
			return Spot{at.x, Core::Input::MapPointHeight(CGround::GetHeightReal(at.x, at.z, false)), at.z};
		}
	}
	const auto t = Cast(x, y, true);
	return t.kind == Hit::Ground ? std::optional<Spot>(t.at) : std::nullopt;
}
std::optional<Minimap> MinimapBox() {
	if (minimap == nullptr) return std::nullopt;
	return Minimap{static_cast<float>(minimap->GetPosX() - globalRendering->viewPosX), static_cast<float>(minimap->GetPosY() - globalRendering->viewPosY),
		static_cast<float>(minimap->GetSizeX()), static_cast<float>(minimap->GetSizeY()), minimap->GetMinimized(), minimap->GetRotationOption()};
}
bool AboveMinimap(float fx, float fy) {
	const auto box = MinimapBox();
	return box && box->Contains(fx, fy);
}
float WindowWidth() { return static_cast<float>(globalRendering->winSizeX); }
Spot MapSize() { return {static_cast<float>(mapDims.mapx * SQUARE_SIZE), 0.0f, static_cast<float>(mapDims.mapy * SQUARE_SIZE)}; }
int MaxUnits() { return static_cast<int>(unitHandler.MaxUnits()); }

bool Dead(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	return unit == nullptr || unit->isDead;
}
bool SameAllyTeam(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	return unit != nullptr && unit->allyteam == gu->myAllyTeam;
}
bool IsProp(int id) {
	const auto* feature = featureHandler.GetFeature(id);
	return feature != nullptr && feature->def->customParams.contains("prop_class");
}
bool Allied(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	return unit != nullptr && teamHandler.AlliedTeams(unit->team, gu->myTeam);
}
bool Own(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	return unit != nullptr && unit->team == gu->myTeam;
}
bool InCategory(int id, const char* category) {
	const auto* unit = unitHandler.GetUnit(id);   // the def's own words: the category handler would add an unknown name
	if (unit == nullptr || unit->unitDef == nullptr) return false;
	const std::string want = StringToLower(std::string(category));
	std::istringstream words(StringToLower(unit->unitDef->categoryString));
	for (std::string w; words >> w;) if (w == want) return true;
	return false;
}
static std::vector<int> Around(lua_State* L, float x, float z, float radius, bool enemies) {
	const int ally = CLuaHandle::GetHandleReadAllyTeam(L);
	const bool full = CLuaHandle::GetHandleFullRead(L);
	const float error = full || ally < 0 ? 0.0f : losHandler->GetAllyTeamRadarErrorSize(ally);
	const float reach = radius + error;
	QuadFieldQuery query;
	quadField.GetUnitsExact(query, float3(x - reach, 0.0f, z - reach), float3(x + reach, 0.0f, z + reach));
	std::vector<int> out;
	for (const auto* unit: *query.units) {
		if ((enemies && unit->allyteam == ally) || !LuaUtils::IsUnitVisible(L, unit)) continue;
		if (HudUnits::KnownFake(unit->id)) continue;   // DS-000182: own fakes are never picked; an enemy's stays a contact
		const float3 at = unit->midPos + unit->GetLuaErrorVector(ally, full);
		if (at.SqDistance2D(float3(x, 0.0f, z)) <= radius * radius) out.push_back(unit->id);
	}
	return out;
}
std::vector<int> UnitsNear(lua_State* L, float x, float z, float radius) { return Around(L, x, z, radius, false); }
Sight SightOf(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	if (unit == nullptr) return {};
	const auto status = unit->losStatus[gu->myAllyTeam];
	return {(status & LOS_INLOS) != 0, (status & LOS_INRADAR) != 0};
}
bool PosInLos(lua_State* L, float x, float y, float z) {
	const int ally = CLuaHandle::GetHandleReadAllyTeam(L);
	return ally < 0 ? ally == CEventClient::AllAccessTeam : IntelCoverageApi::OrdinarySeen(ally, x, y, z);
}
bool CanStand(lua_State* L, int id, const Spot& at, bool centreOnly) {
	const auto* def = unitDefHandler->GetUnitDefByID(id);
	if (def == nullptr || def->pathType == -1U) return false;
	const auto* moveDef = moveDefHandler.GetMoveDefByPathType(def->pathType);
	if (moveDef == nullptr) return !def->IsImmobileUnit();
	if (!PosInLos(L, at.x, at.y, at.z)) return false;
	const float3 pos(at.x, at.y, at.z);
	MoveTypes::CheckCollisionQuery query(moveDef, pos);
	return moveDef->TestMoveSquare(query, pos, ZeroVector, true, false, centreOnly);
}
std::optional<Spot> FeaturePlace(lua_State* L, int id) {
	const auto* feature = featureHandler.GetFeature(id);
	if (feature == nullptr || !LuaUtils::IsFeatureVisible(L, feature)) return std::nullopt;
	return Spot{feature->pos.x, feature->pos.y, feature->pos.z};
}

std::optional<Rebuild> RebuildOf(lua_State* L, int id, int builder) {
	const auto* feature = featureHandler.GetFeature(id);
	const auto* unit = unitHandler.GetUnit(builder);
	if (feature == nullptr || feature->deleteMe || unit == nullptr || !LuaUtils::IsFeatureVisible(L, feature)) return std::nullopt;
	const auto it = feature->modParams.find(Wrecks::SOURCE_DEF);
	const auto* source = it == feature->modParams.end() ? nullptr : std::get_if<float>(&it->second.value);
	std::optional<int> found;
	for (const auto& [slot, name]: unit->unitDef->buildOptions) {
		const UnitDef* def = unitDefHandler->GetUnitDefByName(name);
		if (def == nullptr || def->canmove) continue;
		const auto placeholder = def->customParams.find("pm_wreck");
		if (!Wrecks::RebuildMatches(def->id, source, Wrecks::OwnWreckName(def->modelName) == feature->def->name,
			placeholder != def->customParams.end() && placeholder->second == feature->def->name)) continue;
		if (!HudSites::CanBuild(builder, def->id)) continue;
		if (found && *found != def->id) return std::nullopt;   // DESIGN: a shared placeholder wreck names no one structure
		found = def->id;
	}
	if (!found) return std::nullopt;
	return Rebuild{*found, Spot{feature->pos.x, feature->pos.y, feature->pos.z}, feature->buildFacing};
}

// Use the same facing and reservation as placement. Compact structures can
// reserve more space than their blocking footprint on either axis.
static HudSites::P::Size RingHalf(int def, int facing) {
	const auto block = HudSites::Footprint(def, facing);
	const auto place = HudSites::PlaceSize(def, facing);
	return {std::max(block.w, place.w) * 0.5f, std::max(block.h, place.h) * 0.5f};
}

std::optional<Base> StructureBase(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	if (unit == nullptr || unit->unitDef->canmove) return std::nullopt;
	const auto half = RingHalf(unit->unitDef->id, static_cast<int>(unit->buildFacing));
	return Base{Spot{unit->pos.x, unit->pos.y, unit->pos.z}, half.w, half.h};
}

std::optional<Piece> PieceOf(int builder, const std::string& kind, int onlyTier) {
	const auto* unit = unitHandler.GetUnit(builder);
	if (unit == nullptr || !unit->unitDef->IsBuilderUnit() || unit->unitDef->IsFactoryUnit()) return std::nullopt;
	const std::string mark = "-" + kind + "-";
	const UnitDef* best = nullptr;
	int bestTier = 0;
	for (const auto& button: HudUnits::Buttons(builder)) {
		if (button.id >= 0 || button.disabled) continue;
		const UnitDef* def = unitDefHandler->GetUnitDefByID(-button.id);
		if (def == nullptr) continue;
		const auto code = def->customParams.find("eco_code");
		if (code == def->customParams.end() || code->second.find(mark) == std::string::npos) continue;
		const auto param = def->customParams.find("eco_tier");
		const int tier = param == def->customParams.end() ? 0 : std::atoi(param->second.c_str());
		if (onlyTier > 0 && tier != onlyTier) continue;
		if (best != nullptr && (tier > bestTier || (tier == bestTier && def->id > best->id))) continue;
		best = def;
		bestTier = tier;
	}
	if (best == nullptr) return std::nullopt;
	const auto half = RingHalf(best->id, 0);
	return Piece{best->id, half.w, half.h};
}

std::optional<int> DefaultCommand() {
	if (guihandler == nullptr || mouse == nullptr) return std::nullopt;
	const int index = guihandler->GetDefaultCommand(mouse->lastx, mouse->lasty);
	if (index < 0 || index >= static_cast<int>(guihandler->commands.size())) return std::nullopt;
	return guihandler->commands[index].id;
}
std::optional<int> DefaultCommandOn(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	if (guihandler == nullptr || unit == nullptr) return std::nullopt;
	const int cmd = selectedUnitsHandler.GetDefaultCmd(unit, nullptr);
	const auto& known = guihandler->commands;   // as CGuiHandler::GetDefaultCommand: only a command the selection has
	const bool has = std::any_of(known.begin(), known.end(), [cmd](const auto& command) { return command.id == cmd; });
	return has ? std::optional<int>(cmd) : std::nullopt;
}
void Disarm() { if (guihandler != nullptr) guihandler->SetActiveCommand(-1, false); }
std::vector<float> Params(lua_State* L, int from, int count) {
	std::vector<float> out;
	for (int i = 0; i < count; ++i) out.push_back(static_cast<float>(lua_tonumber(L, from + i)));
	return out;
}
static GivenFn given = nullptr;
void OnGiven(GivenFn fn) { given = fn; }
void NoteGiven(unsigned char options) { if (given != nullptr) given(options); }
static bool MayGive(lua_State* L, const std::vector<int>& units) {
	if (units.empty() || gs->PreSimFrame() || gs->noHelperAIs) return false;
	const int team = CLuaHandle::GetHandleCtrlTeam(L);
	return gu->GetMyPlayer()->CanControlTeam(team) || !(gu->spectating || team != gu->myTeam || team < 0);
}
void GiveAt(lua_State* L, const std::vector<int>& units, int id, const std::vector<std::vector<float>>& points, unsigned char options) {
	if (points.empty() || !MayGive(L, units)) return;
	const auto most = static_cast<size_t>(Core::Input::OrdersPerMessage(static_cast<int>(units.size()), static_cast<int>(points.front().size())));
	if (most == 0) return;                 // more units than one message names: Give would fail too
	std::vector<Command> commands;
	for (size_t i = 0; i < points.size(); ++i) {
		Command& c = commands.emplace_back(id, options);
		for (const float p: points[i]) c.PushParam(p);
		if (commands.size() < most && i + 1 < points.size()) continue;
		selectedUnitsHandler.SendCommandsToUnits(units, commands);
		commands.clear();
	}
	if (given != nullptr) given(options);
}
void Give(lua_State* L, const std::vector<int>& units, int id, const std::vector<float>& params, unsigned char options) {
	if (!MayGive(L, units)) return;
	Command c(id, options);
	for (const float p: params) c.PushParam(p);
	selectedUnitsHandler.SendCommandsToUnits(units, {c});
	if (given != nullptr) given(options);
}
std::optional<float> TeamParam(lua_State* L, const char* key) {
	const auto value = HudMatch::TeamParam(L, HudMatch::MyTeam(), key);
	const auto* number = std::get_if<float>(&value);
	return number == nullptr ? std::nullopt : std::optional<float>(*number);
}

void SetCamera(const State& state, float seconds) {
	if (mouse == nullptr || camHandler == nullptr) return;
	CCameraController::StateMap map;
	for (const auto& [key, value]: state) map[key] = value;
	camHandler->SetState(map);
	camHandler->CameraTransition(seconds);
}
std::optional<Screen> ToScreen(const Spot& at) {
	const float3 p = camera->CalcViewPortCoordinates(float3(at.x, at.y, at.z));
	return p.z < 1.0f ? std::optional<Screen>(Screen{p.x, p.y}) : std::nullopt;
}
int XSize(int def) {
	constexpr int NONE = 2;                // DESIGN: the layout's default
	const auto* d = unitDefHandler->GetUnitDefByID(def);
	return d == nullptr ? NONE : d->xsize;
}
bool CanAssist(int id) {
	const auto* def = unitDefHandler->GetUnitDefByID(id);
	return def != nullptr && def->canAssist;
}
At CameraPosition() {
	const float3 at = camera->GetPos();
	return {at.x, at.y, at.z};
}
float FarPlane() { return CCameraHandler::GetCamera(CCamera::CAMTYPE_PLAYER)->GetFarPlaneDist(); }
void Warp(float x, float y) {
	if (mouse != nullptr) mouse->WarpMouse(static_cast<int>(x), globalRendering->viewSizeY - static_cast<int>(y) - 1);
}
template<class T> static void SetOverlay(const char* key, const T& value) {
	if (configHandler->IsReadOnly(key)) return;
	configHandler->EnableWriting(globalConfig.luaWritableConfigFile);
	configHandler->Set(key, value, true);
	configHandler->EnableWriting(true);
}
void SetInt(const char* key, int value) { SetOverlay(key, value); }
void SetFloat(const char* key, float value) { SetOverlay(key, value); }
void SetText(const char* key, const std::string& value) {
	if (configHandler->IsReadOnly(key)) return;
	configHandler->EnableWriting(globalConfig.luaWritableConfigFile);
	configHandler->SetString(key, value, true);
	configHandler->EnableWriting(true);
}
int ConfigInt(const char* key, int def) { return configHandler->GetIntSafe(key, def); }

} // namespace KT1::Input

namespace KT1 {
namespace {
Core::Input::LineLifetime lineLife;
std::set<std::string> mutedPainters, brushMutes;
}

void MapDrawing::Mutes(const std::set<std::string>& names) { mutedPainters = names; }
bool MapDrawing::Muted(const std::string& name) { return mutedPainters.contains(name) || brushMutes.contains(name); }
void MapDrawing::ResetBrush() { brushMutes.clear(); }

// The brush edits only this viewer's canvas. A network erase would also destroy other players' marks.
std::set<std::string> MapDrawing::Brush(float x, float z, bool mute) {
	std::set<std::string> added;
	if (inMapDrawerModel == nullptr || gu == nullptr || inMapDrawerModel->numLines == 0) return added;
	auto& model = *inMapDrawerModel;
	const auto hit = [&](const auto& line) {
		const auto& a = line.GetPos1();
		const auto& b = line.GetPos2();
		constexpr float RADIUS = 100.0f;   // DESIGN: same ground radius as the native eraser
		return line.IsVisibleToPlayer(model.drawAllMarks) && Core::Input::BrushHit(x, z, a.x, a.z, b.x, b.z, RADIUS);
	};
	std::set<int> ids;
	if (mute) {
		for (const auto& quad : model.drawQuads) {
			for (const auto& line : quad.lines) {
				const int id = line.kt1Painter;
				if (id == gu->myPlayerNum || !playerHandler.IsValidPlayer(id) || !hit(line)) continue;
				ids.insert(id);
				const auto& name = playerHandler.Player(id)->name;
				if (brushMutes.insert(name).second) added.insert(name);
			}
		}
		if (ids.empty()) return added;
	}
	for (auto& quad : model.drawQuads)
		model.numLines -= std::erase_if(quad.lines, [&](const auto& line) {
			return mute ? ids.contains(line.kt1Painter) : hit(line);
		});
	return added;
}
unsigned MapDrawing::Track(int quad) { return lineLife.Active() ? lineLife.Track(quad, HudKit::Now()) : 0; }

// Remove only the received segment. Sending a network erase would also remove nearby marks and other players' lines.
void MapDrawing::Lifetime(float seconds) {
	lineLife.Set(seconds);
	if (seconds <= 0.0f || inMapDrawerModel == nullptr) return;
	auto& model = *inMapDrawerModel;
	lineLife.Expire(HudKit::Now(), [&](int quad, unsigned id) {
		if (quad < 0 || static_cast<size_t>(quad) >= model.drawQuads.size()) return;
		auto& lines = model.drawQuads[quad].lines;
		model.numLines -= std::erase_if(lines, [&](const auto& line) { return line.kt1Line == id; });
	});
}
} // namespace KT1
