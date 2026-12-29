/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <stdio.h>
#include <algorithm>
#include <iostream>
#include <locale>
#include <cctype>

#include "UnitDefHandler.h"
#include "UnitDef.h"
#include "Lua/LuaParser.h"
#include "lib/lua/include/LuaInclude.h" // KT1 hook: #32
#include "Sim/Features/FeatureDefHandler.h"
#include "System/Exceptions.h"
#include "System/Log/ILog.h"
#include "System/StringUtil.h"
#include "System/Sound/ISound.h"

#include "System/Misc/TracyDefs.h"

static CUnitDefHandler gUnitDefHandler;
CUnitDefHandler* unitDefHandler = &gUnitDefHandler;


#if defined(_MSC_VER) && (_MSC_VER < 1800)
bool isblank(int c) {
	return (c == ' ') || (c == '\t') || (c == '\r') || (c == '\n');
}
#endif


namespace {
// KT1 #32. Before LowerKeys and GetMap can collapse case aliases or truncate at a NUL.
// No metamethods, number-to-string conversions or dependence on lua_next order.
std::string_view RawText(lua_State* L, int index)
{
	if (lua_type(L, index) != LUA_TSTRING) return {};
	size_t size = 0;
	const char* p = lua_tolstring(L, index, &size);
	return {p, size};
}

bool FieldIs(std::string_view key, std::string_view lower)
{
	if (key.size() != lower.size()) return false;
	for (size_t i = 0; i < key.size(); ++i) {
		const char c = key[i];
		if ((c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c) != lower[i]) return false;
	}
	return true;
}

bool ContactTable(lua_State* L, unsigned& seen)
{
	using namespace KT1::Core::Move;
	const auto name = RawText(L, -2);
	const int def = lua_gettop(L);
	unsigned params = 0, objects = 0, records = 0;
	std::string_view model, raw;
	for (lua_pushnil(L); lua_next(L, def) != 0; lua_pop(L, 1)) {
		const auto field = RawText(L, -2);
		const auto stem = field.substr(0, field.find('\0'));
		if (FieldIs(stem, "objectname")) {
			objects += stem == field ? 1 : 2;
			model = RawText(L, -1);
		}
		if (!FieldIs(stem, "customparams")) continue;
		params += stem == field ? 1 : 2;
		if (!lua_istable(L, -1)) continue;
		const int cp = lua_gettop(L);
		for (lua_pushnil(L); lua_next(L, cp) != 0; lua_pop(L, 1)) {
			const auto key = RawText(L, -2);
			constexpr std::string_view prefix = "kt1_contact_root";
			if (!FieldIs(key.substr(0, prefix.size()), prefix)) continue;
			if (key != CONTACT_KEY) return false;
			raw = RawText(L, -1);
			++records;
		}
	}
	if (records == 0) return true;
	ContactRoot value;
	if (objects != 1 || params != 1 || records != 1 || !DecodeContactRoot(name, model, raw, value)) return false;
	if ((seen & value.role) != 0) return false;
	seen |= value.role;
	return true;
}

bool CheckContactTables(lua_State* L)
{
	unsigned tables = 0, seen = 0;
	if (!lua_checkstack(L, 8)) return false;
	for (lua_pushnil(L); lua_next(L, 1) != 0; lua_pop(L, 1)) {
		const auto field = RawText(L, -2);
		const auto stem = field.substr(0, field.find('\0'));
		if (!FieldIs(stem, "unitdefs")) continue;
		tables += stem == field ? 1 : 2;
		if (!lua_istable(L, -1)) continue;
		const int units = lua_gettop(L);
		for (lua_pushnil(L); lua_next(L, units) != 0; lua_pop(L, 1)) {
			if (lua_istable(L, -1) && !ContactTable(L, seen)) return false;
		}
	}
	return seen == 0 || (tables == 1 && seen == KT1::Core::Move::CONTACT_SET);
}
} // namespace

bool CUnitDefHandler::CheckRawContactRoots(lua_State* L, std::string& error)
{
	const bool ok = CheckContactTables(L);
	lua_settop(L, 1);
	if (!ok) error = "Invalid or incomplete kt1_contact_root_v1 input";
	return ok;
}

void CUnitDefHandler::Init(LuaParser* defsParser)
{
	RECOIL_DETAILED_TRACY_ZONE;
	noCost = false;

	const LuaTable& rootTable = defsParser->GetRoot().SubTable("UnitDefs");

	if (!rootTable.IsValid())
		throw content_error("Error loading UnitDefs");

	std::vector<std::string> unitDefNames;
	rootTable.GetKeys(unitDefNames);

	unitDefIDs.reserve(unitDefNames.size() + 1);
	unitDefsVector.reserve(unitDefNames.size() + 1);
	unitDefsVector.emplace_back();
	unsigned seen = 0;

	for (unsigned int a = 0; a < unitDefNames.size(); ++a) {
		const string& unitName = unitDefNames[a];
		const LuaTable& udTable = rootTable.SubTable(unitName);

		// parse the unitdef data (but don't load buildpics, etc...)
		const int id = PushNewUnitDef(StringToLower(unitName), udTable);

		// KT1 #32. PushNewUnitDef catches content_error and skips bad units. Fail the set outside it.
		using namespace KT1::Core::Move;
		if (id == 0) {
			if (udTable.SubTable("customParams").KeyExists(CONTACT_KEY))
				throw content_error("Failed to load tagged unit " + unitName);
			continue;
		}
		UnitDef& def = unitDefsVector[id];
		const auto it = def.customParams.find(CONTACT_KEY);
		if (it == def.customParams.end()) continue;
		if (!DecodeContactRoot(def.name, def.modelName, it->second, def.kt1ContactRoot) || (seen & def.kt1ContactRoot.role) != 0)
			throw content_error("Invalid kt1_contact_root_v1 binding for " + unitName);
		seen |= def.kt1ContactRoot.role;
	}
	if (seen != 0 && seen != KT1::Core::Move::CONTACT_SET)
		throw content_error("Incomplete kt1_contact_root_v1 set");

	CleanBuildOptions();
	ProcessDecoys();
}



int CUnitDefHandler::PushNewUnitDef(const std::string& unitName, const LuaTable& udTable)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (std::find_if(unitName.begin(), unitName.end(), isblank) != unitName.end())
		LOG_L(L_WARNING, "[%s] UnitDef name \"%s\" contains white-spaces", __func__, unitName.c_str());

	const int defID = unitDefsVector.size();

	try {
		unitDefsVector.emplace_back(udTable, unitName, defID);
		UnitDef& newDef = unitDefsVector.back();
		UnitDefLoadSounds(&newDef, udTable);

		// map unitName to newDef.decoyName
		if (!newDef.decoyName.empty())
			decoyNameMap.emplace_back(unitName, StringToLower(newDef.decoyName));

		// force-initialize the real* members
		newDef.SetNoCost(true);
		newDef.SetNoCost(noCost);
	} catch (const content_error& err) {
		LOG_L(L_ERROR, "%s", err.what());
		return 0;
	}

	unitDefIDs[unitName] = defID;
	return defID;
}


void CUnitDefHandler::CleanBuildOptions()
{
	RECOIL_DETAILED_TRACY_ZONE;
	std::vector<int> eraseOpts;

	// remove invalid build options
	for (size_t i = 1; i < unitDefsVector.size(); i++) {
		UnitDef& ud = unitDefsVector[i];

		auto& buildOpts = ud.buildOptions;

		eraseOpts.clear();
		eraseOpts.reserve(buildOpts.size());

		for (const auto& buildOpt: buildOpts) {
			const UnitDef* bd = GetUnitDefByName(buildOpt.second);

			if (bd == nullptr /*|| bd->maxThisUnit <= 0*/) {
				LOG_L(L_WARNING, "unit def \"%s\" does not exist (check earlier logs), removing it as entry from the \"%s\" build menu", buildOpt.second.c_str(), ud.name.c_str());
				eraseOpts.push_back(buildOpt.first);
			}
		}

		for (const int buildOptionID: eraseOpts) {
			buildOpts.erase(buildOptionID);
		}
	}
}


void CUnitDefHandler::ProcessDecoys()
{
	RECOIL_DETAILED_TRACY_ZONE;
	// assign the decoy pointers, and build the decoy map
	for (const auto& p: decoyNameMap) {
		const auto fakeIt = unitDefIDs.find(p.first);
		const auto realIt = unitDefIDs.find(p.second);

		if ((fakeIt == unitDefIDs.end()) || (realIt == unitDefIDs.end()))
			continue;

		UnitDef& fakeDef = unitDefsVector[fakeIt->second];
		UnitDef& realDef = unitDefsVector[realIt->second];
		fakeDef.decoyDef = &realDef;
		decoyMap[realDef.id].push_back(fakeDef.id);
	}

	for (auto& pair: decoyMap) {
		auto& vect = pair.second;

		std::sort(vect.begin(), vect.end());

		const auto vend = vect.end();
		const auto vera = std::unique(vect.begin(), vend);

		vect.erase(vera, vend);
	}

	decoyNameMap.clear();
}


void CUnitDefHandler::UnitDefLoadSounds(UnitDef* ud, const LuaTable& udTable)
{
	RECOIL_DETAILED_TRACY_ZONE;
	LuaTable soundsTable = udTable.SubTable("sounds");

	LoadSounds(soundsTable, ud->sounds.ok,          "ok");      // eg. "ok1", "ok2", ...
	LoadSounds(soundsTable, ud->sounds.select,      "select");  // eg. "select1", "select2", ...
	LoadSounds(soundsTable, ud->sounds.arrived,     "arrived"); // eg. "arrived1", "arrived2", ...
	LoadSounds(soundsTable, ud->sounds.build,       "build");
	LoadSounds(soundsTable, ud->sounds.activate,    "activate");
	LoadSounds(soundsTable, ud->sounds.deactivate,  "deactivate");
	LoadSounds(soundsTable, ud->sounds.cant,        "cant");
	LoadSounds(soundsTable, ud->sounds.underattack, "underattack");
}


void CUnitDefHandler::LoadSounds(const LuaTable& soundsTable, GuiSoundSet& gsound, const string& soundName)
{
	RECOIL_DETAILED_TRACY_ZONE;
	string fileName = soundsTable.GetString(soundName, "");
	if (!fileName.empty()) {
		CommonDefHandler::AddSoundSetData(gsound, fileName, 1.0f);
		return;
	}

	LuaTable sndTable = soundsTable.SubTable(soundName);
	for (int i = 1; true; i++) {
		LuaTable sndFileTable = sndTable.SubTable(i);

		if (sndFileTable.IsValid()) {
			fileName = sndFileTable.GetString("file", "");

			if (fileName.empty())
				continue;

			const float volume = sndFileTable.GetFloat("volume", 1.0f);

			if (volume > 0.0f)
				CommonDefHandler::AddSoundSetData(gsound, fileName, volume);

		} else {
			fileName = sndTable.GetString(i, "");

			if (fileName.empty())
				break;

			CommonDefHandler::AddSoundSetData(gsound, fileName, 1.0f);
		}
	}
}


const UnitDef* CUnitDefHandler::GetUnitDefByName(std::string name)
{
	RECOIL_DETAILED_TRACY_ZONE;
	StringToLowerInPlace(name);

	const auto it = unitDefIDs.find(name);

	if (it == unitDefIDs.end())
		return nullptr;

	return &unitDefsVector[it->second];
}


void CUnitDefHandler::SetNoCost(bool value)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (noCost == value)
		return;

	noCost = value;

	for (size_t i = 1; i < unitDefsVector.size(); ++i) {
		unitDefsVector[i].SetNoCost(noCost);
	}
}

void CUnitDefHandler::SanitizeUnitDefs()
{
	for (auto &ud : unitDefsVector) {
		// Factories cannot assist another builder
		if (ud.IsFactoryUnit())
			ud.canAssist = false;

		// Make sure the wreck name refers to an existent feature
		if (ud.wreckName != "") {
			const auto* const wreckFeatureDef = featureDefHandler->GetFeatureDef(ud.wreckName);
			if (wreckFeatureDef == nullptr) {
				// warning message already produced by GetFeatureDef
				ud.wreckName = "";
			}
		}
	}
}
