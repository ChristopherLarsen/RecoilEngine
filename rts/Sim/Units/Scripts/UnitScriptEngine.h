/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

/* heavily based on CobEngine.h */

#ifndef UNIT_SCRIPT_ENGINE_H
#define UNIT_SCRIPT_ENGINE_H

#include <vector>

#include "System/creg/creg_cond.h"

struct UnitDef;
class CUnit;
class CUnitScript;


class CUnitScriptEngine
{
	CR_DECLARE_STRUCT(CUnitScriptEngine)

public:
	void AddInstance(CUnitScript* instance);
	void RemoveInstance(CUnitScript* instance);
	void ReloadScripts(const UnitDef* udef);

	void AddNativeInstance(CUnitScript* instance);
	void RemoveNativeInstance(CUnitScript* instance);
	void NativeFrame(int frame);
	void Tick(int deltaTime);

	void Init() { animating.reserve(256); lastNativeFrame = -1; }
	void Kill() { animating.clear(); nativeScripts.clear(); }

	const auto& GetAnimating() const { return animating; }

	static void InitStatic();
	static void KillStatic();
private:
	CUnitScript* currentScript = nullptr;

	std::vector<CUnitScript*> animating;
	std::vector<CUnitScript*> nativeScripts;
	int lastNativeFrame = -1;   // the frame the native scripts last ran in
};

extern CUnitScriptEngine* unitScriptEngine;

#endif // UNIT_SCRIPT_ENGINE_H
