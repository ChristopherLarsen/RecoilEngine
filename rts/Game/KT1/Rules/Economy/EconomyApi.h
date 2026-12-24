/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy: the one way anything spends or is granted (today's GG.Eco; LUA-FREE ECON step S17). Unit and team ids and
// plain values. While system Economy is off every read answers its neutral value, every write does nothing and Lua owns
// the state: ask Active() first. Writes made while the caller runs in check mode are skipped.
//
// A consumer registers once at setup and asks each step; its grant runs in the next settle, in the order asked, among the
// Lua requests. A request made during a settle goes to the next one. No allocation per request.
#ifndef KT1_RULES_ECONOMY_API_H
#define KT1_RULES_ECONOMY_API_H

#include <cstdint>

#include "Game/KT1/Core/Economy/EconomyTypes.h"

namespace KT1 {

struct SimContext;

namespace Economy {

using ConsumerId = uint32_t;
// share: 0 to 1 of what was asked; unit and tag as asked (the unit may be gone: check)
using GrantFn = void (*)(void* self, const SimContext& context, int unit, uint32_t tag, float share);

bool Active();
// The caller has checked access to the unit. Fall back to the stock counters for untracked units.
bool ReadRates(int unit, Core::Economy::UnitRates& out);

ConsumerId AddConsumer(const char* system, void* self, GrantFn grant);
// amount: per settle. unit: takes part in the rotating remainder (REQ ECO-003 R9); -1: its exact share
void Request(const SimContext& context, int team, Core::Economy::Amounts amount, ConsumerId consumer, int unit, uint32_t tag);
void Gain(const SimContext& context, int team, Core::Economy::Amounts amount);   // reclaim income of this settle

Core::Economy::Amounts Stored(const SimContext& context, int team);
float Income(const SimContext& context, int team, Core::Economy::Resource resource);   // per second, as booked
Core::Economy::Amounts RequestedRate(const SimContext& context, int team);    // per second, averaged: requests and upkeep as asked, before rationing
Core::Economy::Amounts RequestedDrawn(const SimContext& context, int team);   // the last settle: what requests drew
Core::Economy::Amounts OverflowGiven(const SimContext& context, int team);    // the last settle's surplus to allies
bool StoreDepleted(const SimContext& context, int team);          // the army's energy store ran empty and is not yet back at the return level
float PowerFraction(const SimContext& context, int team);          // REQ ECO-003 R5, CMB-009 R2; 1: army not seen

void SetBuildSpeed(const SimContext& context, int unit, float speed);   // GG's SetUnitBuildSpeed record
float Rate(const SimContext& context, int unit, float fallback = 0);   // work per second, fallback only for an unregistered builder
void SetBase(const SimContext& context, int team, Core::Economy::Amounts storage);   // REQ ECO-001 R2
void SetExtra(const SimContext& context, int unit, Core::Economy::Amounts perSecond);
void AddExtra(const SimContext& context, int unit, Core::Economy::Amounts delta);
void SetAdjacency(const SimContext& context, int unit, float energy, float mass, float upkeep, float buildEnergy = 1, float buildMass = 1);
// what an adjacency discount leaves of a building drain of this unit's
void DiscountBuild(int unit, float& mass, float& energy);   // REQ ECO-014
void Adjacency(const SimContext& context, int unit, float& energy, float& mass, float& upkeep);
void SetProductionOff(const SimContext& context, int unit, bool off);
void SetWorkSuspended(const SimContext& context, int unit, bool suspended);   // REQ BLD-003 R4
void AddUpkeep(const SimContext& context, int unit, Core::Economy::Amounts perSecond);   // an enhancement's

bool UpkeepBlocksWork(const SimContext& context, int unit);
bool EnergyIntelOff(const SimContext& context, int unit);         // DS-000008: UpkeepBlocksWork, or energy upkeep with the store depleted        // GG.Eco.UpkeepOn(unit) == false
bool UpkeepOn(const SimContext& context, int unit);                // paid and not suspended
bool UpkeepShare(const SimContext& context, int unit, float& out);   // false: none yet
bool UpkeepEnergy(const SimContext& context, int unit, float& out);  // per second after adjacency; false: no upkeep
bool FreeSensors(const SimContext& context, int unit);              // DS-000251: radar and sonar are maintenance-free (eco_free_sensors)
bool FreeOmni(const SimContext& context, int unit);                 // a command unit or deputy: its omni is maintenance-free
float FieldScale(const SimContext& context, int unit);             // the field range factor; 1: no upkeep
int BookedSettles(const SimContext& context, int unit);            // settles that booked the unit's income

} // namespace Economy
} // namespace KT1

#endif
