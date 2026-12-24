/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef _BUILDER_H
#define _BUILDER_H

#include <string>

#include "Sim/Misc/NanoPieceCache.h"
#include "Sim/Units/Unit.h"
#include "System/float3.h"

struct UnitDef;
struct BuildInfo;
struct Command;
class CFeature;
class CSolidObject;

class CBuilder : public CUnit
{
private:
	void PreInit(const UnitLoadParams& params);

public:
	inline float f3Dist(const float3& a, const float3& b) const { return (f3Len(a - b)); }
	inline float f3SqDist(const float3& a, const float3& b) const { return (f3SqLen(a - b)); }
	inline float f3Len(const float3& a) const { return (range3D ? a.Length() : a.Length2D()); }
	inline float f3SqLen(const float3& a) const { return (range3D ? a.SqLength() : a.SqLength2D()); }

public:
	CR_DECLARE(CBuilder)

	CBuilder();

	void Update();
	void SlowUpdate();
	void DependentDied(CObject* o);

	bool UpdateTerraform(const Command& fCommand);
	bool AssistTerraform(const Command& fCommand);
	bool UpdateBuild(const Command& fCommand);
	bool UpdateReclaim(const Command& fCommand);
	bool UpdateResurrect(const Command& fCommand);
	bool UpdateCapture(const Command& fCommand);

	bool StartBuild(BuildInfo& buildInfo, CFeature*& feature, bool& inWaitStance, bool& limitReached);
	bool KT1StartProduct(const UnitDef* product, int facing, bool& limitReached);   // KT1 hook: SPC-015, inside this unit
	float CalculateBuildTerraformCost(BuildInfo& buildInfo);
	void StopBuild(bool callScript = true);
	bool ChangeTeam(int newTeam, ChangeType type) override;   // KT1 hook: V19, a given mobile factory keeps its product
	CUnit* KT1InsideJob() const;   // KT1 hook: V19, the unfinished unit a mobile factory is making inside itself, else none
	void SetRepairTarget(CUnit* target);
	void SetReclaimTarget(CSolidObject* object);
	void StartRestore(float3 centerPos, float radius);
	bool ScriptStartBuilding(float3 pos, bool silent);

	void HelpTerraform(CBuilder* unit);
	void CreateNanoParticle(const float3& goal, float radius, bool inverse, bool highPriority = false, const CUnit* targetUnit = nullptr, bool fadeWhenTargetComplete = false);
	void SetResurrectTarget(CFeature* feature);
	void SetCaptureTarget(CUnit* unit);

	bool CanAssistUnit(const CUnit* u, const UnitDef* def = nullptr) const;
	bool CanRepairUnit(const CUnit* u) const;

	const NanoPieceCache& GetNanoPieceCache() const { return nanoPieceCache; }
	      NanoPieceCache& GetNanoPieceCache()       { return nanoPieceCache; }

public:
	constexpr static int TERRA_SMOOTHING_RADIUS = 3;

	bool range3D; ///< spheres instead of infinite cylinders for range tests

	float buildDistance;
	float buildSpeed;
	float repairSpeed;
	float reclaimSpeed;
	float resurrectSpeed;
	float captureSpeed;
	float terraformSpeed;

	CFeature* curResurrect;
	int lastResurrected;
	CUnit* curBuild;
	int kt1WorkOff = 0;   // KT1 hook: V19 a command unit's fitted weapons are off (Core/Builders/WorkWeapons.h); saved
	CUnit* curCapture;
	CSolidObject* curReclaim;
	bool reclaimingUnit;
	CBuilder* helpTerraform;

	bool terraforming;
	float terraformHelp;
	float myTerraformLeft;
	enum TerraformType {
		Terraform_Building,
		Terraform_Restore
	} terraformType;
	int tx1,tx2,tz1,tz2;
	float3 terraformCenter;
	float terraformRadius;

private:
	NanoPieceCache nanoPieceCache;

	// KT1 hook (port 10-069): the repair target's position at the previous repair tick; saved (DS-000025)
	float3 repairLastPos;
	bool repairPosSeen;
};

#endif // _BUILDER_H
