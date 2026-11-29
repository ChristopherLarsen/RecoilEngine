/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild Core tests (LUA-FREE D15): what the cases share. The config is the one the headers give; the shipped file's
// values are compared with the Lua's by the game's case FXB-KT1-DATA (tools/test/cases/fx_build_kt1.lua).

#ifndef KT1_FX_BUILD_TEST_RIG_H
#define KT1_FX_BUILD_TEST_RIG_H

#include <cmath>

#include "Game/KT1/Draw/FxBuild/BuildBeamsLogic.h"
#include "Game/KT1/Draw/FxBuild/CriteriaLogic.h"
#include "Game/KT1/Draw/FxBuild/FogPuffMesh.h"
#include "Game/KT1/Draw/FxBuild/FxBuildConfig.h"
#include "Game/KT1/Draw/FxBuild/ReclaimLogic.h"
#include "Game/KT1/Test/KT1Test.h"

namespace FxBuildTest {

using namespace KT1::FxBuild;
namespace Fx = KT1::Core::Fx;

inline bool Near(float a, float b, float within = 0.001f) { return std::fabs(a - b) <= within; }

inline bool Near3(const float* v, float x, float y, float z, float within = 0.001f) {
	return Near(v[0], x, within) && Near(v[1], y, within) && Near(v[2], z, within);
}

inline bool At(const Fx::Vec3& p, float x, float y, float z, float within = 0.001f) {
	return Near(p.x, x, within) && Near(p.y, y, within) && Near(p.z, z, within);
}

} // namespace FxBuildTest

#endif
