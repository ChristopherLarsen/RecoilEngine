/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the hatches over a weapon's tubes (Core/UnitAnim/Hatches.h). This asks the weapons and the silo which tube is next and moves
// the pieces. Nothing waits for a hatch, and no muzzle hangs on one (UnitScriptDef.cpp KeepClear).
#pragma GCC optimize("fp-contract=off")

#include "streflop_cond.h"

#include <vector>

#include "Game/KT1/Rules/Silo/SiloApi.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptPose.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"

using namespace KT1::UnitScripts;
namespace HA = KT1::Core::UnitAnim::Hatches;

void CKT1UnitScript::HatchFired(int weapon) {
	const int k = definition->hatches.Over(weapon, TubeSlot(weapon));
	if (k >= 0 && k < static_cast<int>(state->hatches.size()) && HA::Left(state->hatches[k], definition->hatches.clip.seconds)) PoseHatch(k);
}

void CKT1UnitScript::PoseHatch(int k) {
	const HA::Rig& rig = definition->hatches;
	for (const auto& t : rig.clip.tracks) {
		if (t.piece != rig.doors[k]) continue;
		LocalModelPiece* p = pieces[t.piece];
		const float offset = KT1::Core::UnitAnim::AraCommander::Sample(t.keys, state->hatches[k].time);
		if (t.turn) {
			float3 rotation = p->GetRotation();
			rotation[t.axis] = Rad(offset);
			p->SetRotation(rotation);
			p->SetRotationNoInterpolation(false);
		} else {
			float3 position = p->GetPosition();
			position[t.axis] = p->original->offset[t.axis] + offset;
			p->SetPosition(position);
			p->SetPositionNoInterpolation(false);
		}
	}
}

void CKT1UnitScript::HatchFrame() {
	const HA::Rig& rig = definition->hatches;
	std::vector<HA::Hatch>& hatches = state->hatches;
	hatches.resize(rig.doors.size());
	constexpr float STEP = 1.0f / GAME_SPEED;
	std::vector<bool> due(hatches.size(), false);
	const bool silo = KT1::SiloApi::Active() && KT1::SiloApi::Store(unit->id) >= 0.0f;
	const int launched = silo ? KT1::SiloApi::Weapon(unit->id) : -1;   // it only leaves on a launch order, so its target and reload open nothing
	for (int w = 0; w < static_cast<int>(rig.tubes.size()) && w < static_cast<int>(unit->weapons.size()) && !unit->beingBuilt; ++w) {
		const int n = static_cast<int>(rig.tubes[w].size());
		if (n == 0) continue;
		const CWeapon* gun = unit->weapons[w];
		const auto want = [&](int tube) { if (const int k = rig.Over(w, tube); k >= 0) due[k] = true; };
		if (gun->weaponDef->id != launched && (gun->salvoLeft > 0 || (gun->HaveTarget() && gun->reloadStatus - gs->frameNum <= rig.clip.seconds * GAME_SPEED)))
			for (int k = 0, next = TubeSlot(w); k < std::max(1, gun->projectilesPerShot); ++k) want(next + k);
		if (!silo) continue;
		for (int tube = 0; tube < n; ++tube)
			if (KT1::SiloApi::TubeOpen(unit->id, gun->weaponDef->id, tube, n, HA::CLEAR_S, unit->creationFrame)) want(tube);
	}
	for (size_t k = 0; k < hatches.size(); ++k) {
		if (HA::Step(hatches[k], rig.clip.seconds, STEP, due[k])) PoseHatch(static_cast<int>(k));
	}
}
