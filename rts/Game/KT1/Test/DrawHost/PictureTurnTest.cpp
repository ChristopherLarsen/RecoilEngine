/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/DrawHost/PictureTurn.h"
#include <future>
#include <thread>

using KT1::Core::DrawHost::HandOver;
using KT1::Core::DrawHost::PictureTurn;

namespace {
	// the display thread of the tests: stops inside each half of a picture until told to go on
	struct Held {
		PictureTurn turn;
		std::promise<void> reading, read, swapping, swap;
		int pictures = 0;   // under the lock
		std::thread thread{[this] {
			std::unique_lock lock(turn.mutex);
			while (!turn.Quitting()) {
				turn.changed.wait(lock, [&] { return turn.Quitting() || turn.MayStart(); });
				if (turn.Quitting()) break;
				const bool hold = pictures++ == 0;
				turn.Start(lock);
				if (hold) { reading.set_value(); read.get_future().wait(); }
				turn.ReadDone();
				if (hold) { swapping.set_value(); swap.get_future().wait(); }
				turn.Shown(lock);
			}
		}};
		int Pictures() { std::lock_guard lock(turn.mutex); return pictures; }
	};
}

KT1_CASE("ASYNCVIEW-NOWAIT", "a step ends while a picture is still being drawn; the scene opens before the swap is over") {
	Held h;
	h.turn.Begin();
	h.reading.get_future().wait();
	h.turn.End();                      // hangs here if the end of a step waits for the picture
	h.turn.Begin();                    // a second step without a drawn frame
	h.turn.End();
	KT1_CHECK(h.Pictures() == 1);
	auto open = std::async(std::launch::async, [&] { h.turn.AwaitRead(); });
	KT1_CHECK(open.wait_for(std::chrono::milliseconds(20)) == std::future_status::timeout);
	h.read.set_value();
	open.wait();
	h.swapping.get_future().wait();
	h.turn.AwaitRead();                // the swap alone does not hold the scene
	auto window = std::async(std::launch::async, [&] { h.turn.AwaitShown(); });
	KT1_CHECK(window.wait_for(std::chrono::milliseconds(20)) == std::future_status::timeout);
	h.swap.set_value();
	window.wait();
	KT1_CHECK(h.Pictures() == 1);      // none started after the last End
	h.turn.Quit();
	h.thread.join();
}

KT1_CASE("ASYNCVIEW-FENCE", "a main thread that clears the fence as soon as it may does not make the picture look failed") {
	struct Swift {                     // the main thread gets in before ReadDone returns: SceneOpen
		int*& fence;
		int cleared = 0;
		void ReadDone() { fence = nullptr; ++cleared; }
	};
	int sync = 0;
	int* fence = &sync;
	Swift swift{fence};
	KT1_CHECK(HandOver(swift, fence));
	KT1_CHECK(fence == nullptr && swift.cleared == 1);
	KT1_CHECK(!HandOver(swift, fence) && swift.cleared == 2);   // no fence made: a failure, and the main thread still goes on
}

KT1_CASE("ASYNCVIEW-TURN", "no picture reads a scene while it changes, none is on the window with the main thread's drawing") {
	PictureTurn turn;
	// plain on purpose: a run with -fsanitize=thread reports any access the turns do not order
	int scene[2] = {}, window = 0;
	int torn = 0, pictures = 0;
	std::thread display([&] {
		std::unique_lock lock(turn.mutex);
		while (!turn.Quitting()) {
			turn.changed.wait(lock, [&] { return turn.Quitting() || turn.MayStart(); });
			while (turn.MayStart()) {
				turn.Start(lock);
				torn += scene[0] != scene[1];
				turn.ReadDone();
				++window;
				++pictures;
				turn.Shown(lock);
			}
		}
	});
	int drawn = 0;
	for (int frame = 0; frame < 4000; ++frame) {
		for (int step = 0; step <= frame % 3; ++step) {
			turn.Begin();
			if (frame % 5 == 0) std::this_thread::yield();
			turn.End();
		}
		turn.AwaitRead();
		++scene[0];
		++scene[1];
		turn.AwaitShown();
		++window;
		++drawn;
	}
	turn.Quit();
	display.join();
	KT1_CHECK(torn == 0);
	KT1_CHECK(window == drawn + pictures);
}
