/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Silo: what other native rules read.

#ifndef KT1_RULES_SILO_API_H
#define KT1_RULES_SILO_API_H

namespace KT1::SiloApi {
bool Active();
float Store(int unit);   // missiles stored; -1: no silo
int Weapon(int unit);    // the weapon its stored missiles are; -1: none
bool Loading(int unit);                            // a missile is being made
float Progress(int unit);                          // the missile under construction, 0..1
bool Launching(int unit, float holdS, int born = 0);   // from a launch order until holdS after the missile leaves; holdS 0: the shared hold
bool TubeOpen(int unit, int weaponDef, int tube, int tubes, float holdS, int born = 0);   // the same for one tube of a launcher of `tubes`
bool Aims(int unit);                               // its missile defence has a silo's missile as its target
// while one stands, a Stop given clears orders only: the silo's automatic building, its queued missiles and the one in progress stay
class KeepsWork {
public:
	KeepsWork();
	~KeepsWork();
	KeepsWork(const KeepsWork&) = delete;
	KeepsWork& operator=(const KeepsWork&) = delete;
	static bool Now();
};
void Upgraded(int unit);   // a unit's upgrades changed (CMD-008 v6 missile upgrades)
void Carry(int unit, float store, float progress);   // a captured silo's stock moves to its successor
}

#endif
