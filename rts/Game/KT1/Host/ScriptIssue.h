/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_HOST_SCRIPT_ISSUE_H
#define KT1_HOST_SCRIPT_ISSUE_H

#include <cstdint>

#include "Game/KT1/Core/Move/GroupOrder.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"

// KT1 hook PTH-009: one script order to several units is one command to all of them, as a player's is, so they do not push each
// other while they carry it out (PARITY: faf-re Sim::DoCollisionsFor, the test of the current command; DS-000029)
class KT1ScriptIssue {
public:
	KT1ScriptIssue(): before(Command::kt1IssueScope) {
		static int32_t lastFrame = -1;
		static uint32_t calls = 0;
		calls = KT1::Core::Move::NextCountInFrame(gs->frameNum, lastFrame, calls);
		lastFrame = gs->frameNum;
		Command::kt1IssueScope = KT1::Core::Move::ScriptIssueId(gs->frameNum, calls);
	}
	~KT1ScriptIssue() { Command::kt1IssueScope = before; }
	KT1ScriptIssue(const KT1ScriptIssue&) = delete;
	KT1ScriptIssue& operator=(const KT1ScriptIssue&) = delete;
private:
	const uint64_t before;
};

#endif
