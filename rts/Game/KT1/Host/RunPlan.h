/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: the plan of an unattended run of a package without development Lua (tools/release/nolua_run.py). Only on the host of a
// game with one player:
//   kt1_run_save=<step>   at this step the game is saved to Saves/nolua.ssf
//   kt1_run_end=<step>    at this step the engine quits
//   kt1_run_speed=<x>     the game speed from the first step on
// Each writes a [KT1RUN] line. No option set: nothing is registered.

#ifndef KT1_HOST_RUN_PLAN_H
#define KT1_HOST_RUN_PLAN_H

namespace KT1::RunPlan {

void Start();
void Reset();

} // namespace KT1::RunPlan

#endif
