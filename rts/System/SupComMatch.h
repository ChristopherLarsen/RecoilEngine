/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

/* SupCom: which match of this process runs. The next match starts in the same process (SpringApp::Reload), so a value kept from the
 * match before (a synced option, a mark with a frame number) makes a client that has played already differ from one that has not: a
 * desync (docs/engine/DESYNC-AUDIT-2026-12-23.md in the game repository, row 3). Code of the simulation keeps such a value in one of
 * these instead of a plain static, and a value by unit or weapon def in the def. */
#ifndef SUPCOM_MATCH_H
#define SUPCOM_MATCH_H

#include <atomic>
#include <cstdint>

namespace SupComMatch {
	inline std::atomic<unsigned> number{0};
	inline constexpr unsigned NO_MATCH = ~0u;

	inline unsigned Number() { return number.load(std::memory_order_relaxed); }
	/// CGameSetup, each time it takes the setup of a match. No simulation runs then
	inline void Next() { number.fetch_add(1, std::memory_order_relaxed); }

	/// a frame of this match: never equal to the same frame of another one
	inline std::uint64_t Stamp(int frame) { return (static_cast<std::uint64_t>(Number()) << 32) | static_cast<std::uint32_t>(frame); }

	/// a number read (from the match's options) at its first use in each match; any thread, each reads the same
	template<typename T> class Value {
	public:
		explicit constexpr Value(T (*readFn)()): read(readFn) {}
		operator T() const
		{
			const unsigned now = Number();
			if (match.load(std::memory_order_acquire) != now) [[unlikely]] {
				value.store(read(), std::memory_order_relaxed);
				match.store(now, std::memory_order_release);
			}
			return value.load(std::memory_order_relaxed);
		}
	private:
		T (*read)();
		mutable std::atomic<T> value{};
		mutable std::atomic<unsigned> match{NO_MATCH};
	};
}

#endif
