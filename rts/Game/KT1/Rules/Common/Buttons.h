/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rules: a unit's order buttons as a ported gadget's UnitCreated set them (Spring.FindUnitCmdDesc, EditUnitCmdDesc, InsertUnitCmdDesc).

#ifndef KT1_RULES_COMMON_BUTTONS_H
#define KT1_RULES_COMMON_BUTTONS_H

#include <utility>

#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/Unit.h"

namespace KT1::Buttons {

inline int Find(const CUnit& u, int id) {   // -1: none
	const auto& list = u.commandAI->GetPossibleCommands();
	for (size_t i = 0; i < list.size(); ++i) if (list[i]->id == id) return static_cast<int>(i);
	return -1;
}
inline SCommandDescription Make(int id, int type, const char* name, const char* action) {
	SCommandDescription d;
	d.id = id;
	d.type = type;
	d.name = name;
	d.action = action;
	return d;
}
inline void Add(CUnit& u, SCommandDescription&& d) { u.commandAI->InsertCommandDescription(-1u, std::move(d)); }   // KT1 lint: allow direct-write,number-label a button; behind the last
// change(description) edits the button; nothing without it
template<class F> bool Edit(CUnit& u, int id, F&& change) {
	const int i = Find(u, id);
	if (i < 0) return false;
	SCommandDescription d = *u.commandAI->GetPossibleCommands()[i];
	change(d);
	u.commandAI->UpdateCommandDescription(i, std::move(d));   // KT1 lint: allow direct-write a button
	return true;
}

} // namespace KT1::Buttons

#endif
