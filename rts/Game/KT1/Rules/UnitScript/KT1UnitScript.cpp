/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: UnitScript (version 1). The engine's own unit scripts for every roster unit: the rule holds their switch, the tick
// length and the death poses; the scripts are CKT1UnitScript and CKT1CommanderScript.
//
// Replaces:   scripts/pm_unit.lua with scripts/pm/*, m3_unit.lua, m2_builder.lua, m2_factory.lua, m1_static.lua, hum_cmd_01.lua,
//             cantor_cmd_y.lua and lib/m0_clip.lua; the gadgets kt1_unitanim.lua and pm_tick.lua. A unit made while it is on
//             has no Lua script, so the rule UnitAnim has nothing registered.
// Switch:     mod option kt1_unitscript (default off; empty with the game's marker: on)
// Config:     data/kt1/unitscript.json, the rule UnitAnim's keys
// Timer:      KT1::UnitScript
// Lua:        Spring.KT1.UnitScript.TakeDeathPose(unitID) -> rx, rz, or nothing (eco_wrecks.lua)
// Synced:     yes; saved (Persist::Saved): the tick length and the death poses. Each script saves its own state with its unit.
// Doc:        game-build docs/engine/rules/unitscript.md

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptApi.h"
#include "Game/KT1/Rules/Wrecks/WrecksApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/SupComFeatureStatic.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/TimeProfiler.h"
#include "Game/KT1/Core/Common/Rate.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "UnitScript";
constexpr float COUNT_EVERY_S = 0.5f;   // PARITY: pm_tick.lua UPDATE_EVERY, seconds between counts of the units alive

class UnitScriptRule final : public Rule {
public:
	UnitScriptRule() : Rule({NAME, 1, true, "scripts/pm_unit.lua, pm/*, m3_unit.lua, m2_*, m1_static.lua, the command unit scripts", false,
		false, false, Core::Registry::Persist::Saved}) {}

	static UnitScriptRule* Self() { return static_cast<UnitScriptRule*>(Registry::Get().Find(NAME)); }

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}
	void Start() override {
		CTimeProfiler::RegisterTimer("KT1::UnitScript");
		poses.clear();
		clipPoses.clear();
		Count();
	}
	void GameFrame(int frame) override { if (frame % KT1::Core::Rate::Every(COUNT_EVERY_S) == 0) Count(); }
	void Count() {
		constexpr float MS = 1000;   // DESIGN: milliseconds per second
		units = static_cast<int>(unitHandler.GetActiveUnits().size());
		tickMs = Core::UnitScript::TickMs(units, std::max(1, config.fullUnits), static_cast<int>(std::lround(config.maxTickS * MS)));
	}
	uint32_t SaveVersion() const override { return 2; }   // 2: the death clips' last poses
	uint32_t MinLoadVersion() const override { return 1; }
	void Save(Core::Registry::Writer& w) const override {
		w.I32(units);
		w.I32(tickMs);
		w.U32(static_cast<uint32_t>(poses.size()));
		for (const auto& [id, p] : poses) { w.I32(id); w.F32(p.first); w.F32(p.second); }
		w.U32(static_cast<uint32_t>(clipPoses.size()));
		for (const auto& [id, p] : clipPoses) {
			w.I32(id); w.I32(p.def);
			w.U32(static_cast<uint32_t>(p.pose.size()));
			for (const float v : p.pose) w.F32(v);
		}
	}
	bool Load(Core::Registry::Reader& r, uint32_t version) override {
		poses.clear();
		clipPoses.clear();
		if (version < MinLoadVersion() || version > SaveVersion()) return false;
		units = r.I32();
		tickMs = r.I32();
		constexpr size_t EACH = 12;   // DESIGN: the bytes of one saved pose
		const uint32_t n = r.U32();
		if (!r.Fits(n, EACH)) return false;
		for (uint32_t i = 0; i < n; ++i) {
			const int32_t id = r.I32();
			const float rx = r.F32();
			poses[id] = {rx, r.F32()};
		}
		if (version < 2) return r.Ok();   // the 1227 release's: no unit had a clip
		constexpr size_t LEAST = 12;   // DESIGN: the bytes of a saved clip pose without pieces
		const uint32_t clips = r.U32();
		if (!r.Fits(clips, LEAST)) return false;
		for (uint32_t i = 0; i < clips; ++i) {
			const int32_t id = r.I32();
			ClipPose& p = clipPoses[id];
			p.def = r.I32();
			const uint32_t values = r.U32();
			if (!r.Fits(values, sizeof(float))) return false;
			p.pose.resize(values);
			for (float& v : p.pose) v = r.F32();
		}
		return r.Ok();
	}
	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "TakeDeathPose", LTakeDeathPose);
		LuaPushRawNamedCFunc(L, "Probe", LProbe);
	}
	// Spring.KT1.UnitScript.Probe(unitID): a table of the native script's state (the ANM acceptance driver), or nil
	static int LProbe(lua_State* L) {
		const CUnit* u = unitHandler.GetUnit(luaL_checkint(L, 1));
		const CKT1UnitScript* us = u != nullptr ? dynamic_cast<const CKT1UnitScript*>(u->script) : nullptr;
		if (us == nullptr) return 0;
		us->Probe(L);
		return 1;
	}
	static int LTakeDeathPose(lua_State* L) {
		float rx = 0, rz = 0;
		if (!CLuaHandle::GetHandleSynced(L) || !UnitScripts::TakeDeathPose(luaL_checkint(L, 1), rx, rz)) return 0;
		lua_pushnumber(L, rx);
		lua_pushnumber(L, rz);
		return 2;
	}

	UnitAnimConfig config;
	int units = 0, tickMs = 100;                              // DESIGN: the 100 ms tick
	std::map<int32_t, std::pair<float, float>> poses;         // by unit id, until its wreck takes it
	struct ClipPose { int32_t def = -1; std::vector<float> pose; };
	std::map<int32_t, ClipPose> clipPoses;                    // the same for a model's own death clip, every piece
};

} // namespace

namespace UnitScripts {

bool On() {
	const Rule* r = UnitScriptRule::Self();
	return r != nullptr && r->SwitchMode() == Rule::Mode::On;
}
const UnitAnimConfig& Config() { return UnitScriptRule::Self()->config; }
int TickMs() { return UnitScriptRule::Self()->tickMs; }
int UnitCount() { return UnitScriptRule::Self()->units; }
void SetDeathPose(int32_t unit, float rx, float rz) { UnitScriptRule::Self()->poses[unit] = {rx, rz}; }
void ClearDeathPose(int32_t unit) {
	UnitScriptRule::Self()->poses.erase(unit);
	UnitScriptRule::Self()->clipPoses.erase(unit);
}
void KeepWreckPose(const CUnit& unit, std::vector<float> pose) {
	if (pose.empty() || KT1::Wrecks::DueOf(unit.id) < 0) return;   // no clip, or no wreck still to come
	UnitScriptRule::Self()->clipPoses[unit.id] = {unit.unitDef->id, std::move(pose)};
}
bool PoseWreck(int32_t unit, int32_t def, CFeature& wreck) {
	UnitScriptRule* r = UnitScriptRule::Self();
	std::vector<float> pose;
	if (const auto it = r->clipPoses.find(unit); it != r->clipPoses.end()) {
		if (it->second.def == def) pose = std::move(it->second.pose);
		r->clipPoses.erase(it);
	}
	if (pose.empty()) {   // the hull is still there: the wreck came first
		const CUnit* u = unitHandler.GetUnit(unit);
		if (u != nullptr && u->unitDef->id == def)
			if (const auto* script = dynamic_cast<const CKT1UnitScript*>(u->script)) pose = script->WreckPose();
	}
	const UnitDef* own = unitDefHandler->GetUnitDefByID(def);
	auto& pieces = wreck.localModel.pieces;
	constexpr size_t EACH = CKT1UnitScript::WRECK_POSE_EACH;
	if (own == nullptr || wreck.model == nullptr || wreck.model != own->LoadModel() || pieces.empty()) return false;
	// a wreck has no shield, so its model's shield light stays dark, with a death clip or without
	if (const int light = CKT1UnitScript::ShieldPiece(*own); light >= 0 && light < static_cast<int>(pieces.size())) {
		pieces[light].SetScriptVisible(false);
		SupComFeaturePre::Wake(wreck.id);
	}
	if (pose.size() != pieces.size() * EACH) return false;
	for (size_t i = 0; i < pieces.size(); ++i) {
		const float* v = &pose[i * EACH];
		pieces[i].SetPosition({v[0], v[1], v[2]});
		pieces[i].SetRotation({v[3], v[4], v[5]});
		pieces[i].SetPositionNoInterpolation(true);
		pieces[i].SetRotationNoInterpolation(true);
	}
	SupComFeaturePre::Wake(wreck.id);   // its pieces are saved for the drawn frames in between again
	return true;
}
bool TakeDeathPose(int32_t unit, float& rx, float& rz) {
	UnitScriptRule* r = UnitScriptRule::Self();
	const auto it = r->poses.find(unit);
	if (it == r->poses.end()) return false;
	rx = it->second.first;
	rz = it->second.second;
	r->poses.erase(it);
	return true;
}
bool ProductBay(const CUnit& maker, float3& at, bool& open) {
	const CKT1UnitScript* us = dynamic_cast<const CKT1UnitScript*>(maker.script);
	return us != nullptr && us->ProductBay(at, open);
}
std::vector<float3> AttachPlaces(const CUnit& transport, std::span<const int> sizes) {
	CKT1UnitScript* us = dynamic_cast<CKT1UnitScript*>(transport.script);
	return us != nullptr ? us->AttachPlaces(sizes) : std::vector<float3>(sizes.size(), ZeroVector);
}
int AttachPoints(const CUnit& transport) {
	const CKT1UnitScript* us = dynamic_cast<const CKT1UnitScript*>(transport.script);
	return us != nullptr ? us->AttachPoints() : 0;
}
int LetOut(CUnit& factory, const CUnit& product) {
	CKT1UnitScript* us = dynamic_cast<CKT1UnitScript*>(factory.script);
	return us != nullptr ? us->LetOut(product) : 0;
}
void DeckUsed(int32_t carrier) {
	const CUnit* u = unitHandler.GetUnit(carrier);
	if (CKT1UnitScript* us = u != nullptr ? dynamic_cast<CKT1UnitScript*>(u->script) : nullptr; us != nullptr) us->DeckUsed();
}

} // namespace UnitScripts

// ORDER: 1510, after UnitAnim (1500), whose units it takes over
KT1_REGISTER_SYSTEM(UnitScript, 1510, UnitScriptRule)

} // namespace KT1
