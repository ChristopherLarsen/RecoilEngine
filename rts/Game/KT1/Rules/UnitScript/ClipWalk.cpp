/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Rules/UnitScript/ClipWalk.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <set>
#include <utility>

#include "Lua/LuaParser.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/Scripts/UnitScript.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/Exceptions.h"
#include "System/FileSystem/VFSModes.h"

namespace Ara = KT1::Core::UnitAnim::AraCommander;

namespace KT1::UnitScripts {

namespace {
float Number(const LuaTable& t, const char* key)
{
	const float v = t.GetFloat(key, -1);
	if (!std::isfinite(v) || v <= 0) throw content_error(std::string("walk clip: invalid ") + key);
	return v;
}

ClipWalk::Clip ReadClip(const LuaTable& root, const char* name, const S3DModel& model)
{
	const LuaTable clip = root.SubTable(name);
	ClipWalk::Clip out;
	out.seconds = Number(clip, "seconds");
	const LuaTable tracks = clip.SubTable("pieces");
	std::vector<std::string> names;
	tracks.GetKeys(names);
	if (names.empty()) throw content_error(std::string("walk clip: empty clip ") + name);
	std::sort(names.begin(), names.end());   // the same order on every machine
	for (const std::string& channel : names) {
		const LuaTable track = tracks.SubTable(channel);
		const std::string kind = track.GetString("kind", ""), axis = track.GetString("axis", "");
		const LuaTable keys = track.SubTable("keys");
		if ((kind != "turn" && kind != "move") || axis.size() != 1 || axis[0] < 'x' || axis[0] > 'z' || keys.GetLength() < 1)
			throw content_error("walk clip: invalid track " + channel);
		// the finished rigs have one piece a channel, named as the track
		const std::string piece = track.GetString("piece", channel);
		const size_t index = model.FindPieceOffset(piece);
		if (index == size_t(-1)) throw content_error("walk clip: missing piece " + piece);
		ClipWalk::Track t{static_cast<int>(index), axis[0] - 'x', kind == "turn", {}};
		for (int i = 1; i <= keys.GetLength(); ++i) {
			const LuaTable key = keys.SubTable(i);
			const Ara::Key k{key.GetFloat(1, 0), key.GetFloat(2, 0) * (t.rotation ? 1.0f : model.kt1Scale)};
			if (!std::isfinite(k.time) || !std::isfinite(k.value) || (!t.keys.empty() && k.time < t.keys.back().time))
				throw content_error("walk clip: invalid key " + channel);
			t.keys.push_back(k);
		}
		out.tracks.push_back(std::move(t));
	}
	return out;
}

// every clip drives every channel any of them drives, so no channel is left standing when the clip changes
void Complete(ClipWalk::Clip& into, const ClipWalk::Clip& from)
{
	std::set<std::pair<int, std::pair<int, bool>>> have;
	for (const auto& t : into.tracks) have.insert({t.piece, {t.axis, t.rotation}});
	for (const auto& t : from.tracks) {
		if (have.insert({t.piece, {t.axis, t.rotation}}).second) into.tracks.push_back({t.piece, t.axis, t.rotation, {{0.0f, 0.0f}}});
	}
}
} // namespace

ClipWalk ReadClipWalk(const UnitDef& def, const S3DModel& model)
{
	ClipWalk out;
	const auto name = def.customParams.find("kt1_walk_clips");
	if (name == def.customParams.end()) return out;
	const auto stride = def.customParams.find("kt1_walk_stride");
	out.stride = (stride == def.customParams.end()) ? 0.0f : std::strtof(stride->second.c_str(), nullptr);
	out.stride *= model.kt1Scale;
	if (!(out.stride > 0)) throw content_error("walk clip: kt1_walk_stride is not a positive number");
	LuaParser file("scripts/clips/" + name->second + ".lua", SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	file.SetLowerKeys(false);
	file.SetLowerCppKeys(false);
	if (!file.Execute()) throw content_error(file.GetErrorLog());
	const LuaTable root = file.GetRoot();
	out.walk = ReadClip(root, "Walk", model);
	out.left = ReadClip(root, "TurnLeft", model);
	out.right = ReadClip(root, "TurnRight", model);
	Complete(out.walk, out.left);
	Complete(out.walk, out.right);
	Complete(out.left, out.walk);
	Complete(out.right, out.walk);
	return out;
}

void ShowBetweenSteps(CUnitScript& script, int piece)
{
	if (LocalModelPiece* p = script.SafeGetPiece(piece)) {
		p->SetRotationNoInterpolation(false);
		p->SetPositionNoInterpolation(false);
	}
}

void StepClipWalk(CUnitScript& script, const CUnit& unit, const ClipWalk& clips, Ara::Gait& gait, bool still)
{
	if (still) gait.haveHeading = false;   // its transport's turn is not its own
	constexpr float HEADINGS = 65536;
	const float circle = 2 * std::numbers::pi_v<float>;
	// heading grows from south to east: to the unit's left
	const int delta = ((unit.heading - gait.lastHeading + 32768) & 65535) - 32768;
	const bool toRight = gait.haveHeading && delta < 0;
	// one turn cycle is played in its own length at the unit's full turn rate
	const float fullTurn = std::max(1.0f, unit.unitDef->turnRate) * circle / HEADINGS * GAME_SPEED;
	const Ara::Pose pose = Ara::StepGait(gait, !still, unit.speed.w, unit.heading, GAME_SPEED, clips.walk.seconds, clips.left.seconds,
		clips.stride, fullTurn * clips.left.seconds);
	const ClipWalk::Clip& clip = !pose.turn ? clips.walk : (toRight ? clips.right : clips.left);
	// StepGait runs the turn phase backwards to the right; the right clip is its own and plays forwards
	const float time = (pose.turn && toRight) ? clip.seconds - pose.phase : pose.phase;
	for (const ClipWalk::Track& t : clip.tracks) {
		const float v = Ara::Sample(t.keys, time) * pose.weight;
		if (t.rotation) script.TurnNow(t.piece, t.axis, v * Ara::RADIANS);
		else script.MoveNow(t.piece, t.axis, v);
		ShowBetweenSteps(script, t.piece);
	}
}

} // namespace KT1::UnitScripts
