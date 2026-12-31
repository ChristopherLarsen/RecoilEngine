/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef _FACTORY_H
#define _FACTORY_H

#include "Sim/Units/Unit.h"
#include "Sim/Misc/NanoPieceCache.h"
#include "Sim/Units/CommandAI/Command.h"
#include "System/float3.h"

struct UnitDef;
struct Command;
class CCommandQueue;
class CFactory;

class CFactory : public CUnit
{
public:
	CR_DECLARE(CFactory)

	CFactory();

	void StartBuild(const UnitDef* buildeeDef);
	void UpdateBuild(CUnit* buildee);
	void FinishBuild(CUnit* buildee);
	void StopBuild();
	bool IsCurrentBuildeeMatchingBuildQueueFront(const CCommandQueue& buildQueue) const;
	/// @return whether the to-be-built unit is enqueued
	unsigned int QueueBuild(const UnitDef* buildeeDef, const Command& buildCmd);

	void KT1SendOff(CUnit* unit);   // KT1 hook: a finished unit it did not build leaves as its product (Rules/OrbitBase)

	void Update();

	void DependentDied(CObject* o);
	void CreateNanoParticle(bool highPriority = false);

	/// supply the build piece to speed up
	float3 CalcBuildPos(int buildPiece = -1, const UnitDef* buildeeDef = nullptr);

	void PreInit(const UnitLoadParams& params);
	bool ChangeTeam(int newTeam, ChangeType type);

	// KT1 hook ORD-012 R6: an enemy that takes a factory gets the unit it was building, at its progress and paused
	struct KT1Carry { const UnitDef* def = nullptr; float progress = 0.0f; bool pause = false; };
	KT1Carry KT1CarryOf(bool hostile) const;   // def nullptr: it carries none
	void KT1TakeCarry(const KT1Carry& carry);
	const Command* KT1CarryOrder() const;      // the kept build's order while it waits, else nullptr
	bool KT1CarryWaits() const { return KT1CarryOrder() != nullptr; }                // the kept build is still queued and has not started again

	const NanoPieceCache& GetNanoPieceCache() const { return nanoPieceCache; }
	      NanoPieceCache& GetNanoPieceCache()       { return nanoPieceCache; }

private:
	void SendToEmptySpot(CUnit* unit);
	void AssignBuildeeOrders(CUnit* unit);

public:
	float buildSpeed;

	//BuggerOff fine tuning
	float boOffset;
	float boRadius;
	int boRelHeading;
	bool boSherical;
	bool boForced;
	bool boPerform;

	CUnit* curBuild;

	enum {
		FACTORY_SKIP_BUILD_ORDER = 0,
		FACTORY_KEEP_BUILD_ORDER = 1,
		FACTORY_NEXT_BUILD_ORDER = 2,
	};

private:
	const UnitDef* curBuildDef;
	int lastBuildUpdateFrame;
	int kt1NextAsk; // RR-13: the frame it next asks the units on its build spot to step aside
	float kt1CarryProgress; // PARITY:FAC-PROD-2 progress carried to the build an enemy capture keeps
	uint32_t kt1CarryTag; // that build's order: its progress goes to no other

	Command finishedBuildCommand;

	NanoPieceCache nanoPieceCache;
};

#endif // _FACTORY_H
