/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 freeze recorder (setting KT1FreezeRecorder, on for players): all a hook needs. Every SCOPED_TIMER opens a Scope, so that the
// recorder's thread can see what the main thread is doing. Nothing here gives anything back to the game.

#ifndef KT1_PROF_FREEZE_HOOKS_H
#define KT1_PROF_FREEZE_HOOKS_H

#include "Game/KT1/Core/Freeze/ScopeStack.h"

#include <atomic>

namespace KT1::Freeze {

inline std::atomic<bool> on{false};
inline Core::Freeze::ScopeStack stack;
inline bool (*isMain)() = nullptr;                                            // both set before `on`
inline void (*noteHook)(const char* kind, const char* what) = nullptr;

// a part of the main thread's work, until the end of the block. On any other thread it does nothing
class Scope {
public:
	explicit Scope(const char* name) : open(on.load(std::memory_order_acquire) && isMain()) { if (open) stack.Open(name); }
	~Scope() { if (open) stack.Close(); }
	Scope(const Scope&) = delete;
	Scope& operator=(const Scope&) = delete;

private:
	const bool open;
};

// something rare that may take long, such as a file that is loaded; any thread
inline void Note(const char* kind, const char* what) {
	if (on.load(std::memory_order_acquire)) noteHook(kind, what);
}

} // namespace KT1::Freeze

#endif
