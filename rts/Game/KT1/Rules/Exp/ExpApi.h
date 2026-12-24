/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 SPC-015: a mobile factory can queue several products at the same point.

#ifndef KT1_RULES_EXP_API_H
#define KT1_RULES_EXP_API_H

struct Command;

namespace KT1::ExpApi {
bool QueueProduct(int builderDef, const Command& command);
bool MakesInside(int product, int maker);            // the product in the making rides in this maker
bool LostWithJob(int product, int maker, bool unfinished);   // V19: it goes when the maker stops, dies or changes owner
void Kept(int product, int maker);                   // V19: entered again after an owner change took them off the books
bool LettingOut(int maker);                         // its last product is still on the way out: the next waits
bool MobileFactory(int def);                        // it builds its products beside its other orders, on the move too
void RallyEmptied(int maker);                       // the last of the player's rally orders for a mobile factory is gone
bool Home(int maker, float& x, float& z);           // where a mobile factory's finished units gather without a player's rally
bool Product(int builderDef, int command);          // a build order of a mobile factory for a mobile unit
}

#endif
