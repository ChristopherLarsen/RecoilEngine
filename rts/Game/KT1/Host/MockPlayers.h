/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: the mock players of the multiplayer stress harness (tools/net/mp_harness.py) and its net meter.
// Development only: with none of these mod options in the start script nothing here runs. Doc: game-build docs/net/HARNESS.md
//
// Mod options (the lobby's start script passes on every launch option that starts with mp_):
//   mp_x_<key>=<value>      the match gets the option <key> (any development option, which a lobby start would not pass on)
//   mp_mock=1               the computer opponent plays each army that a player leads, and that player's own process sends the
//                           army's orders over the network. Every client carries them out when they come back, as a real player's
//   mp_mock=sim             the same armies, but every client gives the orders by itself (no order traffic), for comparison
//   mp_meter=1              the [MPNET] lines without mock players (mp_mock turns them on)
//   mp_frames=<step>        the harness's match ends at this step
//   mp_quit=<seconds>       a headless process leaves this long after the end of the match
//   mp_desync=<step>:<name> this player's process draws one extra random number at this step: a real difference, to prove the check
//   mp_leave=<step>:<name>  this player leaves the match at this step, as one who quits does (HostLeaves, when it is the host)
//   mp_hang=<step>:<name>   this player's game hangs at this step for mp_hang_s seconds (120 when not given); its line stays alive
//
// Synced: Plays and Give answer the same on every client. All else only reads the match.

#ifndef KT1_HOST_MOCKPLAYERS_H
#define KT1_HOST_MOCKPLAYERS_H

#include <cstdint>
#include <string>
#include <vector>

struct Command;

namespace KT1::MockPlayers {

void Reset();

bool Plays(int team);                         // the computer opponent plays this army for its player
bool Give(int unit, const ::Command& c);        // the opponent's order. True: it is on its way, or its player is gone; do not carry it out
void Arrived(int player, int firstUnit, int units, const ::Command& c);   // an order batch from the network is about to be carried out

void StepEnd(int frame, float stepMs);        // after a sim step: sends the step's orders
void Update();                                // once per main loop: the meter
void Pong(int tag, int64_t sentMs, int64_t receivedMs);
void ServerFrame(int frame);
bool Late();                                  // more steps wait here than the engine means to keep: a headless process does not sleep now
void Ended(const std::vector<unsigned char>& winners);

} // namespace KT1::MockPlayers

#endif
