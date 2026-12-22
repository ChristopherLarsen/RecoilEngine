/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 teleport arrival cases (DS-000260).

#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Abilities/TeleportArrival.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;

struct Scene {
	std::map<int32_t, float> units, features;   // id -> the gap between the landing point and its body
	std::map<int32_t, float> sheltered;         // id -> the damage a bubble leaves it
	float radius = 32, damage = 100;
	std::map<int32_t, float> took;
	std::vector<std::string> steps;
	mutable bool rightBlast = true;             // every Shelter call named the blast Shield returned

	std::vector<int32_t> Reached(const std::map<int32_t, float>& all) const {
		std::vector<int32_t> out;
		for (const auto& [id, gap] : all) if (gap <= radius) out.push_back(id);
		return out;
	}
	int32_t Shield() { steps.push_back("shield"); return 5; }
	std::vector<int32_t> Units() const { return Reached(units); }
	std::vector<int32_t> Features() const { return Reached(features); }
	float Shelter(int32_t blast, int32_t id) const { rightBlast = rightBlast && blast == 5; return sheltered.contains(id) ? sheltered.at(id) : damage; }
	void Unit(int32_t id, float amount) { took[id] += amount; steps.push_back("unit"); }
	void Feature(int32_t id) { took[id] += damage; steps.push_back("feature"); }
	void Fell() { steps.push_back("fell"); }
};

KT1_CASE("DS-000260", "a teleport's arrival hurts what its sphere reaches: not aircraft overhead nor itself, but wrecks and props") {
	Scene s;
	s.units = {{1, 0}, {2, 10}, {3, 160}, {4, 32}, {5, 33}};   // 1 arrives; 3 flies above the spot
	s.features = {{11, 5}, {12, 40}};
	Arrive(1, s.damage, s);
	KT1_CHECK(s.rightBlast);
	KT1_CHECK((s.took == std::map<int32_t, float>{{2, 100.0f}, {4, 100.0f}, {11, 100.0f}}));
	KT1_CHECK((s.steps == std::vector<std::string>{"shield", "unit", "unit", "feature", "fell"}));
}

KT1_CASE("DS-000260-SHIELD", "a bubble takes the blast first; who it covers keeps the rest or nothing") {
	Scene s;
	s.units = {{2, 10}, {3, 10}, {4, 10}};
	s.sheltered = {{2, 0.0f}, {3, 40.0f}};
	Arrive(1, s.damage, s);
	KT1_CHECK(s.rightBlast);
	KT1_CHECK((s.took == std::map<int32_t, float>{{3, 40.0f}, {4, 100.0f}}));
}

KT1_CASE("DS-000260-FELL", "without damage the push still fells the trees") {
	Scene s;
	s.units = {{2, 10}};
	Arrive(1, 0, s);
	KT1_CHECK(s.rightBlast);
	KT1_CHECK(s.took.empty() && s.steps == std::vector<std::string>{"fell"});
}
}
