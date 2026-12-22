/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "ModelPassSwitch.h"

#include "Rendering/Models/ModelsMemStorage.h"
#include "System/Config/ConfigHandler.h"

CONFIG(bool, KT1ModelPassBatch).defaultValue(true).description("Draw the plain shadows of all unit types in one call and bind nothing for types with nothing in a pass. Same picture either way.");
CONFIG(bool, KT1UniformsOnChange).defaultValue(true).description("Upload a unit's or feature's drawing values only when they changed, not every frame. Same picture either way.");

namespace KT1::ModelPassSwitch {

namespace {
bool batch = true;
}

void Begin() {
	batch = configHandler->GetBool("KT1ModelPassBatch");
	modelUniformsStorage.onlyChanged = configHandler->GetBool("KT1UniformsOnChange");
}

bool Batch() { return batch; }

} // namespace KT1::ModelPassSwitch
