/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Input/CameraPositions.h"

using KT1::Core::Input::CameraPositions;

KT1_CASE("INPUT-CAMERA-CYCLE", "cycle newest-first after advancing, keep the numeric cursor across additions") {
	CameraPositions<int> views;
	views.Remove();
	KT1_CHECK(views.Next() == nullptr);
	for (int i: {1, 2, 3}) views.Add(i);
	for (int expected: {2, 1, 3, 2}) {
		const auto* next = views.Next();
		KT1_CHECK(next && *next == expected);
	}
	views.Add(4);
	const auto* next = views.Next();
	KT1_CHECK(next && *next == 2);
}

KT1_CASE("INPUT-CAMERA-REMOVE", "remove the current position, advance on delete, wrap only on recall") {
	CameraPositions<int> views;
	for (int i: {1, 2, 3, 4, 5}) views.Add(i);
	views.Remove();
	KT1_CHECK(views.saved == (std::vector<int>{1, 2, 3, 4}));
	const auto* next = views.Next();
	KT1_CHECK(next && *next == 2);
	views.Remove();
	views.Remove();
	KT1_CHECK(views.saved == (std::vector<int>{1, 3, 4}));
	next = views.Next();
	KT1_CHECK(next && *next == 4);
}

KT1_CASE("INPUT-CAMERA-LONG", "adding a twenty-first position preserves the oldest view") {
	CameraPositions<int> views;
	for (int i = 1; i <= 21; ++i) views.Add(i);
	for (int i = 20; i >= 1; --i) {
		const auto* next = views.Next();
		KT1_CHECK(next && *next == i);
	}
}
