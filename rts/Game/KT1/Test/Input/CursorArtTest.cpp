/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Input/CursorArt.h"

#include <set>

namespace C = KT1::Core::Input;

KT1_CASE("INPUT-CURSOR-FRAMES", "UI23: each cursor runs the original's frame count at 12 a second; the queued, far and ally forms take their order's count; still ones stay still (lua.nx2:lua/skins/skins.lua:184-218)") {
	KT1_CHECK(C::CursorKind("sp_move_add_32") == "move_add" && C::CursorKind("sp_attack_ground_red_64") == "attack_ground_red");
	KT1_CHECK(C::CursorKind("cursormove").empty() && C::CursorKind("sp_move").empty() && C::CursorKind("sp_move_x").empty());
	const auto frames = [](const char* file) { return C::CursorAnimOf(file).frames; };
	KT1_CHECK(frames("sp_move_32") == 12 && frames("sp_move_add_48") == 12 && frames("sp_attack_red_32") == 11 && frames("sp_attack_ground_red_24") == 11);
	KT1_CHECK(frames("sp_fight_b_red_32") == 12 && frames("sp_reclaim_far_32") == 23 && frames("sp_repair_ally_32") == 7 && frames("sp_patrol_32") == 5);
	KT1_CHECK(frames("sp_guard_ally_40") == 10 && frames("sp_capture_32") == 9 && frames("sp_load_32") == 14 && frames("sp_unload_32") == 14);
	KT1_CHECK(frames("sp_sacrifice_32") == 13 && frames("sp_ping_32") == 11 && frames("sp_shot_kill_32") == 8 && frames("sp_shot_nokill_64") == 8);
	KT1_CHECK(frames("sp_ferry_32") == 1 && frames("sp_teleport_48") == 1 && frames("sp_reclaim_unavailable_32") == 1);
	KT1_CHECK(frames("sp_busy_32") == 0 && frames("sp_normal_32") == 0 && frames("cursornormal") == 0);   // as the engine finds them
	const float length = C::CursorAnimOf("sp_move_32").length;
	KT1_CHECK(length > 0.0833f && length < 0.0834f);
}

KT1_CASE("INPUT-CURSOR-STAND-INS", "UI23: the sacrifice, ferry and teleport slots read their own image when it is there, else the ally repair's, the ally guard's and the white reticle's at the same size; a frame not drawn yet is frame 0 shaded") {
	const std::set<std::string> none;
	const std::set<std::string> drawn{"anims/sp_sacrifice_32_0.png"};
	const auto in = [](const std::set<std::string>& files) { return [&files](const std::string& f) { return files.count(f) > 0; }; };
	KT1_CHECK(C::CursorFiles("sp_sacrifice_32", in(none)) == "sp_repair_ally_32" && C::CursorFiles("sp_ferry_64", in(none)) == "sp_guard_ally_64");
	KT1_CHECK(C::CursorFiles("sp_teleport_48", in(none)) == "sp_reticle_48" && C::CursorFiles("sp_teleport_48", in({"anims/sp_teleport_48_0.png"})) == "sp_teleport_48");
	KT1_CHECK(C::CursorFiles("sp_sacrifice_32", in(drawn)) == "sp_sacrifice_32" && C::CursorFiles("sp_move_32", in(none)) == "sp_move_32");
	KT1_CHECK(C::StandInShade(0, 12) == 1.0f && C::StandInShade(0, 1) == 1.0f && C::StandInShade(6, 12) > 0.499f && C::StandInShade(6, 12) < 0.501f);
	uint8_t px[8] = {200, 100, 40, 255, 0, 0, 0, 0};
	C::StandInFrame(px, 2, 1, 0, 12);
	KT1_CHECK(px[0] == 200 && px[1] == 100 && px[2] == 40 && px[3] == 255);
	C::StandInFrame(px, 2, 1, 6, 12);
	KT1_CHECK(px[0] == 100 && px[1] == 50 && px[2] == 20 && px[3] == 255 && px[7] == 0);   // the colour halves, the alpha stays
}

KT1_CASE("INPUT-CURSOR-READOUTS", "UI23: the teleport readout sums the energy of every jumping unit with its rate over the longest time, dashes off the map; the capture readout shows energy with its drain and mm:ss (lua.nx2:lua/ui/controls/reticles/teleport.lua:60-85, capture.lua:95-145)") {
	KT1_CHECK(!C::TeleportReadout({}, true));
	const auto two = C::TeleportReadout({{3000.0f, 10.0f}, {1000.0f, 20.0f}}, true);
	KT1_CHECK(two && two->energy == "4,000 (-200)" && two->time == "20.0");
	const auto off = C::TeleportReadout({{3000.0f, 10.0f}}, false);
	KT1_CHECK(off && off->energy == "--" && off->time == "--");
	const auto still = C::TeleportReadout({{500.0f, 0.0f}}, true);
	KT1_CHECK(still && still->energy == "500 (-0)" && still->time == "0.0");
	KT1_CHECK(!C::CaptureReadout(100.0f, 500.0f, 0.0f));
	const auto one = C::CaptureReadout(200.0f, 500.0f, 1.0f), both = C::CaptureReadout(200.0f, 500.0f, 2.0f);
	KT1_CHECK(one && one->energy == "500 (-5)" && one->time == "01:40");
	KT1_CHECK(both && both->energy == "500 (-10)" && both->time == "00:50");
	const auto bare = C::CaptureReadout(0.0f, 0.0f, 1.0f);   // the original's fallbacks: build time 10, energy 100
	KT1_CHECK(bare && bare->energy == "100 (-20)" && bare->time == "00:05");
	const auto carry = C::CaptureReadout(119.2f, 100.0f, 1.0f);   // 59.6 s reads 01:00
	KT1_CHECK(carry && carry->time == "01:00");
}
