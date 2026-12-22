/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: effects asked for by name (the API and Spring.KT1.Fx): the Lua budget's name table and the pooled names
// (Core/FxEvents/FxDefsPlan.h FxCatalog, from gamedata/kt1/fxfacts.lua) and the movement effects' lowest budget option
// (gamedata/fx_move.lua). Synced.

#include "Game/KT1/Rules/FxEvents/FxEventsRuntime.h"

#include <vector>

#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Host/HudData.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaSyncedRead.h"
#include "Sim/Projectiles/ExplosionGenerator.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"

namespace KT1::Fx {

namespace {

constexpr const char* FACTS_FILE = "gamedata/kt1/fxfacts.lua";
constexpr const char* MOVE_FILE = "gamedata/fx_move.lua";
constexpr const char* BLAST_TABLE = "gamedata/fx_largelook";

// the id Spring.SpawnCEG would use for the name
int32_t EffectIdOf(void*, const std::string& name) {
	const unsigned int id = explGenHandler.LoadCustomGeneratorID(name.c_str());
	return (id == CExplosionGeneratorHandler::EXPGEN_ID_INVALID) ? Core::Fx::NO_EFFECT : static_cast<int32_t>(id);
}

// the lines of the facts file's name table; empty, with a warning, when the file gives none
std::vector<std::string> NameLines() {
	std::vector<std::string> lines;
	LuaParser parser(FACTS_FILE, SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	parser.GetTable("Spring");
	parser.AddFunc("GetModOptions", LuaSyncedRead::GetModOptions);
	parser.EndTable();
	if (!parser.Execute()) {
		LOG_L(L_WARNING, "[KT1] FxEvents: %s: %s (no effects by name)", FACTS_FILE, parser.GetErrorLog().c_str());
		return lines;
	}
	const LuaTable effects = parser.GetRoot().SubTable("effects");
	const int n = effects.GetLength();
	for (int i = 1; i <= n; ++i) lines.push_back(effects.GetString(i, ""));
	return lines;
}

// The large blasts' own effects (StrategicFx plays them while drawing). Ids are given out in the order of loading, so they are loaded here,
// at the same moment on every machine, and never first by the machine that draws the blast.
void LoadBlastEffects() {
	const Data::Node* table = HudData::Table(BLAST_TABLE);
	const Data::Node* sets = (table != nullptr) ? table->Find("sets") : nullptr;
	if (sets == nullptr) return;
	for (const Data::Node& set: sets->items) {
		const Data::Node* effect = set.Find("effect");
		if (effect != nullptr && !effect->text.empty()) EffectIdOf(nullptr, effect->text);
	}
}

} // namespace

void System::SetupNames() {
	names.clear();
	byId.clear();
	catalog = std::make_unique<Core::Fx::FxCatalog>(NameLines(), Core::Fx::FxEffectIds{nullptr, &EffectIdOf});
	for (const WeaponDef& d: weaponDefHandler->GetWeaponDefsVec()) {
		Core::Fx::FxTextMap params;
		for (const auto& [key, value]: d.customParams) params.emplace(key, value);
		catalog->Pool(params);
	}
	LoadBlastEffects();
	SetupMoves();
}

void System::SetupMoves() {
	moveKnown = {};
	LuaParser parser(MOVE_FILE, SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	if (!parser.Execute()) {
		LOG_L(L_WARNING, "[KT1] FxEvents: %s: %s (no movement effects)", MOVE_FILE, parser.GetErrorLog().c_str());
		return;
	}
	const LuaTable recipes = parser.GetRoot().SubTable("recipes");
	for (size_t k = 0; k < moveKnown.size(); ++k) {
		const LuaTable recipe = recipes.SubTable(Core::Fx::MoveKindName(static_cast<Core::Fx::MoveKind>(k)));
		moveKnown[k] = recipe.IsValid() && recipe.KeyExists("minOption");
		if (moveKnown[k]) moveMinScale[k] = recipe.GetFloat("minOption", 0.0f);
	}
}

const Core::Fx::EffectRef& System::Ref(std::string_view name) {
	const std::string key(name);
	const auto known = names.find(key);
	if (known != names.end()) return known->second;
	const Core::Fx::EffectRef ref = (catalog != nullptr) ? catalog->Ref(key) : Core::Fx::EffectRef{};
	if (ref.effect != Core::Fx::NO_EFFECT) byId.emplace(ref.effect, ref);
	return names.emplace(key, ref).first->second;
}

Core::Fx::EffectRef System::RefOf(int32_t effect) const {
	const auto known = byId.find(effect);
	if (known != byId.end()) return known->second;
	return {effect, effect, false};
}

} // namespace KT1::Fx
