/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DS-000086 (PARITY:faf-re Unit::SetPaused): pause is a per-unit flag in the original, so a queue edit never clears it. Ours
// is a CMD_WAIT at the queue front; a non-Shift order on a mobile builder flushes the queue and so must put it back.
// A factory keeps its own pause (its production queue inserts after the wait). A Stop and the wait toggle itself are not edits.
#ifndef KT1_CORE_ORDERS_PAUSE_KEEP_H
#define KT1_CORE_ORDERS_PAUSE_KEEP_H

namespace KT1::Core::Orders {

inline bool KeepsPauseOnFlush(bool mobileBuilder, bool frontWait, int cmd, int waitCmd, int stopCmd) {
	return mobileBuilder && frontWait && cmd != waitCmd && cmd != stopCmd;
}

} // namespace KT1::Core::Orders

#endif
