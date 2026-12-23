/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <condition_variable>
#include <mutex>

namespace KT1::Core::DrawHost {
	// Who may touch what between the main thread and the display thread (Host/AsyncView). The display thread starts a
	// picture only between Begin and End. A picture has two halves: it reads the last frame's scene, then it only waits
	// for the window's swap. The end of a step waits for neither: the main thread waits for the first half right before it
	// changes the scene, and for the second right before it draws to the window.
	class PictureTurn {
	public:
		std::mutex mutex;
		std::condition_variable changed;

		// main thread
		void Begin() { Set(work, true); }
		void End() { Set(work, false); }
		void Quit() { Set(quit, true); }
		void AwaitRead() { Await(reading); }
		void AwaitShown() { Await(showing); }

		// display thread, with the lock held: whether a picture may start
		bool MayStart() const { return work && !quit; }
		bool Quitting() const { return quit; }
		// releases the lock for the picture
		void Start(std::unique_lock<std::mutex>& lock) {
			reading = showing = true;
			lock.unlock();
		}
		// without the lock: from here on the picture reads nothing the main thread writes
		void ReadDone() { Set(reading, false); }
		// takes the lock again: the window is the main thread's too
		void Shown(std::unique_lock<std::mutex>& lock) {
			lock.lock();
			reading = showing = false;
			changed.notify_all();
		}

	private:
		bool work = false, quit = false, reading = false, showing = false;

		void Set(bool& flag, bool value) {
			std::lock_guard lock(mutex);
			flag = value;
			changed.notify_all();
		}
		void Await(const bool& flag) {
			std::unique_lock lock(mutex);
			changed.wait(lock, [&] { return !flag; });
		}
	};

	// Ends the first half of a picture; true if its fence was made. The fence belongs to the main thread from ReadDone on, which
	// may delete and clear it at once: it is looked at before that, never after.
	template<class Turn, class Fence>
	bool HandOver(Turn& turn, const Fence& fence) {
		const bool made = fence != nullptr;
		turn.ReadDone();
		return made;
	}
}
