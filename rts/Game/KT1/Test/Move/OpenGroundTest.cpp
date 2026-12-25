/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/OpenGround.h, engine-free: a box is open exactly when no square of it is closed.

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/OpenGround.h"

#include <random>
#include <vector>

using namespace KT1::Core::Move;

KT1_CASE("MOVE-OPEN-GROUND", "every box answers as its squares do, for each class, through terrain changes") {
	constexpr int X = 61, Z = 43;   // no whole number of tiles
	std::mt19937 dice(7);
	std::vector<char> ground[2] = {std::vector<char>(X * Z), std::vector<char>(X * Z)};
	OpenGround open;
	int yes = 0, no = 0, wrong = 0;
	for (uint32_t version = 1; version <= 40; ++version) {
		for (int n = 0; n < 30; ++n)
			ground[dice() % 2][dice() % (X * Z)] = dice() % 3 == 0;
		for (int n = 0; n < 2000; ++n) {
			const int k = dice() % 2;
			const int x0 = int(dice() % (X + 4)) - 2, z0 = int(dice() % (Z + 4)) - 2;
			const int x1 = x0 + int(dice() % 20), z1 = z0 + int(dice() % 20);
			bool plain = x0 >= 0 && z0 >= 0 && x1 < X && z1 < Z;
			for (int z = z0; z <= z1 && plain; ++z)
				for (int x = x0; x <= x1 && plain; ++x)
					plain = ground[k][x + z * X] == 0;
			const bool got = open.Open(k, x0, z0, x1, z1, X, Z, version, [&](int x, int z) { return ground[k][x + z * X] != 0; });
			wrong += got != plain;
			(plain ? yes : no)++;
		}
	}
	KT1_CHECK(wrong == 0);
	KT1_CHECK(yes > 5000 && no > 5000);
}

KT1_CASE("MOVE-OPEN-GROUND-READS", "a tile is read once for a state of the terrain, and another map starts anew") {
	OpenGround open;
	int reads = 0;
	const auto none = [&](int, int) { ++reads; return false; };
	KT1_CHECK(open.Open(0, 1, 1, 6, 6, 32, 32, 1, none) && reads == 64);
	KT1_CHECK(open.Open(0, 0, 0, 7, 7, 32, 32, 1, none) && reads == 64);
	KT1_CHECK(open.Open(0, 0, 0, 7, 7, 32, 32, 2, none) && reads == 128);
	KT1_CHECK(open.Open(0, 0, 0, 7, 7, 16, 32, 2, none) && reads == 192);
}
